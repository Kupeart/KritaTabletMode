/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmLasso.h"
#include "TmController.h"
#include "TmKapi.h"
#include "TmSettings.h"
#include "TmTheme.h"

#include <QApplication>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTabletEvent>
#include <QWindow>

#include <cmath>

namespace Tm {

namespace {
const QString TOOL = QStringLiteral("KisToolSelectOutline");
const qreal DRAG_PX = 14;       // further than this is a drag, not a tap
const qreal CLOSE_PX = 26;      // a tap this near the first point closes the shape
const qreal STEP_PX = 5.0;      // how densely the path is handed to Krita
}

LassoOutline::LassoOutline(Lasso *lasso, QWidget *parent)
    : QWidget(parent)
    , m_lasso(lasso)
{
    setObjectName("tmLassoOutline");
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    hide();
}

void LassoOutline::paintEvent(QPaintEvent *)
{
    QList<QPointF> pts = m_lasso->widgetPoints(m_lasso->points + m_lasso->stroke);
    if (pts.isEmpty() || !m_lasso->canvas) return;
    const QPoint off = mapFromGlobal(m_lasso->canvas->mapToGlobal(QPoint(0, 0)));
    for (QPointF &p : pts) p += QPointF(off);
    QPainterPath path(pts.first());
    for (int i = 1; i < pts.size(); ++i) path.lineTo(pts[i]);
    QPainter qp(this);
    qp.setRenderHint(QPainter::Antialiasing);
    qp.setBrush(Qt::NoBrush);
    qp.setPen(pen(QColor(0, 0, 0, 200), 3));
    qp.drawPath(path);
    qp.setPen(pen(QColor(255, 255, 255), 1.5, Qt::DashLine));
    qp.drawPath(path);
    if (!m_lasso->points.isEmpty()) {           // where to tap to close
        qp.setPen(pen(QColor(0, 0, 0, 200), 3));
        qp.drawEllipse(pts.first(), 9, 9);
        qp.setPen(pen(QColor(255, 255, 255), 1.5));
        qp.drawEllipse(pts.first(), 9, 9);
    }
}

Lasso::Lasso(Controller *ctrl)
    : QObject(ctrl)
    , c(ctrl)
{
    m_follow.setInterval(60);
    connect(&m_follow, &QTimer::timeout, this, &Lasso::followTick);
}

Lasso::~Lasso()
{
    if (m_overlay) m_overlay->deleteLater();
}

QList<QPointF> Lasso::imagePoints(const QList<QPointF> &pts) const
{
    QList<QPointF> out;
    KisView *v = c->view();
    if (!v) return out;
    for (const QPointF &p : pts) out << widgetToImage(v, p);
    return out;
}

QList<QPointF> Lasso::widgetPoints(const QList<QPointF> &pts) const
{
    QList<QPointF> out;
    KisView *v = c->view();
    if (!v) return out;
    for (const QPointF &p : pts) out << imageToWidget(v, p);
    return out;
}

bool Lasso::handle(QObject *obj, QEvent *ev)
{
    if (replaying || !settingBool("lasso_taps", true)) return false;
    const QEvent::Type t = ev->type();
    Qt::MouseButton button = Qt::NoButton;
    Qt::KeyboardModifiers mods = Qt::NoModifier;
    QPointF pos;
    if (t == QEvent::TabletPress || t == QEvent::TabletMove || t == QEvent::TabletRelease) {
        QTabletEvent *te = static_cast<QTabletEvent *>(ev);
        button = te->button();
        mods = te->modifiers();
        pos = te->posF();
    } else if (t == QEvent::MouseButtonPress || t == QEvent::MouseMove || t == QEvent::MouseButtonRelease
               || t == QEvent::MouseButtonDblClick) {
        QMouseEvent *me = static_cast<QMouseEvent *>(ev);
        if (me->source() != Qt::MouseEventNotSynthesized) return false;    // fingers keep panning and zooming
        button = me->button();
        mods = me->modifiers();
        pos = me->localPos();
    } else {
        return false;
    }
    const bool press = t == QEvent::TabletPress || t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick;
    QWidget *cv = qobject_cast<QWidget *>(obj);
    if (press) {
        if (button != Qt::LeftButton || mods != Qt::NoModifier || c->currentTool() != TOOL || !c->active || !cv) {
            return false;
        }
        if (canvas != cv) cancel();
        canvas = cv;
        m_down = pos;
        m_hasDown = true;
        m_far = false;
        stroke = imagePoints({m_down});
        c->canvasPressed();
    } else if (!m_hasDown) {
        return false;
    } else if (t == QEvent::TabletMove || t == QEvent::MouseMove) {
        const QPointF d = pos - m_down;
        if (std::hypot(d.x(), d.y()) > DRAG_PX) m_far = true;
        stroke += imagePoints({pos});
        showOutline();
    } else {
        release(pos);
    }
    ev->accept();
    return true;
}

void Lasso::release(const QPointF &pos)
{
    const QPointF down = m_down;
    m_hasDown = false;
    const QList<QPointF> st = stroke;
    stroke.clear();
    if (m_far) {
        const bool first = points.isEmpty();
        points += st;
        points += imagePoints({pos});
        if (first) {            // one plain drag behaves like the normal lasso
            close();
            return;
        }
    } else {
        if (points.size() >= 3) {
            const QList<QPointF> w = widgetPoints(points.mid(0, 1));
            if (!w.isEmpty() && std::hypot(pos.x() - w.first().x(), pos.y() - w.first().y()) <= CLOSE_PX) {
                close();
                return;
            }
        }
        points += imagePoints({down});
    }
    showOutline();
    c->lassoChanged();
}

void Lasso::cancel()
{
    const bool had = !points.isEmpty();
    points.clear();
    stroke.clear();
    m_hasDown = false;
    hideOutline();
    if (had) c->lassoChanged();
}

void Lasso::close()
{
    const QList<QPointF> pts = points;
    points.clear();
    stroke.clear();
    hideOutline();
    QPointer<QWidget> cv = canvas;
    if (!cv || pts.size() < 3) {
        c->lassoChanged();
        return;
    }
    QTimer::singleShot(0, this, [this, cv, pts] { replay(cv, pts); });
}

void Lasso::replay(QPointer<QWidget> cv, const QList<QPointF> &pts)
{
    if (!cv) return;
    const QList<QPointF> path0 = widgetPoints(pts);
    if (path0.size() < 3) return;
    QList<QPointF> dense{path0.first()};
    for (int k = 1; k < path0.size(); ++k) {
        const QPointF a = dense.last(), p = path0[k];
        const qreal d = std::hypot(p.x() - a.x(), p.y() - a.y());
        const int n = int(d / STEP_PX);
        for (int i = 1; i <= n; ++i) {
            dense << QPointF(a.x() + (p.x() - a.x()) * i / (n + 1), a.y() + (p.y() - a.y()) * i / (n + 1));
        }
        dense << p;
    }
    // Krita ignores events a plugin sends straight to the canvas. Sent through the window, Qt hands them on
    // as if they came from the system, and Krita takes them. They go to whatever is under the press, so the
    // closed shape is started at a point where nothing covers the canvas.
    QWidget *top = cv->window();
    QWindow *window = top->windowHandle();
    const QPoint origin = cv->mapTo(top, QPoint(0, 0));
    QList<QPointF> ring = dense;
    if (std::hypot(dense.last().x() - dense.first().x(), dense.last().y() - dense.first().y()) >= 1) ring << dense.first();
    int start = -1;
    for (int i = 0; i < ring.size(); ++i) {
        if (cv->rect().contains(ring[i].toPoint()) && top->childAt(origin + ring[i].toPoint()) == cv) {
            start = i;
            break;
        }
    }
    if (!window || start < 0) {
        c->flash("Bring the shape into view and try again");
        points = pts;
        showOutline();
        c->lassoChanged();
        return;
    }
    QList<QPointF> path = ring.mid(start) + ring.mid(1, start);
    const QPointF gOrigin = QPointF(cv->mapToGlobal(QPoint(0, 0)));
    auto send = [&](QEvent::Type kind, const QPointF &p, Qt::MouseButton b, Qt::MouseButtons bs) {
        const QPointF at = QPointF(origin) + p;
        QMouseEvent me(kind, at, at, gOrigin + p, b, bs, Qt::NoModifier);
        QApplication::sendEvent(window, &me);
    };
    // with the pen near the screen Krita throws mouse events away, so tell it the pen has left
    QTabletEvent leave(QEvent::TabletLeaveProximity, QPointF(), QPointF(), QTabletEvent::Stylus, QTabletEvent::Pen,
                       0.0, 0, 0, 0.0, 0.0, 0, Qt::NoModifier, 0, Qt::NoButton, Qt::NoButton);
    QApplication::sendEvent(qApp, &leave);
    // after a tap on one of the buttons Krita thinks the pointer is away from the canvas
    const QPointF inside = path.first();
    QEnterEvent enter(inside, QPointF(origin) + inside, gOrigin + inside);
    QApplication::sendEvent(cv, &enter);
    replaying = true;
    send(QEvent::MouseButtonPress, path.first(), Qt::LeftButton, Qt::LeftButton);
    for (int i = 1; i < path.size(); ++i) send(QEvent::MouseMove, path[i], Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, path.last(), Qt::LeftButton, Qt::NoButton);
    replaying = false;
    c->canvasReleased();
    c->lassoChanged();
}

void Lasso::showOutline()
{
    QWidget *host = c->host;
    if (!host) return;
    if (!m_overlay) m_overlay = new LassoOutline(this, host);
    m_overlay->setGeometry(host->rect());
    m_overlay->show();
    m_overlay->raise();
    m_overlay->update();
    c->raisePanels();
    if (!m_follow.isActive()) m_follow.start();
}

void Lasso::hideOutline()
{
    m_follow.stop();
    if (m_overlay) m_overlay->hide();
}

void Lasso::followTick()
{
    if (!c->active || c->currentTool() != TOOL) {
        cancel();
    } else if (m_overlay) {
        m_overlay->update();
    }
}

void Lasso::drop()
{
    points.clear();
    stroke.clear();
    m_hasDown = false;
    m_follow.stop();
    if (m_overlay) {
        m_overlay->hide();
        m_overlay->deleteLater();
        m_overlay = nullptr;
    }
}

}
