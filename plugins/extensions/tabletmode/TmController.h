/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_CONTROLLER_H
#define TM_CONTROLLER_H

#include <QAbstractButton>
#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include <functional>

#include <kis_types.h>
#include <kis_paintop_preset.h>

class QAction;
class QLabel;
class QMainWindow;
class QMenu;
class QToolBar;
class QDockWidget;
class QWidget;
class KisCanvas2;
class KisCanvasResourceProvider;
class KisDocument;
class KisView;
class KisViewManager;

namespace Tm {

class ActionRow;
class ActionsPanel;
class AfterStroke;
class BrushEditor;
class BrushLibrary;
class BrushPill;
class CanvasWatcher;
class ColorPanel;
class CornerButton;
class DialogSkin;
class DockManager;
class DockPicker;
class DPad;
class EdgeTabs;
class Gallery;
class GradientOverlay;
class Lasso;
class LayersPanel;
class MeasureOverlay;
class ModifierDrawer;
class NewDocPanel;
class NumberPad;
class OnionOverlay;
class PanelGroups;
class Popup;
class Puck;
class ReferenceWindow;
class Settings;
class SideStrip;
class SizePreview;
class Timeline;
class ToolPanel;
class TopBar;
class WheelPanel;

extern const QString SAMPLER;
extern const QString BRUSH;
extern const QString FILL;
const int MARGIN = 8;

/// Never leave Krita without menus, tools and dockers outside Tablet Mode.
void restoreSafeLayout(QMainWindow *q);

/// Tablet Mode for one Krita window (port of mode.TabletMode): saves the normal layout, hides menus /
/// toolbars / dockers, shows the tablet overlays, keeps them in sync with Krita, and restores the exact
/// layout when turned off.
class Controller : public QObject
{
    Q_OBJECT
public:
    Controller(KisViewManager *vm, QAction *toggle, QObject *parent = nullptr);
    ~Controller() override;

    // ------------------------------------------------------------ Krita access
    KisViewManager *vm() const;
    QMainWindow *window() const;
    KisView *view() const;                  ///< the active view, when it has a picture
    KisDocument *doc() const;
    KisImageSP image() const;
    KisCanvas2 *canvas() const;
    KisCanvasResourceProvider *rp() const;
    KisNodeSP activeNode() const;
    void setActiveNode(KisNodeSP node);
    bool docIsAnimated(KisDocument *d) const;
    QList<QDockWidget *> docks() const;
    QDockWidget *findDock(const QString &namePart) const;
    QString currentTool() const;

    // ------------------------------------------------------------ on / off
    bool isActive() const { return active; }
    void enable();
    void disable();
    void requestExit();
    /// Krita saved its layout while Tablet Mode was on (crash or quit): put the normal layout back.
    void recoverLayout();
    void rebuild();

    // ------------------------------------------------------------ positions
    void savePos(const QString &key, QWidget *w);
    QPoint wheelAnchor() const;
    void setWheelAnchor(const QPoint &pt);
    void placeWheel();

    // ------------------------------------------------------------ panels
    void syncPuck();
    void toggleDpad();
    void toggleActions(QWidget *button = nullptr);
    void setWheelOpen(bool on, bool save = true);
    void wheelAt(const QPoint &gpos);
    void only(QWidget *keep, bool keepLibrary = false);
    void dismissLayers();
    void openLibrary(int slot = -1);
    void showLayers(bool on);
    void editColor(const QColor &c);
    void colorTapped();
    void openGallery();
    void openNewDoc();
    void openBrushEditor();
    void toggleSettings();
    void togglePicker();
    void toggleReference();
    void numberPad(const QString &title, qreal value, qreal lo, qreal hi, std::function<void(qreal)> fn);
    void setPanelsVisible(bool on);
    void updateTabs();
    bool mirrored() const;
    void setMirrored(bool on, bool force = false);
    int leftEdge() const;
    int rightEdge() const;
    void styleKritaMenu(QMenu *menu, int depth = 0);
    QJsonObject captureWorkspace() const;
    void applyWorkspace(const QJsonObject &ws);

    // ------------------------------------------------------------ tools and brushes
    QString effectiveTool(const QString &tool = QString()) const;
    bool inSmudge() const;
    void pickSmudge();
    void backToPaint();
    void pickTool(const QString &tool);
    void brushTapped();
    void brushHeld();
    bool pressureOn(const QString &key) const;
    void setPressure(const QString &key, bool on);
    void applyPressure();
    bool blocked(KisNodeSP node, bool pixels = true);
    void clearLayer();
    void noteColor();
    void previousColor();
    void eraserTapped();
    void usePreset(KisPaintOpPresetSP preset);
    void eraserButton();
    void eraserMenu(QWidget *button);
    void eraserSameBrush();
    /// The eraser's own brush when none was chosen yet: Krita's "a) Eraser Circle" or another eraser.
    QString defaultEraser() const;
    /// Remembers the brush, size and eraser mode in use (the state to restore after a device switch).
    void snapshotBrush();
    void colorDrag(const QPoint &gpos);
    void colorDrop(const QPoint &gpos);

    // ------------------------------------------------------------ canvas
    bool canvasRotation(qreal *deg) const;
    void showAngle();
    void snapRotation();
    void stepFrames(int n);
    void selectLayerAt(const QPointF &pos);
    void startSampling(bool oneshot);
    void stopSampling();
    void canvasReleased();
    void canvasPressed();
    void sizePreview(qreal px);           ///< px < 0 hides the circle
    void quickMenu(const QPoint &gpos);
    void toolOptions();
    void lassoChanged();
    void raisePanels();
    void toolChangedSoon();
    void syncTool();
    bool isDrawing() const;

