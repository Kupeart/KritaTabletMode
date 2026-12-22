/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmTimeline.h"

#include <QApplication>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QScrollBar>
#include <QTouchEvent>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidgetAction>

#include <cmath>

#include <kis_image.h>
#include <kis_node.h>

#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmNodes.h"
#include "TmOnion.h"
#include "TmSettings.h"
#include "TmTlBridge.h"

namespace Tm {

const QString TL_HIDDEN = QStringLiteral("hidden");
const QString TL_COLLAPSED = QStringLiteral("collapsed");
const QString TL_EXPANDED = QStringLiteral("expanded");

namespace {
const qreal CELL_MIN = 7.0, CELL_MAX = 60.0;
const int ROW_MIN = 26, ROW_MAX = 110;
const char *LABEL_COLORS[] = {"", "#2980b9", "#27ae60", "#f1c40f", "#e67e22", "#8b5a2b", "#c0392b", "#8e44ad",
                              "#7f8c8d"};

double nowS()
{
    return QDateTime::currentMSecsSinceEpoch() / 1000.0;
}

int big()
{
    return sizes().btn + 16;
}
}

bool posSetting(const QString &key, QPoint *out)
{
    const QStringList p = setting(key).split(',');
    if (p.size() != 2) return false;
    bool ok1 = false, ok2 = false;
    const int x = p[0].trimmed().toInt(&ok1), y = p[1].trimmed().toInt(&ok2);
    if (!ok1 || !ok2) return false;
    if (out) *out = QPoint(x, y);
    return true;
}

TlView::TlView()
{
    cell = qBound(CELL_MIN, qreal(settingInt("tl_cell", 24)), CELL_MAX);
}

TlGrip::TlGrip(QWidget *target, QWidget *parent, int height)
    : DragArea(target, parent, height)
{
}

void TlGrip::mouseDoubleClickEvent(QMouseEvent *)
{
    Q_EMIT doubleTapped();
}

// ====================================================================== the frame row
FrameStrip::FrameStrip(TlView *v, QWidget *parent)
    : QWidget(parent)
    , view(v)
{
    setObjectName("tmFrameStrip");
    setRowHeight(settingInt("tl_rowh", 36));
    setAttribute(Qt::WA_AcceptTouchEvents, true);
    m_long.setSingleShot(true);
    connect(&m_long, &QTimer::timeout, this, &FrameStrip::longPress);
}

void FrameStrip::setRowHeight(int h)
{
    rowH = qBound(ROW_MIN, h, ROW_MAX);
    setFixedHeight(RULER_H + rowH + 4);
    update();
}

void FrameStrip::setState(int s, int e, int cu, const QSet<int> &k)
{
    if (s != start || e != end || cu != cur || k != keys) {
        start = s;
        end = e;
        cur = cu;
        keys = k;
        selected &= keys;
        update();
    }
}

QPair<int, int> FrameStrip::visibleRange() const
{
    const int first = int(view->first);
    return {first, first + int(width() / view->cell) + 2};
}

qreal FrameStrip::xOf(int f) const
{
    return (f - view->first + 0.5) * view->cell;
}

int FrameStrip::frameAt(qreal x) const
{
    return qMax(0, int(std::floor(view->first + x / view->cell)));
}

int FrameStrip::keyAt(qreal x) const
{
    const int f = frameAt(x);
    if (keys.contains(f)) return f;
    for (int k : {f - 1, f + 1})
        if (keys.contains(k) && std::abs(xOf(k) - x) < qMax(10.0, view->cell * 0.6)) return k;
    return -1;
}

void FrameStrip::setLabel(int l)
{
    if (l != label) {
        label = l;
        update();
    }
}

qreal FrameStrip::endX() const
{
    return xOf(end) + view->cell / 2;
}

// ------------------------------------------------------------ paint
void FrameStrip::paintEvent(QPaintEvent *)
{
    const Theme &T = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal cell = view->cell;
    const qreal top = RULER_H, h = rowH;
    const qreal yc = top + h / 2;
    const QRectF track(0, top, width(), h);
    p.setPen(Qt::NoPen);
    p.setBrush(T.chip);
    p.drawRoundedRect(track, 6, 6);
    if (label > 0 && label < 9) {
        QColor tint(LABEL_COLORS[label]);
        tint.setAlpha(80);
        p.setBrush(tint);
        p.drawRoundedRect(track, 6, 6);
    }
    const auto vr = visibleRange();
    const int a = vr.first, b = vr.second;
    p.setBrush(QColor(0, 0, 0, 70));                 // outside the animation: darker
    const qreal xs = xOf(start) - cell / 2, xe = endX();
    if (xs > 0) p.drawRect(QRectF(0, top, xs, h));
    if (xe < width()) p.drawRect(QRectF(xe, top, width() - xe, h));
    int step = 100;
    for (int s : {1, 2, 4, 5, 10, 12, 24, 48, 100})
        if (cell * s >= 30) {
            step = s;
            break;
        }
    p.setPen(T.dim);
    QFont f = p.font();
    f.setPointSizeF(textPt(-0.5));
    p.setFont(f);
    for (int fr = a - a % step; fr < b; fr += step)
        p.drawText(QRectF(xOf(fr) - 20, 0, 40, 14), Qt::AlignCenter, QString::number(fr));
    p.setPen(pen(T.edge, 1));
    for (int fr = a; fr < b; ++fr) {
        const qreal x = xOf(fr) - cell / 2;
        p.drawLine(QPointF(x, top + 3), QPointF(x, top + h - 3));
    }
    // the end handle (drag = length)
    if (xe > -10 && xe < width() + 10) {
        p.setPen(Qt::NoPen);
        p.setBrush(T.fill);
        p.drawPolygon(QPolygonF({QPointF(xe - 7, 2), QPointF(xe + 1, 2), QPointF(xe + 1, top + h),
                                 QPointF(xe - 2, top + h), QPointF(xe - 2, 14), QPointF(xe - 7, 14)}));
    }
    if (bandOn) {
        const int lo = qMin(band0, band1), hi = qMax(band0, band1);
        p.setBrush(QColor(T.fill.red(), T.fill.green(), T.fill.blue(), 60));
        p.setPen(pen(T.fill, 1));
        p.drawRoundedRect(QRectF(xOf(lo) - cell / 2, top + 1, (hi - lo + 1) * cell, h - 2), 4, 4);
    }
    const qreal xc = xOf(cur);
    p.setPen(Qt::NoPen);
    p.setBrush(T.hi);
    p.drawRoundedRect(QRectF(xc - qMax(4.0, cell / 2), top + 1, qMax(8.0, cell), h - 2), 4, 4);
    p.setPen(pen(T.fill, 2));
    p.drawLine(QPointF(xc, 2), QPointF(xc, top + h - 1));
    const qreal r = qMax(4.0, qMin(qMin(h * 0.3, cell / 2), 12.0));

    auto diamond = [&](qreal x, const QColor &fill, const QColor &edge, qreal w) {
        p.setPen(pen(edge, w));
        p.setBrush(fill);
        p.drawPolygon(QPolygonF({QPointF(x, yc - r * 1.3), QPointF(x + r, yc), QPointF(x, yc + r * 1.3),
                                 QPointF(x - r, yc)}));
    };
    QSet<int> moving;
    if (dragDelta)
        for (int fr : dragging) moving.insert(fr);
    for (int fr : keys) {
        if (fr < a - 1 || fr >= b + 1) continue;
        const bool sel = selected.contains(fr);
        if (moving.contains(fr)) {
            QColor cc(T.dim);
            cc.setAlpha(90);
            diamond(xOf(fr), cc, T.edge, 1.2);
        } else {
            diamond(xOf(fr), sel ? T.fill : (fr == cur ? T.text : T.dim), sel ? T.text : T.edge, sel ? 2.0 : 1.2);
        }
    }
    for (int fr : moving) diamond(xOf(fr + dragDelta), T.fill, T.text, 2.0);
}

// ------------------------------------------------------------ input
void FrameStrip::edgeScroll(qreal x)
{
    if (x > width() - 14) view->first += 1;
    else if (x < 14) view->first = qMax(0.0, view->first - 1);
    else return;
    Q_EMIT viewChanged();
}

void FrameStrip::mousePressEvent(QMouseEvent *e)
{
    const qreal x = e->pos().x(), y = e->pos().y();
    m_down = true;
    m_press = e->pos();
    m_t0 = nowS();
    const int f = frameAt(x);
    if (y < RULER_H) {
        if (std::abs(x - endX()) < 14) {
            m_mode = "len";
        } else {
            m_mode = "scrub";
            Q_EMIT scrubbed(f);
        }
        return;
    }
    if (nowS() - m_lastTapT < 0.35 && std::abs(x - m_lastTapX) < 40) {
        m_mode = "select";
        bandOn = true;
        band0 = band1 = f;
        updateBand();
        return;
    }
    const int k = keyAt(x);
    if (k >= 0) {
        m_mode = "key";
        m_key0 = k;
    } else {
        m_mode = "tap";
    }
    m_long.start(550);
}

void FrameStrip::updateBand()
{
    const int lo = qMin(band0, band1), hi = qMax(band0, band1);
    selected.clear();
    for (int k : keys)
        if (k >= lo && k <= hi) selected.insert(k);
    update();
}

QList<int> FrameStrip::dragFrames() const
{
    if (selected.contains(m_key0)) {
        QList<int> out = selected.values();
        std::sort(out.begin(), out.end());
        return out;
    }
    return {m_key0};
}

void FrameStrip::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    const QPoint d = e->pos() - m_press;
    const qreal x = e->pos().x();
    if (m_mode == "scrub") {
        edgeScroll(x);
        Q_EMIT scrubbed(frameAt(x));
    } else if (m_mode == "len") {
        edgeScroll(x);
        Q_EMIT lengthChanged(qMax(start + 1, frameAt(x)));
    } else if (m_mode == "select") {
        edgeScroll(x);
        band1 = frameAt(x);
        updateBand();
    } else if (m_mode == "key") {
        const bool fast = nowS() - m_t0 < 0.4;
        if (fast && std::abs(d.y()) > 26 && std::abs(d.y()) > 1.6 * std::abs(d.x())) {
            m_long.stop();
            const QList<int> frames = dragFrames();
            m_down = false;
            m_mode.clear();
            if (d.y() < 0) {
                selected.clear();
                Q_EMIT keysDeleted(frames);
            } else {
                Q_EMIT keyCleared(frames.size() == 1 ? frames.first() : m_key0);
            }
            return;
        } else if (std::abs(d.x()) > 8 && std::abs(d.x()) >= std::abs(d.y())) {
            m_long.stop();
            m_mode = "keydrag";
            dragging = dragFrames();
        }
    } else if (m_mode == "tap") {
        if (std::abs(d.x()) > 10) {
            m_long.stop();
            m_mode = "flip";
        } else if (std::abs(d.y()) > 14) {
            m_long.stop();
            m_mode.clear();
        }
    }
    if (m_mode == "keydrag") {
        edgeScroll(x);
        int delta = int(std::round((x - m_press.x()) / view->cell));
        int lowest = dragging.isEmpty() ? 0 : *std::min_element(dragging.begin(), dragging.end());
        delta = qMax(delta, -lowest);
        if (delta != dragDelta) {
            dragDelta = delta;
            update();
        }
    } else if (m_mode == "flip") {
        edgeScroll(x);
        Q_EMIT scrubbed(frameAt(x));
    }
}

