/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_THEME_H
#define TM_THEME_H

#include <QColor>
#include <QElapsedTimer>
#include <QFrame>
#include <QIcon>
#include <QLabel>
#include <QPen>
#include <QPointer>
#include <QTimer>
#include <QToolButton>
#include <QVariant>

#include <functional>

class QAbstractButton;
class QAbstractScrollArea;
class QMenu;
class QMouseEvent;
class QPainter;
class QPainterPath;

/// Shared look (port of common.py): colours come from Krita's active theme (QPalette), sizes from the
/// "ui_scale" / "wheel_scale" / "text_scale" settings.
namespace Tm {

struct Sizes {
    qreal scale = 0.8;   // everything
    int btn = 32;        // touch target in the narrow bars, px
    int row = 35;        // menu / list rows
    int icon = 17;
    qreal wheel = 0.8;
    qreal text = 0.8;
};

const Sizes &sizes();
void reloadSizes();          ///< after Settings > sizes changed

qreal textPt(qreal rel = 0.0);
void setText(QPainter &p, qreal rel = 0.0);

struct Theme {
    bool dark = true;
    QColor bar, panel, chip, edge, track, text, dim, hi, sel, fill, danger;

    void load();
    QString qss() const;
    QString menuQss() const;
    static QString rgba(const QColor &c, int a = 255);
};

Theme &theme();
void reloadTheme();

/// Krita-coloured floating panel.
class Panel : public QFrame
{
    Q_OBJECT
public:
    explicit Panel(QWidget *parent = nullptr);
};

class IconButton : public QToolButton
{
    Q_OBJECT
public:
    IconButton(const QIcon &icon, const QString &tip, QWidget *parent = nullptr,
               const QString &text = QString(), bool checkable = false, int size = -1);
};

/// A grey 'chip' button with text, like the menu buttons in the top bar.
class TextButton : public QToolButton
{
    Q_OBJECT
public:
    TextButton(const QString &text, const QString &tip = QString(), QWidget *parent = nullptr, int height = 30,
               bool chip = true);
};

QLabel *dimLabel(const QString &text, QWidget *parent = nullptr);

/// Small marks drawn with lines instead of font symbols: Roboto on Android has none of ✓ ▸ ▾ ↳, and Qt there
/// does not fall back to a symbols font, so text marks would show as empty boxes.
enum class Mark { Check, Right, Down, Hook };
void drawMark(QPainter &p, const QRectF &r, Mark m, const QColor &color);
/// A chevron on the right of a button's text, for buttons that open a list (instead of "  ▾").
void setDropMark(QToolButton *b);

/// True when a mouse event was made from a finger. Fingers are scrolled by QScroller; a pen or a mouse
/// drag is scrolled by our own code. Not from the event's source alone: on Android a pen also arrives as a
/// mouse event "synthesized by Qt" (from its tablet event), so it would look like a finger and nothing
/// scrolled. A pen is told by the tablet event just before it.
bool fingerEvent(const QMouseEvent *e);
/// Starts watching tablet events for fingerEvent() (call once the mode is on; harmless to repeat).
void watchPointers();
/// True while a pen touched the screen less than 250 ms ago (its mouse / touch copies are to be ignored).
bool penRecent();

/// A grip that moves its overlay (the given target) when dragged.
class DragArea : public QWidget
{
    Q_OBJECT
public:
    DragArea(QWidget *target, QWidget *parent = nullptr, int height = 18);
Q_SIGNALS:
    void moved();
    void dragging();
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    QPointer<QWidget> m_target;
    bool m_down = false;
    QPoint m_start;
};

/// Move a child overlay to pos, clamped inside its parent.
void keepInside(QWidget *widget, const QPoint &pos);

QPainterPath roundedPath(const QRectF &rect, qreal r);
QPen pen(const QColor &color, qreal width = 1.0, Qt::PenStyle style = Qt::SolidLine);

/// Give a QMenu (ours or Krita's) tall touch rows while Tablet Mode shows it.
QMenu *touchMenu(QMenu *menu);

/// "Placed": the user dragged this panel to a spot of their own (Python: w._placed).
bool placed(const QWidget *w);
void setPlaced(QWidget *w, bool on);

/// Adds a long-press handler to a button (the click is suppressed after a long press: check fired()).
class LongPress : public QObject
{
    Q_OBJECT
public:
    LongPress(QAbstractButton *button, std::function<void()> handler, int ms = 500, bool keepDown = false);
    /// True after the hold fired, and for 1.5 s after it: on Android one pen press can reach a button twice
    /// (its tablet and its touch copies), and the second press must not turn the hold into a tap.
    bool fired() const { return m_fired || (m_firedAt.isValid() && m_firedAt.elapsed() < 1500); }
    QTimer *timer() { return &m_timer; }
private:
    QPointer<QAbstractButton> m_button;
    std::function<void()> m_handler;
    bool m_keepDown;
    bool m_fired = false;
    QElapsedTimer m_firedAt;
    int m_ms;
    QTimer m_timer;
};

/// The "style B" slider: a fat bar with the name on the left and the value on the right. It takes touch
/// itself, so a scrolling panel around it cannot steal the drag.
class ThickSlider : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(int value READ value)
public:
    ThickSlider(const QString &name, int lo, int hi, int value = 0, const QString &suffix = QString(),
                QWidget *parent = nullptr, int width = 150);
    int value() const { return m_value; }
    void setValue(qreal v);
    bool busy() const { return m_busy; }
    QString name;
Q_SIGNALS:
    void changed(int value);        ///< while dragging
    void released(int value);
protected:
    bool event(QEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    void setX(qreal x);
    void done();
    int m_lo, m_hi, m_value;
    QString m_suffix;
    bool m_busy = false;
};

/// Pen or mouse drag scrolls a list from anywhere, like a finger. A press is held back until it is clear
/// whether it is a tap (sent on as a click) or a drag (scrolls, nothing gets clicked).
class DragScroll : public QObject
{
    Q_OBJECT
public:
    explicit DragScroll(QAbstractScrollArea *area);
protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
private:
    void click(const QPoint &pos);
    QAbstractScrollArea *m_area;
    QWidget *m_vp;
    bool m_down = false;
    QPoint m_downPos, m_last;
    bool m_moved = false;
    bool m_replay = false;
    bool m_touching = false;
};

/// DragScroll for a panel full of widgets: a pen or mouse drag that starts on any row, button or label
/// scrolls, and the thing it started on is not clicked. A tap works as usual. Sliders keep their drag.
class ContentDrag : public QObject
{
    Q_OBJECT
public:
    explicit ContentDrag(QAbstractScrollArea *area);
    void stop();            ///< take every filter off again (the area may be Krita's own)
protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
private:
    void watch(QObject *w);
    void unwatch(QObject *w);
    QPointer<QAbstractScrollArea> m_area;
    bool m_down = false;
    int m_downY = 0, m_last = 0;
    bool m_moved = false;
    bool m_stopped = false;
};

/// Pen and mouse drag scrolls every list and scroll area inside root (Krita's own dockers and windows too).
void addDragScroll(QWidget *root);
void removeDragScroll(QWidget *root);

}

#endif