    // ------------------------------------------------------------ settings and layout
    void reloadBrushes();
    void resetSlots();
    void resetPositions();
    void relayout(bool reset = false);
    bool timelineVisible() const;
    void timelineToggled(bool on);
    bool isBlockedText(const QString &text) const;
    /// Toast. Shown when it explains a blocked action, carries a button, is a live readout (always), or
    /// the user turned on "Show confirmations".
    void flash(const QString &text, const QString &button = QString(), std::function<void()> callback = nullptr,
               bool always = false);
    void flashAlways(const QString &text) { flash(text, QString(), nullptr, true); }
    void syncWheel(bool force = false);

    // ------------------------------------------------------------ pictures
    void closeDeleted(const QString &path);
    void keepOne(KisDocument *keep);
    void stopPlayback(KisView *v = nullptr);
    void closePicture();
    bool autosave(KisDocument *d);

    // ------------------------------------------------------------ state shared with the panels
    QMainWindow *qwin = nullptr;
    QPointer<QWidget> host;
    bool active = false;
    bool clean = false;                    ///< clean canvas: the panels are hidden
    QString sampling;                      ///< "", "oneshot" or "hold"
    int freeLeft = MARGIN;                 ///< first x not covered by the strips on the left
    int ticks = 0;
    int thumbDirty = 0;                    ///< refresh the layer thumbnails at this tick
    QList<QColor> usedColors;              ///< the colours painted with last, newest first
    QPoint savedColors;                    ///< where the user dragged the colour window
    bool savedColorsSet = false;
    QStringList cleanDocks;

    QPointer<CanvasWatcher> watch;
    QPointer<DialogSkin> skin;
    QPointer<DockManager> docksMgr;
    QPointer<OnionOverlay> onion;
    QPointer<GradientOverlay> gradient;
    QPointer<TopBar> top;
    QPointer<SideStrip> strip;
    QPointer<ModifierDrawer> mods;
    QPointer<Lasso> lasso;
    QPointer<Popup> popup;
    QPointer<ToolPanel> tools;
    QPointer<EdgeTabs> tabs;
    QPointer<LayersPanel> layers;
    QPointer<ActionRow> row;
    QPointer<Puck> puck;
    QPointer<WheelPanel> wheel;
    QPointer<BrushLibrary> library;
    QPointer<Timeline> timeline;
    QPointer<ReferenceWindow> ref;
    QPointer<DockPicker> picker;
    QPointer<Settings> settings;
    QPointer<ActionsPanel> acts;
    QPointer<DPad> dpad;
    QPointer<AfterStroke> after;
    QPointer<CornerButton> corner;
    QPointer<NumberPad> pad;
    QPointer<SizePreview> preview;
    QPointer<BrushPill> pill;
    QPointer<QLabel> dropDot;
    QPointer<MeasureOverlay> measure;
    QPointer<ColorPanel> colors;
    QPointer<Gallery> gallery;
    QPointer<NewDocPanel> newdoc;
    QPointer<BrushEditor> brushEditor;
    QPointer<PanelGroups> panels;

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;

private:
    friend class DialogSkin;
    void build();
    void placeSaved();
    void capturePositions();
    void toolsToggled(bool on);
    void modsToggled(bool on);
    void setEraser(bool on, const QString &presetName);
    KisPaintOpPresetSP defaultSmudge() const;
    void undone();
    void notePlayed();
    void watchActions(bool on);
    void keepClean();
    void newPicture(KisDocument *d, const QString &uid);
    void closeOthers(KisDocument *keep);
    void layerBubble(KisDocument *d);
    void tick();
    QWidget *placeable(const QString &key) const;
    QList<QWidget *> allWidgets() const;

    QPointer<KisViewManager> m_vm;
    QPointer<QAction> m_toggle;
    QTimer m_timer;
    QList<QMetaObject::Connection> m_actionConnections;
    struct BrushState {
        QString preset;
        bool erase = false;
        qreal size = 0;
    } m_brush;
    void inputDeviceChanged(bool penTip);

    struct Saved {
        QByteArray state;
        bool menubar = true;
        bool statusbar = true;
        QList<QPointer<QToolBar>> toolbars;
        Qt::WindowStates window;
        bool valid = false;
    } m_saved;
    QList<QPointer<QWidget>> m_guarded;
    QList<QPointer<QDockWidget>> m_parked;
    QList<QPair<QPointer<QMenu>, QString>> m_styled;      // Krita QMenu -> its old style sheet
    QList<QPointer<QWidget>> m_widgets;

    QString m_prevTool;
    QString m_textToolPrev;
    bool m_animated = false;
    bool m_hasAngle0 = false;
    qreal m_angle0 = 0;
    int m_thumbAll = 0;
    QSet<QString> m_played;               // pictures whose animation was played (see stopPlayback)
    QString m_docKey;
    bool m_docKeySet = false;
    QSet<QString> m_seen;
    bool m_closing = false;
    bool m_covered = false;
    bool m_dirty = false;
    bool m_rebuilding = false;
    bool m_galleryAuto = false;
    int m_playSeen = 0;                    // tick when the frame last moved by itself (playback)
    int m_fullScreenRetries = 0;
    QString m_palSig;
    QPoint m_wheelDefault;
    QList<QPointer<QAbstractButton>> m_toolButtons;
    bool m_hadDoc = false;
    bool m_wheelDefaultSet = false;

    // last seen values (Python: self.last)
    QString m_lastPreset;
    bool m_lastPresetSet = false;
    QColor m_lastCol;
    int m_lastColT = 0;
    QString m_lastTool;
    bool m_lastToolSet = false;
    QString m_lastLayerDoc, m_lastLayerNode;
    bool m_lastLayerSet = false;
};

}

#endif