void FrameStrip::mouseReleaseEvent(QMouseEvent *e)
{
    m_long.stop();
    const QString mode = m_mode;
    m_mode.clear();
    if (!m_down) return;
    m_down = false;
    const qreal x = e->pos().x();
    if (mode == "tap") {
        selected.clear();
        Q_EMIT scrubbed(frameAt(x));
        m_lastTapT = nowS();
        m_lastTapX = x;
    } else if (mode == "key") {
        if (!selected.contains(m_key0)) selected.clear();
        Q_EMIT scrubbed(m_key0);
        m_lastTapT = nowS();
        m_lastTapX = x;
    } else if (mode == "keydrag") {
        const QList<int> frames = dragging;
        const int delta = dragDelta;
        dragging.clear();
        dragDelta = 0;
        if (delta) {
            QSet<int> moved;
            for (int f : selected) moved.insert(f + delta);
            selected = moved;
            Q_EMIT keysMoved(frames, delta);
        }
    } else if (mode == "select") {
        bandOn = false;
        if (!selected.isEmpty()) Q_EMIT scrubbed(*std::min_element(selected.begin(), selected.end()));
    }
    update();
}

void FrameStrip::longPress()
{
    if (!m_down) return;
    const int f = m_mode == "key" ? m_key0 : frameAt(m_press.x());
    const QPoint g = mapToGlobal(m_press);
    m_down = false;
    m_mode.clear();
    Q_EMIT keyMenu(f, g);
}

