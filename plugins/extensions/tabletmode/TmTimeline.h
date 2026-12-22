/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_TIMELINE_H
#define TM_TIMELINE_H

#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QWidget>

#include <kis_types.h>
#include <kis_node.h>

#include "TmTheme.h"

class QLabel;
class QScrollBar;

/// Animation timeline in two parts that each float and move on their own (port of timeline.py):
///
/// FlipBox  - a scrubber, a frames / drawings switch and four big buttons (first, back, play, end). It stays
///            on screen when the timeline itself is closed. Holding back or forward flips on and on.
/// Timeline - an action bar and ONE frame row: the selected layer's.
///    ruler:  drag = scrub; the handle at the end = the animation length (drag it, or tap the counter)
///    row:    swipe = flip through the frames; tap = go there; drag a keyframe = move it (several when
///            selected); double tap + drag = select keyframes; fast swipe up on a keyframe = delete (Undo in
///            the pill), fast swipe down = clear the drawing; hold = menu; pinch = frame width
///    bar:    drag its empty part up or down = taller / lower row; the grip on top moves the timeline.
namespace Tm {

class Controller;
class Timeline;

extern const QString TL_HIDDEN;
extern const QString TL_COLLAPSED;
extern const QString TL_EXPANDED;

/// "x,y" setting -> point; false when not set.
bool posSetting(const QString &key, QPoint *out);

/// Scroll position and frame width.
struct TlView {
    qreal first = 0.0;
    qreal cell = 24.0;
    TlView();
};

/// The grip on top of a floating part: drag = move it, double tap = back in its place.
class TlGrip : public DragArea
{
    Q_OBJECT
public:
    TlGrip(QWidget *target, QWidget *parent, int height);
Q_SIGNALS:
    void doubleTapped();
protected:
    void mouseDoubleClickEvent(QMouseEvent *e) override;
};

class FrameStrip : public QWidget
{
    Q_OBJECT
public:
    static const int RULER_H = 18;
    FrameStrip(TlView *view, QWidget *parent = nullptr);
    void setRowHeight(int h);
    void setState(int start, int end, int cur, const QSet<int> &keys);
    QPair<int, int> visibleRange() const;
    void setLabel(int label);
    void zoom(qreal x, qreal factor);

    TlView *view;
    KisNodeSP node;
    int start = 0, end = 24, cur = 0;
    QSet<int> keys;
    QSet<int> selected;
    int label = 0;
    int dragDelta = 0;
    QList<int> dragging;
    bool bandOn = false;
    int band0 = 0, band1 = 0;
    int rowH = 36;

Q_SIGNALS:
    void scrubbed(int frame);
    void keyMenu(int frame, const QPoint &gpos);
    void viewChanged();
    void keysMoved(const QList<int> &frames, int delta);
    void keysDeleted(const QList<int> &frames);
    void keyCleared(int frame);
    void lengthChanged(int end);

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    bool event(QEvent *e) override;

private:
    qreal xOf(int f) const;
    int frameAt(qreal x) const;
    int keyAt(qreal x) const;          ///< -1 = none
    qreal endX() const;
    void edgeScroll(qreal x);
    void updateBand();
    QList<int> dragFrames() const;
    void longPress();

    bool m_down = false;
    QPoint m_press;
    double m_t0 = 0;
    QString m_mode;
    int m_key0 = -1;
    qreal m_pinch = 0;
    double m_lastTapT = 0;
    qreal m_lastTapX = -999;
    QTimer m_long;
};

/// A jog / shuttle: pushing the knob left or right sets a speed, and it keeps flipping until released.
class Scrubber : public QWidget
{
    Q_OBJECT
public:
    explicit Scrubber(QWidget *parent = nullptr);
    int interval() const;
    qreal offset = 0;
Q_SIGNALS:
    void stepped(int dir);
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void hideEvent(QHideEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    void tick();
    void release();
    bool m_down = false;
    int m_x0 = 0;
    int m_dir = 0;
    QTimer m_timer;
};

class FlipBox : public Panel
{
    Q_OBJECT
public:
    FlipBox(Timeline *tl, QWidget *parent);
    bool byKeys() const;
    bool floating() const;
    void syncBy();

    TlGrip *grip;
    Scrubber *scrub;
    QLabel *caption;
    TextButton *by;
    IconButton *firstBtn, *backBtn, *playBtn, *nextBtn, *lastBtn, *openBtn;
    QLabel *counter;
    QString playIcon;
private:
    Timeline *m_tl;
};

class OnionPanel : public Panel
{
    Q_OBJECT
public:
    OnionPanel(Timeline *tl, QWidget *parent);
    void refresh();
    void openAt(QWidget *button);
    TextButton *onBtn;
    ThickSlider *before, *after, *opacity, *tint;
    TextButton *backCol, *fwdCol;
private:
    void color(const QString &which);
    Timeline *m_tl;
};

/// The action bar: dragging its empty part up or down makes the frame row taller or lower.
class TlBar : public QWidget
{
    Q_OBJECT
public:
    explicit TlBar(Timeline *tl);
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    Timeline *m_tl;
    bool m_down = false;
    int m_y0 = 0, m_h0 = 0;
};

class Timeline : public QWidget
{
    Q_OBJECT
public:
    Timeline(Controller *c, QWidget *parent);

    bool floating() const;
    void setFloat(bool on);
    bool savedPos(QPoint *out) const;
    void setRowHeight(int h);
    void setState(const QString &state);
    int preferredHeight() const;
    void step(int direction, int byDrawing = -1);     ///< byDrawing -1 = as the Drawings / Frames switch says
    void play();
    void deleteKeys(QList<int> frames = QList<int>());
    void clearFrame(int frame = -1);
    void moveKeys(const QList<int> &frames, int delta);
    void setLength(int end);
    void toggleOnion();
    bool onionOn() const;
    void showFrame();
    void sync();
    int shown() const;

    Controller *c;
    TlView view;
    QString state;
    FlipBox *flip;
    OnionPanel *onionPanel;
    Panel *panel;
    TlGrip *grip;
    TlBar *bar;
    IconButton *addKey, *onion, *delBtn, *autoBtn, *floatBtn;
    TextButton *clearBtn, *fps, *counter;
    ThickSlider *fpsSlider;
    FrameStrip *strip;
    QScrollBar *scroll;
    bool playing = false;

Q_SIGNALS:
    void stateChanged(const QString &state);

private:
    void toggleFloat();
    void flipMoved();
    void gripMoved();
    void dockFlip();
    void viewChanged();
    void scrolled(int v);
    void applyState();
    void go(int frame);
    void addMenu();
    void keyMenu(int frame, const QPoint &gpos);
    void selectAll();
    void selectNone();
    void forget();
    void typeLength();
    void onionTap();
    void syncOnion(KisNodeSP node);
    void syncFpsSlider();
    QSet<int> keysIn(KisNodeSP node) const;
    void followFrame();
    void keepInSight(int cur);

    LongPress *m_addHold;
    LongPress *m_onionHold;
    bool m_lastCurSet = false;
    int m_lastCur = 0;
    double m_playT = 0;
    bool m_prevCurSet = false;
    int m_prevCur = 0;
    int m_expect = -1;
    QList<double> m_autoMoves;
    QString m_onionNode;
    bool m_onionNodeSet = false;
    QTimer m_follow;
};

}

#endif
