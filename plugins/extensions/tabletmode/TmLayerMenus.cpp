/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmLayerMenus.h"
#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmLayers.h"
#include "TmNodes.h"
#include "TmSettings.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QScroller>
#include <QSizePolicy>
#include <QVBoxLayout>

#include <kis_image.h>
#include <kis_node.h>

namespace Tm {

namespace {
const QStringList DEFAULT_FAVS = {"normal", "multiply", "screen", "overlay", "add", "color", "erase"};
const QStringList LABEL_COLORS = {"#7f7f7f", "#2980b9", "#27ae60", "#f1c40f", "#e67e22", "#8b5a2b", "#c0392b",
                                  "#8e44ad", "#7f8c8d"};

void clearLayout(QLayout *layout)
{
    while (layout->count()) {
        QLayoutItem *item = layout->takeAt(0);
        if (QWidget *w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
}

QWidget *line()
{
    QWidget *w = new QWidget();
    w->setFixedHeight(1);
    w->setStyleSheet(QString("background: %1;").arg(Theme::rgba(theme().edge)));
    w->setAttribute(Qt::WA_StyledBackground, true);
    return w;
}

int rowHeight()
{
    return qMax(24, int(sizes().row * 0.86));
}
}

const QList<BlendTab> &blendTabs()
{
    static const QList<BlendTab> tabs = {
        {"Favs", {}},
        {"All", {}},
        {"Normal", {"normal", "dissolve", "behind", "erase"}},
        {"Darken", {"darken", "multiply", "burn", "linear_burn", "darker color"}},
        {"Lighten", {"lighten", "screen", "dodge", "linear_dodge", "add", "lighter color"}},
        {"Contrast", {"overlay", "soft_light", "hard_light", "vivid_light", "linear light", "pin_light", "hard mix"}},
        {"Other", {"diff", "exclusion", "subtract", "divide", "hue", "saturation", "color", "luminize"}},
    };
    return tabs;
}

QString blendModeName(const QString &mode)
{
    static const QHash<QString, QString> names = {
        {"normal", "Normal"}, {"dissolve", "Dissolve"}, {"behind", "Behind"}, {"erase", "Erase"},
        {"darken", "Darken"}, {"multiply", "Multiply"}, {"burn", "Color Burn"}, {"linear_burn", "Linear Burn"},
        {"darker color", "Darker Color"}, {"lighten", "Lighten"}, {"screen", "Screen"}, {"dodge", "Color Dodge"},
        {"linear_dodge", "Linear Dodge"}, {"add", "Addition"}, {"lighter color", "Lighter Color"},
        {"overlay", "Overlay"}, {"soft_light", "Soft Light"}, {"hard_light", "Hard Light"},
        {"vivid_light", "Vivid Light"}, {"linear light", "Linear Light"}, {"pin_light", "Pin Light"},
        {"hard mix", "Hard Mix"}, {"diff", "Difference"}, {"exclusion", "Exclusion"}, {"subtract", "Subtract"},
        {"divide", "Divide"}, {"hue", "Hue"}, {"saturation", "Saturation"}, {"color", "Color"},
        {"luminize", "Luminosity"}};
    return names.value(mode, mode);
}

QStringList blendFavourites()
{
    const QString raw = setting("blend_favs", "");
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8(), &err);
    if (raw.isEmpty() || err.error != QJsonParseError::NoError || !doc.isArray()) return DEFAULT_FAVS;
    QStringList out;
    for (const QJsonValue &v : doc.array()) {
        const QString m = v.toString();
        if (blendModeName(m) != m || m == "normal") out << m;   // a known mode
    }
    return out;
}

namespace {
void saveFavourites(const QStringList &favs)
{
    setSetting("blend_favs", QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(favs)).toJson(QJsonDocument::Compact)));
}
}

// ================================================================== MenuRow