void FrameStrip::zoom(qreal x, qreal factor)
{
    const qreal frame = view->first + x / view->cell;
    view->cell = qBound(CELL_MIN, view->cell * factor, CELL_MAX);
    view->first = qMax(0.0, frame - x / view->cell);
    setSetting("tl_cell", QString::number(qRound(view->cell)));
    Q_EMIT viewChanged();
}

void FrameStrip::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        zoom(e->position().x(), std::pow(1.0015, e->angleDelta().y()));
    } else {
        view->first = qMax(0.0, view->first - e->angleDelta().y() / 60.0);
        Q_EMIT viewChanged();
    }
}

bool FrameStrip::event(QEvent *ev)
{
    if (ev->type() == QEvent::TouchBegin || ev->type() == QEvent::TouchUpdate || ev->type() == QEvent::TouchEnd) {
        const auto pts = static_cast<QTouchEvent *>(ev)->touchPoints();
        if (pts.size() == 2) {
            m_long.stop();
            m_down = false;
            m_mode.clear();
            bandOn = false;
            const qreal dist = std::abs(pts[0].pos().x() - pts[1].pos().x());
            const qreal mid = (pts[0].pos().x() + pts[1].pos().x()) / 2;
            if (m_pinch > 0 && dist > 10) zoom(mid, dist / m_pinch);
            m_pinch = dist > 10 ? dist : 0;
            ev->accept();
            return true;
        }
        if (ev->type() == QEvent::TouchEnd) m_pinch = 0;
    }
    return QWidget::event(ev);
}

// ====================================================================== the scrubber in the flip box
namespace {
const int STEP_PX = 16;          // spacing of the ruler marks
const int DEAD = 6;              // px around the middle that do nothing
const qreal SLOW = 2.0, FAST = 24.0;          // steps per second
}

Scrubber::Scrubber(QWidget *parent)
    : QWidget(parent)
{
    setObjectName("tmScrubber");
    setFixedHeight(int(40 * sizes().scale));
    setMinimumWidth(int(220 * sizes().scale));
    setAttribute(Qt::WA_AcceptTouchEvents, false);
    connect(&m_timer, &QTimer::timeout, this, &Scrubber::tick);
}

int Scrubber::interval() const
{
    const qreal reach = qMax(1.0, width() / 2.0 - 10 - DEAD);
    const qreal t = qBound(0.0, (std::abs(offset) - DEAD) / reach, 1.0);
    return int(1000 / (SLOW + (FAST - SLOW) * t * t));
}

void Scrubber::tick()
{
    if (m_dir) {
        Q_EMIT stepped(m_dir);
        m_timer.start(interval());
    }
}

void Scrubber::mousePressEvent(QMouseEvent *e)
{
    m_down = true;
    m_x0 = e->pos().x();
}

void Scrubber::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    const int dx = e->pos().x() - m_x0;
    offset = qBound(-width() / 2.0 + 10, qreal(dx), width() / 2.0 - 10);
    const int way = std::abs(dx) <= DEAD ? 0 : (dx > 0 ? 1 : -1);
    if (way != m_dir) {
        m_dir = way;
        m_timer.stop();
        if (way) {
            Q_EMIT stepped(way);          // the first one at once
            m_timer.start(qMax(250, interval()));
        }
    }
    update();
}

void Scrubber::release()
{
    m_down = false;
    m_dir = 0;
    m_timer.stop();
    offset = 0.0;
    update();
}

void Scrubber::mouseReleaseEvent(QMouseEvent *)
{
    release();
}

void Scrubber::hideEvent(QHideEvent *e)
{
    release();
    QWidget::hideEvent(e);
}

void Scrubber::paintEvent(QPaintEvent *)
{
    const Theme &T = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal w = width(), h = height();
    p.setPen(pen(T.dim, 1));
    const qreal shift = m_down ? std::fmod(std::fmod(offset, STEP_PX) + STEP_PX, STEP_PX) : 0;
    qreal x = 8 + shift;
    while (x < w - 6) {
        const bool bigMark = int((x - shift - 8) / STEP_PX) % 4 == 0;
        p.drawLine(QPointF(x, h / 2 - (bigMark ? 8 : 4)), QPointF(x, h / 2 + (bigMark ? 8 : 4)));
        x += STEP_PX / 2.0;
    }
    p.setPen(pen(T.edge, 1));
    p.drawLine(QPointF(6, h / 2), QPointF(w - 6, h / 2));
    const qreal kx = w / 2 + offset;
    p.setPen(pen(T.edge, 1));
    p.setBrush(T.text);
    p.drawRoundedRect(QRectF(kx - 7, h / 2 - 12, 14, 24), 4, 4);
}

