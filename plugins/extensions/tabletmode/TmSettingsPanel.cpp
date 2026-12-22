/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <cmath>

#include "TmSettingsPanel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScroller>
#include <QStackedWidget>
#include <QTimer>
#include <QTouchEvent>
#include <QVBoxLayout>

#include "TmController.h"
#include "TmGestures.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmLayers.h"
#include "TmPen.h"
#include "TmSettings.h"
#include "TmSidebar.h"
#include "TmToolGroups.h"

namespace Tm {

namespace {

const char *const GUIDE[][2] = {
    {"One finger hold", "Eyedropper (can be changed)"},
    {"Pinch / twist", "Zoom and rotate; snaps to 0°, 45°, 90°…"},
    {"Quick pinch in", "Fit the image to the screen"},
    {"Two-finger tap", "Undo (Krita)"},
    {"Two-finger hold", "Rapid undo"},
    {"Three-finger tap", "Redo (Krita)"},
    {"Three-finger hold", "Rapid redo"},
    {"Three fingers down", "Cut / copy / paste menu"},
    {"Three fingers sideways", "Step through frames (animation)"},
    {"Four-finger tap", "Floating wheel"},
    {"Drag the colour dot", "Fill where you drop it"},
    {"Hold the colour dot, lift", "Previous colour"},
    {"Brush button: tap again", "Brush library (while erasing: back to painting)"},
    {"Tool column: hold or slide", "All the tools of that group"},
    {"Tool column: tap again", "Options of the tool"},
    {"Lasso: drag and tap", "Freehand and straight lines in one shape"},
    {"Layers: drag (finger: hold first)", "Move; drop on a layer = folder"},
    {"Layers: pinch two", "Merge"},
    {"Layers: swipe left / right", "Actions / multi-select"},
    {"Layers: two fingers right", "Alpha lock"},
    {"Layers: two-finger tap", "Opacity slider on the layer"},
    {"Layers: hold the eye", "Solo"},
    {"Layers: hold the thumbnail", "Select by contents"},
};

struct ButtonSize {
    const char *name;
    qreal value;
};
const ButtonSize BUTTON_SIZES[] = {{"Mini", 0.65}, {"Tiny", 0.8}, {"Small", 0.95},
                                   {"Normal", 1.15}, {"Large", 1.32}, {"Huge", 1.5}};
const int PEN_BUTTONS[] = {1, 2, 3};

qreal settingReal(const QString &key, qreal def)
{
    bool ok = false;
    const qreal v = setting(key, QString::number(def)).toDouble(&ok);
    return ok ? v : def;
}

}

// ================================================================ SizeBar

SizeBar::SizeBar(int value, int lo, int hi, QWidget *parent)
    : QWidget(parent)
    , m_lo(lo)
    , m_hi(hi)
    , m_value(qBound(lo, value, hi))
{
    setMinimumSize(80, qMax(28, sizes().btn - 6));
    setAttribute(Qt::WA_AcceptTouchEvents, true);
}

void SizeBar::setValue(int v)
{
    v = qBound(m_lo, v, m_hi);
    if (v != m_value) {
        m_value = v;
        Q_EMIT changed(v);
        update();
    }
}

void SizeBar::setX(qreal x)
{
    const qreal r = height() / 2.0;
    const qreal t = (x - r) / qMax<qreal>(1.0, width() - 2 * r);
    setValue(qRound(m_lo + qBound<qreal>(0.0, t, 1.0) * (m_hi - m_lo)));
}

bool SizeBar::event(QEvent *e)
{
    const QEvent::Type t = e->type();
    if (t == QEvent::TouchBegin || t == QEvent::TouchUpdate || t == QEvent::TouchEnd) {
        const auto pts = static_cast<QTouchEvent *>(e)->touchPoints();
        if (!pts.isEmpty() && t != QEvent::TouchEnd) setX(pts.first().pos().x());
        if (t == QEvent::TouchEnd) Q_EMIT released();
        e->accept();
        return true;
    }
    return QWidget::event(e);
}

void SizeBar::mousePressEvent(QMouseEvent *e) { setX(e->pos().x()); }
void SizeBar::mouseMoveEvent(QMouseEvent *e) { setX(e->pos().x()); }
void SizeBar::mouseReleaseEvent(QMouseEvent *) { Q_EMIT released(); }

void SizeBar::paintEvent(QPaintEvent *)
{
    const Theme &T = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const qreal r = height() / 2.0;
    const qreal x = r + qreal(m_value - m_lo) / (m_hi - m_lo) * (width() - 2 * r);
    p.setBrush(T.track);
    p.drawRoundedRect(QRectF(r, r - 4, width() - 2 * r, 8), 4, 4);
    p.setBrush(T.fill);
    p.drawRoundedRect(QRectF(r, r - 4, x - r, 8), 4, 4);
    p.setBrush(T.text);
    p.drawEllipse(QPointF(x, r), r - 2, r - 2);
}

// ================================================================ Settings

Settings::Settings(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName(QStringLiteral("tmSettings"));
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(10, 8, 10, 10);
    auto *head = new QHBoxLayout();
    const char *const tabs[][2] = {{"settings", "Settings"}, {"gesture", "Gestures"}, {"workspace", "Workspaces"},
                                   {"help", "Gesture guide"}, {"options", "Tool groups"}};
    for (int i = 0; i < 5; ++i) {
        auto *b = new IconButton(icon(QString::fromLatin1(tabs[i][0])), QString::fromLatin1(tabs[i][1]), nullptr,
                                 QString(), true);
        connect(b, &QAbstractButton::clicked, this, [this, i]() { page(i); });
        head->addWidget(b);
        m_tabs << b;
    }
    head->addStretch(1);
    auto *x = new IconButton(icon(QStringLiteral("x")), QStringLiteral("Close"), nullptr, QString(), false, 36);
    connect(x, &QAbstractButton::clicked, this, &QWidget::hide);
    head->addWidget(x);
    lay->addLayout(head);
    m_stack = new QStackedWidget();
    lay->addWidget(m_stack, 1);
    const QList<std::function<void(QVBoxLayout *)>> builds = {
        [this](QVBoxLayout *v) { general(v); }, [this](QVBoxLayout *v) { gestures(v); },
        [this](QVBoxLayout *v) { workspaces(v); }, [this](QVBoxLayout *v) { guide(v); },
        [this](QVBoxLayout *v) { toolGroups(v); }};
    for (const auto &build : builds) {
        auto *sa = new QScrollArea();
        sa->setWidgetResizable(true);
        sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        QScroller::grabGesture(sa->viewport(), QScroller::TouchGesture);
        auto *body = new QWidget();
        auto *v = new QVBoxLayout(body);
        v->setContentsMargins(0, 4, 0, 4);
        v->setSpacing(8);
        build(v);
        v->addStretch(1);
        sa->setWidget(body);
        new ContentDrag(sa);
        m_stack->addWidget(sa);
    }
    setFixedWidth(int(W * qMax<qreal>(0.85, sizes().scale)));
    page(0);
    hide();
}

void Settings::page(int i)
{
    m_stack->setCurrentIndex(i);
    for (int j = 0; j < m_tabs.size(); ++j) m_tabs[j]->setChecked(i == j);
}

void Settings::toolGroups(QVBoxLayout *lay)
{
    auto *title = new QLabel(QStringLiteral("<b>Tool groups</b><br>Tap a tool's group to move it. The star marks "
                                            "what a group shows at first."));
    title->setWordWrap(true);
    lay->addWidget(title);
    auto names = std::make_shared<QList<QPair<QString, QString>>>();
    for (const ToolFamily &f : toolFamilies()) names->append({f.key, f.name});
    names->append({QStringLiteral("alone"), QStringLiteral("Own button")});
    names->append({QStringLiteral("hidden"), QStringLiteral("Hidden")});
    auto nameOf = [names](const QString &key) {
        for (const auto &n : *names) {
            if (n.first == key) return n.second;
        }
        return key;
    };
    struct Row {
        QString tool;
        QPointer<TextButton> star, where;
    };
    auto rows = std::make_shared<QList<Row>>();

    auto refresh = [rows, nameOf]() {
        for (const Row &r : *rows) {
            if (!r.star || !r.where) continue;
            const QString place = placeOf(r.tool);
            r.where->setText(nameOf(place));
            const bool grouped = place != QLatin1String("alone") && place != QLatin1String("hidden");
            r.star->setEnabled(grouped);
            r.star->setIcon(grouped ? icon(defaultOf(place) == r.tool ? QStringLiteral("starfill") : QStringLiteral("star"))
                                    : QIcon());
        }
    };
    auto changed = [this, refresh]() {
        if (c->tools) c->tools->build();
        c->relayout();
        refresh();
    };
    auto choose = [this, names, changed](const QString &tool, QWidget *where) {
        QMenu *m = touchMenu(new QMenu(this));
        m->setAttribute(Qt::WA_DeleteOnClose, true);
        for (const auto &n : *names) {
            const QString key = n.first;
            QAction *a = m->addAction(n.second, this, [tool, key, changed]() {
                setPlace(tool, key);
                changed();
            });
            a->setCheckable(true);
            a->setChecked(placeOf(tool) == key);
        }
        m->exec(where->mapToGlobal(where->rect().bottomLeft()));
    };
    for (const auto &tn : toolNames()) {
        const QString tool = tn.first;
        if (!has(tool)) continue;
        auto *h = new QHBoxLayout();
        auto *ic = new QLabel();
        ic->setPixmap(icon(tool).pixmap(20, 20));
        h->addWidget(ic);
        h->addWidget(new QLabel(tn.second), 1);
        auto *star = new TextButton(QString());
        star->setIcon(icon(QStringLiteral("star")));
        star->setToolButtonStyle(Qt::ToolButtonIconOnly);
        star->setFixedWidth(40);
        auto *where = new TextButton(QString());
        where->setFixedWidth(150);
        setDropMark(where);
        h->addWidget(star);
        h->addWidget(where);
        lay->addLayout(h);
        rows->append({tool, star, where});
        connect(star, &QAbstractButton::clicked, this, [tool, changed]() {
            setDefault(placeOf(tool), tool);
            changed();
        });
        connect(where, &QAbstractButton::clicked, this, [tool, where, choose]() { choose(tool, where); });
    }
    auto *back = new TextButton(QStringLiteral("Back to the original groups"));
    connect(back, &QAbstractButton::clicked, this, [changed]() {
        resetToolGroups();
        changed();
    });
    lay->addWidget(back);
    refresh();
}

void Settings::check(QVBoxLayout *lay, const QString &text, const QString &key, bool def,
                     std::function<void()> after)
{
    // the text is a label beside the box that wraps: a check box's own text never wraps, and one long
    // line made the whole page wider than the panel (cut off on the right, seen on Android)
    auto *row = new QWidget();
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(10);
    auto *cb = new QCheckBox();
    cb->setAccessibleName(text);
    cb->setObjectName(QStringLiteral("tmSetBox_") + key);
    cb->setStyleSheet(QStringLiteral("QCheckBox { min-height: 34px; }"
                                     "QCheckBox::indicator { width: 22px; height: 22px; }"));
    cb->setChecked(settingBool(key, def));
    connect(cb, &QCheckBox::toggled, this, [key, after](bool v) {
        setSettingBool(key, v);
        if (after) after();
    });
    auto *lab = new QLabel(text);
    lab->setWordWrap(true);
    lab->setObjectName(QStringLiteral("tmSetText_") + key);
    lab->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::rgba(theme().text)));
    lab->setProperty("tmToggles", QVariant::fromValue<QObject *>(cb));   // a tap on the text ticks the box
    lab->installEventFilter(this);
    h->addWidget(cb, 0, Qt::AlignTop);
    h->addWidget(lab, 1);
    lay->addWidget(row);
}

