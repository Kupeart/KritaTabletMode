/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmAfterStroke.h"
#include "TmController.h"
#include "TmGestures.h"
#include "TmKapi.h"
#include "TmNodes.h"
#include "TmSettings.h"
#include "TmSidebar.h"
#include "TmSmoothing.h"

#include <QApplication>
#include <QCursor>
#include <QEnterEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTabletEvent>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <cmath>

#include <KisViewManager.h>
#include <kis_image.h>
#include <kis_image_animation_interface.h>
#include <kis_node.h>
#include <kis_selection.h>

namespace Tm {

namespace {
const QString BRUSH_TOOL = QStringLiteral("KritaShape/KisToolBrush");
const int MIN_POINTS = 4;
const int MAX_WAIT_TICKS = 40;
}

void afterStrokeSettings(int *amount, int *corner)
{
    *amount = qBound(0, settingInt("smooth_amount", 8), 20);
    *corner = qBound(0, settingInt("smooth_sharp", 125), 150);
}

bool afterStrokeEnabled()
{
    return settingBool("smooth_after", false);
}

AfterStroke::AfterStroke(Controller *ctrl)
    : QObject(ctrl)
    , c(ctrl)
{
}

// ------------------------------------------------------------------ eligible strokes

bool AfterStroke::eligible() const
{
    if (!afterStrokeEnabled() || !c->view() || !c->image()) return false;
    if (c->currentTool() != BRUSH_TOOL || checked("erase_action")) return false;
    for (const char *a : {"hmirror_action", "vmirror_action", "wrap_around_mode"}) {
        if (checked(a)) return false;
    }
    if (!m_keys.isEmpty() || (c->mods && c->mods->mods() != Qt::NoModifier)) {
        return false;           // a held key: Krita pans, samples or resizes instead of drawing
    }
    KisNodeSP node = c->activeNode();
    return node && nodeType(node) == "paintlayer" && blockedReason(node).isEmpty();
}

QVector<qreal> AfterStroke::viewAt() const
{
    // the canvas position, zoom and turn: if they change during a "stroke", it was not a stroke
    KisView *v = c->view();
    if (!v) return {};
    QVector<qreal> out;
    for (const QPointF &p : {QPointF(0, 0), QPointF(100, 0), QPointF(0, 100)}) {
        const QPointF w = imageToWidget(v, p);
        out << std::round(w.x() * 100) / 100 << std::round(w.y() * 100) / 100;
    }
    return out;
}

qreal AfterStroke::imagePerScreen() const
{
    KisView *v = c->view();
    if (!v) return 1.0;
    const QPointF a = widgetToImage(v, QPointF(0, 0)), b = widgetToImage(v, QPointF(100, 0));
    return qMax(0.01, std::hypot(b.x() - a.x(), b.y() - a.y()) / 100.0);
}

// ------------------------------------------------------------------ events (never swallowed)

void AfterStroke::handle(QObject *obj, QEvent *ev)
{
    const QEvent::Type t = ev->type();
    if (t == QEvent::KeyPress) {        // keys are followed even while a stroke is replayed
        QKeyEvent *ke = static_cast<QKeyEvent *>(ev);
        if (!ke->isAutoRepeat()) m_keys.insert(ke->key());
        return;
    }
    if (t == QEvent::KeyRelease) {
        QKeyEvent *ke = static_cast<QKeyEvent *>(ev);
        if (!ke->isAutoRepeat()) m_keys.remove(ke->key());
        return;
    }
    if (t == QEvent::FocusOut) {
        m_keys.clear();
        return;
    }
    if (busy) return;
    const bool mouse = t == QEvent::MouseButtonPress || t == QEvent::MouseMove || t == QEvent::MouseButtonRelease;
    if (mouse && static_cast<QMouseEvent *>(ev)->source() != Qt::MouseEventNotSynthesized) {
        return;                 // a finger or an echo of a pen event: the pen event is the one that counts
    }
    if (t == QEvent::TabletPress || t == QEvent::MouseButtonPress) {
        ++m_generation;
        m_stroke.reset();
        Qt::MouseButton button;
        Qt::KeyboardModifiers mods;
        if (t == QEvent::TabletPress) {
            button = static_cast<QTabletEvent *>(ev)->button();
            mods = static_cast<QTabletEvent *>(ev)->modifiers();
        } else {
            button = static_cast<QMouseEvent *>(ev)->button();
            mods = static_cast<QMouseEvent *>(ev)->modifiers();
        }
        if (button != Qt::LeftButton || mods != Qt::NoModifier || !eligible()) return;
        KisImageSP image = c->image();
        QSharedPointer<Stroke> st(new Stroke);
        st->widget = qobject_cast<QWidget *>(obj);
        st->node = c->activeNode();
        st->docId = nid(image->root());
        st->time = image->animationInterface()->currentTime();
        st->pen = t == QEvent::TabletPress;
        if (st->pen) {
            QTabletEvent *te = static_cast<QTabletEvent *>(ev);
            st->device = te->deviceType();
            st->pointer = te->pointerType();
            st->uid = te->uniqueId();
        }
        st->viewAt = viewAt();
        m_stroke = st;
        add(ev);
    } else if ((t == QEvent::TabletMove || t == QEvent::MouseMove) && m_stroke) {
        add(ev);
    } else if ((t == QEvent::TabletRelease || t == QEvent::MouseButtonRelease) && m_stroke) {
        add(ev, true);
        QSharedPointer<Stroke> st = m_stroke;
        m_stroke.reset();
        const int gen = m_generation;
        if (st->samples.size() >= MIN_POINTS && c->view() && st->viewAt == viewAt()) {
            QTimer::singleShot(120, this, [this, st, gen] { commit(st, gen, 0); });
        }
    }
}

void AfterStroke::add(QEvent *ev, bool release)
{
    Stroke &st = *m_stroke;
    KisView *v = c->view();
    if (!v) return;
    Sample s{};
    QPointF pos;
    if (ev->type() == QEvent::TabletPress || ev->type() == QEvent::TabletMove || ev->type() == QEvent::TabletRelease) {
        QTabletEvent *te = static_cast<QTabletEvent *>(ev);
        pos = te->posF();
        // a release reports no pressure
        s.pressure = (release && !st.samples.isEmpty()) ? st.samples.last().pressure : te->pressure();
        s.xTilt = te->xTilt();
        s.yTilt = te->yTilt();
        s.tangential = te->tangentialPressure();
        s.rotation = te->rotation();
        s.z = te->z();
        s.ms = te->timestamp();
    } else {
        QMouseEvent *me = static_cast<QMouseEvent *>(ev);
        pos = me->localPos();
        s.pressure = 1.0;
        s.ms = me->timestamp();
    }
    const QPointF ip = widgetToImage(v, pos);
    s.x = ip.x();
    s.y = ip.y();
    st.samples.append(s);
}

// ------------------------------------------------------------------ the replacement

void AfterStroke::commit(QSharedPointer<Stroke> st, int gen, int tries)
{
    if (gen != m_generation || !c->active || !samePlace(*st)) {
        return;                 // a new stroke started, or the layer changed: leave everything alone
    }
    if (c->watch && c->watch->drawing && tries < MAX_WAIT_TICKS) {
        QTimer::singleShot(60, this, [this, st, gen, tries] { commit(st, gen, tries + 1); });
        return;
    }
    int amount = 0, corner = 0;
    afterStrokeSettings(&amount, &corner);
    if (amount <= 0 || !paintedSomething(*st)) return;
    redraw(*st);
}

bool AfterStroke::samePlace(const Stroke &st) const
{
    KisImageSP image = c->image();
    KisNodeSP node = c->activeNode();
    return image && node && nid(image->root()) == st.docId
        && image->animationInterface()->currentTime() == st.time && node == st.node;
}

bool AfterStroke::paintedSomething(const Stroke &st) const
{
    // a stroke wholly outside the picture or the selection leaves no undo step: undoing would take back the
    // one before it
    KisImageSP image = c->image();
    QRect r = image->bounds();
    KisSelectionSP sel = c->vm() ? c->vm()->selection() : KisSelectionSP();
    if (sel) r = sel->selectedExactRect();
    for (const Sample &s : st.samples) {
        if (s.x >= r.x() && s.x < r.x() + r.width() && s.y >= r.y() && s.y < r.y() + r.height()) return true;
    }
    return false;
}

QVector<AfterStroke::Sample> AfterStroke::path(const Stroke &st) const
{
    // the samples to play back: the tidied positions, with the pressure, tilt and timing the pen had at the
    // matching place of the drawn stroke
    const qreal px = imagePerScreen();          // the sliders mean screen pixels, at any zoom
    int amount = 0, sharp = 0;
    afterStrokeSettings(&amount, &sharp);
    Smooth::Pts raw;
    for (const Sample &s : st.samples) raw.append(QPointF(s.x, s.y));
    const QVector<qreal> drawn = Smooth::arcs(raw);
    QVector<Sample> out;
    for (const Smooth::Tidied &td : Smooth::tidy(raw, amount, sharp, px)) {
        const int bis = int(std::upper_bound(drawn.begin(), drawn.end(), td.s) - drawn.begin());
        const int i = qMax(0, qMin(int(drawn.size()) - 2, bis - 1));
        const Sample &a = st.samples[i], &b = st.samples[i + 1];
        const qreal span = drawn[i + 1] - drawn[i];
        const qreal t = span <= 0 ? 0.0 : qBound(0.0, (td.s - drawn[i]) / span, 1.0);
        auto mix = [t](qreal x, qreal y) { return x + (y - x) * t; };
        Sample s;
        s.x = td.x;
        s.y = td.y;
        s.pressure = mix(a.pressure, b.pressure);
        s.xTilt = int(mix(a.xTilt, b.xTilt));
        s.yTilt = int(mix(a.yTilt, b.yTilt));
        s.tangential = mix(a.tangential, b.tangential);
        s.rotation = mix(a.rotation, b.rotation);
        s.z = int(mix(a.z, b.z));
        s.ms = qint64(mix(a.ms, b.ms));
        out.append(s);
    }
    return out;
}

void AfterStroke::redraw(const Stroke &st)
{
    // take the stroke on the canvas back and draw it again, tidied
    const QVector<Sample> p = path(st);
    if (p.size() < 2) return;
    KisImageSP image = c->image();
    if (!image || !c->view() || !st.widget) return;     // it could not be drawn again: leave it as it is
    busy = true;
    image->waitForDone();
    act("edit_undo");
    image->waitForDone();
    play(st, p);
    QApplication::processEvents();
    image->waitForDone();
    image->refreshGraphAsync();
    c->thumbDirty = c->ticks + 2;
    busy = false;
}

void AfterStroke::play(const Stroke &st, const QVector<Sample> &p)
{
    KisView *v = c->view();
    QWidget *widget = st.widget;
    if (!v || !widget) return;
    const QPointF origin(widget->mapToGlobal(QPoint(0, 0)));
    const QPointF offset(widget->mapTo(widget->window(), QPoint(0, 0)));
    auto send = [&](QEvent::Type kind, const Sample &s, Qt::MouseButton button, Qt::MouseButtons buttons, qreal pressure) {
        const QPointF pos = imageToWidget(v, QPointF(s.x, s.y));
        if (st.pen) {
            QTabletEvent ev(kind, pos, pos + origin, st.device, st.pointer, pressure, s.xTilt, s.yTilt, s.tangential,
                            s.rotation, s.z, Qt::NoModifier, st.uid, button, buttons);
            ev.setTimestamp(ulong(s.ms));
            QApplication::sendEvent(widget, &ev);
        } else {
            QMouseEvent ev(kind, pos, pos + offset, pos + origin, button, buttons, Qt::NoModifier);
            ev.setTimestamp(ulong(s.ms));
            QApplication::sendEvent(widget, &ev);
        }
    };
    // Krita ignores input once the pointer has left the canvas (it can, right after lifting)
    const QPointF first = imageToWidget(v, QPointF(p.first().x, p.first().y));
    QEnterEvent enter(first, first + offset, first + origin);
    QApplication::sendEvent(widget, &enter);
    const QEvent::Type press = st.pen ? QEvent::TabletPress : QEvent::MouseButtonPress;
    const QEvent::Type move = st.pen ? QEvent::TabletMove : QEvent::MouseMove;
    const QEvent::Type release = st.pen ? QEvent::TabletRelease : QEvent::MouseButtonRelease;
    send(press, p.first(), Qt::LeftButton, Qt::LeftButton, p.first().pressure);
    for (int i = 1; i < p.size(); ++i) send(move, p[i], Qt::NoButton, Qt::LeftButton, p[i].pressure);
    send(release, p.last(), Qt::LeftButton, Qt::NoButton, 0.0);
    if (QApplication::widgetAt(QCursor::pos()) != widget) {
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(widget, &leave);    // so no brush outline is left behind
    }
}

}
