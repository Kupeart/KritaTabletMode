/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <cmath>

#include "TmGestures.h"
#include "TmAfterStroke.h"
#include "TmController.h"
#include "TmDock.h"
#include "TmDocks.h"
#include "TmKapi.h"
#include "TmLasso.h"
#include "TmMeasure.h"
#include "TmPen.h"
#include "TmSettings.h"
#include "TmTopBar.h"

#include <QApplication>
#include <QChildEvent>
#include <QMainWindow>
#include <QMouseEvent>
#include <QTabletEvent>
#include <QTouchEvent>
#include <QtMath>

namespace Tm {

static const int HOLD_MS = 550;
static const int MOVE_PX = 14;
static const int REPEAT_MS = 170;

const GestureAction GESTURE_ACTIONS[] = {
    {"none", "Nothing"}, {"eyedropper", "Eyedropper"}, {"select_layer", "Select the layer"},
    {"undo_rep", "Rapid undo"}, {"redo_rep", "Rapid redo"}, {"wheel", "Floating wheel"},
    {"clipboard", "Cut / copy menu"}, {"fit", "Fit to screen"}, {"frames", "Scrub frames"},
    {"clean", "Clean canvas"}, {"mirror", "Mirror view"},
};
const int GESTURE_ACTION_COUNT = int(sizeof(GESTURE_ACTIONS) / sizeof(GESTURE_ACTIONS[0]));

const GestureDef GESTURES[] = {
    {"one_hold", "One finger hold", "eyedropper"}, {"two_hold", "Two-finger hold", "undo_rep"},
    {"three_hold", "Three-finger hold", "redo_rep"}, {"three_down", "Three fingers down", "clipboard"},
    {"three_side", "Three fingers sideways", "frames"}, {"four_tap", "Four-finger tap", "wheel"},
    {"quick_pinch", "Quick pinch in", "fit"},
};
const int GESTURE_COUNT = int(sizeof(GESTURES) / sizeof(GESTURES[0]));

QString gestureActionFor(const QString &key)
{
    for (const GestureDef &g : GESTURES) {
        if (key == g.key) return setting("g_" + key, g.def);
    }
    return "none";
}

QList<GestureAction> gestureActionsFor(const QString &key)
{
    QList<GestureAction> out;
    for (const GestureAction &a : GESTURE_ACTIONS) {
        if (QString(a.key) != "frames" || key == "three_side") out << a;
    }
    return out;
}

static bool isSelectionBar(QObject *o)
{
    // the parts of Krita's selection actions bar
    const char *cls = o->metaObject()->className();
    return qstrcmp(cls, "QAbstractButton") == 0 || qstrcmp(cls, "QWidget") == 0;
}

CanvasWatcher::CanvasWatcher(Controller *ctrl)
    : QObject(ctrl)
    , trtouch(ctrl)
    , c(ctrl)
{
    m_hold.setSingleShot(true);
    connect(&m_hold, &QTimer::timeout, this, &CanvasWatcher::onHold);
    connect(&m_repeat, &QTimer::timeout, this, &CanvasWatcher::onRepeat);
}

CanvasWatcher::~CanvasWatcher()
{
    detach();
}

void CanvasWatcher::attach(QWidget *root)
{
    for (QWidget *w : canvasWidgets(root)) {
        bool known = false;
        for (const auto &p : m_widgets) known = known || p == w;
        if (!known) {
            w->installEventFilter(this);
            m_widgets << w;
        }
        for (QObject *child : w->children()) watchMessage(child);
    }
}

void CanvasWatcher::watchMessage(QObject *child)
{
    if (!child) return;
    for (const auto &p : m_messages) {
        if (p == child) return;
    }
    const char *cls = child->metaObject()->className();
    if (qstrcmp(cls, "KisFloatingMessage") == 0) {
        child->installEventFilter(this);
        m_messages << child;
    } else if (isSelectionBar(child) && child->isWidgetType()) {
        // Krita's floating selection buttons on the canvas cover our bottom row
        child->installEventFilter(this);
        m_messages << child;
        static_cast<QWidget *>(child)->hide();
    }
}

void CanvasWatcher::detach()
{
    for (const auto &w : m_widgets) {
        if (w) w->removeEventFilter(this);
    }
    for (const auto &m : m_messages) {
        if (m) m->removeEventFilter(this);
    }
    m_widgets.clear();
    m_messages.clear();
    m_hold.stop();
    m_repeat.stop();
}

void CanvasWatcher::toFront(QObject *widget)
{
    // Krita re-installs its input filter when the pointer enters the canvas or it gets focus, and then sees
    // presses before we do. Put ours in front again, after Krita has done that.
    QPointer<QObject> w(widget);
    QTimer::singleShot(0, this, [this, w] {
        if (!w) return;
        for (const auto &p : m_widgets) {
            if (p == w) {
                w->removeEventFilter(this);
                w->installEventFilter(this);
                return;
            }
        }
    });
}

void CanvasWatcher::keepClear(QWidget *msg)
{
    // Krita's own canvas messages ("Layer is invisible") appear under the strips on the left
    if (!c->active || !msg->parentWidget() || !c->host) return;
    const QPoint edge = c->host->mapToGlobal(QPoint(c->freeLeft + 4, 0));
    const int x = msg->parentWidget()->mapFromGlobal(edge).x();
    if (msg->x() < x) msg->move(x, msg->y());
}

void CanvasWatcher::doubleTapCheck(QObject *obj, QEvent *ev)
{
    // A pen or a finger gives two presses, never a "double click": Krita's transform tool wants one (it adds a
    // point on a mesh line with it). So two quick taps close together get a double click sent after them.
    QPoint gp, local;
    if (ev->type() == QEvent::TabletPress) {
        QTabletEvent *te = static_cast<QTabletEvent *>(ev);
        gp = te->globalPos();
        local = te->pos();
    } else if (ev->type() == QEvent::TouchBegin && !static_cast<QTouchEvent *>(ev)->touchPoints().isEmpty()) {
        local = static_cast<QTouchEvent *>(ev)->touchPoints().first().pos().toPoint();
        if (!obj->isWidgetType()) return;
        gp = static_cast<QWidget *>(obj)->mapToGlobal(local);
    } else {
        return;
    }
    if (c->currentTool() != "KisToolTransform") {
        m_lastTapObj = nullptr;
        return;
    }
    const bool hadLast = m_lastTapObj != nullptr;
    const bool same = hadLast && m_lastTapObj == obj && m_lastTapTime.elapsed() < 420
        && (m_lastTapPos - gp).manhattanLength() < 26;
    m_lastTapObj = obj;
    m_lastTapPos = gp;
    m_lastTapTime.start();
    if (same) {
        m_lastTapObj = nullptr;
        QPointer<QObject> o(obj);
        QTimer::singleShot(30, this, [this, o, local] { if (o) sendDouble(o, local); });
    }
}

void CanvasWatcher::sendDouble(QObject *obj, const QPoint &local)
{
    if (!obj->isWidgetType()) return;
    const QPoint gp = static_cast<QWidget *>(obj)->mapToGlobal(local);
    QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(local), QPointF(gp), Qt::LeftButton, Qt::LeftButton,
                    Qt::NoModifier);
    QApplication::sendEvent(obj, &dbl);
    QMouseEvent rel(QEvent::MouseButtonRelease, QPointF(local), QPointF(gp), Qt::LeftButton, Qt::NoButton,
                    Qt::NoModifier);
    QApplication::sendEvent(obj, &rel);
}

