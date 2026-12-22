/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_GRADIENT_H
#define TM_GRADIENT_H

#include <QColor>
#include <QElapsedTimer>
#include <QList>
#include <QPointF>
#include <QWidget>

/// Gradient tool with handles on the canvas (port of gradient.py). Drag on the picture to draw the line; round
/// handles sit on it, each with its own colour: tap a handle to change its colour, drag it to move it, tap the
/// line twice to add one more colour. Linear or round. Apply puts the gradient on a new layer (inside the
/// selection, if there is one).
namespace Tm {

class Controller;

class GradientOverlay : public QWidget
{
    Q_OBJECT
public:
    GradientOverlay(Controller *c, QWidget *parent);
    void follow(const QString &tool);
    void reset();
    void setRadial(bool on);
    void addStop();
    void removeStop();
    bool apply();
    bool isOn() const { return on; }

    struct Stop {
        qreal t;
        QColor color;
    };
    bool on = false;
    bool radial = false;
    bool hasLine = false;
    QPointF a, b;               ///< the line, in picture pixels
    QList<Stop> stops;
    int sel = -1;
    int editing = -1;           ///< the stop whose colour the colour window is changing

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    QWidget *canvasWidget() const;
    bool toWidget(const QPointF &img, QPointF *out) const;
    bool toImage(const QPointF &pos, QPointF *out) const;
    bool stopPos(int i, QPointF *out) const;
    void makeDefault();
    void insert(qreal t);
    void sortStops();
    QBrush brush() const;
    int hitStop(const QPointF &pos) const;
    qreal lineT(const QPointF &pos, qreal *t) const;

    Controller *c;
    QString m_drag;             // "", "stop", "new"
    int m_dragI = -1;
    bool m_moved = false;
    QPointF m_press;
    QElapsedTimer m_tap;
    bool m_lastTapOnLine = false;
    bool m_hasNewAt = false;
    QPointF m_newAt;
};

}

#endif
