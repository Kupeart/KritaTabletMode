/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_AFTER_STROKE_H
#define TM_AFTER_STROKE_H

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QSharedPointer>
#include <QVector>

#include <kis_types.h>
#include <kis_node.h>

class QWidget;

/// Snap to shape (port of afterstroke.py): the stroke is drawn as it comes (so it feels normal); when the pen
/// lifts, the stroke is taken back and drawn again along the tidied path, as one stroke (one Undo). It is drawn
/// again by playing it back to the canvas as input (pen as pen, mouse as mouse), so the brush works exactly as
/// it did: same grain, and the pressure and tilt of the pen follow along.
namespace Tm {

class Controller;

/// (strength 0-20, corner angle 0-150): one setting for every brush.
void afterStrokeSettings(int *amount, int *corner);
bool afterStrokeEnabled();

class AfterStroke : public QObject
{
    Q_OBJECT
public:
    explicit AfterStroke(Controller *c);
    void handle(QObject *obj, QEvent *ev);
    bool busy = false;          ///< true while we play a stroke back: nothing else should react to those events

    struct Sample {
        qreal x, y, pressure;
        int xTilt, yTilt;
        qreal tangential, rotation;
        int z;
        qint64 ms;
    };
    struct Stroke {
        QPointer<QWidget> widget;
        KisNodeSP node;
        QString docId;
        int time = 0;
        bool pen = false;
        int device = 0, pointer = 0;
        qint64 uid = 0;
        QVector<Sample> samples;
        QVector<qreal> viewAt;
    };

private:
    bool eligible() const;
    QVector<qreal> viewAt() const;
    qreal imagePerScreen() const;
    void add(QEvent *ev, bool release = false);
    void commit(QSharedPointer<Stroke> st, int gen, int tries);
    bool samePlace(const Stroke &st) const;
    bool paintedSomething(const Stroke &st) const;
    QVector<Sample> path(const Stroke &st) const;
    void redraw(const Stroke &st);
    void play(const Stroke &st, const QVector<Sample> &path);

    Controller *c;
    QSharedPointer<Stroke> m_stroke;    // the stroke being drawn
    QSet<int> m_keys;                   // keys held on the canvas (Space + drag moves the canvas)
    int m_generation = 0;               // grows with every press: a later press cancels a waiting commit
};

}

#endif