MenuRow::MenuRow(const QIcon &ic, const QString &text, std::function<void()> fn, int switchState, bool check,
                 bool strong, QWidget *parent)
    : QToolButton(parent)
    , text_(text)
    , m_icon(ic)
    , m_switch(switchState)
    , m_check(check)
    , m_strong(strong)
{
    setFocusPolicy(Qt::NoFocus);
    setFixedHeight(rowHeight());
    setMinimumWidth(int(230 * sizes().scale));
    setAccessibleName(text);
    connect(this, &QToolButton::clicked, this, [fn] { fn(); });
}

QSize MenuRow::sizeHint() const
{
    return QSize(int(250 * sizes().scale), height());
}

void MenuRow::paintEvent(QPaintEvent *)
{
    const Theme &T = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(2, 1, -2, -1);
    if (m_strong || isDown()) {
        p.setPen(Qt::NoPen);
        p.setBrush(T.hi);
        p.drawRoundedRect(r, 6, 6);
    }
    if (!isEnabled()) p.setOpacity(0.4);
    const int side = int(18 * sizes().scale);
    int x = 10;
    if (!m_icon.isNull()) m_icon.paint(&p, x, (height() - side) / 2, side, side);
    x += side + 10;
    Tm::setText(p);
    p.setPen(T.text);
    p.drawText(r.adjusted(x, 0, -10, 0), Qt::AlignVCenter | Qt::AlignLeft, text_);
    if (m_check) drawMark(p, QRectF(r.right() - 12 - 18, r.top(), 18, r.height()), Mark::Check, T.text);
    if (m_switch >= 0) {
        const bool on = m_switch > 0;
        const qreal w = int(34 * sizes().scale), h = int(18 * sizes().scale);
        const QRectF sw(r.right() - w - 8, r.center().y() - h / 2, w, h);
        p.setPen(Qt::NoPen);
        p.setBrush(on ? T.fill : T.track);
        p.drawRoundedRect(sw, h / 2, h / 2);
        p.setBrush(on ? T.text : T.dim);
        const qreal cx = on ? sw.right() - h / 2 : sw.left() + h / 2;
        p.drawEllipse(QRectF(cx - h / 2 + 2, sw.top() + 2, h - 4, h - 4));
    }
}

// ================================================================== LayerPopover

LayerPopover::LayerPopover(LayersPanel *panel, QWidget *parent)
    : Panel(parent)
    , m_panel(panel)
{
    m_lay = new QVBoxLayout(this);
    m_lay->setContentsMargins(10, 8, 10, 10);
    m_lay->setSpacing(5);
    QHBoxLayout *head = new QHBoxLayout();
    title = new QLabel("");
    head->addWidget(title, 1);
    IconButton *renameBtn = new IconButton(icon("rename"), "Rename", nullptr, QString(), false, int(sizes().btn * 0.85));
    connect(renameBtn, &QToolButton::clicked, this, [this] { renameNode(); });
    head->addWidget(renameBtn);
    IconButton *x = new IconButton(icon("x"), "Close", nullptr, QString(), false, int(sizes().btn * 0.85));
    connect(x, &QToolButton::clicked, this, &QWidget::hide);
    head->addWidget(x);
    m_lay->addLayout(head);
    m_lay->addWidget(line());
    hide();
}

void LayerPopover::renameNode()
{
    KisNodeSP n = node;
    hide();
    m_panel->renameNode(n);
}

void LayerPopover::place(const QPoint &gpos)
{
    QWidget *host = parentWidget();
    if (!host) return;
    const QPoint pos = host->mapFromGlobal(gpos);
    int x = m_panel->x() - width() - 8;
    if (x < 4) x = qMin(m_panel->x() + m_panel->width() + 8, host->width() - width() - 4);
    const int y = qMax(4, qMin(pos.y() - 60, host->height() - height() - 4));
    move(qMax(4, x), y);
    show();
    raise();
}

bool LayerPopover::alive() const
{
    return node && node->parent() && m_panel->c->image();
}

// ================================================================== BlendPanel

