/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_LAYERS_H
#define TM_LAYERS_H

#include <QElapsedTimer>
#include <QHash>
#include <QPixmap>
#include <QPointF>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include <kis_types.h>
#include <kis_node.h>

#include "TmTheme.h"

class QLabel;
class QLineEdit;
class QMenu;
class QScrollArea;
class QTouchEvent;

/// Layers panel, Procreate style, in Krita colours (port of layers.py).
///
/// Rows: [▸ group arrow] [thumbnail] name / blend + clip [blend letter] [eye]
///   tap row            = make it the active layer (and drop any multi-selection)
///   tap thumbnail      = layer card (clipping, alpha lock, masks, convert, properties...)
///   tap blend letter   = opacity + blend modes
///   tap eye / arrow    = show-hide / open-close group
///   drag               = move the layer; drop ON a layer = make a folder (or put it into a group);
///                        the lower part of a folder row = the bottom of that folder. Moves use Krita's
///                        own undoable commands, so folders, masks and frames move whole and Undo works.
///   swipe left         = Clear / Lock / Duplicate / Delete slide in from the right
///   swipe right        = select several layers (Group / Merge / Delete bar)
///   two fingers right  = alpha lock;  two-finger tap = opacity slider on the row
///   hold eye / thumb   = solo / select by contents;  pinch two layers = merge them
namespace Tm {

class Controller;
class BlendPanel;
class LayerActionsPanel;
class LayersPanel;

extern int ROW_H;
extern int THUMB;
const int HOLD_MS_LAYERS = 450;
const int FINGER_MS = 220;
const int SWIPE_PX = 50;
const int ACTION_W = 40;
const int N_ACTIONS = 4;

QStringList layerLabelNames();
QStringList layerLabelColors();         ///< "" for "None"
void setRowHeight(int h);
int rowPx(int h);
QString blendLetter(const QString &mode);
/// Top-down rows like Procreate: children of collapsed groups are skipped.
QList<QPair<KisNodeSP, int>> rowsOf(KisNodeSP node, int depth = 0);

class LayerList : public QWidget
{
    Q_OBJECT
public:
    explicit LayerList(LayersPanel *panel, QWidget *parent = nullptr);
    void setRows(const QList<QPair<KisNodeSP, int>> &rows, const QString &activeId, bool thumbs = false);
    void fit();
    int shift(int i) const;
    KisNodeSP nodeAt(qreal y, int *index = nullptr) const;
    bool startRename(KisNodeSP node);
    int indexOf(KisNodeSP node) const;

