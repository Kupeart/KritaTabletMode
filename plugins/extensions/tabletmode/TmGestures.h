/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_GESTURES_H
#define TM_GESTURES_H

#include "TmTrTouch.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>

/// Watches the canvas (port of gestures.py). It never eats events, so Krita keeps its own pinch / rotate /
/// two- and three-finger taps. Holds, swipes, four fingers and quick pinch are added on top and can be
/// remapped (Settings > Gestures).
namespace Tm {

class Controller;

struct GestureAction {
    const char *key;
    const char *label;
};
struct GestureDef {
    const char *key;
    const char *label;
    const char *def;
};
extern const GestureAction GESTURE_ACTIONS[];
extern const int GESTURE_ACTION_COUNT;
extern const GestureDef GESTURES[];
extern const int GESTURE_COUNT;

QString gestureActionFor(const QString &key);
/// The actions a gesture can have: only a sideways move can scrub frames.
QList<GestureAction> gestureActionsFor(const QString &key);

class CanvasWatcher : public QObject
{
    Q_OBJECT
public:
    explicit CanvasWatcher(Controller *c);
    ~CanvasWatcher() override;
    void attach(QWidget *root);
    void detach();
    bool drawing = false;
    TransformTouch trtouch;

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;

private:
    void watchMessage(QObject *child);
    void toFront(QObject *widget);
    void keepClear(QWidget *msg);
    void doubleTapCheck(QObject *obj, QEvent *ev);
    void sendDouble(QObject *obj, const QPoint &local);
    void touch(QObject *obj, QTouchEvent *ev);
    void onHold();
    void onRepeat();
    void run(const QString &gesture, QPoint gpos, bool hasPos);

    Controller *c;
    QList<QPointer<QObject>> m_widgets;
    QList<QPointer<QObject>> m_messages;
    QTimer m_hold;
    QTimer m_repeat;
    QString m_repeatAction;
    bool m_touching = false;
    QElapsedTimer m_t;
    QHash<int, QPointF> m_starts;
    QHash<int, QPointF> m_pos;
    int m_maxPts = 0;
    bool m_done = false;
    bool m_moved = false;
    bool m_hasFrameX = false;
    qreal m_frameX = 0;
    qreal m_gap0 = 0;
    qreal m_gap = 0;
    QPointer<QObject> m_widget;
    QPointF m_first;
    // the last tap, for the transform tool's double tap
    QPointer<QObject> m_lastTapObj;
    QPoint m_lastTapPos;
    QElapsedTimer m_lastTapTime;
};

}

#endif
