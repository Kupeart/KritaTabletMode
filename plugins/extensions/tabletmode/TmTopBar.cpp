/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmTopBar.h"
#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"

#include <QAction>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSizePolicy>
#include <QVBoxLayout>

#include <KisDocument.h>
#include <kis_image.h>
#include <kis_image_animation_interface.h>

namespace Tm {

namespace {
// Adjust: the filters used most (possible Krita names, label)
const struct { const char *name; const char *label; } ADJUST_ROWS[] = {
    {"krita_filter_hsvadjustment", "Hue / Saturation"},
    {"krita_filter_levels", "Brightness (Levels)"},
    {"krita_filter_perchannel", "Curves"},
    {"krita_filter_colorbalance", "Color Balance"},
};
}

// ------------------------------------------------------------------ ColorDot

ColorDot::ColorDot(QWidget *parent)
    : QToolButton(parent)
{
    setFixedSize(sizes().btn, sizes().btn);
    setToolTip("Colour: tap = wheel, hold = previous colour, drag to the canvas = fill");
    setFocusPolicy(Qt::NoFocus);
}

void ColorDot::mousePressEvent(QMouseEvent *e)
{
    m_since.start();
    m_p0 = e->globalPos();
    m_pressed = true;
    m_dragging = false;
    QToolButton::mousePressEvent(e);
}

void ColorDot::mouseMoveEvent(QMouseEvent *e)
{
    if (m_pressed && (m_dragging || (e->globalPos() - m_p0).manhattanLength() > 24)) {
        m_dragging = true;
        Q_EMIT dragged(e->globalPos());
    }
}

void ColorDot::mouseReleaseEvent(QMouseEvent *e)
{
    const bool was = m_dragging;
    m_dragging = false;
    m_pressed = false;
    const bool isLong = m_since.isValid() && m_since.elapsed() >= HOLD_MS;
    const bool inside = rect().contains(e->pos());
    QToolButton::mouseReleaseEvent(e);
    if (was) {
        Q_EMIT dropped(e->globalPos());
    } else if (inside) {
        if (isLong) {
            Q_EMIT held();
        } else {
            Q_EMIT tapped();
        }
    }
}

void ColorDot::setColor(const QColor &c)
{
    if (c != m_color) {
        m_color = c;
        update();
    }
}

void ColorDot::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    const int b = sizes().btn;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(pen(t.edge, 1.5));
    p.setBrush(m_color);
    p.drawEllipse(QRectF(7, 7, b - 14, b - 14));
    p.setPen(pen(t.text, 1));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(5.5, 5.5, b - 11, b - 11));
}

// ------------------------------------------------------------------ TopBar

