/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmTheme.h"
#include "TmSettings.h"
#include "TmIcons.h"

#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QApplication>
#include <QComboBox>
#include <QFontInfo>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextEdit>
#include <QTouchEvent>
#include <QtMath>

namespace Tm {

namespace {

const qreal DEFAULT_UI = 0.8;     // "Tiny" is the default button size (the user's choice, 2026-12-15)

qreal readScale(const QString &key)
{
    bool ok = false;
    qreal v = setting(key, "1.0").toDouble(&ok);
    if (!ok) v = 1.0;
    return qBound(0.5, v, 1.5);
}

void defaultTinyOnce()
{
    // Move everyone to Tiny once, when Tiny became the default.
    if (setting("size_default") != "tiny") {
        setSetting("ui_scale", QString::number(DEFAULT_UI, 'f', 2));
        setSetting("size_default", "tiny");
    }
}

Sizes computeSizes()
{
    defaultTinyOnce();
    qreal ui = readScale("ui_scale");
    if (qAbs(ui - 1.0) < 0.001) {
        ui = DEFAULT_UI;   // no size chosen yet
    }
    Sizes s;
    s.scale = ui;
    s.btn = int(40 * ui);
    s.row = int(44 * ui);
    s.icon = int(22 * ui);
    s.wheel = qBound(0.45, ui * readScale("wheel_scale"), 1.7);
    s.text = qBound(0.55, ui * readScale("text_scale"), 1.7);
    return s;
}

Sizes &sizesRef()
{
    static Sizes s = computeSizes();
    return s;
}

QColor mix(const QColor &a, const QColor &b, qreal t)
{
    return QColor(int(a.red() * (1 - t) + b.red() * t), int(a.green() * (1 - t) + b.green() * t),
                  int(a.blue() * (1 - t) + b.blue() * t));
}

qreal basePt()
{
    // QFontInfo, not QFont: on Android Krita gives its font in pixels, and then QFont's point size is -1
    const qreal pt = QFontInfo(QApplication::font()).pointSizeF();
    return pt > 0 ? pt : 9.0;
}

}

const Sizes &sizes()
{
    return sizesRef();
}

void reloadSizes()
{
    sizesRef() = computeSizes();
}

qreal textPt(qreal rel)
{
    return qMax(5.0, (basePt() + rel) * sizes().text);
}

void setText(QPainter &p, qreal rel)
{
    QFont f = p.font();
    f.setPointSizeF(textPt(rel));
    p.setFont(f);
}

void Theme::load()
{
    const QPalette pal = QApplication::palette();
    const QColor win = pal.color(QPalette::Window);
    const QColor txt = pal.color(QPalette::WindowText);
    const QColor hiC = pal.color(QPalette::Highlight);
    dark = win.lightness() < 128;
    bar = dark ? win.lighter(112) : win.darker(104);        // top bar  (#3b3b3b on Krita Dark)
    panel = dark ? win.lighter(104) : win;                  // panels   (#343434)
    chip = dark ? win.darker(118) : win.darker(108);        // buttons  (#2c2c2c)
    edge = dark ? win.darker(180) : win.darker(140);        // borders  (#1c1c1c)
    track = dark ? win.darker(150) : win.darker(125);       // slider track
    text = txt;
    dim = mix(txt, win, 0.38);
    hi = mix(hiC, win, 0.35);                               // selected (#3e6185)
    sel = mix(hiC, win, 0.12);                              // switched on: clearly blue
    fill = mix(hiC, QColor(150, 150, 150), 0.45);           // slider fill (#6f90b6)
    danger = QColor(168, 64, 60);
}

QString Theme::rgba(const QColor &c, int a)
{
    return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(a);
}

QString Theme::qss() const
{
    const Sizes &s = sizes();
    QString q = QStringLiteral(
        "QFrame[tmPanel=\"true\"] { background: %panel; border: 1px solid %edge; border-radius: 6px; }\n"
        "QLabel { color: %text; background: transparent; }\n"
        "QLabel, QToolButton, QCheckBox, QComboBox, QLineEdit, QListWidget { font-size: %fptpt; }\n"
        "QLabel[dim=\"true\"] { color: %dim; font-size: %smallpt; }\n"
        "QToolButton { background: transparent; border: none; border-radius: 4px; color: %text; padding: 2px 6px; }\n"
        "QToolButton:hover { background: %hover; }\n"
        "QToolButton:pressed { background: %hi; }\n"
        "QToolButton:checked { background: %sel; border: 1px solid %fill; }\n"
        "QToolButton[chip=\"true\"] { background: %chip; border: 1px solid %edge; padding: 2px 10px; }\n"
        "QToolButton[chip=\"true\"]:pressed { background: %hi; }\n"
        "QToolButton[chip=\"true\"]:checked { background: %sel; border: 1px solid %fill; }\n"
        "QToolButton::menu-indicator { image: none; width: 0; }\n"
        "QComboBox, QLineEdit { background: %chip; color: %text; border: 1px solid %edge; border-radius: 4px;\n"
        "    padding: %pvpx %phpx; min-height: %combopx; }\n"
        "QComboBox QAbstractItemView { background: %panel; color: %text; selection-background-color: %hi; }\n"
        "QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }\n"
        "QScrollBar:vertical { background: transparent; width: 8px; }\n"
        "QScrollBar::handle:vertical { background: %dim; border-radius: 4px; min-height: 30px; }\n"
        "QScrollBar::add-line, QScrollBar::sub-line { height: 0; }\n");
    q.replace("%panel", rgba(panel)).replace("%edge", rgba(edge)).replace("%text", rgba(text))
     .replace("%dim", rgba(dim)).replace("%hover", rgba(text, 22)).replace("%hi", rgba(hi))
     .replace("%chip", rgba(chip)).replace("%sel", rgba(sel)).replace("%fill", rgba(fill))
     .replace("%fpt", QString::number(textPt(), 'f', 1)).replace("%small", QString::number(textPt(-1.0), 'f', 1))
     .replace("%pv", QString::number(int(4 * s.scale))).replace("%ph", QString::number(int(10 * s.scale)))
     .replace("%combo", QString::number(qMax(16, int(28 * s.scale))));
    return q;
}

QString Theme::menuQss() const
{
    QString q = QStringLiteral(
        "QMenu { background: %panel; color: %text; border: 1px solid %edge; padding: 4px; font-size: %fptpt; }\n"
        "QMenu::item { padding: 0 28px 0 14px; min-height: %rowpx; border-radius: 4px; }\n"
        "QMenu::item:selected { background: %hi; }\n"
        "QMenu::item:disabled { color: %dim; }\n"
        "QMenu::separator { height: 1px; background: %edge; margin: 4px 8px; }\n"
        "QMenu::icon { padding-left: 8px; }\n");
    q.replace("%panel", rgba(panel)).replace("%edge", rgba(edge)).replace("%text", rgba(text))
     .replace("%dim", rgba(dim)).replace("%hi", rgba(hi))
     .replace("%row", QString::number(sizes().row)).replace("%fpt", QString::number(textPt(0.5), 'f', 1));
    return q;
}

Theme &theme()
{
    static Theme t = [] { Theme x; x.load(); return x; }();
    return t;
}

void reloadTheme()
{
    theme().load();
}

Panel::Panel(QWidget *parent)
    : QFrame(parent)
{
    setObjectName("tmPanel");
    // subclasses give themselves their own object names, so the style keys on a property instead
    setProperty("tmPanel", true);
    setStyleSheet(theme().qss());
    setAttribute(Qt::WA_StyledBackground, true);
}

IconButton::IconButton(const QIcon &icon, const QString &tip, QWidget *parent, const QString &text,
                       bool checkable, int size)
    : QToolButton(parent)
{
    if (!icon.isNull()) {
        setIcon(icon);
        setIconSize(QSize(sizes().icon, sizes().icon));
    } else if (!text.isEmpty()) {
        setText(text);
    }
    setToolTip(tip);
    const int side = size < 0 ? sizes().btn : size;
    setFixedSize(side, side);
    setCheckable(checkable);
    setFocusPolicy(Qt::NoFocus);
}

void keepInside(QWidget *widget, const QPoint &pos)
{
    QWidget *par = widget->parentWidget();
    if (!par) {
        widget->move(pos);
        return;
    }
    const int x = qMax(0, qMin(pos.x(), par->width() - widget->width()));
    const int y = qMax(0, qMin(pos.y(), par->height() - widget->height()));
    widget->move(x, y);
}


QPainterPath roundedPath(const QRectF &rect, qreal r)
{
    QPainterPath path;
    path.addRoundedRect(rect, r, r);
    return path;
}

QPen pen(const QColor &color, qreal width, Qt::PenStyle style)
{
    QPen p(color);
    p.setWidthF(width);
    p.setStyle(style);
    return p;
}

QMenu *touchMenu(QMenu *menu)
{
    menu->setStyleSheet(theme().menuQss());
    return menu;
}

bool placed(const QWidget *w)
{
    return w && w->property("tmPlaced").toBool();
}

void setPlaced(QWidget *w, bool on)
{
    if (w) w->setProperty("tmPlaced", on);
}

// ------------------------------------------------------------------ TextButton, dim label

TextButton::TextButton(const QString &text, const QString &tip, QWidget *parent, int height, bool chip)
    : QToolButton(parent)
{
    setText(text);
    setToolTip(tip.isEmpty() ? text : tip);
    setFixedHeight(height);
    setFocusPolicy(Qt::NoFocus);
    setToolButtonStyle(Qt::ToolButtonTextOnly);
    if (chip) setProperty("chip", QStringLiteral("true"));
}

QLabel *dimLabel(const QString &text, QWidget *parent)
{
    QLabel *lab = new QLabel(text, parent);
    lab->setProperty("dim", QStringLiteral("true"));
    lab->setAlignment(Qt::AlignCenter);
    return lab;
}

void drawMark(QPainter &p, const QRectF &r, Mark m, const QColor &color)
{
    const qreal s = qMin(r.width(), r.height()) * 0.62;
    const QRectF b(r.center().x() - s / 2, r.center().y() - s / 2, s, s);
    auto at = [&b](qreal x, qreal y) { return QPointF(b.left() + x * b.width(), b.top() + y * b.height()); };
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    if (m == Mark::Right || m == Mark::Down) {
        QPainterPath tri;
        if (m == Mark::Right) {
            tri.moveTo(at(0.3, 0.15));
            tri.lineTo(at(0.8, 0.5));
            tri.lineTo(at(0.3, 0.85));
        } else {
            tri.moveTo(at(0.15, 0.3));
            tri.lineTo(at(0.85, 0.3));
            tri.lineTo(at(0.5, 0.8));
        }
        tri.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPath(tri);
    } else {
        QPen pen(color, qMax<qreal>(1.5, s / 7.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        QPainterPath path;
        if (m == Mark::Check) {
            path.moveTo(at(0.12, 0.55));
            path.lineTo(at(0.4, 0.82));
            path.lineTo(at(0.9, 0.22));
        } else {                                        // ↳: down, then right, with an arrow head
            path.moveTo(at(0.2, 0.1));
            path.lineTo(at(0.2, 0.7));
            path.lineTo(at(0.88, 0.7));
            path.moveTo(at(0.66, 0.48));
            path.lineTo(at(0.88, 0.7));
            path.lineTo(at(0.66, 0.92));
        }
        p.drawPath(path);
    }
    p.restore();
}

namespace {
/// Remembers when the last tablet (pen) event went by, anywhere in the application.
class PointerWatch : public QObject
{
public:
    qint64 lastTablet = -100000;
    QElapsedTimer clock;
    PointerWatch() { clock.start(); }
protected:
    bool eventFilter(QObject *, QEvent *ev) override
    {
        switch (ev->type()) {
        case QEvent::TabletPress: case QEvent::TabletMove: case QEvent::TabletRelease:
            lastTablet = clock.elapsed();
            break;
        default:
            break;
        }
        return false;
    }
};

PointerWatch *pointerWatch()
{
    static PointerWatch *w = nullptr;
    if (!w && qApp) {
        w = new PointerWatch;
        w->setParent(qApp);
        qApp->installEventFilter(w);
    }
    return w;
}
}

void watchPointers()
{
    pointerWatch();
}

bool fingerEvent(const QMouseEvent *e)
{
    if (e->source() == Qt::MouseEventNotSynthesized) return false;       // a mouse, or a pen on the desktop
    PointerWatch *w = pointerWatch();
    return !w || w->clock.elapsed() - w->lastTablet > 250;               // no pen event just before it
}

bool penRecent()
{
    PointerWatch *w = pointerWatch();
    return w && w->clock.elapsed() - w->lastTablet < 250;
}

void setDropMark(QToolButton *b)
{
    b->setIcon(icon(QStringLiteral("chevd")));
    b->setIconSize(QSize(14, 14));
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setLayoutDirection(Qt::RightToLeft);             // the chevron goes after the text
}

// ------------------------------------------------------------------ DragArea

DragArea::DragArea(QWidget *target, QWidget *parent, int height)
    : QWidget(parent)
    , m_target(target)
{
    setFixedHeight(height);
    setCursor(Qt::OpenHandCursor);
}

void DragArea::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && m_target) {
        m_down = true;
        m_start = e->globalPos() - m_target->pos();
        e->accept();
    }
}

void DragArea::mouseMoveEvent(QMouseEvent *e)
{
    if (m_down && m_target) {
        keepInside(m_target, e->globalPos() - m_start);
        e->accept();
        Q_EMIT dragging();
    }
}

void DragArea::mouseReleaseEvent(QMouseEvent *)
{
    if (m_down) {
        m_down = false;
        Q_EMIT moved();
    }
}

void DragArea::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(theme().dim);
    const int w = 32;
    p.drawRoundedRect(QRectF((width() - w) / 2.0, height() / 2.0 - 2, w, 4), 2, 2);
}