BlendPanel::BlendPanel(LayersPanel *panel, QWidget *parent)
    : LayerPopover(panel, parent)
{
    setObjectName("tmBlendPanel");
    const Theme &T = theme();
    const qreal k = sizes().scale;
    m_redraw.setSingleShot(true);
    connect(&m_redraw, &QTimer::timeout, this, [this] {
        if (alive()) m_panel->changed();      // refreshes the picture and the rows
    });
    setAttribute(Qt::WA_AcceptTouchEvents, true);
    opacity = new ThickSlider("Opacity", 0, 100, 100, "%", nullptr, 260);
    connect(opacity, &ThickSlider::changed, this, [this](int v) { setOpacity(v); });
    m_lay->addWidget(opacity);
    QHBoxLayout *quick = new QHBoxLayout();
    for (int v : {25, 50, 75, 100}) {
        TextButton *b = new TextButton(QString("%1%").arg(v), QString(), nullptr, int(26 * k));
        connect(b, &QToolButton::clicked, this, [this, v] {
            opacity->setValue(v);
            setOpacity(v);
        });
        quick->addWidget(b);
    }
    m_lay->addLayout(quick);
    QGridLayout *tabs = new QGridLayout();
    tabs->setSpacing(2);
    const auto &all = blendTabs();
    for (int i = 0; i < all.size(); ++i) {
        const QString name = all[i].name;
        QToolButton *b = new QToolButton();
        b->setText(name);
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setMinimumHeight(int(30 * k));
        b->setStyleSheet("QToolButton { padding: 2px 0px; }");
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(b, &QToolButton::clicked, this, [this, name] { setTab(name); });
        tabs->addWidget(b, i / 4, i % 4);       // two rows: the names stay readable
        m_tabs[name] = b;
    }
    m_lay->addLayout(tabs);
    m_scroll = new QScrollArea();
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QScroller::grabGesture(m_scroll->viewport(), QScroller::TouchGesture);
    QWidget *body = new QWidget();
    m_modes = new QVBoxLayout(body);
    m_modes->setContentsMargins(0, 0, 0, 0);
    m_modes->setSpacing(1);
    m_scroll->setWidget(body);
    new ContentDrag(m_scroll);
    m_lay->addWidget(m_scroll, 1);
    m_lay->addWidget(line());
    QHBoxLayout *labels = new QHBoxLayout();
    labels->setSpacing(2);
    const int side = int(26 * k);
    for (int i = 0; i < LABEL_COLORS.size(); ++i) {
        QToolButton *b = new QToolButton();
        b->setFixedSize(side, side);
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolTip(i == 0 ? "No colour label" : "Colour label");
        b->setStyleSheet(QString("QToolButton { background: %1; border: 2px solid %2; border-radius: %3px; }"
                                 "QToolButton:checked { border-color: %4; }")
                             .arg(LABEL_COLORS[i], Theme::rgba(T.panel))
                             .arg(side / 2)
                             .arg(Theme::rgba(T.text)));
        connect(b, &QToolButton::clicked, this, [this, i] { setLabel(i); });
        labels->addWidget(b);
        m_labels << b;
    }
    m_lay->addLayout(labels);
    const qreal kk = qMax(k, 0.8);
    setFixedSize(int(360 * kk), int(500 * kk));
}

void BlendPanel::openFor(KisNodeSP n, const QPoint &gpos)
{
    Q_UNUSED(gpos);
    if (!isHidden() && node && node == n) {
        hide();             // a second tap on the badge closes it
        return;
    }
    node = n;
    if (m_panel->actions) m_panel->actions->hide();
    m_panel->activate(n);
    title->setText(n->name());
    opacity->setValue(n->opacity() / 2.55);
    for (int i = 0; i < m_labels.size(); ++i) m_labels[i]->setChecked(i == colorLabel(n));
    const QString mode = blendMode(n);
    QString t = "Favs";
    if (!blendFavourites().contains(mode)) {
        for (const BlendTab &bt : blendTabs()) {
            if (bt.modes.contains(mode)) {
                t = bt.name;
                break;
            }
        }
    }
    setTab(t);
    placeUnder(n);
}