TopBar::TopBar(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setProperty("tmName", QStringLiteral("tmTopBar"));
    QHBoxLayout *lay = new QHBoxLayout(this);
    lay->setContentsMargins(6, 3, 6, 3);
    lay->setSpacing(4);

    // the wrench = the Actions popover (File, Edit, Image, View, Animation, Settings)
    actionsBtn = new IconButton(icon("tools"), "Actions: file, edit, image, view, animation, settings");
    actionsBtn->setObjectName("tmActionsBtn");
    connect(actionsBtn, &QToolButton::clicked, this, [this] { c->toggleActions(actionsBtn); });
    lay->addWidget(actionsBtn);
    searchBtn = new IconButton(icon("search"), "Search actions");
    searchBtn->setObjectName("tmSearchBtn");
    connect(searchBtn, &QToolButton::clicked, this, [] { act("command_bar_open"); });
    lay->addWidget(searchBtn);
    galleryBtn = new IconButton(icon("gallery"), "Gallery: your pictures");
    galleryBtn->setObjectName("tmGalleryBtn");
    connect(galleryBtn, &QToolButton::clicked, this, [this] { c->openGallery(); });
    lay->addWidget(galleryBtn);
    lay->addSpacing(8);
    adjustBtn = menuButton(icon("adjust"), "Adjustments and filters", [this](QMenu *m) { fillAdjust(m); });
    adjustBtn->setObjectName("tmAdjustBtn");
    lay->addWidget(adjustBtn);

    lay->addStretch(1);
    mid = new QWidget();
    QVBoxLayout *midLay = new QVBoxLayout(mid);
    midLay->setContentsMargins(0, 0, 0, 0);
    midLay->setSpacing(0);
    docLabel = new QLabel("");
    docLabel->setObjectName("tmDocLabel");
    docLabel->setAlignment(Qt::AlignCenter);
    docInfo = new QLabel("");
    docInfo->setObjectName("tmDocInfo");
    docInfo->setProperty("dim", QStringLiteral("true"));
    docInfo->setAlignment(Qt::AlignCenter);
    midLay->addWidget(docLabel);
    midLay->addWidget(docInfo);
    mid->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    lay->addWidget(mid, 3);
    lay->addStretch(1);

    auto btn = [&](const QString &key, const QString &tip, std::function<void()> fn, bool checkable,
                   const QString &objName) {
        IconButton *b = new IconButton(icon(key), tip, nullptr, QString(), checkable);
        b->setObjectName(objName);
        if (fn) connect(b, &QToolButton::clicked, this, [fn] { fn(); });
        lay->addWidget(b);
        return b;
    };

    brushBtn = btn("KritaShape/KisToolBrush", "Brush: tap = brush, tap again = brushes", nullptr, true, "tmBrushBtn");
    m_brushHold = new LongPress(brushBtn, [this] { c->brushHeld(); });
    connect(brushBtn, &QToolButton::clicked, this, &TopBar::brushClicked);
    // the Eraser beside the brush (user 12-18): tap = erase / back to the pen, hold = which eraser brush
    eraserBtn = btn("eraser_side", "Eraser: tap = on / off, hold = choose the eraser brush", nullptr, true,
                    "tmEraserBtn");
    m_eraserHold = new LongPress(eraserBtn, [this] { c->eraserMenu(eraserBtn); });
    connect(eraserBtn, &QToolButton::clicked, this, &TopBar::eraserClicked);
    clearBtn = new IconButton(icon("clear_layer"), "Clear the layer");     // Clear lives in the layer card now
    clearBtn->hide();
    lay->addSpacing(8);
    selectBtn = menuButton(actionIcon("KisToolSelectRectangular", "tool_rect_selection"), "Selection",
                           [this](QMenu *m) { fillSelectionMenu(m); });
    selectBtn->setObjectName("tmSelectBtn");
    lay->addWidget(selectBtn);
    transformBtn = btn("KisToolTransform", "Transform", [this] { c->pickTool("KisToolTransform"); }, false,
                       "tmTransformBtn");
    // the reference window always has its button here, so a closed window is never forgotten
    refBtn = btn("ref", "Reference window", [this] { c->toggleReference(); }, false, "tmRefBtn");
    clapper = new IconButton(icon("timeline"), "Timeline", nullptr, QString(), true);
    clapper->setObjectName("tmClapper");
    connect(clapper, &QToolButton::clicked, this, [this](bool on) { Q_EMIT timelineToggled(on); });
    lay->addWidget(clapper);
    layersBtn = btn("all-layers", "Layers", nullptr, true, "tmLayersBtn");
    connect(layersBtn, &QToolButton::toggled, this, &TopBar::layersToggled);
    colorBtn = new ColorDot();
    colorBtn->setObjectName("tmColorBtn");
    connect(colorBtn, &ColorDot::held, this, [this] { c->previousColor(); });
    connect(colorBtn, &ColorDot::tapped, this, &TopBar::colorClicked);
    connect(colorBtn, &ColorDot::dragged, this, [this](const QPoint &g) { c->colorDrag(g); });
    connect(colorBtn, &ColorDot::dropped, this, [this](const QPoint &g) { c->colorDrop(g); });
    lay->addWidget(colorBtn);
    panelsBtn = btn("fit", "Hide / show the panels (clean canvas)", nullptr, true, "tmPanelsBtn");
    connect(panelsBtn, &QToolButton::toggled, this, [this](bool on) { Q_EMIT panelsToggled(!on); });
    setFixedHeight(sizes().btn + 6);
}

void TopBar::eraserClicked()
{
    if (!m_eraserHold->fired()) c->eraserButton();
    eraserBtn->setChecked(checked("erase_action"));
    c->toolChangedSoon();
}

void TopBar::brushClicked()
{
    if (!m_brushHold->fired()) c->brushTapped();
    c->toolChangedSoon();           // the button's tick follows Krita, not the tap
}