bool Settings::eventFilter(QObject *obj, QEvent *ev)
{
    if (ev->type() == QEvent::MouseButtonPress || ev->type() == QEvent::MouseButtonRelease) {
        if (auto *cb = qobject_cast<QCheckBox *>(obj->property("tmToggles").value<QObject *>())) {
            const QPoint gp = static_cast<QMouseEvent *>(ev)->globalPos();
            if (ev->type() == QEvent::MouseButtonPress) {
                obj->setProperty("tmPressAt", gp);
            } else {
                // a tap ticks the box; a drag that scrolled the page does not
                const QPoint at = obj->property("tmPressAt").toPoint();
                if (obj->property("tmPressAt").isValid() && (gp - at).manhattanLength() < 12) cb->toggle();
                obj->setProperty("tmPressAt", QVariant());
            }
            return false;
        }
    }
    if (ev->type() == QEvent::Wheel && qobject_cast<QComboBox *>(obj)) {
        ev->ignore();               // the mouse wheel scrolls the page, it never changes a choice on the way
        return true;
    }
    return Panel::eventFilter(obj, ev);
}

void Settings::combo(QVBoxLayout *lay, const QString &label, const QList<QPair<QString, QString>> &items,
                     const QString &current, std::function<void(const QString &)> fn)
{
    auto *row = new QHBoxLayout();
    auto *lab = new QLabel(label);
    lab->setWordWrap(true);
    row->addWidget(lab, 1);
    auto *box = new QComboBox();
    for (const auto &it : items) box->addItem(it.second, it.first);
    box->installEventFilter(this);
    box->setCurrentIndex(qMax(0, box->findData(current)));
    connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [box, fn](int i) { fn(box->itemData(i).toString()); });
    row->addWidget(box);
    lay->addLayout(row);
}