// ====================================================================== flip box
FlipBox::FlipBox(Timeline *tl, QWidget *parent)
    : Panel(parent)
    , m_tl(tl)
{
    setObjectName("tmFlipBox");
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(10, 2, 10, 8);
    lay->setSpacing(4);
    grip = new TlGrip(this, this, 14);
    lay->addWidget(grip);
    scrub = new Scrubber;
    connect(scrub, &Scrubber::stepped, this, [this](int dir) { m_tl->step(dir); });
    lay->addWidget(scrub);
    auto *mid = new QHBoxLayout;
    caption = new QLabel("Scrub");
    caption->setProperty("dim", QStringLiteral("true"));
    mid->addWidget(caption);
    mid->addStretch(1);
    by = new TextButton("Drawings", "Flip by drawings (keyframes) or by every frame", nullptr,
                        qMax(26, int(28 * sizes().scale)));
    by->setObjectName("tmFlipBy");
    connect(by, &QToolButton::clicked, this, [this] {
        setSetting("flip_by", byKeys() ? "frames" : "keys");
        syncBy();
    });
    mid->addWidget(by);
    lay->addLayout(mid);
    auto *row = new QHBoxLayout;
    row->setSpacing(6);
    const int B = big();
    auto mk = [row, B, this](const QString &name, const QString &key, const QString &tip, std::function<void()> fn,
                             bool repeat) {
        auto *b = new IconButton(icon(key), tip, nullptr, QString(), false, B);
        b->setObjectName(name);
        b->setIconSize(QSize(int(B * 0.55), int(B * 0.55)));
        connect(b, &QToolButton::clicked, this, [fn] { fn(); });
        if (repeat) {               // hold = flip on and on
            b->setAutoRepeat(true);
            b->setAutoRepeatDelay(350);
            b->setAutoRepeatInterval(110);
        }
        row->addWidget(b);
        return b;
    };
    firstBtn = mk("tmFlipPrevDrawing", "tl_prevdraw", "Previous drawing (hold = keep going)",
                  [tl] { tl->step(-1, 1); }, true);
    backBtn = mk("tmFlipPrev", "tl_prevkey", "Previous frame (hold = keep going)", [tl] { tl->step(-1, 0); }, true);
    playBtn = mk("tmFlipPlay", "tl_play", "Play / pause", [tl] { tl->play(); }, false);
    playIcon = "tl_play";
    nextBtn = mk("tmFlipNext", "tl_nextkey", "Next frame (hold = keep going)", [tl] { tl->step(1, 0); }, true);
    lastBtn = mk("tmFlipNextDrawing", "tl_nextdraw", "Next drawing (hold = keep going)", [tl] { tl->step(1, 1); },
                 true);
    openBtn = new IconButton(icon("chevu"), "Open the timeline", nullptr, QString(), false, B - 12);
    openBtn->setObjectName("tmFlipOpen");
    connect(openBtn, &QToolButton::clicked, this, [tl] { tl->setState(TL_COLLAPSED); });
    row->addWidget(openBtn);
    lay->addLayout(row);
    counter = new QLabel("");
    counter->setAlignment(Qt::AlignCenter);
    counter->hide();
    lay->addWidget(counter);
    syncBy();
}

bool FlipBox::byKeys() const
{
    return setting("flip_by", "keys") != "frames";
}

void FlipBox::syncBy()
{
    const bool k = byKeys();
    by->setText(k ? "Drawings" : "Frames");
    caption->setText(QString::fromUtf8(k ? "Scrub · by drawing" : "Scrub · by frame"));
}

bool FlipBox::floating() const
{
    return posSetting("flip_pos", nullptr);
}

// ====================================================================== onion-skin options
OnionPanel::OnionPanel(Timeline *tl, QWidget *parent)
    : Panel(parent)
    , m_tl(tl)
{
    setObjectName("tmOnionPanel");
    const int BTN = sizes().btn;
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(12, 8, 12, 12);
    lay->setSpacing(6);
    auto *head = new QHBoxLayout;
    QLabel *t = new QLabel("Onion skin");
    t->setStyleSheet("font-weight: 600;");
    head->addWidget(t);
    head->addStretch(1);
    auto *x = new IconButton(icon("x"), "Close", nullptr, QString(), false, BTN - 6);
    connect(x, &QToolButton::clicked, this, &QWidget::hide);
    head->addWidget(x);
    lay->addLayout(head);
    onBtn = new TextButton("On for this layer", QString(), nullptr, BTN);
    onBtn->setObjectName("tmOnionOn");
    onBtn->setCheckable(true);
    connect(onBtn, &QToolButton::clicked, this, [tl] { tl->toggleOnion(); });
    lay->addWidget(onBtn);
    before = new ThickSlider("Before", 0, 10, 2, QString(), nullptr, 240);
    after = new ThickSlider("After", 0, 10, 2, QString(), nullptr, 240);
    opacity = new ThickSlider("Opacity", 0, 100, 100, "%", nullptr, 240);
    tint = new ThickSlider("Colour tint", 0, 100, 75, "%", nullptr, 240);
    auto changedOpts = [tl] {
        if (tl->c->onion) tl->c->onion->optionsChanged();
    };
    connect(before, &ThickSlider::released, this, [tl, changedOpts](int v) {
        Tl::setOnionOptions(tl->c->qwin, v, -1, -1, -1);
        changedOpts();
    });
    connect(after, &ThickSlider::released, this, [tl, changedOpts](int v) {
        Tl::setOnionOptions(tl->c->qwin, -1, v, -1, -1);
        changedOpts();
    });
    connect(opacity, &ThickSlider::released, this, [tl, changedOpts](int v) {
        Tl::setOnionOptions(tl->c->qwin, -1, -1, v, -1);
        changedOpts();
    });
    connect(tint, &ThickSlider::released, this, [tl, changedOpts](int v) {
        Tl::setOnionOptions(tl->c->qwin, -1, -1, -1, v);
        changedOpts();
    });
    for (ThickSlider *s : {before, after, opacity, tint}) lay->addWidget(s);
    auto *cols = new QHBoxLayout;
    backCol = new TextButton("Before colour", QString(), nullptr, BTN);
    fwdCol = new TextButton("After colour", QString(), nullptr, BTN);
    connect(backCol, &QToolButton::clicked, this, [this] { color("back"); });
    connect(fwdCol, &QToolButton::clicked, this, [this] { color("fwd"); });
    cols->addWidget(backCol);
    cols->addWidget(fwdCol);
    lay->addLayout(cols);
    hide();
}

