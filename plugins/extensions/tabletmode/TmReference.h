/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_REFERENCE_H
#define TM_REFERENCE_H

#include <QByteArray>
#include <QPixmap>
#include <QPointF>
#include <QPointer>
#include <QWidget>

#include <kis_types.h>

#include "TmTheme.h"

#include <QTouchEvent>

/// PureRef-like reference window (port of reference.py): any number of images, drag to move, pinch / wheel to
/// scale, a transform box (corners scale, knob turns, button flips), mirror, eyedropper, collapsible,
/// resizable from the corner.
/// The pictures are kept inside the open picture (.kra), as the annotation "tabletmode-references": every picture
/// has its own board. "+" adds pictures from the device or (Android) from the web, see TmWebRefs.h.
namespace Tm {

class Controller;
class ReferenceWindow;

struct RefItem {
    QByteArray data;              ///< the picture file (PNG / JPEG, at most 2048 px) as kept in the .kra
    QString src;                  ///< the page it was collected from (web pictures), shown only when asked
    QString url;                  ///< the picture's own address
    QPixmap pm;
    qreal x = 0, y = 0, s = 1;
    bool m = false;
    qreal r = 0;
};

class RefBoard : public QWidget
{
    Q_OBJECT
public:
    explicit RefBoard(ReferenceWindow *panel);
    /// a picture file (also content:// on Android)
    bool add(const QString &path);
    /// s < 0 / hasPos false = choose them
    bool addData(QByteArray bytes, const QString &src = QString(), const QString &url = QString(),
                 bool hasPos = false, qreal x = 0, qreal y = 0, qreal s = -1, bool m = false, qreal r = 0);
    /// lays the pictures from index `from` on out in a grid over the visible part of the board
    void arrange(int from);
    void save();
    QString itemsJson() const;
    int gen = 0;                  ///< counts added / removed pictures
    void pick(const QPointF &pos);
    void scaleAt(const QPointF &center, qreal factor, int item);

    QList<RefItem> items;
    QPointF off;
    qreal zoom = 1.0;
    qreal rot = 0.0;              ///< the view is turned like the canvas (degrees)
    QPointF fromBoard(const QPointF &b) const;
    QPointF toBoard(const QPointF &p) const;
    int sel = -1;
    bool picking = false;

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    bool event(QEvent *e) override;

private:
    // the pen (and a desktop mouse) works the pictures; fingers only move, zoom and turn the view
    void penDown(const QPointF &pos);
    void penMove(const QPointF &pos);
    void penUp();
    void fingers(QTouchEvent *ev);
    QPointF local(const RefItem &it, const QPointF &b) const;
    int at(const QPointF &pos) const;
    QList<QPair<QString, QPointF>> handles(const RefItem &it, qreal *rad) const;
    QString handleAt(const RefItem &it, const QPointF &pos) const;

    ReferenceWindow *m_panel;
    bool m_down = false;
    QPointF m_press;
    QString m_drag;
    qreal m_dragDist = 1, m_dragS = 1;
    bool m_penDown = false;
    bool m_finger = false;          // one finger is moving the view
    QPointF m_fingerAt;
    bool m_pinchOn = false;
    QPointF m_pinchMid;
    qreal m_pinchDist = 0, m_pinchAngle = 0;
};

class RefCorner : public QWidget
{
    Q_OBJECT
public:
    explicit RefCorner(ReferenceWindow *target);
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    ReferenceWindow *m_t;
    bool m_down = false;
    QPoint m_p;
    QSize m_s;
};

class ReferenceWindow : public Panel
{
    Q_OBJECT
public:
    ReferenceWindow(Controller *c, QWidget *parent = nullptr);
    void addImages();             ///< the + menu: from device / from web / the source of the selected picture
    void addFromDevice();
    void storeInImage();          ///< writes the board into the open picture (only when something changed)
    void syncImage();             ///< another picture became active: show its board
    Q_INVOKABLE bool importWeb(); ///< pictures applied in the web browser (or shared to Krita) come in
    Q_INVOKABLE QString state() const; ///< for the tests: the pictures as JSON (x, y, w, h, src)
    void mirrorSelected();
    void mirror();
    void stopPick();
    void remove();
    void resetView();
    void togglePick();
    void toggleCollapse();

    Controller *c;
    DragArea *grip;
    IconButton *pickBtn, *collapseBtn, *addBtn;
    RefBoard *board;
    RefCorner *corner = nullptr;
    int fullH = 320;

private:
    KisImageWSP m_img;
    const void *m_imgRaw = nullptr;
    QString m_lastJson;
    int m_lastGen = -1;
    int m_ticks = 0;
    bool m_waitNoted = false;

protected:
    void resizeEvent(QResizeEvent *e) override;
};

}

#endif