void Settings::sizeChoice(QVBoxLayout *lay)
{
    lay->addWidget(new QLabel(QStringLiteral("Button size")));
    auto *row = new QGridLayout();            // two rows of three: six do not fit in one
    row->setSpacing(4);
    qreal cur = settingReal(QStringLiteral("ui_scale"), 1.0);
    if (qAbs(cur - 1.0) < 0.001) cur = 0.8;   // no size chosen yet = the default, Tiny
    auto group = std::make_shared<QList<QPointer<TextButton>>>();
    int n = 0;
    for (const ButtonSize &bs : BUTTON_SIZES) {
        const QString text = QString::fromLatin1(bs.name);
        auto *b = new TextButton(text, QStringLiteral("%1 buttons").arg(text), nullptr, 36);
        b->setCheckable(true);
        b->setChecked(qAbs(cur - bs.value) < 0.03);
        group->append(b);
        const qreal value = bs.value;
        connect(b, &QAbstractButton::clicked, this, [this, group, b, value]() {
            for (const auto &o : *group) {
                if (o) o->setChecked(o == b);
            }
            if (qAbs(settingReal(QStringLiteral("ui_scale"), 1.0) - value) > 0.01) {
                setSetting(QStringLiteral("ui_scale"), QString::number(value, 'f', 2));
                QTimer::singleShot(0, c, [ctrl = QPointer<Controller>(c)]() { if (ctrl) ctrl->rebuild(); });
            }
        });
        row->addWidget(b, n / 3, n % 3);
        ++n;
    }
    lay->addLayout(row);
}