void OnionPanel::color(const QString &which)
{
    if (!Tl::pickOnionColor(m_tl->c->qwin, which))
        m_tl->c->flash("Open Krita's Onion Skins docker once to change the colours");
    refresh();
}

void OnionPanel::refresh()
{
    const Tl::OnionOptions o = Tl::onionOptions(m_tl->c->qwin);
    before->setValue(o.valid ? o.before : 2);
    after->setValue(o.valid ? o.after : 2);
    opacity->setValue(o.valid ? o.opacity : 100);
    tint->setValue(o.valid ? o.tint : 75);
    backCol->setStyleSheet(QString("QToolButton { border-left: 10px solid %1; }").arg(Tl::onionColor("back").name()));
    fwdCol->setStyleSheet(QString("QToolButton { border-left: 10px solid %1; }").arg(Tl::onionColor("fwd").name()));
    onBtn->setChecked(m_tl->onion->isChecked());
}

void OnionPanel::openAt(QWidget *button)
{
    refresh();
    adjustSize();
    QWidget *par = parentWidget();
    const QPoint g = button->mapTo(par, QPoint(button->width() / 2, 0));
    keepInside(this, QPoint(g.x() - width() / 2, g.y() - height() - 8));
    show();
    raise();
}

// ====================================================================== the timeline
TlBar::TlBar(Timeline *tl)
    : m_tl(tl)
{
    setObjectName("tmTimelineBar");
    setCursor(Qt::SizeVerCursor);
}

void TlBar::mousePressEvent(QMouseEvent *e)
{
    m_down = true;
    m_y0 = e->globalPos().y();
    m_h0 = m_tl->strip->rowH;
}

void TlBar::mouseMoveEvent(QMouseEvent *e)
{
    if (m_down) m_tl->setRowHeight(m_h0 + (m_y0 - e->globalPos().y()));
}

void TlBar::mouseReleaseEvent(QMouseEvent *)
{
    if (m_down) {
        m_down = false;
        setSetting("tl_rowh", QString::number(m_tl->strip->rowH));
    }
}