void BlendPanel::placeUnder(KisNodeSP n)
{
    // Like Procreate: it opens inside the list, right under the layer's row, and the rows below move down.
    // It takes its own list of modes to scroll, so it keeps one size.
    LayerList *lst = m_panel->list;
    const int i = lst->indexOf(n);
    if (i < 0 || m_panel->isHidden()) return;
    hide();
    const qreal k = qMax(sizes().scale, 0.8);
    // the panel grows for as long as this is open (leftwards and down), so there is room to work in
    LayersPanel *p = m_panel;
    QWidget *host = p->parentWidget();
    if (host) {
        const int wantH = qMax(p->height(), qMin(int(660 * k), host->height() - p->y() - 8));
        const int wantW = qMax(p->width(), qMin(int(360 * k), host->width() - 8));
        if (wantW != p->width() || wantH != p->height()) {
            m_shrink = true;
            m_shrinkWanted = p->wantedH;
            m_shrinkW = p->width();
            m_shrinkH = p->height();
            m_shrinkX = p->x();
            p->wantedH = wantH;                 // or the next re-layout takes the room back
            p->move(qMax(4, p->x() - (wantW - p->width())), p->y());
            p->resize(wantW, wantH);
            p->scroll->widget()->resize(p->scroll->viewport()->width(), lst->height());
        }
    }
    const int h = qMax(int(300 * k), qMin(int(430 * k), m_panel->height() - ROW_H - int(100 * k)));
    lst->inlineId = nid(n);
    lst->inlineW = this;
    setFixedSize(p->scroll->viewport()->width() - 4, h);
    show();
    raise();
    lst->fit();
    QPointer<LayersPanel> guard(m_panel);
    QTimer::singleShot(0, this, [guard, i] {
        if (guard) guard->scroll->verticalScrollBar()->setValue(i * ROW_H);
    });
}

void BlendPanel::hideEvent(QHideEvent *e)
{
    LayerPopover::hideEvent(e);
    LayerList *lst = m_panel->list;
    if (isHidden() && !lst->inlineId.isEmpty() && lst->inlineW == this) {   // closed, not just covered
        lst->inlineId.clear();
        lst->inlineW = nullptr;
        lst->fit();
        if (m_shrink) {
            m_panel->wantedH = m_shrinkWanted;
            m_panel->move(m_shrinkX, m_panel->y());
            m_panel->resize(m_shrinkW, m_shrinkH);
            m_shrink = false;
        }
    }
}

// a press on the panel's own background must not reach the layer rows behind it
void BlendPanel::mousePressEvent(QMouseEvent *e) { e->accept(); }
void BlendPanel::mouseMoveEvent(QMouseEvent *e) { e->accept(); }
void BlendPanel::mouseReleaseEvent(QMouseEvent *e) { e->accept(); }

bool BlendPanel::event(QEvent *e)
{
    if (e->type() == QEvent::TouchBegin) {
        e->accept();
        return true;
    }
    return LayerPopover::event(e);
}

void BlendPanel::setTab(const QString &name)
{
    tab = name;
    for (auto it = m_tabs.begin(); it != m_tabs.end(); ++it) it.value()->setChecked(it.key() == name);
    fill();
}

void BlendPanel::fill()
{
    clearLayout(m_modes);
    const QStringList favs = blendFavourites();
    QStringList modes;
    if (tab == "Favs") {
        modes = favs;
    } else if (tab == "All") {
        for (const BlendTab &bt : blendTabs()) modes << bt.modes;
    } else {
        for (const BlendTab &bt : blendTabs()) {
            if (bt.name == tab) modes = bt.modes;
        }
    }
    const QString current = alive() ? blendMode(node) : QString();
    for (const QString &mode : modes) {
        QWidget *holder = new QWidget();
        QHBoxLayout *h = new QHBoxLayout(holder);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(0);
        IconButton *st = new IconButton(icon(favs.contains(mode) ? "starfill" : "star"), "Favourite", nullptr,
                                        QString(), false, rowHeight());
        connect(st, &QToolButton::clicked, this, [this, mode] { star(mode); });
        h->addWidget(st);
        h->addWidget(new MenuRow(QIcon(), blendModeName(mode), [this, mode] { setMode(mode); }, -1, mode == current), 1);
        m_modes->addWidget(holder);
        holder->show();
    }
    m_modes->addStretch(1);
}