bool CanvasWatcher::eventFilter(QObject *obj, QEvent *ev)
{
    if (c->after && c->after->busy) return false;      // our own replay of a stroke: nothing else reacts to it
    const QEvent::Type t = ev->type();
    if (t == QEvent::TabletPress || t == QEvent::TouchBegin) doubleTapCheck(obj, ev);
    if (t == QEvent::ChildPolished) watchMessage(static_cast<QChildEvent *>(ev)->child());
    const char *cls = obj->metaObject()->className();
    if (qstrcmp(cls, "KisFloatingMessage") == 0) {
        if (t == QEvent::Show || t == QEvent::Move || t == QEvent::Resize) keepClear(static_cast<QWidget *>(obj));
        return false;
    }
    if (isSelectionBar(obj)) {
        bool mine = false;
        for (const auto &m : m_messages) mine = mine || m == obj;
        if (mine) {
            if (t == QEvent::Show && c->active) {
                QPointer<QWidget> w(static_cast<QWidget *>(obj));
                QTimer::singleShot(0, this, [w] { if (w) w->hide(); });
            }
            return false;
        }
    }
    if (t == QEvent::Enter || t == QEvent::FocusIn || t == QEvent::TabletEnterProximity) toFront(obj);
    const bool penOrMouse = t == QEvent::TabletPress || t == QEvent::TabletRelease
        || t == QEvent::MouseButtonPress || t == QEvent::MouseButtonRelease;
    if (penOrMouse && penHandle(c, ev)) return true;
    if (c->lasso && c->lasso->handle(obj, ev)) return true;
    if (c->after) {
        switch (t) {
        case QEvent::TabletPress: case QEvent::TabletMove: case QEvent::TabletRelease:
        case QEvent::MouseButtonPress: case QEvent::MouseMove: case QEvent::MouseButtonRelease:
        case QEvent::KeyPress: case QEvent::KeyRelease: case QEvent::FocusOut:
            c->after->handle(obj, ev);
            break;
        default:
            break;
        }
    }
    if (c->row && c->row->kind == "measure" && c->measure) {
        switch (t) {
        case QEvent::TabletPress: case QEvent::TabletMove: case QEvent::TabletRelease:
        case QEvent::MouseButtonPress: case QEvent::MouseMove: case QEvent::MouseButtonRelease:
            c->measure->handle(obj, ev);
            break;
        default:
            break;
        }
    }
    if (t == QEvent::TouchBegin || t == QEvent::TouchUpdate || t == QEvent::TouchEnd || t == QEvent::TouchCancel) {
        if (trtouch.handle(obj, ev)) {
            if (t == QEvent::TouchBegin) {
                c->canvasPressed();
            } else if (t == QEvent::TouchEnd) {
                c->canvasReleased();
            }
            return true;
        }
        m_widget = obj;
        touch(obj, static_cast<QTouchEvent *>(ev));
    } else if (t == QEvent::TabletPress || t == QEvent::MouseButtonPress) {
        drawing = true;
        c->canvasPressed();
    } else if (t == QEvent::TabletMove) {
        if (drawing && c->docksMgr) c->docksMgr->fadeNear(static_cast<QTabletEvent *>(ev)->globalPos());
    } else if (t == QEvent::TabletRelease || t == QEvent::MouseButtonRelease) {
        drawing = false;
        c->canvasReleased();
        if (c->row && c->row->kind == "transform" && settingBool("tr_snap", false)) {
            QPointer<Controller> ctrl(c);
            QTimer::singleShot(40, this, [ctrl] { if (ctrl) snapRotationNow(ctrl->qwin); });
        }
    }
    return false;
}