// ------------------------------------------------------------------ LongPress

LongPress::LongPress(QAbstractButton *button, std::function<void()> handler, int ms, bool keepDown)
    : QObject(button)
    , m_button(button)
    , m_handler(std::move(handler))
    , m_keepDown(keepDown)
    , m_ms(ms)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        m_fired = true;
        m_firedAt.start();
        if (!m_keepDown && m_button) m_button->setDown(false);
        if (m_handler) m_handler();
    });
    connect(button, &QAbstractButton::pressed, this, [this] {
        m_fired = false;
        if (m_firedAt.isValid() && m_firedAt.elapsed() < 1500) return;      // a copy of the press that held
        m_timer.start(m_ms);
    });
    connect(button, &QAbstractButton::released, &m_timer, &QTimer::stop);
}

// ------------------------------------------------------------------ ThickSlider

ThickSlider::ThickSlider(const QString &name_, int lo, int hi, int value, const QString &suffix, QWidget *parent,
                         int width)
    : QWidget(parent)
    , name(name_)
    , m_lo(lo)
    , m_hi(hi)
    , m_value(qBound(lo, value, hi))
    , m_suffix(suffix)
{
    setMinimumSize(int(width * sizes().scale), qMax(24, int(34 * sizes().scale)));
    setAttribute(Qt::WA_AcceptTouchEvents, true);
    setFocusPolicy(Qt::NoFocus);
}