void Settings::repeatSliderRow(QVBoxLayout *lay)
{
    auto *sl = new ThickSlider(QStringLiteral("Hold-repeat delay"), 30, 300,
                               settingInt(QStringLiteral("hold_repeat_ms"), 90), QStringLiteral(" ms"), nullptr, 260);
    connect(sl, &ThickSlider::released, this, [this](int v) {
        setSetting(QStringLiteral("hold_repeat_ms"), QString::number(v));
        if (c->strip) c->strip->applyRepeat();
    });
    lay->addWidget(sl);
    m_repeat = sl;
}

void Settings::sizeSlider(QVBoxLayout *lay, const QString &label, const QString &key)
{
    auto *lab = new QLabel(QString());
    lay->addWidget(lab);
    bool ok = false;
    int start = qRound(setting(key, QStringLiteral("1.0")).toDouble(&ok) * 20);
    if (!ok) start = 20;
    auto *bar = new SizeBar(start, 10, 30);   // steps of 5 %
    auto show = [lab, label](int v) { lab->setText(QStringLiteral("%1   %2%").arg(label).arg(v * 5)); };
    auto apply = [this, bar, key]() {
        const QString value = QString::number(bar->value() / 20.0, 'f', 2);
        const QString now = setting(key, QStringLiteral("1.00"));
        const QString raw = setting(key, QString());
        if (value != now && !(value == QLatin1String("1.00") && (raw.isEmpty() || raw == QLatin1String("1.0")))) {
            setSetting(key, value);
            QTimer::singleShot(0, c, [ctrl = QPointer<Controller>(c)]() { if (ctrl) ctrl->rebuild(); });
        }
    };
    show(bar->value());
    connect(bar, &SizeBar::changed, lab, show);
    connect(bar, &SizeBar::released, this, apply);
    auto *row = new QHBoxLayout();
    auto *minus = new IconButton(icon(QStringLiteral("minus")), QStringLiteral("Smaller"));
    connect(minus, &QAbstractButton::clicked, this, [bar, apply]() {
        bar->setValue(bar->value() - 1);
        apply();
    });
    row->addWidget(minus);
    row->addWidget(bar, 1);
    auto *plus = new IconButton(icon(QStringLiteral("plus")), QStringLiteral("Bigger"));
    connect(plus, &QAbstractButton::clicked, this, [bar, apply]() {
        bar->setValue(bar->value() + 1);
        apply();
    });
    row->addWidget(plus);
    auto *back = new TextButton(QStringLiteral("100%"), QStringLiteral("Back to the normal size"), nullptr,
                                sizes().btn);
    connect(back, &QAbstractButton::clicked, this, [bar, apply]() {
        bar->setValue(20);
        apply();
    });
    row->addWidget(back);
    lay->addLayout(row);
}