void CanvasWatcher::touch(QObject *obj, QTouchEvent *ev)
{
    const QEvent::Type t = ev->type();
    const QList<QTouchEvent::TouchPoint> pts = ev->touchPoints();
    m_touching = t == QEvent::TouchBegin || t == QEvent::TouchUpdate;
    if (t == QEvent::TouchBegin) {
        m_t.start();
        m_starts.clear();
        m_pos.clear();
        m_maxPts = 0;
        m_done = false;
        m_moved = false;
        m_hasFrameX = false;
        m_gap0 = m_gap = 0.0;
    }
    for (const auto &tp : pts) {
        if (!m_starts.contains(tp.id())) m_starts[tp.id()] = tp.pos();
        m_pos[tp.id()] = tp.pos();
    }
    if (t == QEvent::TouchBegin && !pts.isEmpty()) {
        m_first = pts.first().pos();
        c->canvasPressed();
    }
    QWidget *w = obj->isWidgetType() ? static_cast<QWidget *>(obj) : nullptr;

    if (t == QEvent::TouchBegin || t == QEvent::TouchUpdate) {
        const int n = pts.size();
        if (n > m_maxPts) {          // a finger was added: (re)start the hold clock
            m_maxPts = n;
            if (n <= 3 && !m_moved && !m_done) {
                m_hold.start(HOLD_MS + (n > 1 ? 80 : 0));
            } else {
                m_hold.stop();
            }
        }
        if (n == 2) {
            const QPointF d = m_pos[pts[0].id()] - m_pos[pts[1].id()];
            const qreal gap = std::hypot(d.x(), d.y());
            if (m_gap0 == 0) m_gap0 = gap;
            m_gap = gap;
        }
        for (auto it = m_pos.constBegin(); it != m_pos.constEnd(); ++it) {
            if ((it.value() - m_starts[it.key()]).manhattanLength() > MOVE_PX) m_moved = true;
        }
        if (m_moved) {
            m_hold.stop();
            if (m_maxPts == 2 && n == 2) c->showAngle();
        }
        if (n == 3 && !m_done) {
            qreal dx = 0, dy = 0;
            for (const auto &tp : pts) {
                dx += m_pos[tp.id()].x() - m_starts[tp.id()].x();
                dy += m_pos[tp.id()].y() - m_starts[tp.id()].y();
            }
            dx /= 3;
            dy /= 3;
            const QPoint gfirst = w ? w->mapToGlobal(pts[0].pos().toPoint()) : QPoint();
            if (dy > 80 && qAbs(dy) > 2 * qAbs(dx)) {
                m_done = true;
                run("three_down", gfirst, w != nullptr);
            } else if (qAbs(dx) > 50 && qAbs(dx) > 2 * qAbs(dy) && gestureActionFor("three_side") == "frames") {
                if (!m_hasFrameX) {
                    m_frameX = dx;
                    m_hasFrameX = true;
                }
                const int steps = int((dx - m_frameX) / 40);
                if (steps) {
                    m_frameX += steps * 40;
                    c->stepFrames(steps);
                }
            } else if (qAbs(dx) > 80 && qAbs(dx) > 2 * qAbs(dy) && gestureActionFor("three_side") != "frames") {
                m_done = true;
                run("three_side", gfirst, w != nullptr);
            }
        }
    } else {
        m_hold.stop();
        m_repeat.stop();
        if (t == QEvent::TouchEnd && !m_done) {
            if (m_maxPts >= 4 && !m_moved && m_t.elapsed() < 600) {
                run("four_tap", w ? w->mapToGlobal(m_first.toPoint()) : QPoint(), w != nullptr);
            } else if (m_maxPts == 2 && m_t.elapsed() < 320 && m_gap0 > 80 && m_gap < m_gap0 * 0.55) {
                QTimer::singleShot(60, this, [this] { run("quick_pinch", QPoint(), false); });
            }
        }
        if (m_maxPts == 2 && m_moved) {
            QPointer<Controller> ctrl(c);
            QTimer::singleShot(120, this, [ctrl] { if (ctrl) ctrl->snapRotation(); });
        }
        c->canvasReleased();
    }
}