void TopBar::resizeEvent(QResizeEvent *e)
{
    Panel::resizeEvent(e);
    mid->setVisible(width() >= 1180);
}

// ------------------------------------------------------------ menus

IconButton *TopBar::menuButton(const QIcon &ic, const QString &tip, std::function<void(QMenu *)> filler)
{
    IconButton *b = new IconButton(ic, tip);
    b->setPopupMode(QToolButton::InstantPopup);
    QMenu *m = touchMenu(new QMenu(b));
    b->setMenu(m);
    connect(m, &QMenu::aboutToShow, this, [m, filler] {
        m->clear();
        filler(m);
    });
    return b;
}

void TopBar::copyMenu(QMenu *target, QMenu *source)
{
    // Put the actions of one of Krita's menus into ours (its submenus get touch rows too).
    for (QAction *a : source->actions()) {
        if (a->menu()) c->styleKritaMenu(a->menu());
        target->addAction(a);
    }
}

void TopBar::fillAdjust(QMenu *m)
{
    // Adjust first (colour, brightness, curves, balance), then every filter by its group.
    for (const auto &row : ADJUST_ROWS) {
        QAction *a = action(row.name);
        if (!a) continue;
        QPointer<QAction> pa(a);
        m->addAction(QString(row.name).contains("hsv") ? icon("hsv") : a->icon(), row.label,
                     [pa] { if (pa) pa->trigger(); });
    }
    m->addSeparator();
    QMenu *src = menubarMenu(c->qwin, "filter");
    if (!src) return;
    QAction *head = m->addAction(icon("filter"), "All filters");
    head->setEnabled(false);
    for (QAction *a : src->actions()) {
        if (a->menu()) {
            c->styleKritaMenu(a->menu());
            m->addAction(a);
        }
    }
}

void TopBar::fillKritaMenu(QMenu *m, const QString &key)
{
    QMenu *src = menubarMenu(c->qwin, key);
    if (!src) {
        m->addAction(QString("(Krita's %1 menu is not available)").arg(key))->setEnabled(false);
        return;
    }
    if (key == "filter") {
        m->addAction("Search actions…", [] { act("command_bar_open"); });
        m->addSeparator();
    }
    if (key == "image" && has("KisToolCrop")) {
        m->addAction(actionIcon("KisToolCrop"), "Crop tool", [this] { c->pickTool("KisToolCrop"); });
        m->addSeparator();
    }
    copyMenu(m, src);
    if (key == "window") {
        if (QMenu *view = menubarMenu(c->qwin, "view")) {
            m->addSeparator();
            c->styleKritaMenu(view);
            if (view->title().isEmpty()) view->setTitle("View");
            m->addMenu(view);
        }
    }
}

void TopBar::fillSelectionMenu(QMenu *m)
{
    const struct { const char *action; const char *label; } tools[] = {
        {"KisToolSelectRectangular", "Rectangle selection"},
        {"KisToolSelectElliptical", "Ellipse selection"},
        {"KisToolSelectOutline", "Lasso selection"},
        {"KisToolSelectContiguous", "Magic wand"},
        {"KisToolSelectSimilar", "Similar colour selection"},
    };
    for (const auto &t : tools) {
        if (!has(t.action)) continue;
        const QString a = t.action;
        m->addAction(actionIcon(a), t.label, [a] { act(a); });
    }
    m->addSeparator();
    const struct { const char *action; const char *label; const char *key; } acts[] = {
        {"select_all", "Select all", "selectall"}, {"deselect", "Deselect", "deselect"},
        {"invert_selection", "Invert", "invert"}, {"reselect", "Reselect", "reselect"},
    };
    for (const auto &t : acts) {
        if (!has(t.action)) continue;
        const QString a = t.action;
        m->addAction(icon(t.key), t.label, [a] { act(a); });
    }
    m->addSeparator();
    QMenu *sub = touchMenu(m->addMenu("All selection actions"));
    fillKritaMenu(sub, "select");
}

// ------------------------------------------------------------ sync