void ThickSlider::setValue(qreal v)
{
    const int iv = qBound(m_lo, qRound(v), m_hi);
    if (iv != m_value) {
        m_value = iv;
        update();
    }
}

void ThickSlider::setX(qreal x)
{
    m_busy = true;
    const qreal t = qBound(0.0, x / qMax(1.0, qreal(width())), 1.0);
    const int v = qRound(m_lo + t * (m_hi - m_lo));
    if (v != m_value) {
        m_value = v;
        update();
        Q_EMIT changed(v);
    }
}

void ThickSlider::done()
{
    m_busy = false;
    Q_EMIT released(m_value);
}

bool ThickSlider::event(QEvent *e)
{
    const QEvent::Type t = e->type();
    if (t == QEvent::TouchBegin || t == QEvent::TouchUpdate || t == QEvent::TouchEnd) {
        QTouchEvent *te = static_cast<QTouchEvent *>(e);
        if (t == QEvent::TouchEnd) {
            done();
        } else if (!te->touchPoints().isEmpty()) {
            setX(te->touchPoints().first().pos().x());
        }
        e->accept();
        return true;
    }
    return QWidget::event(e);
}

void ThickSlider::mousePressEvent(QMouseEvent *e) { setX(e->pos().x()); }
void ThickSlider::mouseMoveEvent(QMouseEvent *e) { setX(e->pos().x()); }
void ThickSlider::mouseReleaseEvent(QMouseEvent *) { done(); }