void CanvasWatcher::onHold()
{
    QString key;
    if (m_maxPts == 1) key = "one_hold";
    else if (m_maxPts == 2) key = "two_hold";
    else if (m_maxPts == 3) key = "three_hold";
    if (!key.isEmpty() && !m_moved && !m_done) {
        m_done = true;
        run(key, QPoint(), false);
    }
}

void CanvasWatcher::onRepeat()
{
    act(m_repeatAction);
}

void CanvasWatcher::run(const QString &gesture, QPoint gpos, bool hasPos)
{
    const QString a = gestureActionFor(gesture);
    if (!hasPos && m_widget && m_widget->isWidgetType()) {
        gpos = static_cast<QWidget *>(m_widget.data())->mapToGlobal(m_first.toPoint());
    }
    if (a == "eyedropper") {
        const QColor col = sampleProjection(c->view(), m_first);
        if (col.isValid()) {
            setFg(c->vm(), col);
            c->flash(QString("Picked colour  %1").arg(col.name()));
        }
    } else if (a == "select_layer") {
        c->selectLayerAt(m_first);
    } else if (a == "undo_rep" || a == "redo_rep") {
        m_repeatAction = a == "undo_rep" ? "edit_undo" : "edit_redo";
        onRepeat();
        if (m_touching) m_repeat.start(REPEAT_MS);    // it goes on until the fingers lift; a tap is one step
    } else if (a == "wheel") {
        c->wheelAt(gpos);
    } else if (a == "clipboard") {
        QPointer<Controller> ctrl(c);
        QTimer::singleShot(0, this, [ctrl, gpos] { if (ctrl) ctrl->quickMenu(gpos); });
    } else if (a == "fit") {
        act("zoom_to_fit");
    } else if (a == "clean") {
        if (c->top) c->top->panelsBtn->toggle();
    } else if (a == "mirror") {
        act("mirror_canvas");
    }
}

}