void Settings::penRows(QVBoxLayout *lay)
{
    lay->addWidget(new QLabel(QStringLiteral("Pen buttons")));
    for (int n : PEN_BUTTONS) {
        auto *row = new QHBoxLayout();
        row->addWidget(new QLabel(QStringLiteral("Button %1").arg(n)));
        auto *detect = new TextButton(QString(), QStringLiteral("Then press that button on the pen"), nullptr,
                                      sizes().btn);
        row->addWidget(detect);
        auto *box = new QComboBox();
        box->installEventFilter(this);
        for (int i = 0; i < PEN_ACTION_COUNT; ++i) {
            box->addItem(QString::fromUtf8(PEN_ACTIONS[i].label), QString::fromLatin1(PEN_ACTIONS[i].key));
        }
        const QString actKey = QStringLiteral("pen_act%1").arg(n);
        box->setCurrentIndex(qMax(0, box->findData(setting(actKey, QString()))));
        connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [box, actKey](int i) { setSetting(actKey, box->itemData(i).toString()); });
        row->addWidget(box, 1);
        lay->addLayout(row);

        QPointer<TextButton> det(detect);
        auto label = [det, n]() {
            if (det) {
                det->setText(setting(QStringLiteral("pen_code%1").arg(n), QString()).isEmpty()
                                 ? QStringLiteral("Detect") : QStringLiteral("Detected"));
            }
        };
        auto found = [this, n, label](const QString &code) {
            if (!code.isEmpty()) {
                for (int other : PEN_BUTTONS) {        // one physical button belongs to one row
                    const QString k = QStringLiteral("pen_code%1").arg(other);
                    if (other != n && setting(k, QString()) == code) setSetting(k, QString());
                }
                setSetting(QStringLiteral("pen_code%1").arg(n), code);
                c->flash(QStringLiteral("Button %1 detected").arg(n));
            } else {
                c->flash(QStringLiteral("No pen button was pressed"));
            }
            label();
        };
        connect(detect, &QAbstractButton::clicked, this, [this, det, found, label]() {
            if (det) det->setText(QStringLiteral("Press it now…"));
            if (m_detector) m_detector->cancel();      // only one detection waits at a time
            m_detector = new PenDetector(found, this);
            m_detector->reset = label;                 // shown again if another row takes over
        });
        label();
    }
}