    QList<QPair<KisNodeSP, int>> rows;
    QHash<QString, QPixmap> thumbs;
    QString active;
    QStringList selected;           ///< ids, multi-selection
    QString swiped;                 ///< id whose row shows Clear / Lock / Duplicate / Delete
    QHash<QString, qreal> offsets;  ///< id -> how far its row is slid sideways now (px)
    QHash<QString, qreal> anim;     ///< id -> painted y, eased towards the row's place
    QString inlineId;               ///< a panel opened under this row; the rows below move down
    QPointer<QWidget> inlineW;
    QString sliderRow;              ///< id of the row in opacity-slider mode
    int filterLabel = 0;
    QSet<QString> bases;

protected:
    void resizeEvent(QResizeEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    bool event(QEvent *e) override;

private:
    struct Parts {
        QRectF arrow, thumb, eye, blend, text, clear, dup, lock, del;
    };
    struct Target {
        QString kind;   // "into", "bottom", "gap", "gap_in"
        int at = 0;
    };
    QPair<int, int> inlineAt() const;
    QHash<QString, qreal> targets() const;
    int actW() const;
    qreal offTarget(const QString &id) const;
    void animate();
    void step();
    QString chipText(int i) const;
    qreal chipW(int i) const;
    Parts parts(int i, int depth) const;
    void paintActions(QPainter &p, int i, KisNodeSP n, int depth, qreal off, int w);
    void paintRow(QPainter &p, int i, KisNodeSP n, int depth, const QFont &font, int w, bool lifted = false);
    bool isBase(KisNodeSP n) const;
    static bool findBase(KisNodeSP n);
    void down(const QPointF &pos);
    void move(const QPointF &pos);
    void lift(KisNodeSP n, int depth);
    void up(const QPointF &pos);
    void startDrag();
    QRectF sliderRect(int i) const;
    void slide(const QPointF &pos);
    Target dropTarget(qreal y, qreal x, bool useX = true) const;
    qreal gapIndent(const Target &t) const;
    void autoscroll(const QPointF &pos);
    void tap(const QPointF &pos);
    void finishRename();
    int upShift(qreal y) const;
    void twoFinger(QTouchEvent *ev);

    LayersPanel *m_panel;
    Controller *c;
    bool m_touching = false;
    bool m_hasPress = false;
    bool m_penDown = false;     // a pen press taken as tablet events (Android hands those on unreliably)
    QPointF m_press;
    QPoint m_global0;
    int m_row0 = -1;
    bool m_moved = false;
    QString m_held;                 // "", "eye", "thumb"
    bool m_sliding = false;
    bool m_swiping = false;
    QString m_swipeId;
    qreal m_swipeBase = 0;
    bool m_scrolling = false;
    int m_scroll0 = 0;
    QElapsedTimer m_clock;
    bool m_dragging = false;
    int m_dragI = -1;
    qreal m_dragY = 0;
    qreal m_dragX = 0;
    bool m_dragXSet = false;
    QTimer m_hold;
    QTimer m_animTimer;
    // two-finger gesture state
    bool m_two = false;
    QPointF m_a0, m_b0;
    bool m_twoDone = false;
    QElapsedTimer m_twoClock;
    qreal m_twoMoved = 0;
    // double tap on the name = rename
    QString m_lastTapId;
    QElapsedTimer m_lastTap;
    QLineEdit *m_editor = nullptr;
    KisNodeSP m_renaming;
};

class LayersCorner;

class LayersPanel : public Panel
{
    Q_OBJECT
public:
    LayersPanel(Controller *c, QWidget *parent = nullptr);
    void setPinned(bool on);
    void selectContents(KisNodeSP node);
    void solo(KisNodeSP node);
    void refresh(bool force = false, bool thumbs = false);
    void changed();
    void activate(KisNodeSP node);
    void toggleVisible(KisNodeSP node);
    void toggleAlphaLock(KisNodeSP node);
    void toggleSelected(KisNodeSP node);
    void clearSelection();
    static int lockState(KisNodeSP node);
    void cycleLock(KisNodeSP node);
    void rowAction(KisNodeSP node, const QString &key);
    struct DropTarget {
        QString kind;
        int at = 0;
    };
    void drop(KisNodeSP node, const QString &kind, int i);
    void groupSelected();
    void toggleClip();
    void clippingGroup();
    bool isClippingFolder(KisNodeSP node);
    void clipFolder(KisNodeSP node, bool on);
    void setClippingGroup(KisNodeSP node);
    void deleteHidden(KisNodeSP node);
    void mergeRows(int i1, int i2);
    void mergeSelected();
    void mergeDown(KisNodeSP node);
    void deleteSelected();
    void settingsMenu(KisNodeSP node, const QPoint &gpos);
    void renameNode(KisNodeSP node);

    Controller *c;
    bool pinned = false;
    int wantedH = 0;
    DragArea *grip = nullptr;
    QScrollArea *scroll = nullptr;
    LayerList *list = nullptr;
    BlendPanel *blend = nullptr;
    QPointer<LayerActionsPanel> actions;
    QSet<QString> clipFolders;
    IconButton *addBtn = nullptr;
    IconButton *moreBtn = nullptr;
    IconButton *pinBtn = nullptr;
    IconButton *clipBtn = nullptr;

Q_SIGNALS:
    void openFullDocker();

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    QStringList signature() const;
    void updateBar();
    QList<KisNodeSP> selectedNodes() const;
    QList<KisNodeSP> outermostSelected() const;
    bool landsInPlace(KisNodeSP node, int gap) const;
    void execMenu(QMenu *m, const QPoint &gpos);
    void addMenu();
    void moreMenu();
    void rowSize(int h);
    void setFilter(int label);
    void setLabel(KisNodeSP node, int i);

    QWidget *m_bar = nullptr;
    QLabel *m_barLabel = nullptr;
    LongPress *m_addHold = nullptr;
    LongPress *m_clipHold = nullptr;
    LayersCorner *m_corner = nullptr;
    QStringList m_sig;
    bool m_sigSet = false;
    struct Solo {
        QString id;
        QList<QPair<KisNodeSP, bool>> saved;
    };
    QHash<QString, Solo> m_solos;       // one per picture
};

/// Resize corner of the layers panel.
class LayersCorner : public QWidget
{
    Q_OBJECT
public:
    explicit LayersCorner(LayersPanel *target);
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    LayersPanel *m_t;
    bool m_down = false;
    QPoint m_p;
    QSize m_s;
};

}

#endif