void ThickSlider::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const QPainterPath shape = roundedPath(r, 7);
    p.fillPath(shape, t.chip);
    p.save();
    p.setClipPath(shape);
    const qreal span = qMax(1.0, qreal(m_hi - m_lo));
    const qreal part = (m_value - m_lo) / span;
    const qreal zero = m_lo < 0 ? -m_lo / span : 0.0;
    const qreal a = qMin(zero, part), b = qMax(zero, part);
    p.fillRect(QRectF(r.left() + a * r.width(), r.top(), (b - a) * r.width(), r.height()), t.hi);
    p.restore();
    Tm::setText(p);
    p.setPen(t.text);
    const QRectF box = r.adjusted(10, 0, -10, 0);
    p.drawText(box, Qt::AlignVCenter | Qt::AlignLeft, name);
    p.drawText(box, Qt::AlignVCenter | Qt::AlignRight, QString("%1%2").arg(m_value).arg(m_suffix));
}

// ------------------------------------------------------------------ DragScroll

static const int SLOP = 9;

DragScroll::DragScroll(QAbstractScrollArea *area)
    : QObject(area)
    , m_area(area)
    , m_vp(area->viewport())
{
    m_vp->installEventFilter(this);
}

bool DragScroll::eventFilter(QObject *obj, QEvent *ev)
{
    if (m_replay || obj != m_vp) return false;
    const QEvent::Type t = ev->type();
    if (t == QEvent::TouchBegin) {
        m_touching = true;
    } else if (t == QEvent::TouchEnd || t == QEvent::TouchCancel) {
        m_touching = false;
    }
    if (m_touching && !m_down) return false;       // fingers: QScroller scrolls those
    if (t == QEvent::MouseButtonPress && static_cast<QMouseEvent *>(ev)->button() == Qt::LeftButton) {
        m_down = true;
        m_downPos = m_last = static_cast<QMouseEvent *>(ev)->pos();
        m_moved = false;
        return true;
    }
    if (t == QEvent::MouseMove && m_down) {
        const QPoint pos = static_cast<QMouseEvent *>(ev)->pos();
        if (!m_moved && (pos - m_downPos).manhattanLength() < SLOP) return true;
        m_moved = true;
        QScrollBar *bar = m_area->verticalScrollBar();
        bar->setValue(bar->value() - (pos.y() - m_last.y()));
        m_last = pos;
        return true;
    }
    if (t == QEvent::MouseButtonRelease && m_down) {
        m_down = false;
        if (!m_moved) click(m_downPos);
        return true;
    }
    if (t == QEvent::MouseButtonDblClick) return true;
    return false;
}