void Settings::button(QVBoxLayout *lay, const QString &key, const QString &text, std::function<void()> fn)
{
    auto *b = new TextButton(QStringLiteral("  ") + text, QString(), nullptr, sizes().btn);
    b->setIcon(icon(key));
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(b, &QAbstractButton::clicked, this, [fn]() { fn(); });
    lay->addWidget(b);
}

void Settings::general(QVBoxLayout *v)
{
    QPointer<Controller> cp(c);
    check(v, QStringLiteral("Left-handed layout (mirror the panels)"), QStringLiteral("mirror_ui"), false, [cp]() {
        if (cp) cp->setMirrored(settingBool(QStringLiteral("mirror_ui"), false), true);
    });
    check(v, QStringLiteral("Floating wheel on the canvas (colours and brushes)"), QStringLiteral("puck_always"), true,
          [cp]() { if (cp) cp->syncPuck(); });
    check(v, QStringLiteral("Show the selection mask in the layers list"), QStringLiteral("show_selection_mask"),
          false, [cp]() { if (cp && cp->layers) cp->layers->refresh(true); });
    check(v, QStringLiteral("Show the layer name when switching layers"), QStringLiteral("layer_bubble"), true);
    check(v, QStringLiteral("Show confirmation toasts (otherwise only when something is blocked)"),
          QStringLiteral("info_toasts"), false);
    repeatSliderRow(v);
    check(v, QStringLiteral("Close the wheel on canvas touch"), QStringLiteral("wheel_autoclose"), true);
    check(v, QStringLiteral("Lasso: tap for straight lines"), QStringLiteral("lasso_taps"), true);
    check(v, QStringLiteral("Selection tools also in the tool column"), QStringLiteral("select_in_column"), false,
          [cp]() { QTimer::singleShot(0, [cp]() { if (cp) cp->rebuild(); }); });
    check(v, QStringLiteral("Start Krita in Tablet Mode"), QStringLiteral("start_on"), true);
    check(v, QStringLiteral("Show the gallery when no picture is open"), QStringLiteral("gallery_start"), true);
    check(v, QStringLiteral("Full screen in Tablet Mode"), QStringLiteral("fullscreen"), true);
    check(v, QStringLiteral("Performance mode (no animations)"), QStringLiteral("performance"), false);
    combo(v, QStringLiteral("Timeline"),
          {{QStringLiteral("auto"), QStringLiteral("Animated images")}, {QStringLiteral("on"), QStringLiteral("Always")},
           {QStringLiteral("off"), QStringLiteral("Never")}},
          setting(QStringLiteral("timeline_show"), QStringLiteral("auto")), [cp](const QString &k) {
              setSetting(QStringLiteral("timeline_show"), k);
              if (cp) cp->relayout();
          });
    sizeChoice(v);
    sizeSlider(v, QStringLiteral("Size: wheel"), QStringLiteral("wheel_scale"));
    sizeSlider(v, QStringLiteral("Size: text"), QStringLiteral("text_scale"));
    penRows(v);
    button(v, QStringLiteral("import"), QStringLiteral("Import brushes / bundles"),
           []() { act(QStringLiteral("manage_bundles")); });
    button(v, QStringLiteral("resources"), QStringLiteral("Manage resources"),
           []() { act(QStringLiteral("manage_resources")); });
    button(v, QStringLiteral("keyboard"), QStringLiteral("Shortcuts, pen buttons, canvas input (Krita)"),
           []() { act(QStringLiteral("options_configure")); });
    button(v, QStringLiteral("refill"), QStringLiteral("Refill the wheel from its tag"),
           [cp]() { if (cp) cp->resetSlots(); });
    button(v, QStringLiteral("reload"), QStringLiteral("Reload brush tags"), [cp]() { if (cp) cp->reloadBrushes(); });
    button(v, QStringLiteral("resetpos"), QStringLiteral("Reset panel positions"),
           [cp]() { if (cp) cp->resetPositions(); });
}

