/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_TRTOUCH_H
#define TM_TRTOUCH_H

#include <QElapsedTimer>
#include <QHash>
#include <QPointF>
#include <QPointer>
#include <QTouchEvent>

class QAbstractSpinBox;
class QMainWindow;

/// Fingers in the Free transform box (port of trtouch.py). Krita pans the canvas with one finger; here one
/// finger drags the layer and (in the Procreate setting) two fingers turn and resize it. Works through the
/// transform tool's own number boxes, so Krita keeps doing the transform and its undo.
namespace Tm {

class Controller;

QHash<QString, QPointer<QWidget>> transformBoxes(QMainWindow *qwin);
qreal boxValue(QWidget *w);
void setBoxValue(QWidget *w, qreal v);
qreal snapAngle(qreal a);
/// After the pen turned the box: land on the nearest 15° when snapping is on.
void snapRotationNow(QMainWindow *qwin);

class TransformTouch
{
public:
    explicit TransformTouch(Controller *c);
    bool wanted() const;
    QString mode() const;
    /// True = eaten (the touch moves the layer).
    bool handle(QObject *obj, QEvent *ev);

    bool on = false;          // this touch is ours
    bool passing = false;     // this touch belongs to Krita
    bool replaying = false;

private:
    struct Pair {
        QPointF mid;
        qreal gap = 0;
        qreal angle = 0;
        bool ok = false;
    };
    bool img(const QPointF &pos, QPointF *out) const;
    void snapshot(const QList<QTouchEvent::TouchPoint> &pts);
    Pair pair(const QList<QTouchEvent::TouchPoint> &pts) const;
    bool handOver(QObject *obj);
    void apply(const QList<QTouchEvent::TouchPoint> &pts);

    Controller *c;
    QElapsedTimer m_t;
    bool m_hasBegin = false;
    QTouchDevice *m_beginDevice = nullptr;
    Qt::KeyboardModifiers m_beginMods;
    Qt::TouchPointStates m_beginStates;
    QList<QTouchEvent::TouchPoint> m_beginPts;
    QHash<int, QPointF> m_start;
    QHash<QString, qreal> m_vals;
    QHash<QString, QPointer<QWidget>> m_boxes;
    Pair m_two0;
};

}

#endif