void TopBar::syncTools(const QString &tool, bool eraser)
{
    m_erasing = eraser;
    // the brush button keeps its own icon; while erasing the brush button is simply not marked
    const bool brushOn = tool == BRUSH && !eraser;
    const bool eraserOn = tool == BRUSH && eraser;
    if (brushBtn->isChecked() != brushOn) brushBtn->setChecked(brushOn);
    if (eraserBtn->isChecked() != eraserOn) eraserBtn->setChecked(eraserOn);
}

void TopBar::sync(KisDocument *doc, const QColor &color, bool animated)
{
    colorBtn->setColor(color);
    if (!doc || !doc->image()) {
        docLabel->setText("No image");
        docInfo->setText("");
        return;
    }
    QString name = docName(doc);
    if (name.isEmpty()) name = "[Not Saved]";
    docLabel->setText(name + (doc->isModified() ? " *" : ""));
    QString info = QString::fromUtf8("%1 × %2 px").arg(doc->image()->width()).arg(doc->image()->height());
    if (animated) {
        info += QString::fromUtf8(" · %1 FPS").arg(doc->image()->animationInterface()->framerate());
    }
    docInfo->setText(info);
}

// ------------------------------------------------------------------ CornerButton

CornerButton::CornerButton(QWidget *parent)
    : Panel(parent)
{
    QHBoxLayout *lay = new QHBoxLayout(this);
    lay->setContentsMargins(3, 3, 3, 3);
    btn = new IconButton(icon("fit"), "Show the panels again");
    btn->setObjectName("tmCornerBtn");
    connect(btn, &QToolButton::clicked, this, &CornerButton::clicked);
    lay->addWidget(btn);
    hide();
}

// ------------------------------------------------------------------ BrushPill

BrushPill::BrushPill(QWidget *parent)
    : Panel(parent)
{
    setProperty("tmName", QStringLiteral("tmPill"));
    QHBoxLayout *lay = new QHBoxLayout(this);
    lay->setContentsMargins(16, 4, 8, 4);
    lay->setSpacing(8);
    label = new QLabel("");
    label->setObjectName("tmPillLabel");
    lay->addWidget(label);
    button = new TextButton("Undo", QString(), nullptr, 30);
    button->setObjectName("tmPillButton");
    lay->addWidget(button);
    button->hide();
    connect(button, &QToolButton::clicked, this, [this] {
        std::function<void()> cb = m_cb;
        m_cb = nullptr;
        hide();
        if (cb) cb();
    });
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &QWidget::hide);
    hide();
}

void BrushPill::flash(const QString &text, const QString &btnText, std::function<void()> callback, int ms)
{
    label->setText(text);
    m_cb = callback;
    button->setVisible(!btnText.isEmpty());
    if (!btnText.isEmpty()) {
        button->setText(btnText);
        ms = qMax(ms, 3500);
    }
    adjustSize();
    if (QWidget *par = parentWidget()) move((par->width() - width()) / 2, sizes().btn + 20);
    show();
    raise();
    m_timer.start(ms);
}

// ------------------------------------------------------------------ EdgeTabs

EdgeTabs::EdgeTabs(QWidget *parent)
    : QWidget(parent)
{
    m_lay = new QVBoxLayout(this);
    m_lay->setContentsMargins(0, 0, 0, 0);
    m_lay->setSpacing(6);
    setFixedWidth(sizes().btn);
}

void EdgeTabs::setTabs(const QList<Item> &items)
{
    QStringList keys;
    for (const Item &i : items) keys << i.key;
    if (keys == m_keys) return;
    for (IconButton *t : m_tabs) {
        m_lay->removeWidget(t);
        t->hide();
        t->deleteLater();
    }
    m_tabs.clear();
    m_keys = keys;
    const Theme &th = theme();
    for (const Item &i : items) {
        IconButton *b = new IconButton(i.icon, i.title, nullptr, i.title.left(2));
        b->setStyleSheet(QString("QToolButton { background: %1; border: 1px solid %2; border-radius: 6px; color: %3; }")
                             .arg(Theme::rgba(th.bar), Theme::rgba(th.edge), Theme::rgba(th.text)));
        const QString key = i.key;
        connect(b, &QToolButton::clicked, this, [this, key] { Q_EMIT tabClicked(key); });
        m_lay->addWidget(b);
        b->show();
        m_tabs << b;
    }
    setFixedHeight(qMax(1, int(items.size()) * (sizes().btn + 6)));
}

}