void BlendPanel::star(const QString &mode)
{
    QStringList favs = blendFavourites();
    if (favs.contains(mode)) {
        favs.removeAll(mode);
    } else {
        favs.append(mode);
    }
    saveFavourites(favs);
    QTimer::singleShot(0, this, [this] { fill(); });
}

void BlendPanel::setMode(const QString &mode)
{
    if (!alive()) return;
    setBlendMode(m_panel->c->image(), node, mode);
    m_panel->changed();
    QTimer::singleShot(0, this, [this] { fill(); });
}

void BlendPanel::setOpacity(int v)
{
    // the slider sends many values a second: the picture is redrawn at most every 60 ms
    if (!alive()) return;
    setOpacityLive(node, qRound(v * 2.55));
    if (!m_redraw.isActive()) m_redraw.start(60);
}

void BlendPanel::setLabel(int i)
{
    if (!alive()) return;
    setColorLabel(node, i);
    for (int j = 0; j < m_labels.size(); ++j) m_labels[j]->setChecked(i == j);
    m_panel->refresh(true);
}

// ================================================================== LayerActionsPanel

LayerActionsPanel::LayerActionsPanel(LayersPanel *panel, QWidget *parent)
    : LayerPopover(panel, parent)
{
    setObjectName("tmLayerCard");
    m_scroll = new QScrollArea();
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QScroller::grabGesture(m_scroll->viewport(), QScroller::TouchGesture);
    QWidget *body = new QWidget();
    m_rows = new QVBoxLayout(body);
    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->setSpacing(1);
    m_scroll->setWidget(body);
    new ContentDrag(m_scroll);
    m_lay->addWidget(m_scroll, 1);
    m_redraw.setSingleShot(true);
    connect(&m_redraw, &QTimer::timeout, this, [this] {
        if (alive()) m_panel->changed();
    });
}

void LayerActionsPanel::openFor(KisNodeSP n, const QPoint &gpos)
{
    if (!isHidden() && node && node == n) {
        hide();
        return;
    }
    node = n;
    m_gpos = gpos;
    masksOpen = false;
    m_panel->blend->hide();
    m_panel->activate(n);
    build();
    place(gpos);
}

void LayerActionsPanel::build()
{
    KisNodeSP n = node;
    if (!n) return;
    clearLayout(m_rows);
    names.clear();
    const QString kind = nodeType(n);
    title->setText(QString::fromUtf8("%1  ·  %2").arg(kind == "grouplayer" ? "Folder" : "Layer", n->name()));
    if (!kind.endsWith("mask")) opacityRow(n);
    if (kind == "grouplayer") {
        folder(n);
    } else if (kind.endsWith("mask")) {
        mask(n);
    } else {
        layer(n, kind == "vectorlayer");
    }
    m_rows->addStretch(1);
    QWidget *host = parentWidget();
    const int ln = rowHeight() + 1;
    const int want = int(75 * sizes().scale) + names.size() * ln + 24;
    setFixedSize(int(290 * qMax(sizes().scale, 0.8)), host ? qMin(want, host->height() - 12) : want);
}

void LayerActionsPanel::opacityRow(KisNodeSP n)
{
    // Opacity first, above everything (user 12-18: it is used all the time and was hidden in Blend)
    ThickSlider *sl = new ThickSlider("Opacity", 0, 100, qRound(n->opacity() / 2.55), "%", nullptr, 200);
    sl->setMinimumHeight(qMax(30, int(40 * sizes().scale)));
    connect(sl, &ThickSlider::changed, this, [this, n](int v) {
        if (!node || !m_panel->c->image()) return;
        setOpacityLive(n, qRound(v * 2.55));
        if (!m_redraw.isActive()) m_redraw.start(60);
    });
    connect(sl, &ThickSlider::released, this, [this](int) { m_panel->changed(); });
    opacity = sl;
    m_rows->addWidget(sl);
    sl->show();
    names << "opacity" << "opacity";
}

