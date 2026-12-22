/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <cmath>

#include "TmTrTouch.h"
#include "TmController.h"
#include "TmDock.h"
#include "TmKapi.h"
#include "TmSettings.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QMainWindow>
#include <QSpinBox>
#include <QtMath>

namespace Tm {

static const qreal SNAP_STEP = 15.0;
static const int HANDOVER_MS = 150;      // a second finger this soon after the first = canvas navigation

QHash<QString, QPointer<QWidget>> transformBoxes(QMainWindow *qwin)
{
    QHash<QString, QPointer<QWidget>> out;
    if (!qwin) return out;
    QDockWidget *dock = qwin->findChild<QDockWidget *>("sharedtooldocker");
    if (!dock) return out;
    for (const char *name : {"translateXBox", "translateYBox", "scaleXBox", "scaleYBox", "aZBox"}) {
        QWidget *w = dock->findChild<QAbstractSpinBox *>(name);
        if (!w) {
            // the angle is a dial with a number box inside
            if (QWidget *outer = dock->findChild<QWidget *>(name)) {
                if (outer->metaObject()->indexOfProperty("angle") >= 0) {
                    w = outer;
                } else {
                    w = outer->findChild<QDoubleSpinBox *>();
                }
            }
        }
        if (w) out[name] = w;
    }
    return out;
}

qreal boxValue(QWidget *w)
{
    if (!w) return 0;
    if (w->metaObject()->indexOfProperty("angle") >= 0) return w->property("angle").toDouble();
    if (QDoubleSpinBox *d = qobject_cast<QDoubleSpinBox *>(w)) return d->value();
    if (QSpinBox *s = qobject_cast<QSpinBox *>(w)) return s->value();
    return w->property("value").toDouble();
}

void setBoxValue(QWidget *w, qreal v)
{
    if (!w) return;
    if (w->metaObject()->indexOfProperty("angle") >= 0) {
        w->setProperty("angle", v);
    } else if (QSpinBox *s = qobject_cast<QSpinBox *>(w)) {
        s->setValue(qRound(v));
    } else if (QDoubleSpinBox *d = qobject_cast<QDoubleSpinBox *>(w)) {
        d->setValue(v);
    } else {
        w->setProperty("value", v);
    }
}

qreal snapAngle(qreal a)
{
    return qRound(a / SNAP_STEP) * SNAP_STEP;
}

static qreal pmod(qreal a, qreal m)
{
    const qreal r = std::fmod(a, m);
    return r < 0 ? r + m : r;
}

void snapRotationNow(QMainWindow *qwin)
{
    QWidget *b = transformBoxes(qwin).value("aZBox");
    if (!b) return;
    const qreal a = boxValue(b);
    const qreal s = pmod(snapAngle(a), 360);
    if (qAbs(pmod(a - s + 180, 360) - 180) > 0.01) setBoxValue(b, s);
}

TransformTouch::TransformTouch(Controller *ctrl)
    : c(ctrl)
{
}

bool TransformTouch::wanted() const
{
    return c->row && c->row->kind == "transform" && c->row->transformMode() == "freeTransformButton";
}

QString TransformTouch::mode() const
{
    return setting("tr_touch", "procreate");
}

bool TransformTouch::img(const QPointF &pos, QPointF *out) const
{
    KisView *v = c->view();
    if (!v) return false;
    *out = widgetToImage(v, pos);
    return true;
}

void TransformTouch::snapshot(const QList<QTouchEvent::TouchPoint> &pts)
{
    m_start.clear();
    for (const auto &tp : pts) {
        QPointF p;
        if (img(tp.pos(), &p)) m_start[tp.id()] = p;
    }
    m_vals.clear();
    for (auto it = m_boxes.constBegin(); it != m_boxes.constEnd(); ++it) {
        if (it.value()) m_vals[it.key()] = boxValue(it.value());
    }
    m_two0 = pts.size() >= 2 ? pair(pts) : Pair();
}

TransformTouch::Pair TransformTouch::pair(const QList<QTouchEvent::TouchPoint> &pts) const
{
    Pair out;
    QPointF a, b;
    if (!img(pts[0].pos(), &a) || !img(pts[1].pos(), &b)) return out;
    out.mid = (a + b) / 2;
    const QPointF d = b - a;
    out.gap = std::hypot(d.x(), d.y());
    out.angle = qRadiansToDegrees(qAtan2(d.y(), d.x()));
    out.ok = true;
    return out;
}

bool TransformTouch::handle(QObject *obj, QEvent *ev)
{
    if (replaying) return false;
    const QEvent::Type t = ev->type();
    QTouchEvent *te = static_cast<QTouchEvent *>(ev);
    if (t == QEvent::TouchBegin) {
        on = passing = false;
        if (!wanted()) return false;
        m_boxes = transformBoxes(c->qwin);
        if (!m_boxes.contains("translateXBox")) return false;
        const QList<QTouchEvent::TouchPoint> pts = te->touchPoints();
        if (pts.size() >= 2 && mode() != "procreate") {
            passing = true;
            return false;
        }
        on = true;
        m_t.start();
        m_hasBegin = true;
        m_beginDevice = te->device();
        m_beginMods = te->modifiers();
        m_beginStates = te->touchPointStates();
        m_beginPts = pts;
        snapshot(pts);
        return true;
    }
    if (!on) return false;
    if (t == QEvent::TouchCancel) {
        on = false;
        return true;
    }
    if (t == QEvent::TouchEnd) {
        on = false;
        m_hasBegin = false;
        return true;
    }
    // TouchUpdate
    QList<QTouchEvent::TouchPoint> pts;
    for (const auto &tp : te->touchPoints()) {
        if (tp.state() != Qt::TouchPointReleased) pts << tp;
    }
    if (pts.size() >= 2 && mode() != "procreate") {
        if (m_t.elapsed() < HANDOVER_MS && handOver(obj)) {
            on = false;
            passing = true;
            return false;
        }
        pts = pts.mid(0, 1);          // pen / finger: a finger only moves
    }
    if (pts.size() >= 2 && (!m_two0.ok || m_start.size() < 2)) {
        snapshot(pts);                // a finger was added or lifted: start again from here
    } else if (pts.size() == 1 && (m_two0.ok || !m_start.contains(pts[0].id()))) {
        snapshot(pts);
    }
    apply(pts);
    return true;
}

bool TransformTouch::handOver(QObject *obj)
{
    // The second finger came quickly: give the whole touch to Krita (pinch / turn the canvas).
    if (!m_hasBegin) return false;
    QTouchEvent ev(QEvent::TouchBegin, m_beginDevice, m_beginMods, m_beginStates, m_beginPts);
    replaying = true;
    QApplication::sendEvent(obj, &ev);
    replaying = false;
    return true;
}

void TransformTouch::apply(const QList<QTouchEvent::TouchPoint> &pts)
{
    auto box = [this](const char *k) -> QWidget * { return m_boxes.value(k).data(); };
    if (!box("translateXBox") || !box("translateYBox") || pts.isEmpty()) {
        on = !pts.isEmpty() && on;
        return;
    }
    if (pts.size() == 1) {
        QPointF p;
        if (!img(pts[0].pos(), &p) || !m_start.contains(pts[0].id())) return;
        const QPointF s = m_start[pts[0].id()];
        setBoxValue(box("translateXBox"), m_vals.value("translateXBox") + (p.x() - s.x()));
        setBoxValue(box("translateYBox"), m_vals.value("translateYBox") + (p.y() - s.y()));
        return;
    }
    const Pair now = pair(pts);
    if (!now.ok || !m_two0.ok) return;
    setBoxValue(box("translateXBox"), m_vals.value("translateXBox") + (now.mid.x() - m_two0.mid.x()));
    setBoxValue(box("translateYBox"), m_vals.value("translateYBox") + (now.mid.y() - m_two0.mid.y()));
    if (m_two0.gap > 4) {
        const qreal f = now.gap / m_two0.gap;
        for (const char *k : {"scaleXBox", "scaleYBox"}) {
            if (box(k)) setBoxValue(box(k), m_vals.value(k) * f);
        }
    }
    if (box("aZBox")) {
        qreal a = m_vals.value("aZBox") + (now.angle - m_two0.angle);
        if (settingBool("tr_snap", false)) a = snapAngle(a);
        setBoxValue(box("aZBox"), pmod(a, 360));
    }
}

}
