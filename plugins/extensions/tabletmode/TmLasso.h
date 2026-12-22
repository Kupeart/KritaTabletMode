/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_LASSO_H
#define TM_LASSO_H

#include <QList>
#include <QObject>
#include <QPointer>
#include <QPointF>
#include <QTimer>
#include <QWidget>

/// The lasso, extended: drag = draw freehand, tap = a corner joined by a straight line, both in one shape.
/// While you work on a shape the plugin keeps the points and shows the outline. When it is closed the whole
/// path is drawn once into Krita's own lasso tool, so undo, add / subtract and feathering work as usual
/// (port of lasso.py).
namespace Tm {

class Controller;
class Lasso;

class LassoOutline : public QWidget
{
    Q_OBJECT
public:
    LassoOutline(Lasso *lasso, QWidget *parent);
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    Lasso *m_lasso;
};

class Lasso : public QObject
{
    Q_OBJECT
public:
    explicit Lasso(Controller *c);
    ~Lasso() override;
    bool pending() const { return !points.isEmpty(); }
    QList<QPointF> imagePoints(const QList<QPointF> &pts) const;
    QList<QPointF> widgetPoints(const QList<QPointF> &pts) const;
    /// Called by the canvas watcher. True = Krita must not see this event.
    bool handle(QObject *canvas, QEvent *ev);
    void cancel();
    void close();
    void drop();            ///< Tablet Mode is being switched off

    QPointer<QWidget> canvas;
    QList<QPointF> points;  ///< image coordinates, so pan and zoom keep the shape in place
    QList<QPointF> stroke;  ///< the drag in progress
    bool replaying = false;

private:
    void release(const QPointF &pos);
    void replay(QPointer<QWidget> canvas, const QList<QPointF> &points);
    void showOutline();
    void hideOutline();
    void followTick();
    Controller *c;
    bool m_hasDown = false;
    QPointF m_down;
    bool m_far = false;
    QPointer<LassoOutline> m_overlay;
    QTimer m_follow;
};

}

#endif