MenuRow *LayerActionsPanel::row(const QString &key, const QString &text, std::function<void()> fn, int switchState,
                                bool strong, bool keep, bool enabled)
{
    auto go = [this, fn, keep] {
        if (!keep) hide();
        fn();
        if (keep) QTimer::singleShot(120, this, [this] { again(); });
        m_panel->changed();
    };
    MenuRow *r = new MenuRow(key.isEmpty() ? QIcon() : icon(key), text, go, switchState, false, strong);
    r->setEnabled(enabled);
    m_rows->addWidget(r);
    r->show();
    names << text;
    return r;
}

void LayerActionsPanel::again()
{
    if (!isHidden() && alive()) build();
}

void LayerActionsPanel::grid(const QList<GridEntry> &entries, int cols)
{
    // The icon grid at the top of the card: on = -1 for a plain button, else its tick; keep leaves the card
    // open and shows the new state.
    QWidget *box = new QWidget();
    QGridLayout *g = new QGridLayout(box);
    g->setContentsMargins(0, 2, 0, 4);
    g->setSpacing(4);
    const int size = qMax(36, int(sizes().row * 0.95));
    for (int k = 0; k < entries.size(); ++k) {
        const GridEntry e = entries[k];
        IconButton *b = new IconButton(icon(e.icon), e.tip, nullptr, QString(), e.on >= 0, size);
        if (e.on >= 0) b->setChecked(e.on > 0);
        connect(b, &QToolButton::clicked, this, [this, e] {
            if (!e.keep) hide();
            e.fn();
            if (e.keep) QTimer::singleShot(120, this, [this] { again(); });
            m_panel->changed();
        });
        g->addWidget(b, k / cols, k % cols);
    }
    m_rows->addWidget(box);
    box->show();
    for (int i = 0; i < 2 * ((entries.size() + cols - 1) / cols); ++i) names << "grid";
}

LayerActionsPanel::GridEntry LayerActionsPanel::lockEntry(KisNodeSP n)
{
    const int state = LayersPanel::lockState(n);
    const char *icons[] = {"unlock", "lock", "alpha"};
    const char *words[] = {"open", "locked", "alpha locked"};
    LayersPanel *p = m_panel;
    return {icons[state],
            QString::fromUtf8("Lock: tap to go open, then locked, then alpha locked (now: %1)").arg(words[state]),
            [p, n] { p->cycleLock(n); }, state != 0 ? 1 : 0, true};
}

void LayerActionsPanel::sep()
{
    QWidget *w = line();
    m_rows->addWidget(w);
    w->show();
}

std::function<void()> LayerActionsPanel::actFn(const QString &action)
{
    return [action] { act(action); };
}

void LayerActionsPanel::bottomRows(bool merge)
{
    if (merge) row("merge", "Merge down", actFn("merge_layer"));
    row("dup", "Duplicate", actFn("duplicatelayer"));
    row("delete", "Delete", actFn("remove_layer"));
    row("more", QString::fromUtf8("More…"), [this] { m_panel->settingsMenu(node, m_gpos); });
}

void LayerActionsPanel::layer(KisNodeSP n, bool vector)
{
    LayersPanel *p = m_panel;
    Controller *c = p->c;
    QList<GridEntry> g = {{"dup", "Duplicate", actFn("duplicatelayer"), -1, false},
                          {"merge", "Merge down", actFn("merge_layer"), -1, false}};
    if (!vector) g.append({"clear_layer", "Clear the layer", [c] { c->clearLayer(); }, -1, false});
    g.append({"delete", "Delete", actFn("remove_layer"), -1, false});
    g.append(lockEntry(n));
    g.append({"quickclip", "Clipping group: this layer clips to the one below", [p, n] { p->setClippingGroup(n); }, -1, false});
    g.append({"copy", "Copy", actFn("copy_layer_clipboard"), -1, false});
    g.append({"cut", "Cut", actFn("cut_layer_clipboard"), -1, false});
    g.append({"paste", "Paste", actFn("paste_layer_from_clipboard"), -1, false});
    grid(g);
    row("blend", QString::fromUtf8("Blend mode…"), [this, n] { m_panel->blend->openFor(n, m_gpos); });
    row("selectall", "Select opaque", actFn("selectopaque"));
    row("alpha", "Inherit alpha", [p, n] { setInheritAlpha(p->c->image(), n, !inheritAlpha(n)); },
        inheritAlpha(n) ? 1 : 0, false, true);
    if (vector) {
        row("convert", "Rasterize to paint layer", actFn("convert_to_paint_layer"));
        row("props", "Edit shapes", [c] { c->pickTool("InteractionTool"); });
    } else {
        row("mask_color", "Fill layer", actFn("fill_selection_foreground_color"));
    }
    sep();
    row("masks", "Add mask", [this] { masksOpen = !masksOpen; }, -1, false, true);
    if (masksOpen) maskBox();
    if (!vector) row("split_alpha", "Split alpha", actFn("split_alpha_into_mask"));
    row("more", QString::fromUtf8("More…"), [this] { m_panel->settingsMenu(node, m_gpos); });
}

