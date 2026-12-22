/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_MEASURE_H
#define TM_MEASURE_H

#include <QPointer>
#include <QPointF>
#include <QWidget>

/// The measure line stays on the canvas after the pen is lifted (Krita's Measure tool forgets it), until the
/// ✕ in the bottom row. The line is kept in image pixels, so it follows zoom, pan and rotation (port of measure.py).
namespace Tm {

class Controller;

class MeasureOverlay : public QWidget
{
    Q_OBJECT
public:
    MeasureOverlay(Controller *c, QWidget *parent);
    /// Pen / mouse events on the canvas while the Measure tool is on. Never eats them.
    void handle(QObject *canvas, QEvent *ev);
    void clear();
    bool hasLine() const;
    QString text() const;
    qreal length(qreal *angle = nullptr) const;
    void follow();          ///< the view moved: draw the line again where it now is
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    bool toImage(const QPointF &pos, QPointF *out) const;
    bool toHost(const QPointF &img, QPointF *out) const;
    Controller *c;
    bool m_has = false;
    QPointF m_a, m_b;       // image points
    QPointer<QWidget> m_canvas;
    bool m_down = false;
    QString m_docId;
};

}

#endif
