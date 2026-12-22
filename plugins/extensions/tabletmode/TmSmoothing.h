/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_SMOOTHING_H
#define TM_SMOOTHING_H

#include <QList>
#include <QPointF>
#include <QVector>

/// Snap to shape: the maths only (port of smoothing.py). tidy() takes the points of a stroke as it was drawn and
/// returns a cleaner path. Sharp corners are found first and stay where they are; each piece between them
/// becomes a line, arc, circle or ellipse when it is close to one, and a clean curve otherwise. Every returned
/// point also says how far along the drawn stroke it belongs, so the pen pressure and timing can be carried over.
namespace Tm {
namespace Smooth {

using Pts = QVector<QPointF>;

struct Tidied {
    qreal x, y, s;
};

qreal tolerance(qreal strength);
QVector<qreal> arcs(const Pts &pts);
Pts resample(const Pts &pts, qreal step);
Pts gauss(const Pts &seg, qreal sigma);
QVector<int> cornerIndices(const Pts &pts, qreal step, qreal sharp, qreal px);
Pts cleanCurve(const Pts &seg, qreal step, qreal strength, qreal px);
Pts snapShape(const Pts &seg, qreal step, qreal strength, qreal px, bool closed, bool whole);
/// raw as drawn; strength 0-20; sharp: inside angle below which a corner stays (0 = none); px: image pixels
/// per screen pixel.
QVector<Tidied> tidy(const Pts &raw, qreal strength, qreal sharp, qreal px = 1.0);

}
}

#endif