void LayerActionsPanel::maskBox()
{
    // the kinds of mask: smaller rows, pushed in, in their own frame
    const Theme &T = theme();
    QFrame *box = new QFrame();
    box->setObjectName("maskBox");
    box->setStyleSheet(QString("QFrame#maskBox { border: 1px solid %1; border-radius: 7px; background: %2; }")
                           .arg(Theme::rgba(T.fill), Theme::rgba(T.chip)));
    QVBoxLayout *v = new QVBoxLayout(box);
    v->setContentsMargins(4, 3, 4, 3);
    v->setSpacing(0);
    QWidget *holder = new QWidget();
    QHBoxLayout *h = new QHBoxLayout(holder);
    h->setContentsMargins(int(22 * sizes().scale), 0, 0, 2);
    h->addWidget(box);
    const int small = qMax(22, int(sizes().row * 0.66));
    const struct { const char *key; const char *text; const char *action; } kinds[] = {
        {"mask_transp", "Transparency mask", "add_new_transparency_mask"},
        {"mask_filter", "Filter mask", "add_new_filter_mask"},
        {"mask_transf", "Transform mask", "add_new_transform_mask"},
        {"mask_color", "Colorize mask", "add_new_colorize_mask"}};
    for (const auto &kd : kinds) {
        if (!has(kd.action)) continue;
        const QString a = kd.action;
        MenuRow *r = new MenuRow(icon(kd.key), kd.text, [this, a] {
            hide();
            act(a);
            m_panel->changed();
        });
        r->setFixedHeight(small);
        r->setMinimumWidth(int(180 * sizes().scale));
        v->addWidget(r);
        names << kd.text;
    }
    m_rows->addWidget(holder);
    holder->show();
}

void LayerActionsPanel::folder(KisNodeSP n)
{
    LayersPanel *p = m_panel;
    const bool clip = p->isClippingFolder(n);
    grid({{"dup", "Duplicate", actFn("duplicatelayer"), -1, false},
          {"flatten", "Merge the folder into one layer", actFn("flatten_layer"), -1, false},
          {"delete", "Delete", actFn("remove_layer"), -1, false},
          lockEntry(n),
          {"quickclip", "Clipping group", [p, n, clip] { p->clipFolder(n, !clip); }, clip ? 1 : 0, true},
          {"ungroup", "Ungroup", actFn("quick_ungroup"), -1, false}});
    const bool through = passThrough(n);
    row("blend", QString("Pass through") + (clip ? " (off while clipping)" : ""),
        [p, n, through] { setPassThrough(p->c->image(), n, !through); }, through ? 1 : 0, false, true, !clip);
    sep();
    row("selectall", "Select opaque (folder)", actFn("selectopaque"));
    row("eyeoff", "Delete hidden layers", [p, n] { p->deleteHidden(n); });
    row("more", QString::fromUtf8("More…"), [this] { m_panel->settingsMenu(node, m_gpos); });
}

void LayerActionsPanel::mask(KisNodeSP)
{
    row("invert", "Invert mask", actFn("invert"));
    row("merge", "Apply mask", actFn("merge_layer"));
    row("mask_sel", "Show mask overlay", actFn("toggle-selection-overlay-mode"));
    sep();
    bottomRows(false);
}

}
