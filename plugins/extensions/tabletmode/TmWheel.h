/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_WHEEL_H
#define TM_WHEEL_H

#include "TmTheme.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QPixmap>
#include <QTimer>
#include <QWidget>

class QToolButton;

namespace Tm {

class Controller;
class WheelPanel;

extern const char *MIME;            ///< drag of a brush preset name from the library

QPixmap presetPixmap(const QString &name, int size);
void clearPresetPixmaps();

/// The list of brush groups over the wheel: "My wheel" and one row per Krita brush tag; two columns when one
/// would not fit.
class SetRow : public QWidget
{
    Q_OBJECT
public:
    explicit SetRow(WheelPanel *wheel);
    void fill();
    void open();
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    WheelPanel *m_wheel;
    QList<QToolButton *> m_chips;
};

/// Colour c as hue, saturation, value; black keeps its hue and saturation, grey its hue.
void keepHsv(const QColor &c, qreal &h, qreal &s, qreal &v);

/// Hue ring + saturation / value square.
class ColorWheel : public QWidget
{
    Q_OBJECT
public:
    explicit ColorWheel(QWidget *parent = nullptr, int ring = 16);
    void setColor(const QColor &c);
    QColor color() const;
Q_SIGNALS:
    void colorChanged(const QColor &c);
protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    void geom(QPointF *c, qreal *rOut, qreal *rIn, QRectF *sq) const;
    void apply(const QPoint &pos);
    int m_ring;
    qreal m_h = 0, m_s = 0, m_v = 0;
    int m_mode = 0;          // 0 none, 1 hue, 2 sv
};

class HsvSliders : public QWidget
{
    Q_OBJECT
public:
    explicit HsvSliders(QWidget *parent = nullptr);
    void setColor(const QColor &c);
Q_SIGNALS:
    void colorChanged(const QColor &c);
protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    QList<QRectF> rects() const;
    qreal m_h = 0, m_s = 0, m_v = 0;
    int m_bar = -1;
};

/// A grid of colour squares: palette or history. Tap = pick.
class Swatches : public QWidget
{
    Q_OBJECT
public:
    explicit Swatches(QWidget *parent = nullptr, int cols = 8);
    void setColors(const QList<QColor> &colors, const QString &empty = QString());
    QList<QColor> colors() const { return m_colors; }
Q_SIGNALS:
    void picked(const QColor &c);
protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
private:
    QRectF rectAt(int i) const;
    int m_cols;
    QList<QColor> m_colors;
    QString m_empty;
};

class SideCorner;

/// The top colour button's selector (like Procreate): one big colour wheel, HSV sliders or swatches.
class ColorPanel : public Panel
{
    Q_OBJECT
public:
    ColorPanel(Controller *c, QWidget *parent = nullptr);
    void setSide(int side, bool save = false);
    void setPage(int i);
    void sync(bool refresh = false);
    DragArea *grip;
    IconButton *pin;
    ColorWheel *wheel;
    HsvSliders *hsv;
    Swatches *swatches;
protected:
    void resizeEvent(QResizeEvent *e) override;
private:
    Controller *c;
    QList<QWidget *> m_pages;
    QList<QToolButton *> m_tabBtns;
    int m_page = 0;
    SideCorner *m_corner;
};

/// Resize corner of the colour panel: one drag changes the size of the square pages.
class SideCorner : public QWidget
{
    Q_OBJECT
public:
    explicit SideCorner(ColorPanel *target);
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    ColorPanel *m_t;
    bool m_down = false;
    QPoint m_p;
    int m_side = 0;
};

/// Round wheel. Tag tab on top: tap = tag menu, double tap = close, drag = move. Slots: tap = brush, long press
/// = Edit / Replace / Remove, drop a brush from the library = assign. Arcs: left = Opacity, right = Size (drag up
/// / down). Pinch out = brush library.
class WheelPanel : public QWidget
{
    Q_OBJECT
public:
    static const int TAB_H = 30;
    static const int TAB_W = 60;
    static const int SLOT_GAP = 3;

    WheelPanel(Controller *c, QWidget *parent = nullptr);

    void reloadSlots();
    void saveSlots();
    void setSlot(int i, const QString &name);
    QStringList ownSlots() const;
    void chooseSet(const QString &tag, const QStringList *names = nullptr);
    void renameSet(const QString &oldName, const QString &newName);
    void resetSet();
    void setCount(int n);
    void nextPage();
    void pushRecent(const QColor &c);
    void sync(qreal sizePx, qreal opacity, const QColor &color, const QString &preset);
    void remember();          ///< keep the slots of the set on the wheel

    qreal cx = 0, cy = 0;
    bool opOff = false;
    QStringList slotNames;
    QList<QColor> recent;
    SetRow *sets;
    int page = 0;

Q_SIGNALS:
    void collapse();
    void moved();
    void libraryRequested(int slot);

protected:
    bool event(QEvent *ev) override;
    void hideEvent(QHideEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragMoveEvent(QDragMoveEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    void geometryUpdate();
    void fillPage();
    void setColor(const QColor &c);
    void setPalette(const QString &name);
    QStringList defaultNames(int count) const;
    QJsonObject savedSets() const;
    QStringList namesFor(const QString &tag) const;
    QList<QPointF> slotCenters() const;
    int slotAt(const QPointF &pos, qreal slack = 6) const;
    void activate(int i);
    void slotLongPress();
    QRectF tabRect() const;
    QString zone(const QPoint &pos, int *slot) const;
    void tagMenu();
    QList<QRectF> recentRects() const;
    void recentClick(const QPoint &pos);

    Controller *c;
    int m_rd = 160;            // disc radius (times the wheel size)
    int m_arcIn = 6, m_arcOut = 22;
    int m_slotR = 23;
    QList<QPair<int, int>> m_rings;   // (radius, count)
    bool m_small = false;
    int m_recentY = 0;
    qreal m_sizeU = 0.3, m_opacity = 1.0;
    QString m_current;
    QString m_mode;
    QPoint m_press;
    QPoint m_pos0;
    bool m_moved = false;
    qreal m_val0 = 0;
    int m_slotDown = -1;
    QElapsedTimer m_lastTabTap;
    QTimer m_long;
    bool m_pinchDone = false;
    QHash<QString, QStringList> m_spare;   // what did not fit comes back on a bigger wheel

    ColorWheel *m_wheel;
    HsvSliders *m_sliders;
    Swatches *m_paletteGrid;
    Swatches *m_historyGrid;
    QList<QWidget *> m_pages;
    IconButton *m_mirrorBtn, *m_libBtn, *m_moreBtn;
    QList<IconButton *> m_buttons;
};

/// Always on screen. Centre: tap = eyedropper, double tap = open the wheel, drag = move. Right half of the ring
/// (blue arc): drag up / down = size. Left half (grey arc): drag up / down = opacity.
class Puck : public QWidget
{
    Q_OBJECT
public:
    Puck(Controller *c, QWidget *parent = nullptr);
    void sync(qreal sizePx, qreal opacity, const QColor &color);
    bool opOff = false;
Q_SIGNALS:
    void expand();
    void moved();
protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    QString zone(const QPoint &pos) const;
    Controller *c;
    int m_r = 46;
    QColor m_color = QColor(0, 0, 0);
    qreal m_sizeU = 0.3, m_opacity = 1.0;
    QString m_mode;
    QPoint m_press, m_startPos;
    qreal m_startVal = 0;
    bool m_moved = false;
    QElapsedTimer m_timer, m_lastTap;
    bool m_double = false;
};

}

#endif