Timeline::Timeline(Controller *ctrl, QWidget *parent)
    : QWidget(parent)
    , c(ctrl)
{
    setObjectName("tmTimeline");
    const int BTN = sizes().btn;
    const qreal S = sizes().scale;
    state = setting("timeline_state", TL_COLLAPSED);
    if (state != TL_HIDDEN && state != TL_COLLAPSED && state != TL_EXPANDED) state = TL_COLLAPSED;
    flip = new FlipBox(this, parent);
    onionPanel = new OnionPanel(this, parent);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    panel = new Panel;
    lay->addWidget(panel);
    auto *pl = new QVBoxLayout(panel);
    pl->setContentsMargins(10, 0, 10, 6);
    pl->setSpacing(2);
    grip = new TlGrip(this, panel, 12);
    pl->addWidget(grip);

    bar = new TlBar(this);
    auto *row = new QHBoxLayout(bar);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);

    auto btn = [this, row, BTN](const QString &name, const QString &ic, const QString &tip, std::function<void()> fn,
                                int size = -1) {
        auto *b = new IconButton(icon(ic), tip, nullptr, QString(), false, size < 0 ? BTN : size);
        b->setObjectName(name);
        if (fn) connect(b, &QToolButton::clicked, this, [fn] { fn(); });
        row->addWidget(b);
        return b;
    };
    auto actFn = [](const QString &a) { return std::function<void()>([a] { act(a); }); };

    addKey = btn("tmTlAdd", "tl_add", "New empty drawing (hold = more)", nullptr);
    m_addHold = new LongPress(addKey, [this] { addMenu(); });
    connect(addKey, &QToolButton::clicked, this, [this] {
        if (!m_addHold->fired()) act("add_blank_frame");
    });
    btn("tmTlDup", "tl_dup", "Copy this drawing to a new keyframe", actFn("add_duplicate_frame"));
    onion = btn("tmTlOnion", "toggle_onion_skin", "Onion skin on / off (hold = options)", nullptr);
    onion->setCheckable(true);
    m_onionHold = new LongPress(onion, [this] { onionPanel->openAt(onion); });
    connect(onion, &QToolButton::clicked, this, [this] { onionTap(); });
    row->addSpacing(4);
    clearBtn = new TextButton("Clear", "Clear the drawing (the keyframe stays)", nullptr, BTN);
    clearBtn->setObjectName("tmTlClear");
    clearBtn->setIcon(icon("tl_clear"));
    clearBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    clearBtn->setMinimumWidth(int(96 * S));
    connect(clearBtn, &QToolButton::clicked, this, [this] { clearFrame(); });
    row->addWidget(clearBtn);
    delBtn = btn("tmTlDelete", "tl_del", "Delete the keyframe (the selected ones)", [this] { deleteKeys(); });
    row->addSpacing(4);
    btn("tmTlHoldPlus", "holdplus", "Hold one frame longer", actFn("insert_hold_frame"));
    btn("tmTlHoldMinus", "holdminus", "Remove one hold frame", actFn("remove_hold_frame"));
    autoBtn = btn("tmTlAuto", "auto", "Auto keyframe", actFn("auto_key"));
    autoBtn->setCheckable(true);
    fps = new TextButton("24", "Frames per second", nullptr, BTN);
    fps->setObjectName("tmTlFps");
    fps->setIcon(icon("fps"));
    fps->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    fps->setPopupMode(QToolButton::InstantPopup);
    QMenu *fpsMenu = touchMenu(new QMenu(fps));
    fpsSlider = new ThickSlider("FPS", 1, 60, 24, QString(), nullptr, 300);
    connect(fpsSlider, &ThickSlider::released, this, [this](int v) {
        if (c->image()) setFps(c->image(), v);
    });
    auto *wa = new QWidgetAction(fpsMenu);
    wa->setDefaultWidget(fpsSlider);
    fpsMenu->addAction(wa);
    connect(fpsMenu, &QMenu::aboutToShow, this, &Timeline::syncFpsSlider);
    fps->setMenu(fpsMenu);
    row->addWidget(fps);
    row->addStretch(1);
    counter = new TextButton("0 / 24", "Tap to type the length of the animation", nullptr, BTN);
    counter->setObjectName("tmTlCounter");
    counter->setMinimumWidth(int(84 * S));
    connect(counter, &QToolButton::clicked, this, &Timeline::typeLength);
    row->addWidget(counter);
    row->addStretch(1);
    floatBtn = btn("tmTlFloat", "tl_float", "Float the timeline / put it back at the bottom", [this] { toggleFloat(); });
    floatBtn->setCheckable(true);
    floatBtn->setChecked(floating());
    btn("tmTlClose", "chevd", "Close the timeline (the flip buttons stay)", [this] { setState(TL_HIDDEN); }, 36);
    pl->addWidget(bar);

    strip = new FrameStrip(&view);
    connect(strip, &FrameStrip::scrubbed, this, &Timeline::go);
    connect(strip, &FrameStrip::keyMenu, this, &Timeline::keyMenu);
    connect(strip, &FrameStrip::viewChanged, this, &Timeline::viewChanged);
    connect(strip, &FrameStrip::keysMoved, this, &Timeline::moveKeys);
    connect(strip, &FrameStrip::keysDeleted, this, [this](const QList<int> &f) { deleteKeys(f); });
    connect(strip, &FrameStrip::keyCleared, this, [this](int f) { clearFrame(f); });
    connect(strip, &FrameStrip::lengthChanged, this, &Timeline::setLength);
    pl->addWidget(strip);
    scroll = new QScrollBar(Qt::Horizontal);
    scroll->setFixedHeight(10);
    connect(scroll, &QScrollBar::valueChanged, this, &Timeline::scrolled);
    pl->addWidget(scroll);

    connect(grip, &DragArea::moved, this, &Timeline::gripMoved);
    connect(grip, &TlGrip::doubleTapped, this, [this] { setFloat(false); });
    connect(flip->grip, &DragArea::moved, this, &Timeline::flipMoved);
    connect(flip->grip, &TlGrip::doubleTapped, this, &Timeline::dockFlip);

    connect(&m_follow, &QTimer::timeout, this, &Timeline::followFrame);
    m_follow.start(33);
    applyState();
}

// ------------------------------------------------------------ layout helpers (used by the controller's relayout)
bool Timeline::floating() const
{
    return settingBool("tl_float", false);
}

void Timeline::setFloat(bool on)
{
    setSettingBool("tl_float", on);
    if (on && !posSetting("tl_pos", nullptr)) setSetting("tl_pos", QString("%1,%2").arg(x()).arg(qMax(0, y() - 60)));
    floatBtn->setChecked(on);
    c->relayout();
}

void Timeline::toggleFloat()
{
    setFloat(!floating());
}

void Timeline::flipMoved()
{
    FlipBox *fb = flip;
    if (isVisible() && floating()) {          // dragging the play box drags the timeline with it
        setSetting("tl_pos", QString("%1,%2").arg(fb->x() + fb->width() + 6).arg(qMax(0, fb->y() + fb->height() - height())));
    } else {
        setSetting("flip_pos", QString("%1,%2").arg(fb->x()).arg(fb->y()));
    }
    c->relayout();
}

void Timeline::gripMoved()
{
    setSetting("tl_pos", QString("%1,%2").arg(x()).arg(y()));
    if (!floating()) {
        setSettingBool("tl_float", true);
        floatBtn->setChecked(true);
    }
    c->relayout();
}

void Timeline::dockFlip()
{
    setSetting("flip_pos", "");
    c->relayout();
}

bool Timeline::savedPos(QPoint *out) const
{
    return posSetting("tl_pos", out);
}

void Timeline::setRowHeight(int h)
{
    strip->setRowHeight(h);
    c->relayout();
}

void Timeline::viewChanged()
{
    sync();
    strip->update();
}

void Timeline::scrolled(int v)
{
    if (std::abs(view.first - v) >= 1) {
        view.first = v;
        sync();
        strip->update();
    }
}

void Timeline::setState(const QString &s)
{
    state = s == TL_EXPANDED ? TL_COLLAPSED : s;        // one row only now (the selected layer)
    setSetting("timeline_state", state);
    applyState();
    Q_EMIT stateChanged(state);
}