void Settings::gestures(QVBoxLayout *v)
{
    for (int i = 0; i < GESTURE_COUNT; ++i) {
        const QString key = QString::fromLatin1(GESTURES[i].key);
        QList<QPair<QString, QString>> items;
        for (const GestureAction &a : gestureActionsFor(key)) {
            items.append({QString::fromLatin1(a.key), QString::fromUtf8(a.label)});
        }
        combo(v, QString::fromUtf8(GESTURES[i].label), items, gestureActionFor(key),
              [key](const QString &val) { setSetting(QStringLiteral("g_") + key, val); });
    }
    auto *note = new QLabel(QStringLiteral("Two- and three-finger taps are Krita's own: change them in\n"
                                           "Krita's canvas input settings."));
    note->setProperty("dim", QStringLiteral("true"));
    v->addWidget(note);
}

void Settings::workspaces(QVBoxLayout *v)
{
    m_wsName = new QLineEdit();
    m_wsName->setPlaceholderText(QStringLiteral("Name for the current layout"));
    v->addWidget(m_wsName);
    button(v, QStringLiteral("plus"), QStringLiteral("Save the current layout"), [this]() { saveWs(); });
    m_wsList = new QListWidget();
    new DragScroll(m_wsList);                 // pen and mouse scroll it too
    m_wsList->setMinimumHeight(220);
    const Theme &T = theme();
    m_wsList->setStyleSheet(QStringLiteral("QListWidget { background: %1; border: 1px solid %2; color: %3; }"
                                           "QListWidget::item { min-height: 40px; padding-left: 8px; }"
                                           "QListWidget::item:selected { background: %4; }")
                                .arg(Theme::rgba(T.chip), Theme::rgba(T.edge), Theme::rgba(T.text),
                                     Theme::rgba(T.hi)));
    connect(m_wsList, &QListWidget::itemClicked, this,
            [this](QListWidgetItem *it) { c->applyWorkspace(ws().value(it->text()).toObject()); });
    v->addWidget(m_wsList);
    button(v, QStringLiteral("delete"), QStringLiteral("Delete the selected one"), [this]() { delWs(); });
    fillWs();
}

QJsonObject Settings::ws() const
{
    const QJsonDocument d = QJsonDocument::fromJson(setting(QStringLiteral("workspaces"), QStringLiteral("{}")).toUtf8());
    return d.isObject() ? d.object() : QJsonObject();
}

void Settings::fillWs()
{
    m_wsList->clear();
    QStringList names = ws().keys();
    names.sort();
    m_wsList->addItems(names);
}

void Settings::saveWs()
{
    QJsonObject w = ws();
    QString name = m_wsName->text().trimmed();
    if (name.isEmpty()) name = QStringLiteral("Layout %1").arg(w.size() + 1);
    w.insert(name, c->captureWorkspace());
    setSetting(QStringLiteral("workspaces"), QString::fromUtf8(QJsonDocument(w).toJson(QJsonDocument::Compact)));
    m_wsName->clear();
    fillWs();
}

void Settings::delWs()
{
    QListWidgetItem *it = m_wsList->currentItem();
    if (!it) return;
    QJsonObject w = ws();
    w.remove(it->text());
    setSetting(QStringLiteral("workspaces"), QString::fromUtf8(QJsonDocument(w).toJson(QJsonDocument::Compact)));
    fillWs();
}

void Settings::guide(QVBoxLayout *v)
{
    for (const auto &g : GUIDE) {
        auto *lab = new QLabel(QStringLiteral("<b>%1</b><br><span style='color:%2'>%3</span>")
                                   .arg(QString::fromUtf8(g[0]), theme().dim.name(), QString::fromUtf8(g[1])));
        lab->setWordWrap(true);
        v->addWidget(lab);
    }
}

// ================================================================ NumberPad