void DragScroll::click(const QPoint &pos)
{
    m_replay = true;
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(pos), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(m_vp, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(pos), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(m_vp, &release);
    m_replay = false;
}

// ------------------------------------------------------------------ ContentDrag

ContentDrag::ContentDrag(QAbstractScrollArea *area)
    : QObject(area)
    , m_area(area)
{
    setObjectName("tmContentDrag");
    watch(area->viewport());
}

void ContentDrag::watch(QObject *o)
{
    if (!o || !o->isWidgetType()) return;
    if (qobject_cast<ThickSlider *>(o) || qobject_cast<QAbstractSlider *>(o) || qobject_cast<QLineEdit *>(o)
        || qobject_cast<QComboBox *>(o) || qobject_cast<QAbstractScrollArea *>(o)) {
        return;
    }
    o->installEventFilter(this);
    for (QObject *c : o->children()) {
        if (c->isWidgetType()) watch(c);
    }
}

void ContentDrag::unwatch(QObject *o)
{
    if (!o || !o->isWidgetType()) return;
    o->removeEventFilter(this);
    for (QObject *c : o->children()) {
        if (c->isWidgetType()) unwatch(c);
    }
}

void ContentDrag::stop()
{
    m_stopped = true;
    if (m_area) unwatch(m_area->viewport());
    setParent(nullptr);
    deleteLater();
}

bool ContentDrag::eventFilter(QObject *obj, QEvent *ev)
{
    const QEvent::Type t = ev->type();
    if (m_stopped || !m_area) return false;
    if (t == QEvent::ChildPolished) {           // panels that fill their rows again and again
        watch(static_cast<QChildEvent *>(ev)->child());
        return false;
    }
    if (t != QEvent::MouseButtonPress && t != QEvent::MouseMove && t != QEvent::MouseButtonRelease) return false;
    QMouseEvent *me = static_cast<QMouseEvent *>(ev);
    if (fingerEvent(me)) return false;                  // fingers: QScroller scrolls those
    const int y = me->globalPos().y();
    if (t == QEvent::MouseButtonPress && me->button() == Qt::LeftButton) {
        if (!m_down) {                          // an ignored press comes by again on the parent
            m_down = true;
            m_downY = m_last = y;
            m_moved = false;
        }
        return false;
    }
    if (!m_down) return false;
    if (t == QEvent::MouseMove) {
        if (!(me->buttons() & Qt::LeftButton)) {
            m_down = false;
            return false;
        }
        if (!m_moved && qAbs(y - m_downY) < SLOP) return false;
        if (!m_moved) {
            m_moved = true;
            m_last = m_downY;
            if (QAbstractButton *b = qobject_cast<QAbstractButton *>(obj)) {
                b->setDown(false);
                for (QTimer *timer : b->findChildren<QTimer *>()) timer->stop();    // no long press from a scroll
                for (LongPress *lp : b->findChildren<LongPress *>()) lp->timer()->stop();
            }
        }
        QScrollBar *bar = m_area->verticalScrollBar();
        bar->setValue(bar->value() - (y - m_last));
        m_last = y;
        return true;
    }
    m_down = false;
    return m_moved;                             // a release after scrolling clicks nothing
}

void addDragScroll(QWidget *root)
{
    if (!root) return;
    for (QAbstractScrollArea *area : root->findChildren<QAbstractScrollArea *>()) {
        if (qobject_cast<QTextEdit *>(area) || qobject_cast<QPlainTextEdit *>(area) || area->property("tmDrag").toBool()) {
            continue;
        }
        if (area->inherits("QGraphicsView") || area->inherits("KisAbstractCanvasWidget")) continue;
        area->setProperty("tmDrag", true);
        new ContentDrag(area);
    }
}

void removeDragScroll(QWidget *root)
{
    if (!root) return;
    for (QAbstractScrollArea *area : root->findChildren<QAbstractScrollArea *>()) {
        if (!area->property("tmDrag").toBool()) continue;
        for (ContentDrag *d : area->findChildren<ContentDrag *>(QString(), Qt::FindDirectChildrenOnly)) d->stop();
        area->setProperty("tmDrag", false);
    }
}

}