void Timeline::applyState()
{
    flip->openBtn->setVisible(state == TL_HIDDEN);
    flip->counter->setVisible(state == TL_HIDDEN);
    if (state == TL_HIDDEN) onionPanel->hide();
    flip->adjustSize();
}

int Timeline::preferredHeight() const
{
    if (state == TL_HIDDEN) return 0;
    return 12 + sizes().btn + 2 + strip->height() + 2 + 10 + 8;
}

// ------------------------------------------------------------ flipping
void Timeline::step(int direction, int byDrawing)
{
    KisImageSP image = c->image();
    if (!image) return;
    KisNodeSP node = c->activeNode();
    const bool byKey = byDrawing < 0 ? flip->byKeys() : byDrawing > 0;
    const int cur = curTime(image);
    if (byKey && node && node->isAnimated()) {
        const QList<int> ks = keyTimes(node);
        if (direction < 0) {
            for (int i = ks.size() - 1; i >= 0; --i)
                if (ks[i] < cur) {
                    go(ks[i]);
                    return;
                }
        } else {
            const int end = qMax(clipEnd(image), cur) + 1;
            for (int k : ks)
                if (k > cur && k <= end) {
                    go(k);
                    return;
                }
        }
        return;
    }
    go(qMax(0, cur + direction));
}

void Timeline::play()
{
    act("toggle_playback");
}

void Timeline::go(int frame)
{
    KisImageSP image = c->image();
    if (image && curTime(image) != frame) {
        m_lastCurSet = false;
        m_expect = frame;
        setCurTime(image, frame);
        showFrame();
    }
}

// ------------------------------------------------------------ keyframe actions
void Timeline::addMenu()
{
    QMenu *m = touchMenu(new QMenu(this));
    m->setAttribute(Qt::WA_DeleteOnClose);
    m->addAction(icon("tl_add"), "Empty drawing", this, [] { act("add_blank_frame"); });
    m->addAction(icon("tl_dup"), "Copy of this drawing", this, [] { act("add_duplicate_frame"); });
    m->exec(addKey->mapToGlobal(QPoint(0, -10)));
}

void Timeline::keyMenu(int frame, const QPoint &gpos)
{
    KisImageSP image = c->image();
    if (!image) return;
    setCurTime(image, frame);
    QMenu *m = touchMenu(new QMenu(this));
    m->setAttribute(Qt::WA_DeleteOnClose);
    m->addAction(icon("tl_add"), "Empty drawing here", this, [] { act("add_blank_frame"); });
    m->addAction(icon("tl_dup"), "Copy of the drawing", this, [] { act("add_duplicate_frame"); });
    m->addAction(icon("holdplus"), "Hold one frame longer", this, [] { act("insert_hold_frame"); });
    m->addAction(icon("holdminus"), "Remove one hold frame", this, [] { act("remove_hold_frame"); });
    m->addAction(icon("tl_clear"), "Clear the drawing", this, [this, frame] { clearFrame(frame); });
    m->addAction(icon("tl_del"), "Delete the keyframe", this, [this, frame] { deleteKeys({frame}); });
    m->addSeparator();
    m->addAction("Select all keyframes", this, &Timeline::selectAll);
    if (!strip->selected.isEmpty()) m->addAction("Select none", this, &Timeline::selectNone);
    m->exec(gpos);
}

void Timeline::selectAll()
{
    KisNodeSP node = c->activeNode();
    if (node && node->isAnimated()) {
        const QList<int> ks = keyTimes(node);
        strip->selected = QSet<int>(ks.begin(), ks.end());
        strip->update();
    }
}

void Timeline::selectNone()
{
    strip->selected.clear();
    strip->update();
}

void Timeline::forget()
{
    if (c->onion) c->onion->changed();
}

void Timeline::deleteKeys(QList<int> frames)
{
    KisImageSP image = c->image();
    if (!image) return;
    KisNodeSP node = c->activeNode();
    if (frames.isEmpty()) {
        frames = strip->selected.values();
        std::sort(frames.begin(), frames.end());
        if (frames.isEmpty()) frames << curTime(image);
    }
    if (!node) return;
    QList<int> have;
    for (int f : frames)
        if (hasKey(node, f)) have << f;
    if (have.isEmpty()) {
        c->flash("No keyframe here");
        return;
    }
    const int n = have.size();
    Tl::removeKeys(image, node, have);           // one undo step
    strip->selected.clear();
    forget();
    c->flash(QString("Deleted %1 keyframe%2").arg(n).arg(n == 1 ? "" : "s"), "Undo", [] { act("edit_undo"); });
    sync();
}

void Timeline::clearFrame(int frame)
{
    KisImageSP image = c->image();
    if (!image) return;
    if (frame >= 0 && frame != curTime(image)) setCurTime(image, frame);
    KisNodeSP node = c->activeNode();
    if (!node || c->blocked(node)) return;
    act("clear");
    c->flash("Drawing cleared", "Undo", [] { act("edit_undo"); });
}

void Timeline::moveKeys(const QList<int> &frames, int delta)
{
    KisImageSP image = c->image();
    if (!image) return;
    const bool ok = Tl::moveKeys(image, c->activeNode(), frames, delta);
    forget();
    if (!ok) c->flash("Could not move the keyframe");
    sync();
}

void Timeline::setLength(int end)
{
    KisImageSP image = c->image();
    if (image && end != clipEnd(image)) {
        setClipEnd(image, qMax(clipStart(image) + 1, end));
        sync();
    }
}

void Timeline::typeLength()
{
    KisImageSP image = c->image();
    if (!image) return;
    QPointer<Timeline> self(this);
    c->numberPad("Last frame of the animation", clipEnd(image), 1, 100000, [self](qreal v) {
        if (self) self->setLength(int(v));
    });
}