NumberPad::NumberPad(QWidget *parent)
    : Panel(parent)
{
    setObjectName(QStringLiteral("tmNumberPad"));
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(12, 10, 12, 12);
    title = new QLabel(QString());
    lay->addWidget(title);
    value = new QLabel(QString());
    value->setAlignment(Qt::AlignRight);
    value->setStyleSheet(QStringLiteral("font-size: 30px; color: %1;").arg(Theme::rgba(theme().text)));
    lay->addWidget(value);
    auto *grid = new QGridLayout();
    const QStringList keys = {QStringLiteral("7"), QStringLiteral("8"), QStringLiteral("9"), QStringLiteral("4"),
                              QStringLiteral("5"), QStringLiteral("6"), QStringLiteral("1"), QStringLiteral("2"),
                              QStringLiteral("3"), QStringLiteral("."), QStringLiteral("0"), QStringLiteral("Del")};
    for (int i = 0; i < keys.size(); ++i) {
        auto *b = new TextButton(keys[i], QString(), nullptr, 56);
        b->setFixedWidth(68);
        const QString k = keys[i];
        connect(b, &QAbstractButton::clicked, this, [this, k]() { key(k); });
        grid->addWidget(b, i / 3, i % 3);
    }
    lay->addLayout(grid);
    auto *row = new QHBoxLayout();
    m_sign = new TextButton(QStringLiteral("±"), QStringLiteral("Below zero / above zero"), nullptr, 48);
    m_sign->setFixedWidth(60);
    connect(m_sign, &QAbstractButton::clicked, this, [this]() { key(QStringLiteral("±")); });
    for (const QString &ik : {QStringLiteral("cancel"), QStringLiteral("apply")}) {
        auto *b = new TextButton(QString(), QString(), nullptr, 48);
        b->setIcon(icon(ik));
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        if (ik == QLatin1String("cancel")) {
            connect(b, &QAbstractButton::clicked, this, &QWidget::hide);
        } else {
            connect(b, &QAbstractButton::clicked, this, [this]() { ok(); });
        }
        row->addWidget(b);
        m_wide << b;
        if (ik == QLatin1String("cancel")) row->addWidget(m_sign);
    }
    lay->addLayout(row);
    hide();
}

void NumberPad::open(const QString &t, qreal v, qreal lo, qreal hi, std::function<void(qreal)> fn)
{
    m_lo = lo;
    m_hi = hi;
    m_fn = fn;
    title->setText(t);
    value->setText(QString::number(std::round(v * 10) / 10.0, 'g', 7));
    m_fresh = true;
    m_signed = false;
    m_sign->setVisible(lo < 0);                // only where a number below zero is allowed
    for (TextButton *b : m_wide) b->setFixedWidth(lo < 0 ? 73 : 106);
    adjustSize();
    if (QWidget *par = parentWidget()) {
        if (!isWindow()) move((par->width() - width()) / 2, (par->height() - height()) / 2);
    }
    show();
    raise();
}

void NumberPad::key(const QString &k)
{
    const QString now = value->text();
    if (k == QLatin1String("±") || k == QLatin1String("-")) {   // the sign; typing then replaces its digits
        if (m_lo < 0) {
            value->setText(now.startsWith(QLatin1Char('-')) ? now.mid(1) : QStringLiteral("-") + now);
            m_signed = true;
        }
        return;
    }
    QString s = m_fresh ? ((m_signed && now.startsWith(QLatin1Char('-'))) ? QStringLiteral("-") : QString()) : now;
    m_fresh = false;
    if (k == QLatin1String("Del")) {
        s.chop(1);
    } else if (k != QLatin1String(".") || !s.contains(QLatin1Char('.'))) {
        s += k;
    }
    value->setText(s.left(s.startsWith(QLatin1Char('-')) ? 8 : 7));
}

void NumberPad::ok()
{
    bool good = false;
    const qreal v = value->text().toDouble(&good);
    hide();
    if (good && m_fn) m_fn(qBound(m_lo, v, m_hi));
}

}