// ------------------------------------------------------------ onion skin
bool Timeline::onionOn() const
{
    return onion->isChecked();
}

void Timeline::toggleOnion()
{
    KisImageSP image = c->image();
    KisNodeSP node = c->activeNode();
    if (!image || !node) return;
    int st = Tl::toggleOnion(image, node);
    if (st < 0) {
        c->flash("Onion skin: this layer cannot show one");
        st = 0;
    }
    if (st) {
        // Krita can have every "previous / next frame" switched off: then the layer switch shows nothing
        const Tl::OnionOptions o = Tl::onionOptions(c->qwin);
        if (o.valid && (!(o.before || o.after) || !o.opacity)) Tl::setOnionOptions(c->qwin, 2, 1, 100, -1);
    }
    onion->setChecked(st);
    onionPanel->onBtn->setChecked(st);
    if (c->onion) c->onion->setOn(st);
    c->flash(st ? "Onion skin on" : "Onion skin off");
}

void Timeline::onionTap()
{
    if (m_onionHold->fired()) {
        onion->setChecked(!onion->isChecked());     // the hold opened the options instead
        return;
    }
    toggleOnion();
}

void Timeline::syncOnion(KisNodeSP node)
{
    const QString key = node ? nid(node) : QString();
    if (!m_onionNodeSet || key != m_onionNode) {
        m_onionNodeSet = true;
        m_onionNode = key;
        const bool st = node && Tl::onionState(node) == 1;
        onion->setChecked(st);
        if (c->onion) c->onion->setOn(st);
    }
}

void Timeline::syncFpsSlider()
{
    if (c->image()) fpsSlider->setValue(Tm::fps(c->image()));
}

// ------------------------------------------------------------ sync
QSet<int> Timeline::keysIn(KisNodeSP node) const
{
    QSet<int> out;
    if (!node || !node->isAnimated()) return out;
    const auto vr = strip->visibleRange();
    for (int k : keyTimes(node))
        if (k >= qMax(0, vr.first - 1) && k <= vr.second) out.insert(k);
    return out;
}

void Timeline::followFrame()
{
    if (!c->active) return;
    if (isVisible() || flip->isVisible() || playing) showFrame();
}

void Timeline::keepInSight(int cur)
{
    if (!m_lastCurSet || cur != m_lastCur) {
        m_lastCurSet = true;
        m_lastCur = cur;
        const int shownN = qMax(4, int(strip->width() / view.cell));
        if (!(view.first <= cur && cur < view.first + shownN - 1)) view.first = qMax(0, cur - shownN / 3);
    }
}

int Timeline::shown() const
{
    return Tl::shownFrame(c->canvas(), c->image());
}

void Timeline::showFrame()
{
    // move the cursor and the counters to the frame on screen; also notices playback: the frame moving by
    // itself (no finger or pen down, not one of our own steps) twice within 0.4 s
    KisImageSP image = c->image();
    if (!image) return;
    const int cur = shown();
    const double now = nowS();
    if (m_prevCurSet && cur != m_prevCur) {
        if (cur == m_expect || QApplication::mouseButtons() != Qt::NoButton) {
            m_autoMoves.clear();
        } else {
            QList<double> keep;
            for (double t : m_autoMoves)
                if (now - t < 0.4) keep << t;
            keep << now;
            m_autoMoves = keep;
            if (m_autoMoves.size() >= 2) m_playT = now;
        }
    }
    m_expect = -1;
    m_prevCur = cur;
    m_prevCurSet = true;
    const bool isPlaying = now - m_playT < 0.45;
    if (isPlaying != playing) {
        playing = isPlaying;
        if (c->onion) c->onion->setPlaying(playing);
    }
    const QString want = playing ? "tl_pause" : "tl_play";
    if (flip->playIcon != want) {
        flip->playIcon = want;
        flip->playBtn->setIcon(icon(want));
    }
    if (cur == strip->cur) return;
    const int end = qMax(strip->end, cur);
    keepInSight(cur);
    const QString text = QString("%1 / %2").arg(cur).arg(end);
    counter->setText(text);
    flip->counter->setText(text);
    strip->cur = cur;
    strip->update();
    if (!playing && c->onion) c->onion->follow();     // flipping by hand: the ghosts follow at once
}

void Timeline::sync()
{
    KisImageSP image = c->image();
    if (!image) return;
    const int start = clipStart(image);
    int end = qMax(clipEnd(image), start + 1);
    const int cur = shown();
    KisNodeSP act = c->activeNode();
    // a key made after the end of the animation makes the animation longer
    if (!playing && cur > end && act && act->isAnimated() && hasKey(act, cur)) {
        setClipEnd(image, cur);
        end = cur;
    }
    keepInSight(cur);
    const QString text = QString("%1 / %2").arg(cur).arg(end);
    counter->setText(text);
    flip->counter->setText(text);
    fps->setText(QString::number(Tm::fps(image)));
    const bool a = checked("auto_key");
    if (autoBtn->isChecked() != a) autoBtn->setChecked(a);
    const int shownN = qMax(4, int(strip->width() / view.cell));
    const int top = qMax(qMax(end, cur), int(view.first) + shownN) + 24 - shownN;
    scroll->blockSignals(true);
    scroll->setRange(0, qMax(0, top));
    scroll->setPageStep(shownN);
    scroll->setValue(int(view.first));
    scroll->blockSignals(false);
    if (state == TL_HIDDEN) return;
    if (!strip->node || !act || strip->node != act) {
        strip->node = act;
        strip->selected.clear();
    }
    strip->setState(start, end, cur, keysIn(act));
    strip->setLabel(act ? act->colorLabelIndex() : 0);
    syncOnion(act);
}

}
