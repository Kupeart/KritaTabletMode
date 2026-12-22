/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <cmath>

#include "TmController.h"

#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileInfo>
#include <QFontInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLayout>
#include <QMainWindow>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMenuBar>
#include <QPalette>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabletEvent>
#include <QToolBar>

#include <KisDocument.h>
#include <KisMainWindow.h>
#include <KisMimeDatabase.h>
#include <KisPart.h>
#include <KisView.h>
#include <KisViewManager.h>
#include <KoCanvasController.h>
#include <KoInputDevice.h>
#include <KoToolManager.h>
#include <kis_canvas2.h>
#include <kis_canvas_controller.h>
#include <kis_canvas_resource_provider.h>
#include <kis_coordinates_converter.h>
#include <kis_group_layer.h>
#include <kis_image.h>
#include <kis_node_manager.h>
#include <kis_node_selection_adapter.h>

#include "TmActions.h"
#include "TmAfterStroke.h"
#include "TmBrushEditor.h"
#include "TmDialogs.h"
#include "TmDock.h"
#include "TmDocks.h"
#include "TmDPad.h"
#include "TmFloatPanels.h"
#include "TmGallery.h"
#include "TmGestures.h"
#include "TmGradient.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmLasso.h"
#include "TmLayerMenus.h"
#include "TmLayers.h"
#include "TmLibrary.h"
#include "TmMeasure.h"
#include "TmNewDoc.h"
#include "TmNodes.h"
#include "TmOnion.h"
#include "TmPopup.h"
#include "TmReference.h"
#include "TmSettings.h"
#include "TmSettingsPanel.h"
#include "TmSidebar.h"
#include "TmTheme.h"
#include "TmTimeline.h"
#include "TmToolGroups.h"
#include "TmTopBar.h"
#include "TmWheel.h"

namespace Tm {

const QString SAMPLER = QStringLiteral("KritaSelected/KisToolColorSampler");
const QString BRUSH = QStringLiteral("KritaShape/KisToolBrush");
const QString FILL = QStringLiteral("KritaFill/KisToolFill");

namespace {

const QStringList PLACEABLE = {QStringLiteral("puck"), QStringLiteral("wheel"), QStringLiteral("layers"),
                               QStringLiteral("library"), QStringLiteral("ref")};

// Krita's tool box is never one of "the dockers" the user sees as panels
bool isSkipped(const QDockWidget *d)
{
    return d->objectName() == QLatin1String("ToolBox");
}

// the dockers of Krita's own default workspace, shown if the normal layout came back with none at all
const QStringList DEFAULT_DOCKS = {"ToolBox", "KisLayerBox", "sharedtooldocker", "PresetDocker",
                                   "ColorSelectorNg", "KisBrushHudDocker"};

QList<QToolBar *> ownToolBars(QMainWindow *q)
{
    QList<QToolBar *> out;
    for (QToolBar *tb : q->findChildren<QToolBar *>()) {
        if (tb->parentWidget() == q) out << tb;
    }
    return out;
}

bool parsePoint(const QString &text, QPoint *out)
{
    const QStringList p = text.split(QLatin1Char(','));
    if (p.size() != 2) return false;
    bool a = false, b = false;
    const int x = p[0].trimmed().toInt(&a), y = p[1].trimmed().toInt(&b);
    if (!a || !b) return false;
    *out = QPoint(x, y);
    return true;
}

QString pointText(const QPoint &p)
{
    return QStringLiteral("%1,%2").arg(p.x()).arg(p.y());
}

QList<KisView *> windowViews(QMainWindow *q)
{
    QList<KisView *> out;
    for (const QPointer<KisView> &v : KisPart::instance()->views()) {
        if (v && v->document() && static_cast<QMainWindow *>(v->mainWindow()) == q) out << v.data();
    }
    return out;
}

void showView(KisMainWindow *w, KisView *v)
{
    if (!w || !v) return;
    v->setVisible(true);
    w->setActiveView(v);
}

/// The MDI window a view sits in (bringing a view to the front does not always make it the current one).
QMdiSubWindow *subWindowOf(QWidget *v)
{
    for (QWidget *w = v; w; w = w->parentWidget()) {
        if (auto *sub = qobject_cast<QMdiSubWindow *>(w)) return sub;
    }
    return nullptr;
}

int angleText(qreal r)
{
    return int(std::round(std::fmod(std::fmod(r + 180.0, 360.0) + 360.0, 360.0) - 180.0));
}

}

void restoreSafeLayout(QMainWindow *q)
{
    if (!q) return;
    q->menuBar()->setVisible(true);
    const QList<QDockWidget *> all = q->findChildren<QDockWidget *>();
    bool anyShown = false;
    for (QDockWidget *d : all) {
        if (!isSkipped(d) && !d->isHidden()) anyShown = true;
    }
    if (!anyShown) {
        for (QDockWidget *d : all) {
            if (DEFAULT_DOCKS.contains(d->objectName())) d->show();
        }
    }
    for (QDockWidget *d : all) {
        if (d->objectName() == QLatin1String("ToolBox") && d->isHidden()) d->show();
    }
    const QList<QToolBar *> bars = ownToolBars(q);
    bool anyBar = false;
    for (QToolBar *tb : bars) {
        if (!tb->isHidden()) anyBar = true;
    }
    if (!bars.isEmpty() && !anyBar) {
        for (QToolBar *tb : bars) {
            if (tb->objectName() == QLatin1String("mainToolBar") || tb->objectName() == QLatin1String("BrushesAndStuff")) {
                tb->show();
            }
        }
    }
}

// ================================================================ construction

Controller::Controller(KisViewManager *vm, QAction *toggle, QObject *parent)
    : QObject(parent)
    , m_vm(vm)
    , m_toggle(toggle)
{
    connect(&m_timer, &QTimer::timeout, this, &Controller::tick);
    watch = new CanvasWatcher(this);
    skin = new DialogSkin(this);
}

Controller::~Controller()
{
    if (active) disable();
    delete skin.data();
}

// ================================================================ Krita access

KisViewManager *Controller::vm() const
{
    return m_vm;
}

QMainWindow *Controller::window() const
{
    return m_vm ? m_vm->qtMainWindow() : nullptr;
}

KisView *Controller::view() const
{
    auto *mw = qobject_cast<KisMainWindow *>(window());
    if (!mw) return nullptr;
    KisView *v = mw->activeView();
    if (!v || !v->document()) return nullptr;
    return v;
}

KisDocument *Controller::doc() const
{
    KisView *v = view();
    return v ? v->document() : nullptr;
}

KisImageSP Controller::image() const
{
    KisView *v = view();
    return v ? KisImageSP(v->image()) : KisImageSP();
}

KisCanvas2 *Controller::canvas() const
{
    KisView *v = view();
    return v ? v->canvasBase() : nullptr;
}

KisCanvasResourceProvider *Controller::rp() const
{
    return m_vm ? m_vm->canvasResourceProvider() : nullptr;
}

KisNodeSP Controller::activeNode() const
{
    return (m_vm && view()) ? m_vm->activeNode() : KisNodeSP();
}

void Controller::setActiveNode(KisNodeSP node)
{
    if (!node || !m_vm || !m_vm->nodeManager()) return;
    KisNodeSelectionAdapter *a = m_vm->nodeManager()->nodeSelectionAdapter();
    if (a) a->setActiveNode(node);
}

bool Controller::docIsAnimated(KisDocument *d) const
{
    return d && d->image() && !animatedNodes(d->image()).isEmpty();
}

QList<QDockWidget *> Controller::docks() const
{
    QList<QDockWidget *> out;
    if (!qwin) return out;
    for (QDockWidget *d : qwin->findChildren<QDockWidget *>()) {
        if (!isSkipped(d)) out << d;
    }
    return out;
}

QDockWidget *Controller::findDock(const QString &namePart) const
{
    QMainWindow *q = qwin ? qwin : window();
    if (!q) return nullptr;
    const QList<QDockWidget *> all = q->findChildren<QDockWidget *>();
    for (QDockWidget *d : all) {
        if (d->objectName().compare(namePart, Qt::CaseInsensitive) == 0) return d;
    }
    for (QDockWidget *d : all) {
        if (d->objectName().contains(namePart, Qt::CaseInsensitive)) return d;
    }
    return nullptr;
}

QString Controller::currentTool() const
{
    auto *self = const_cast<Controller *>(this);
    if (m_toolButtons.isEmpty() || ticks % 40 == 0) {
        self->m_toolButtons.clear();
        if (QDockWidget *box = findDock(QStringLiteral("ToolBox"))) {
            for (QAbstractButton *b : box->findChildren<QAbstractButton *>()) {
                if (QLatin1String(b->metaObject()->className()) == QLatin1String("KoToolBoxButton")) {
                    self->m_toolButtons << b;
                }
            }
        }
    }
    if (m_toolButtons.isEmpty()) return Tm::currentTool();
    for (const QPointer<QAbstractButton> &b : m_toolButtons) {
        if (!b) {
            self->m_toolButtons.clear();
            return Tm::currentTool();
        }
        if (b->isChecked()) return b->objectName();
    }
    return QString();
}

// ================================================================ on / off

void Controller::enable()
{
    QMainWindow *q = window();
    if (active || !q) return;
    qwin = q;
    watchPointers();                        // pen or finger, for the lists that scroll by drag
    reloadTheme();
    reloadSizes();
    clearIcons();
    m_seen.clear();                         // pictures that are open already are not "new"
    for (KisView *v : windowViews(q)) m_seen.insert(docKey(v->document()));
    host = q->centralWidget();

    const QList<QToolBar *> toolbars = ownToolBars(q);
    bool anyDock = false;
    for (QDockWidget *d : q->findChildren<QDockWidget *>()) {
        if (!isSkipped(d) && !d->isHidden()) anyDock = true;
    }
    const bool stripped = q->menuBar()->isHidden() && !anyDock;
    const QString old = setting(QStringLiteral("normal_state"));
    // The window has no menus and no dockers (it was saved while Tablet Mode was on, or Krita's
    // canvas-only mode is on): keep the last normal layout instead of saving this empty one.
    m_saved.state = (stripped && !old.isEmpty()) ? QByteArray::fromBase64(old.toLatin1()) : q->saveState();
    m_saved.menubar = true;                 // a Krita without its menus is never wanted (it opened "empty")
    m_saved.statusbar = stripped ? true : (q->statusBar() && !q->statusBar()->isHidden());
    m_saved.toolbars.clear();
    for (QToolBar *tb : toolbars) {
        if (stripped || !tb->isHidden()) m_saved.toolbars << tb;
    }
    m_saved.window = q->windowState();
    m_saved.valid = true;

    // Keep the normal layout on disk too: if Krita saves its layout while Tablet Mode is on
    // (e.g. on quit), the next start puts this one back (see recoverLayout).
    setSetting(QStringLiteral("normal_state"), QString::fromLatin1(m_saved.state.toBase64()));
    setSettingBool(QStringLiteral("normal_menubar"), true);
    setSettingBool(QStringLiteral("normal_statusbar"), m_saved.statusbar);
    setSettingBool(QStringLiteral("active"), true);

    if (settingBool(QStringLiteral("fullscreen"), true) && !q->isFullScreen()) q->showFullScreen();
    q->menuBar()->hide();
    if (q->statusBar()) q->statusBar()->hide();
    for (const QPointer<QToolBar> &tb : m_saved.toolbars) {
        if (tb) tb->hide();
    }
    for (QDockWidget *d : q->findChildren<QDockWidget *>()) d->hide();
    clean = false;
    docksMgr = new DockManager(this);
    build();
    host->installEventFilter(this);
    q->installEventFilter(this);
    m_covered = false;
    m_dirty = true;
    m_guarded.clear();
    m_guarded << q->menuBar();
    if (q->statusBar()) m_guarded << q->statusBar();
    for (QToolBar *tb : q->findChildren<QToolBar *>(QString(), Qt::FindDirectChildrenOnly)) m_guarded << tb;
    for (QDockWidget *d : q->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly)) m_guarded << d;
    for (const QPointer<QWidget> &w : m_guarded) {
        if (w) w->installEventFilter(this);
    }
    active = true;
    m_hadDoc = false;
    m_docKeySet = false;
    m_lastPresetSet = m_lastToolSet = m_lastLayerSet = false;
    watchActions(true);
    relayout();
    watch->attach(q);
    skin->start();
    m_timer.start(150);
    tick();
    if (docksMgr) docksMgr->restorePinned();

    qInfo().noquote() << QString("TabletMode: on (window %1x%2, top bar %3x%4, strip %5x%6)")
                         .arg(host->width()).arg(host->height())
                         .arg(top->width()).arg(top->height()).arg(strip->width()).arg(strip->height());
    const QFont f = QApplication::font();
    QScreen *scr = q->screen();
    qInfo().noquote() << QString("TabletMode: font pt %1 px %2 (info pt %3 px %4), logical dpi %5, physical dpi %6, "
                                 "ratio %7, screen %8x%9, full screen %10")
                         .arg(f.pointSizeF()).arg(f.pixelSize()).arg(QFontInfo(f).pointSizeF()).arg(QFontInfo(f).pixelSize())
                         .arg(scr ? scr->logicalDotsPerInch() : 0).arg(scr ? scr->physicalDotsPerInch() : 0)
                         .arg(q->devicePixelRatioF()).arg(scr ? scr->size().width() : 0).arg(scr ? scr->size().height() : 0)
                         .arg(q->isFullScreen() ? "yes" : "no");
}

void Controller::disable()
{
    if (!active) return;
    active = false;
    watchActions(false);
    m_timer.stop();
    if (skin) skin->stop();
    m_parked.clear();
    for (const QPointer<QWidget> &w : m_guarded) {
        if (w) w->removeEventFilter(this);
    }
    m_guarded.clear();
    if (watch) watch->detach();
    capturePositions();
    if (mods) mods->releaseAll();
    if (!sampling.isEmpty()) stopSampling();
    QMainWindow *q = qwin ? qwin : window();
    if (host) host->removeEventFilter(this);
    if (q) q->removeEventFilter(this);
    if (lasso) {
        lasso->drop();
        lasso->deleteLater();
    }
    if (after) after->deleteLater();
    for (const QPointer<QWidget> &w : m_widgets) {
        if (w) {
            w->hide();
            w->deleteLater();
        }
    }
    m_widgets.clear();
    if (panels) panels->deleteLater();
    for (const auto &p : m_styled) {
        if (p.first) {
            p.first->setProperty("tmSearch", false);
            p.first->setStyleSheet(p.second);
        }
    }
    m_styled.clear();
    m_toolButtons.clear();
    if (q) {
        if (!m_rebuilding && q->isFullScreen() && !(m_saved.window & Qt::WindowFullScreen)) {
            q->setWindowState(m_saved.window);        // first: Krita hides its menus in full screen
        }
        if (docksMgr) docksMgr->restore();
        q->restoreState(m_saved.state);
        q->menuBar()->setVisible(m_saved.menubar);
        if (q->statusBar()) q->statusBar()->setVisible(m_saved.statusbar);
        for (const QPointer<QToolBar> &tb : m_saved.toolbars) {
            if (tb) tb->show();
        }
        restoreSafeLayout(q);
        // The panel button that turned the mode off had the keyboard focus and is gone now: Krita attaches its
        // canvas input again only when the canvas gets the focus (or the pointer enters it), so the pen did
        // nothing until then.
        if (KisCanvas2 *cv = canvas()) {
            if (QWidget *cw = cv->canvasWidget()) cw->setFocus(Qt::OtherFocusReason);
        }
        // Krita puts its menu bar back the way it was when full screen started (hidden by us) a moment
        // after leaving full screen: show it again after that.
        QPointer<QMainWindow> qp(q);
        for (int ms : {300, 1000}) {
            QTimer::singleShot(ms, this, [this, qp] {
                if (!active && qp) restoreSafeLayout(qp);
            });
        }
    }
    if (docksMgr) docksMgr->deleteLater();
    m_saved = Saved();
    setSettingBool(QStringLiteral("active"), false);
    if (q) {
        qInfo().noquote() << QString("TabletMode: off (menu bar %1)").arg(q->menuBar()->isHidden() ? "hidden" : "shown");
    }
}

void Controller::requestExit()
{
    if (m_toggle && m_toggle->isChecked()) {
        m_toggle->setChecked(false);              // the action's toggled() turns the mode off
    } else {
        disable();
    }
}

void Controller::recoverLayout()
{
    QMainWindow *q = window();
    if (!q) return;
    const QString data = setting(QStringLiteral("normal_state"));
    if (!data.isEmpty()) q->restoreState(QByteArray::fromBase64(data.toLatin1()));
    if (q->statusBar()) q->statusBar()->setVisible(settingBool(QStringLiteral("normal_statusbar"), true));
    restoreSafeLayout(q);
    setSettingBool(QStringLiteral("active"), false);
}

// ================================================================ building

void Controller::build()
{
    QWidget *h = host;
    onion = new OnionOverlay(this, h);
    gradient = new GradientOverlay(this, h);
    top = new TopBar(this, h);
    strip = new SideStrip(this, h);
    mods = new ModifierDrawer(this, h);
    mods->hide();
    lasso = new Lasso(this);
    popup = new Popup(this, h);
    usedColors.clear();
    tools = new ToolPanel(this, h);
    tools->setVisible(settingBool(QStringLiteral("tools_open"), false));
    strip->tools->setChecked(!tools->isHidden());
    tabs = new EdgeTabs(h);
    layers = new LayersPanel(this, h);
    layers->hide();
    row = new ActionRow(this, h);
    puck = new Puck(this, h);
    wheel = new WheelPanel(this, h);
    library = new BrushLibrary(this, h);
    library->hide();
    timeline = new Timeline(this, h);
    ref = new ReferenceWindow(this, h);
    picker = new DockPicker(this, h);
    settings = new Settings(this, h);
    acts = new ActionsPanel(this, h);
    dpad = new DPad(this, h);
    after = new AfterStroke(this);
    corner = new CornerButton(h);
    pad = new NumberPad(h);
    preview = new SizePreview(h);
    pill = new BrushPill(h);
    dropDot = new QLabel(h);
    dropDot->setFixedSize(34, 34);
    dropDot->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    dropDot->hide();
    measure = new MeasureOverlay(this, h);
    colors = new ColorPanel(this, h);
    savedColorsSet = false;
    connect(colors->grip, &DragArea::moved, this, [this]() {
        if (colors) {
            savedColors = colors->pos();
            savedColorsSet = true;
        }
    });
    gallery = new Gallery(this, h);
    newdoc = new NewDocPanel(this, h);
    brushEditor = new BrushEditor(this, h);
    panels = new PanelGroups(this);
    panels->reg(QStringLiteral("colors"), colors, QStringLiteral("Colour"),
                [this]() { if (colors && colors->isHidden()) colorTapped(); },
                [this]() { if (colors) colors->hide(); }, colors->grip);
    panels->reg(QStringLiteral("layers"), layers, QStringLiteral("Layers"), [this]() { showLayers(true); },
                [this]() { showLayers(false); }, layers->grip);
    panels->reg(QStringLiteral("library"), library, QStringLiteral("Brushes"), [this]() { openLibrary(); },
                [this]() { if (library) library->closeLibrary(); }, library->grip);
    panels->reg(QStringLiteral("ref"), ref, QStringLiteral("References"),
                [this]() { if (ref && ref->isHidden()) toggleReference(); },
                [this]() { if (ref && !ref->isHidden()) toggleReference(); }, ref->grip);
    panels->load();
    m_widgets.clear();
    for (QWidget *w : std::initializer_list<QWidget *>{
             onion, gradient, measure, top, strip, mods, tools, tools->fan, popup, tabs, layers, layers->blend,
             layers->actions, row, puck, wheel, colors, library, timeline, timeline->flip, timeline->onionPanel, ref,
             picker, settings, acts, corner, dpad, gallery, newdoc, brushEditor, pad, preview, pill, dropDot}) {
        if (w) m_widgets << w;
    }

    connect(strip, &SideStrip::toolsToggled, this, &Controller::toolsToggled);
    connect(strip, &SideStrip::modsToggled, this, &Controller::modsToggled);
    connect(tools, &ToolPanel::toolPicked, this, [this](const QString &) { toolChangedSoon(); });
    connect(top, &TopBar::layersToggled, this, &Controller::showLayers);
    connect(top, &TopBar::timelineToggled, this, &Controller::timelineToggled);
    connect(top, &TopBar::panelsToggled, this, &Controller::setPanelsVisible);
    connect(corner, &CornerButton::clicked, this, [this]() { if (top) top->panelsBtn->setChecked(false); });
    connect(top, &TopBar::colorClicked, this, &Controller::colorTapped);
    connect(top, &TopBar::exitRequested, this, &Controller::requestExit);
    connect(tabs, &EdgeTabs::tabClicked, this, [this](const QString &name) { if (docksMgr) docksMgr->open(name); });
    connect(layers, &LayersPanel::openFullDocker, this,
            [this]() { if (docksMgr) docksMgr->open(QStringLiteral("KisLayerBox")); });
    connect(row, &ActionRow::optionsRequested, this,
            [this]() { if (docksMgr) docksMgr->toggle(QStringLiteral("sharedtooldocker")); });
    connect(puck, &Puck::expand, this, [this]() { setWheelOpen(true); });
    connect(puck, &Puck::moved, this, [this]() { if (puck) setWheelAnchor(puck->pos() + puck->rect().center()); });
    connect(wheel, &WheelPanel::collapse, this, [this]() { setWheelOpen(false); });
    connect(wheel, &WheelPanel::moved, this, [this]() {
        if (wheel) setWheelAnchor(wheel->pos() + QPoint(int(wheel->cx), int(wheel->cy)));
    });
    connect(wheel, &WheelPanel::libraryRequested, this, [this](int slot) { openLibrary(slot); });
    connect(library->grip, &DragArea::moved, this, [this]() { if (library) savePos(QStringLiteral("library"), library); });
    connect(timeline, &Timeline::stateChanged, this, [this](const QString &) { relayout(); });
    connect(gallery, &Gallery::newRequested, this, &Controller::openNewDoc);
    m_galleryAuto = false;

    // Children added to an already-visible window stay hidden until shown explicitly.
    for (QWidget *w : std::initializer_list<QWidget *>{top, strip, tabs, row}) w->show();
    setWheelOpen(settingBool(QStringLiteral("wheel_open"), false), false);
    placeSaved();
    ref->setVisible(settingBool(QStringLiteral("ref_open"), false));
    updateTabs();
}

QWidget *Controller::placeable(const QString &key) const
{
    if (key == QLatin1String("puck")) return puck;
    if (key == QLatin1String("wheel")) return wheel;
    if (key == QLatin1String("layers")) return layers;
    if (key == QLatin1String("library")) return library;
    if (key == QLatin1String("ref")) return ref;
    return nullptr;
}

QList<QWidget *> Controller::allWidgets() const
{
    QList<QWidget *> out;
    for (const QPointer<QWidget> &w : m_widgets) {
        if (w) out << w.data();
    }
    return out;
}

void Controller::placeSaved()
{
    for (const QString &key : PLACEABLE) {
        QWidget *w = placeable(key);
        if (!w) continue;
        setPlaced(w, false);
        QPoint p;
        if (parsePoint(setting(key + QStringLiteral("_pos")), &p)) {
            w->move(p);
            setPlaced(w, true);
        }
    }
}

void Controller::capturePositions()
{
    if (ref && ref->board) ref->board->save();
}

void Controller::savePos(const QString &key, QWidget *w)
{
    if (!w) return;
    setSetting(key + QStringLiteral("_pos"), pointText(w->pos()));
    setPlaced(w, true);
}

// ================================================================ the wheel and the closed puck share one spot

QPoint Controller::wheelAnchor() const
{
    QPoint p;
    if (parsePoint(setting(QStringLiteral("wheel_anchor")), &p)) return p;
    if (m_wheelDefaultSet) return m_wheelDefault;
    return host ? QPoint(host->width() - 80, host->height() - 160) : QPoint(200, 200);
}

void Controller::setWheelAnchor(const QPoint &pt)
{
    setSetting(QStringLiteral("wheel_anchor"), pointText(pt));
    placeWheel();
}

void Controller::placeWheel()
{
    // the puck sits on the spot; the open wheel is centred on it, pushed inside near the edges
    if (!puck || !wheel) return;
    const QPoint a = wheelAnchor();
    keepInside(puck, a - puck->rect().center());
    keepInside(wheel, a - QPoint(int(wheel->cx), int(wheel->cy)));
}

// ================================================================ panels

void Controller::syncPuck()
{
    // The floating colour and brush wheel button. It can be switched off in Settings; it still shows then
    // when the top bar (with its own colour dot) is hidden.
    if (!puck || !wheel) return;
    const bool want = wheel->isHidden() && (clean || settingBool(QStringLiteral("puck_always"), true));
    if (want != !puck->isHidden()) {
        puck->setVisible(want);
        if (want) relayout();
    }
}

void Controller::toggleDpad()
{
    if (!dpad) return;
    dpad->toggle();
    if (row) row->syncChecks();
}

void Controller::toggleActions(QWidget *button)
{
    if (acts) acts->toggle(button);
}

void Controller::setWheelOpen(bool on, bool save)
{
    if (!wheel) return;
    if (on && wheel->isHidden()) {
        only(wheel, library && !library->isHidden() && library->targetSlot >= 0);
    }
    wheel->setVisible(on);
    syncPuck();
    if (on) {
        wheel->raise();
        syncWheel(true);
    }
    if (save) setSettingBool(QStringLiteral("wheel_open"), on);
    relayout();
}

void Controller::wheelAt(const QPoint &gpos)
{
    // four-finger tap: the wheel opens under the fingers
    if (!wheel || !host) return;
    if (!wheel->isHidden()) {
        setWheelOpen(false);
        return;
    }
    setWheelAnchor(host->mapFromGlobal(gpos));
    setWheelOpen(true);
}

void Controller::only(QWidget *keep, bool keepLibrary)
{
    // Like on an iPad: one window at a time. Opening one closes the others (the layers panel stays if it
    // is pinned).
    if (colors && keep != colors) colors->hide();
    if (settings && keep != settings) settings->hide();
    if (acts && keep != acts) acts->hide();
    if (picker && keep != picker) picker->hide();
    if (brushEditor && keep != brushEditor) brushEditor->hide();
    if (library && keep != library && !keepLibrary && !library->isHidden()) library->closeLibrary();
    if (wheel && keep != wheel && !wheel->isHidden() && !keepLibrary) setWheelOpen(false, false);
    if (popup) popup->hide();
    if (keep != layers) dismissLayers();
}

void Controller::dismissLayers()
{
    // like a Procreate popover: opening something else closes an unpinned Layers panel
    if (layers && !layers->isHidden() && !layers->pinned) showLayers(false);
}

void Controller::openLibrary(int slot)
{
    if (!library) return;
    only(library, slot >= 0);
    dismissLayers();
    if (!placed(library)) relayout();
    library->openFor(slot);
}

void Controller::toolsToggled(bool on)
{
    if (!tools) return;
    tools->setVisible(on);
    setSettingBool(QStringLiteral("tools_open"), on);
    relayout();
}

void Controller::modsToggled(bool on)
{
    if (!mods) return;
    mods->setVisible(on);
    if (!on) mods->releaseAll();
    relayout();
}

void Controller::showLayers(bool on)
{
    if (!layers || !top) return;
    IconButton *b = top->layersBtn;
    b->blockSignals(true);
    b->setChecked(on);
    b->blockSignals(false);
    layers->setVisible(on);
    if (on && !layers->pinned) only(layers);        // one popover at a time
    if (on) {
        layers->refresh(true, true);
        layers->raise();
    } else {
        if (layers->blend) layers->blend->hide();
        if (layers->actions) layers->actions->hide();
    }
    relayout();
}

void Controller::editColor(const QColor &col)
{
    // open the colour window set to this colour (the gradient handles use it)
    setFg(m_vm, col);
    if (!colors) return;
    if (colors->isHidden()) {
        colorTapped();
    } else {
        colors->sync();
    }
}

void Controller::colorTapped()
{
    // the top colour button: the big colour wheel, under the button
    if (!colors || !top || !host) return;
    if (!colors->isHidden()) {
        colors->hide();
        return;
    }
    only(colors);
    colors->sync();
    colors->adjustSize();
    QWidget *b = top->colorBtn;
    const QPoint at = b->mapTo(host, QPoint(b->width() / 2, b->height()));
    keepInside(colors, savedColorsSet ? savedColors : QPoint(at.x() - colors->width() / 2, at.y() + 10));
    colors->show();
    colors->raise();
}

void Controller::rebuild()
{
    // build the panels again, so that new size settings apply without restarting Krita
    if (!active) {
        reloadSizes();
        return;
    }
    const bool layersOpen = layers && !layers->isHidden();
    const bool layersPinned = layers && layers->pinned;
    const bool settingsOpen = settings && !settings->isHidden();
    int page = 0, scrolled = 0;
    if (settings && settings->stack()) {
        page = settings->stack()->currentIndex();
        if (auto *sa = qobject_cast<QScrollArea *>(settings->stack()->currentWidget())) {
            scrolled = sa->verticalScrollBar()->value();
        }
    }
    m_rebuilding = true;
    const Qt::WindowStates win = m_saved.window;
    disable();
    reloadSizes();
    enable();
    m_saved.window = win;
    m_rebuilding = false;
    if (layersOpen && (layersPinned || !settingsOpen)) showLayers(true);
    if (settingsOpen && settings) {
        settings->page(page);
        settings->show();
        if (auto *sa = qobject_cast<QScrollArea *>(settings->stack()->currentWidget())) {
            QPointer<QScrollBar> bar(sa->verticalScrollBar());
            QTimer::singleShot(0, this, [bar, scrolled]() { if (bar) bar->setValue(scrolled); });   // after layout
        }
    }
    relayout();
}

void Controller::openGallery()
{
    if (newdoc) newdoc->hide();
    if (gallery) gallery->open();
}

void Controller::openNewDoc()
{
    if (newdoc) newdoc->open();
}

void Controller::openBrushEditor()
{
    if (!brushEditor) return;
    only(brushEditor);
    if (library) library->hide();
    brushEditor->openEditor();
}

void Controller::timelineToggled(bool on)
{
    setSetting(QStringLiteral("timeline_show"), on ? QStringLiteral("on") : QStringLiteral("off"));
    relayout();
}

void Controller::toggleSettings()
{
    if (!settings) return;
    if (settings->isHidden()) {
        only(settings);
        settings->show();
        relayout();
    } else {
        settings->hide();
    }
}

void Controller::togglePicker()
{
    if (!picker) return;
    if (picker->isHidden()) {
        only(picker);
        picker->open();
    } else {
        picker->hide();
    }
}

void Controller::toggleReference()
{
    if (!ref) return;
    const bool on = ref->isHidden();
    ref->setVisible(on);
    setSettingBool(QStringLiteral("ref_open"), on);
    relayout();
}

void Controller::numberPad(const QString &title, qreal value, qreal lo, qreal hi, std::function<void(qreal)> fn)
{
    if (pad) pad->open(title, value, lo, hi, fn);
}

void Controller::setPanelsVisible(bool on)
{
    // clean canvas: the top bar goes too; a small corner button, the floating colour dot and the timeline stay
    clean = !on;
    for (QWidget *w : std::initializer_list<QWidget *>{strip, tabs, row, top}) {
        if (w) w->setVisible(on);
    }
    if (!on && dpad) dpad->hide();
    if (corner) corner->setVisible(!on);
    syncPuck();
    if (!on) {
        for (QWidget *w : std::initializer_list<QWidget *>{mods, tools, layers, layers ? layers->blend : nullptr,
                                                           layers ? layers->actions.data() : nullptr, library, picker,
                                                           settings, acts, ref, colors, popup, pad}) {
            if (w) w->hide();
        }
        if (brushEditor && !brushEditor->isHidden()) brushEditor->closeEditor();
        cleanDocks.clear();
        if (docksMgr) {
            for (QDockWidget *d : docksMgr->opened()) {
                cleanDocks << d->objectName();
                d->hide();
            }
        }
    } else {
        if (tools && strip) tools->setVisible(strip->tools->isChecked());
        if (mods && strip) mods->setVisible(strip->mods->isChecked());
        if (layers && top) layers->setVisible(top->layersBtn->isChecked());
        if (ref) ref->setVisible(settingBool(QStringLiteral("ref_open"), false));
        if (docksMgr) {
            for (const QString &name : cleanDocks) docksMgr->open(name);
        }
    }
    relayout();
}

void Controller::updateTabs()
{
    if (!tabs || !docksMgr) return;
    QList<EdgeTabs::Item> items;
    for (const EdgeItem &e : docksMgr->edgeItems()) items << EdgeTabs::Item{e.name, e.title, e.icon};
    tabs->setTabs(items);
    relayout();
}

bool Controller::mirrored() const
{
    return settingBool(QStringLiteral("mirror_ui"), false);
}

void Controller::setMirrored(bool on, bool force)
{
    // Left-handed layout. Panels the user dragged to a spot are flipped to the other side too (force: the
    // setting is already written, only the panels still have to move).
    if (on == mirrored() && !force) return;
    setSettingBool(QStringLiteral("mirror_ui"), on);
    if (!host) return;
    const int W = host->width();
    for (const QString &key : PLACEABLE) {
        QWidget *w = placeable(key);
        if (w && placed(w)) {
            w->move(W - w->x() - w->width(), w->y());
            savePos(key, w);
        }
    }
    const QPoint a = wheelAnchor();
    if (!setting(QStringLiteral("wheel_anchor")).isEmpty()) {
        setSetting(QStringLiteral("wheel_anchor"), pointText(QPoint(W - a.x(), a.y())));
    }
    setSetting(QStringLiteral("dock_geo"), QStringLiteral("{}"));
    relayout();
}

int Controller::leftEdge() const
{
    // left-handed layout: where the side panels end on the left (floating dockers start there)
    int x = MARGIN;
    if (layers && !layers->isHidden() && !placed(layers)) x += layers->width() + 8;
    return x;
}

int Controller::rightEdge() const
{
    int x = (host ? host->width() : 0) - MARGIN;
    if (layers && !layers->isHidden() && !placed(layers)) x -= layers->width() + 8;
    return x;
}

void Controller::styleKritaMenu(QMenu *menu, int depth)
{
    if (!menu || depth > 3) return;
    bool known = false;
    for (const auto &p : m_styled) {
        if (p.first == menu) known = true;
    }
    if (!known) {
        m_styled.append({QPointer<QMenu>(menu), menu->styleSheet()});
        touchMenu(menu);
    }
    for (QAction *a : menu->actions()) {
        if (a->menu()) styleKritaMenu(a->menu(), depth + 1);
    }
}

// ================================================================ workspaces

QJsonObject Controller::captureWorkspace() const
{
    QJsonObject ws;
    if (!tools || !layers || !wheel || !timeline || !ref || !docksMgr) return ws;
    ws.insert(QStringLiteral("tools"), !tools->isHidden());
    ws.insert(QStringLiteral("layers"), QJsonArray{!layers->isHidden(), layers->x(), layers->y(), layers->width(),
                                                   layers->height(), layers->pinned, placed(layers)});
    ws.insert(QStringLiteral("wheel"), QJsonArray{!wheel->isHidden(), wheel->x(), wheel->y()});
    ws.insert(QStringLiteral("timeline"), QJsonArray{setting(QStringLiteral("timeline_show"), QStringLiteral("auto")),
                                                     timeline->state});
    ws.insert(QStringLiteral("ref"), !ref->isHidden());
    QJsonArray docksArr;
    const QJsonObject geo = docksMgr->geo();
    for (QDockWidget *d : docksMgr->opened()) {
        const QString name = d->objectName();
        docksArr.append(QJsonArray{name, geo.contains(name) ? geo.value(name) : QJsonValue(),
                                   docksMgr->pinned(name)});
    }
    ws.insert(QStringLiteral("docks"), docksArr);
    return ws;
}

void Controller::applyWorkspace(const QJsonObject &ws)
{
    if (ws.isEmpty() || !strip || !layers || !wheel || !timeline || !ref || !docksMgr) return;
    strip->tools->setChecked(ws.value(QStringLiteral("tools")).toBool());
    const QJsonArray l = ws.value(QStringLiteral("layers")).toArray();
    if (l.size() >= 7) {
        layers->setPinned(l[5].toBool());
        layers->resize(l[3].toInt(), l[4].toInt());
        layers->wantedH = l[4].toInt();
        layers->move(l[1].toInt(), l[2].toInt());
        setPlaced(layers, l[6].toBool());
        showLayers(l[0].toBool());
    }
    const QJsonArray wh = ws.value(QStringLiteral("wheel")).toArray();
    if (wh.size() >= 3) {
        setWheelAnchor(QPoint(wh[1].toInt(), wh[2].toInt()) + QPoint(int(wheel->cx), int(wheel->cy)));
        setWheelOpen(wh[0].toBool());
    }
    const QJsonArray tl = ws.value(QStringLiteral("timeline")).toArray();
    if (tl.size() >= 2) {
        setSetting(QStringLiteral("timeline_show"), tl[0].toString());
        timeline->setState(tl[1].toString());
    }
    if (ws.value(QStringLiteral("ref")).toBool() == ref->isHidden()) toggleReference();
    docksMgr->closeAll();
    for (const QJsonValue &v : ws.value(QStringLiteral("docks")).toArray()) {
        const QJsonArray d = v.toArray();
        if (d.size() < 3) continue;
        const QString name = d[0].toString();
        if (!d[1].isNull() && !d[1].isUndefined()) {
            QJsonObject all = docksMgr->geo();
            all.insert(name, d[1]);
            setSetting(QStringLiteral("dock_geo"), QString::fromUtf8(QJsonDocument(all).toJson(QJsonDocument::Compact)));
        }
        docksMgr->open(name, d[2].toBool() ? 1 : 0);
    }
    flash(QStringLiteral("Workspace loaded"));
}

// ================================================================ tools

QString Controller::effectiveTool(const QString &toolIn) const
{
    // The tool as the tool column sees it: the brush tool is 'Smudge' with a smudge brush and 'Eraser'
    // while erasing.
    const QString tool = toolIn.isNull() ? currentTool() : toolIn;
    if (tool == BRUSH) {
        if (checked(QStringLiteral("erase_action"))) return QStringLiteral("tm:eraser");
        if (inSmudge()) return QStringLiteral("tm:smudge");
    }
    return tool;
}

bool Controller::inSmudge() const
{
    KisCanvasResourceProvider *r = rp();
    if (!view() || !r || !r->currentPreset()) return false;
    return presetEngine(r->currentPreset()->name()) == QLatin1String("colorsmudge");
}

KisPaintOpPresetSP Controller::defaultSmudge() const
{
    const QString name = setting(QStringLiteral("smudge_preset"));
    const QStringList names = presetNames();
    if (!name.isEmpty() && names.contains(name)) return preset(name);
    for (const QString &n : names) {
        if (n.contains(QLatin1String("smear"), Qt::CaseInsensitive) && presetEngine(n) == QLatin1String("colorsmudge")) {
            return preset(n);
        }
    }
    for (const QString &n : names) {
        if (presetEngine(n) == QLatin1String("colorsmudge")) return preset(n);
    }
    return KisPaintOpPresetSP();
}

void Controller::pickSmudge()
{
    if (!view() || !rp()) return;
    KisPaintOpPresetSP cur = rp()->currentPreset();
    if (cur && presetEngine(cur->name()) != QLatin1String("colorsmudge") && !checked(QStringLiteral("erase_action"))) {
        setSetting(QStringLiteral("paint_preset"), cur->name());
    }
    KisPaintOpPresetSP r = defaultSmudge();
    if (!r) {
        flash(QStringLiteral("No smudge brush found"));
        return;
    }
    if (checked(QStringLiteral("erase_action"))) {
        setSetting(QStringLiteral("eraser_size"), QString::number(rp()->size()));
        setSetting(QStringLiteral("eraser_preset"), cur ? cur->name() : QString());
        act(QStringLiteral("erase_action"));
    }
    act(BRUSH);
    activatePreset(m_vm, r);
    if (docksMgr) docksMgr->closeUnpinned();
    toolChangedSoon();
}

void Controller::backToPaint()
{
    // the Brush entry of the family while a smudge brush is on: the painting brush it came from
    if (checked(QStringLiteral("erase_action"))) {
        act(BRUSH);
        eraserTapped();                     // leaves the eraser and remembers its brush
        if (docksMgr) docksMgr->closeUnpinned();
        toolChangedSoon();
        return;
    }
    const QString name = setting(QStringLiteral("paint_preset"));
    KisPaintOpPresetSP r = name.isEmpty() ? KisPaintOpPresetSP() : preset(name);
    act(BRUSH);
    if (r && view()) activatePreset(m_vm, r);
    if (docksMgr) docksMgr->closeUnpinned();
    toolChangedSoon();
}

void Controller::pickTool(const QString &tool)
{
    if (tool == QLatin1String("tm:smudge")) {
        pickSmudge();
        return;
    }
    if (tool == QLatin1String("tm:eraser")) {
        if (currentTool() != BRUSH) act(BRUSH);
        if (!checked(QStringLiteral("erase_action"))) eraserTapped();
        if (docksMgr) docksMgr->closeUnpinned();
        toolChangedSoon();
        return;
    }
    act(tool);
    if (docksMgr) docksMgr->closeUnpinned();
    toolChangedSoon();
}

void Controller::setEraser(bool on, const QString &presetName)
{
    // The eraser and the pen each keep their own brush and their own size.
    if (!view() || !rp()) return;
    const bool was = checked(QStringLiteral("erase_action"));
    if (was != on) {
        setSetting(was ? QStringLiteral("eraser_size") : QStringLiteral("paint_size"), QString::number(rp()->size()));
    }
    KisPaintOpPresetSP r = presetName.isEmpty() ? KisPaintOpPresetSP() : preset(presetName);
    if (r) activatePreset(m_vm, r);
    if (checked(QStringLiteral("erase_action")) != on) act(QStringLiteral("erase_action"));
    if (was != on) {
        const qreal size = setting(on ? QStringLiteral("eraser_size") : QStringLiteral("paint_size")).toDouble();
        if (size > 0) rp()->setSize(size);
    }
    snapshotBrush();
    toolChangedSoon();
}

QString Controller::defaultEraser() const
{
    const QStringList names = presetNames();
    if (names.contains(QStringLiteral("a) Eraser Circle"))) return QStringLiteral("a) Eraser Circle");
    for (const QString &n : names) {
        if (n.contains(QLatin1String("eraser"), Qt::CaseInsensitive)) return n;
    }
    return QString();
}

void Controller::snapshotBrush()
{
    KisCanvasResourceProvider *r = rp();
    if (!view() || !r || !r->currentPreset()) return;
    m_brush.preset = r->currentPreset()->name();
    m_brush.erase = checked(QStringLiteral("erase_action"));
    m_brush.size = r->size();
}

void Controller::inputDeviceChanged(bool penTip)
{
    // Runs inside Krita's switch, before the stroke starts, so the very first stroke is already right.
    // The eraser end of a pen keeps Krita's own behaviour (its own eraser brush).
    KisCanvasResourceProvider *r = rp();
    if (!active || !penTip || !view() || !r || m_brush.preset.isEmpty()) return;
    const BrushState want = m_brush;
    if (!r->currentPreset() || r->currentPreset()->name() != want.preset) {
        KisPaintOpPresetSP p = preset(want.preset);
        if (p) activatePreset(m_vm, p);
    }
    if (checked(QStringLiteral("erase_action")) != want.erase) act(QStringLiteral("erase_action"));
    if (want.size > 0 && !qFuzzyCompare(r->size(), want.size)) r->setSize(want.size);
    m_brush = want;
    if (strip) strip->syncEraser();
    toolChangedSoon();
}

void Controller::brushTapped()
{
    // The brush button only picks the brush or opens the brushes: the eraser lives in the side strip.
    // Tapped while erasing it goes back to painting.
    if (currentTool() != BRUSH) {
        pickTool(BRUSH);
        if (checked(QStringLiteral("erase_action"))) eraserTapped();
    } else if (checked(QStringLiteral("erase_action"))) {
        eraserTapped();
    } else if (library && library->isHidden()) {
        openLibrary();
    } else if (library) {
        library->closeLibrary();
    }
}

void Controller::brushHeld()
{
    if (currentTool() != BRUSH) pickTool(BRUSH);
    if (!library) return;
    if (library->isHidden()) {
        openLibrary();
    } else {
        library->closeLibrary();
    }
}

// ================================================================ side docker: pressure, Clear

bool Controller::pressureOn(const QString &key) const
{
    return settingBool(QStringLiteral("press_") + key, true);
}

void Controller::setPressure(const QString &key, bool on)
{
    // one switch for every brush: it is applied to each brush as it is picked
    setSettingBool(QStringLiteral("press_") + key, on);
    applyPressure();
    flash(QStringLiteral("Pressure for %1: %2 (all brushes)").arg(key, on ? QStringLiteral("on") : QStringLiteral("off")));
}

void Controller::applyPressure()
{
    KisCanvasResourceProvider *r = rp();
    if (!view() || !r || !r->currentPreset()) return;
    KisPaintOpPresetSP p = r->currentPreset();
    const QString xml = presetXml(p);
    if (xml.isEmpty()) return;
    QString out = xml;
    const QList<QPair<QString, QString>> params = {{QStringLiteral("size"), QStringLiteral("PressureSize")},
                                                   {QStringLiteral("opacity"), QStringLiteral("OpacityUseCurve")}};
    for (const auto &kp : params) {
        const QString want = pressureOn(kp.first) ? QStringLiteral("true") : QStringLiteral("false");
        const QRegularExpression re(QStringLiteral("(<param[^>]*name=\"%1\"[^>]*>(?:<!\\[CDATA\\[)?)(true|false)")
                                        .arg(kp.second));
        out.replace(re, QStringLiteral("\\1") + want);
    }
    if (out != xml) {
        const qreal size = r->size(), op = r->opacity();
        presetFromXml(p, out);
        r->setSize(size);
        r->setOpacity(op);
    }
}

void Controller::undone()
{
    // Undo / Redo (from any button, key or menu) can change any layer and any drawing.
    if (active && !(after && after->busy)) {       // not our own replay of a stroke
        m_thumbAll = ticks + 3;
        if (onion) onion->changed();
    }
}

void Controller::watchActions(bool on)
{
    for (const QMetaObject::Connection &cn : m_actionConnections) disconnect(cn);
    m_actionConnections.clear();
    if (!on) return;
    // Krita keeps a brush per input device and loads the device's last brush when another one is first used
    // on a picture (every new picture starts as 'mouse', so the first pen stroke switched): the eraser lost
    // its brush and erasing went off. Put back what was in use.
    m_actionConnections << connect(KoToolManager::instance(), &KoToolManager::inputDeviceChanged, this,
                                   [this](const KoInputDevice &d) {
                                       inputDeviceChanged(d.pointer() != KoInputDevice::Pointer::Eraser);
                                   }, Qt::DirectConnection);
    for (const QString &name : {QStringLiteral("edit_undo"), QStringLiteral("edit_redo"), QStringLiteral("toggle_playback")}) {
        QAction *a = action(name);
        if (!a) continue;
        if (name == QLatin1String("toggle_playback")) {
            m_actionConnections << connect(a, &QAction::triggered, this, [this]() { notePlayed(); });
        } else {
            m_actionConnections << connect(a, &QAction::triggered, this, [this]() { undone(); });
        }
    }
}

bool Controller::blocked(KisNodeSP node, bool pixels)
{
    // True (and it says why) when Krita would not change this layer: "done, Undo" would be wrong then, and
    // its Undo would take back something else.
    if (!node) return true;
    const QString why = (pixels && nodeType(node) == QLatin1String("grouplayer"))
                            ? QStringLiteral("A folder cannot be changed itself: pick a layer in it first")
                            : blockedReason(node);
    if (!why.isEmpty()) flash(why, QString(), nullptr, true);
    return !why.isEmpty();
}

void Controller::clearLayer()
{
    KisNodeSP n = activeNode();
    if (!doc() || !n || blocked(n)) return;
    act(QStringLiteral("clear"));
    thumbDirty = ticks + 2;
    if (onion) onion->edited();
    flash(QStringLiteral("Cleared: %1").arg(n->name()), QStringLiteral("Undo"), []() { act(QStringLiteral("edit_undo")); });
}

// ================================================================ previous colour

void Controller::noteColor()
{
    if (!view()) return;
    const QColor col = fgColor(m_vm);
    if (usedColors.isEmpty() || usedColors.first() != col) {
        QList<QColor> rest;
        for (const QColor &x : usedColors) {
            if (x != col) rest << x;
        }
        usedColors = QList<QColor>{col} + rest.mid(0, 1);
    }
}

void Controller::previousColor()
{
    if (!view()) return;
    const QColor now = fgColor(m_vm);
    QColor other;
    for (const QColor &x : usedColors) {
        if (x != now) {
            other = x;
            break;
        }
    }
    if (!other.isValid()) {
        flash(QStringLiteral("No earlier colour yet"));
        return;
    }
    setFg(m_vm, other);
    usedColors = {other, now};
    flash(QStringLiteral("Previous colour"));
}

void Controller::eraserTapped()
{
    // the eraser always has its own brush (Krita's eraser until you choose another one in eraser mode)
    if (!view() || !rp()) return;
    KisPaintOpPresetSP p = rp()->currentPreset();
    const QString name = p ? p->name() : QString();
    if (!checked(QStringLiteral("erase_action"))) {
        setSetting(QStringLiteral("paint_preset"), name);
        QString own = setting(QStringLiteral("eraser_preset"));
        if (own.isEmpty() || !preset(own)) own = defaultEraser();
        setEraser(true, own);
    } else {
        setSetting(QStringLiteral("eraser_preset"), name);
        setEraser(false, setting(QStringLiteral("paint_preset")));
    }
}

void Controller::usePreset(KisPaintOpPresetSP r)
{
    // Every brush pick of ours goes through here. While erasing, the brush picked is the eraser's own brush
    // (the eraser and the pen keep separate brushes) and erasing stays on: Krita switches eraser mode off
    // when a brush is loaded.
    if (!view() || !r) return;
    const bool erasing = checked(QStringLiteral("erase_action"));
    activatePreset(m_vm, r);
    if (erasing) {
        setSetting(QStringLiteral("eraser_preset"), r->name());
        auto again = [this]() {
            if (!checked(QStringLiteral("erase_action"))) act(QStringLiteral("erase_action"));
            if (strip) strip->syncEraser();
            toolChangedSoon();
        };
        again();
        QTimer::singleShot(60, this, again);
    }
    snapshotBrush();
}

void Controller::eraserButton()
{
    // the top bar's Eraser: the brush tool in eraser mode, a second tap goes back to the pen brush
    if (currentTool() != BRUSH) {
        act(BRUSH);
        if (!checked(QStringLiteral("erase_action"))) eraserTapped();
    } else {
        eraserTapped();
    }
    if (docksMgr) docksMgr->closeUnpinned();
    if (strip) strip->syncEraser();
    toolChangedSoon();
}

void Controller::eraserMenu(QWidget *button)
{
    // long press on the Eraser (user 12-22): straight to all the brushes, in eraser mode; the brush picked
    // there becomes the eraser's own brush
    if (!button) return;
    if (currentTool() != BRUSH) act(BRUSH);
    if (!checked(QStringLiteral("erase_action"))) eraserTapped();
    if (strip) strip->syncEraser();
    toolChangedSoon();
    openLibrary();
}

void Controller::eraserSameBrush()
{
    setSetting(QStringLiteral("eraser_preset"), QString());
    const QString paint = checked(QStringLiteral("erase_action")) ? setting(QStringLiteral("paint_preset")) : QString();
    setEraser(true, paint);
    flash(QStringLiteral("Erasing with the current brush"));
}

// ================================================================ ColorDrop

void Controller::colorDrag(const QPoint &gpos)
{
    if (!dropDot || !host) return;
    if (dropDot->isHidden()) {               // style and raise once: doing it on every move lags
        const QColor col = fgColor(m_vm);
        dropDot->setStyleSheet(QStringLiteral("background: %1; border: 2px solid white; border-radius: 17px;")
                                   .arg(col.name()));
        dropDot->show();
        dropDot->raise();
    }
    dropDot->move(host->mapFromGlobal(gpos) - QPoint(17, 40));
}

void Controller::colorDrop(const QPoint &gpos)
{
    if (dropDot) dropDot->hide();
    if (!view() || !qwin) return;
    const QPoint target = gpos - QPoint(0, 23);
    for (QWidget *w : canvasWidgets(qwin)) {
        if (!w->isVisible()) continue;
        const QPoint local = w->mapFromGlobal(target);
        if (!w->rect().contains(local)) continue;
        KisNodeSP node = activeNode();
        if (!node || blocked(node)) return;
        const QString prev = currentTool();
        noteColor();
        act(FILL);
        QPointer<QWidget> pw(w);
        QTimer::singleShot(150, this, [this, pw, local, prev]() {
            if (!pw) return;
            // A pen tap, not mouse events: Krita ignores the mouse while a pen is near the screen,
            // which is always the case when the drag was done with a pen.
            const QPointF lp(local);
            const QPointF gp(pw->mapToGlobal(local));
            QTabletEvent press(QEvent::TabletPress, lp, gp, QTabletEvent::Stylus, QTabletEvent::Pen, 0.8, 0, 0, 0.0,
                               0.0, 0, Qt::NoModifier, 0, Qt::LeftButton, Qt::LeftButton);
            QApplication::sendEvent(pw, &press);
            QTabletEvent release(QEvent::TabletRelease, lp, gp, QTabletEvent::Stylus, QTabletEvent::Pen, 0.0, 0, 0,
                                 0.0, 0.0, 0, Qt::NoModifier, 0, Qt::LeftButton, Qt::NoButton);
            QApplication::sendEvent(pw, &release);
            if (!prev.isEmpty() && prev != FILL) {
                QTimer::singleShot(500, this, [this, prev]() {
                    act(prev);
                    toolChangedSoon();
                });
            }
            flash(QStringLiteral("Filled"), QStringLiteral("Undo"), []() { act(QStringLiteral("edit_undo")); });
        });
        return;
    }
}

// ================================================================ canvas gestures

bool Controller::canvasRotation(qreal *deg) const
{
    KisView *v = view();
    if (!v || !v->canvasController()) return false;
    *deg = v->canvasController()->rotation();
    return true;
}

void Controller::showAngle()
{
    qreal r = 0;
    if (!canvasRotation(&r) || !m_hasAngle0) return;
    if (qAbs(r - m_angle0) > 1.0) flash(QStringLiteral("%1°").arg(angleText(r)), QString(), nullptr, true);
}

void Controller::snapRotation()
{
    qreal r = 0;
    if (!canvasRotation(&r) || !m_hasAngle0 || qAbs(r - m_angle0) < 1.0) return;
    const qreal nearest = std::round(r / 45.0) * 45.0;
    if (qAbs(r - nearest) > 0.01 && qAbs(r - nearest) <= 5.0) {
        KisView *v = view();
        v->canvasController()->rotateCanvas(nearest - r);
        flash(QStringLiteral("%1°").arg(angleText(nearest)), QString(), nullptr, true);
    }
}

void Controller::stepFrames(int n)
{
    KisImageSP img = image();
    if (img && m_animated) {
        setCurTime(img, qMax(0, curTime(img) + n));
        flash(QStringLiteral("Frame %1").arg(curTime(img)), QString(), nullptr, true);
    }
}

void Controller::selectLayerAt(const QPointF &pos)
{
    KisView *v = view();
    QPoint pt;
    if (!v || !imagePoint(v, pos, &pt)) return;
    KisImageSP img = v->image();
    if (!img) return;
    for (const auto &nd : walkNodes(img->root())) {
        KisNodeSP n = nd.first;
        if (n->visible() && opaqueAt(n, pt.x(), pt.y())) {
            setActiveNode(n);
            flash(QStringLiteral("Layer: %1").arg(n->name()), QString(), nullptr, true);
            if (layers && !layers->isHidden()) layers->refresh(true);
            return;
        }
    }
}

// ================================================================ eyedropper, size preview, canvas

void Controller::startSampling(bool oneshot)
{
    const QString cur = currentTool();
    if (cur != SAMPLER) m_prevTool = cur;
    act(SAMPLER);
    sampling = oneshot ? QStringLiteral("oneshot") : QStringLiteral("hold");
    flash(oneshot ? QStringLiteral("Eyedropper: touch the canvas") : QStringLiteral("Eyedropper while you hold"));
}

void Controller::stopSampling()
{
    sampling.clear();
    // another tool picked in the meantime stays
    const QString cur = currentTool();
    if (!m_prevTool.isEmpty() && m_prevTool != SAMPLER && (cur == SAMPLER || cur.isEmpty())) act(m_prevTool);
    m_prevTool.clear();
    toolChangedSoon();
}

void Controller::canvasReleased()
{
    if (!active) return;
    if (docksMgr) docksMgr->unfade();
    thumbDirty = ticks + 2;
    if (onion) onion->edited();
    if (sampling == QLatin1String("oneshot")) {
        QTimer::singleShot(60, this, [this]() { stopSampling(); });
    }
}

void Controller::canvasPressed()
{
    // a tap elsewhere closes what is not pinned
    if (!active) return;
    m_hasAngle0 = canvasRotation(&m_angle0);
    if (wheel && wheel->sets) wheel->sets->hide();
    if (ref) ref->stopPick();                   // a touch outside the reference window ends its eyedropper
    if (colors && !colors->isHidden() && !colors->pin->isChecked()) colors->hide();   // a picker: "done"
    if (tools && tools->fan) tools->fan->hide();
    if (popup) popup->hide();
    noteColor();
    if (wheel && !wheel->isHidden() && settingBool(QStringLiteral("wheel_autoclose"), true)) setWheelOpen(false);
    if (layers && !layers->isHidden() && !layers->pinned) showLayers(false);
    if (layers) {
        if (layers->blend) layers->blend->hide();
        if (layers->actions) layers->actions->hide();
    }
    if (library && !library->isHidden()) library->closeLibrary();
    for (QWidget *w : std::initializer_list<QWidget *>{picker, settings, pad, acts}) {
        if (w) w->hide();
    }
    if (docksMgr) docksMgr->closeUnpinned();
}

void Controller::sizePreview(qreal px)
{
    if (!preview) return;
    if (px < 0) {
        preview->hide();
        return;
    }
    qreal scale = 1.0;
    if (KisCanvas2 *cv = canvas()) {
        const QTransform t = cv->coordinatesConverter()->imageToWidgetTransform();
        const qreal a = QLineF(t.map(QPointF(0, 0)), t.map(QPointF(100, 0))).length();
        if (a > 0) scale = a / 100.0;
    }
    preview->showSize(px * scale);
}

void Controller::quickMenu(const QPoint &gpos)
{
    if (!host) return;
    QMenu *m = touchMenu(new QMenu(host));
    m->setAttribute(Qt::WA_DeleteOnClose, true);
    const char *const items[][3] = {{"cut", "Cut", "edit_cut"}, {"copy", "Copy", "edit_copy"},
                                    {"copym", "Copy merged", "copy_merged"}, {"paste", "Paste", "edit_paste"},
                                    {"pastenew", "Paste as new image", "paste_new"},
                                    {"dup", "Duplicate layer", "duplicatelayer"}, {"empty", "Clear", "clear"},
                                    {"selectall", "Select all", "select_all"}, {"deselect", "Deselect", "deselect"}};
    for (const auto &it : items) {
        const QString a = QString::fromLatin1(it[2]);
        if (has(a)) m->addAction(icon(QString::fromLatin1(it[0])), QString::fromLatin1(it[1]), this, [a]() { act(a); });
    }
    m->exec(gpos);
}

void Controller::toolOptions()
{
    if (docksMgr) docksMgr->toggle(QStringLiteral("sharedtooldocker"));
}

void Controller::lassoChanged()
{
    if (row) row->refreshLasso();
    relayout();
}

void Controller::raisePanels()
{
    // panels stay above the lasso outline
    for (QWidget *w : allWidgets()) {
        if (!w->isHidden() && w != preview && w != ref) w->raise();
    }
    if (ref && !ref->isHidden() && top) ref->stackUnder(top);
}

void Controller::toolChangedSoon()
{
    QTimer::singleShot(80, this, [this]() { syncTool(); });
}

void Controller::syncTool()
{
    if (!active || !tools || !top || !row) return;
    const QString tool = currentTool();
    tools->sync(effectiveTool(tool));
    top->syncTools(tool, checked(QStringLiteral("erase_action")));
    // the text tool: its options (font, size, bold, colour...) are Krita's "Text Properties" docker; it opens
    // with the tool and goes away with it
    if (tool != m_textToolPrev) {
        const QString was = m_textToolPrev;
        m_textToolPrev = tool;
        if (tool == QLatin1String("SvgTextTool")) {
            if (docksMgr) docksMgr->open(QStringLiteral("TextProperties"));
        } else if (was == QLatin1String("SvgTextTool")) {
            QDockWidget *dk = findDock(QStringLiteral("TextProperties"));
            if (dk && !dk->isHidden() && docksMgr && !docksMgr->pinned(QStringLiteral("TextProperties"))) {
                docksMgr->close(dk);
            }
        }
    }
    if (tool != QLatin1String("KritaTransform/KisToolMove") && tool != QLatin1String("KisToolTransform") && dpad
        && !dpad->isHidden()) {
        dpad->hide();
    }
    const QString old = row->kind;
    row->setTool(tool);
    if (row->kind != old) relayout();
}

bool Controller::isDrawing() const
{
    return watch && watch->drawing;
}

// ================================================================ settings

void Controller::reloadBrushes()
{
    if (library) library->reload();
    if (wheel) wheel->reloadSlots();
}

void Controller::resetSlots()
{
    if (wheel) wheel->resetSet();
}

void Controller::resetPositions()
{
    for (const QString &key : PLACEABLE) {
        setSetting(key + QStringLiteral("_pos"), QString());
        if (QWidget *w = placeable(key)) setPlaced(w, false);
    }
    setSetting(QStringLiteral("dock_geo"), QStringLiteral("{}"));
    setSetting(QStringLiteral("lib_size"), QString());
    relayout(true);
}

// ================================================================ layout

bool Controller::eventFilter(QObject *obj, QEvent *ev)
{
    if (!active) return false;
    if (ev->type() == QEvent::Show) {
        for (const QPointer<QWidget> &w : m_guarded) {
            if (w == obj) {
                m_dirty = true;          // Krita is bringing it back: the next tick decides
                break;
            }
        }
    }
    if (obj == qwin && ev->type() == QEvent::Close) {
        requestExit();                   // restore the normal layout before Krita saves the window state
    } else if (obj == host && ev->type() == QEvent::Resize) {
        relayout();
    }
    return false;
}

bool Controller::timelineVisible() const
{
    if (!doc()) return false;
    const QString show = setting(QStringLiteral("timeline_show"), QStringLiteral("auto"));
    return show == QLatin1String("on") || (show == QLatin1String("auto") && m_animated);
}

void Controller::relayout(bool reset)
{
    if (m_widgets.isEmpty() || !host || !top || !strip || !tools || !timeline || !row || !layers || !tabs || !puck
        || !library || !ref || !settings || !corner || !mods || !gallery) {
        return;
    }
    const int W = host->width(), H = host->height();
    const bool mir = mirrored();
    auto X = [W, mir](int x, int w) {
        // left-handed layout: everything that sits against one side goes to the other
        return mir ? W - x - w : x;
    };
    top->setLayoutDirection(mir ? Qt::RightToLeft : Qt::LeftToRight);
    top->setGeometry(6, 6, W - 12, top->sizeHint().height());
    corner->adjustSize();
    corner->move(X(W - corner->width() - 6, corner->width()), 6);
    const int y0 = top->height() + 14;

    const bool tlOn = timelineVisible();
    Timeline *tl = timeline;
    FlipBox *fb = tl->flip;
    const bool tlShown = tlOn && tl->state != TL_HIDDEN;
    tl->setVisible(tlShown);
    fb->setVisible(tlOn);
    if (!tlShown && tl->onionPanel) tl->onionPanel->hide();
    fb->adjustSize();
    const int tlH = tlShown ? tl->preferredHeight() : 0;
    const bool fbDocked = tlOn && !fb->floating();
    const bool tlDocked = tlShown && !tl->floating();
    int dockH = qMax(tlDocked ? tlH : 0, fbDocked ? fb->height() : 0);
    // a narrow screen: beside the play box the timeline's buttons would lie on each other, so the box goes on top
    const int barMin = (tl->bar && tl->bar->layout()) ? tl->bar->layout()->minimumSize().width() : 0;
    const bool stacked = tlDocked && fbDocked && W - fb->width() - 6 - 2 * MARGIN < barMin + 20;
    if (stacked) dockH = tlH + 6 + fb->height();
    // the bottom bar stays at the very bottom of the screen; a docked timeline rises above it
    row->setVisible(!clean && row->itemCount() > 0);
    row->adjustSize();
    const int rowH = !row->isHidden() ? row->height() : 0;
    const int base = H - MARGIN - (rowH ? rowH + 6 : 0);     // the bottom edge of the timeline band
    const int bottom = dockH ? base - (dockH + 6) : H - MARGIN;

    const int avail = bottom - y0;
    int sh = qMax(int(280 * sizes().scale), qMin(strip->preferredHeight(), avail));
    strip->fit(sh);
    if (!tools->isHidden() && !clean) {
        // the side strip and the tools column start at the same height; the strip stretches to the tools' height
        tools->fit(qMax(200, avail));
        sh = qMax(sh, qMin(tools->fullHeight(), avail));
    }
    strip->fit(sh);
    strip->setGeometry(X(MARGIN, strip->width()), y0, strip->width(), sh);
    int x = MARGIN + (!clean ? strip->width() + 6 : 0);
    if (!mods->isHidden()) {
        mods->adjustSize();
        mods->move(X(x, mods->width()), y0);
        x += mods->width() + 6;
    }
    tools->fit(qMax(200, avail));
    tools->setGeometry(X(x, tools->width()), y0, tools->width(), qMin(tools->fullHeight(), qMax(200, avail)));
    const int left = x + (!tools->isHidden() ? tools->width() + 6 : 0);

    int right = W - MARGIN;
    freeLeft = mir ? MARGIN : left;              // first x not covered by the strips on the left
    tabs->move(X(right - tabs->width(), tabs->width()), y0 + 10);
    if (tabs->count() > 0) right -= tabs->width() + 6;

    const int lw = layers->width();
    const int lh = qMax(240, qMin(layers->wantedH, avail));
    layers->resize(lw, lh);
    if (placed(layers) && !reset) {
        keepInside(layers, layers->pos());
    } else {
        layers->move(X(right - lw, lw), y0);
        if (!layers->isHidden()) right -= lw + 8;
    }

    const int rw = qMin(row->sizeHint().width(), right - left);
    const int ry = H - MARGIN - row->height();
    if (!row->kind.isEmpty() && settingBool(QStringLiteral("row_collapsed"), false)) {
        row->setGeometry(X(left, rw), ry, rw, row->height());
    } else {
        row->setGeometry(X(left + qMax(0, (right - left - rw) / 2), rw), ry, rw, row->height());
    }
    if (tlShown && tl->floating()) {             // the pair moves together: play box, then timeline
        fb->move(X(MARGIN, fb->width()), fb->y());
        const int tw = qMax(420, qMin(1400, W - 2 * MARGIN - fb->width() - 6));
        tl->resize(tw, tlH);
        QPoint sp;
        if (!tl->savedPos(&sp)) sp = QPoint(MARGIN + fb->width() + 6, H - tlH - MARGIN - 80);
        keepInside(tl, sp);
        if (tl->x() < MARGIN + fb->width() + 6) tl->move(MARGIN + fb->width() + 6, tl->y());
        fb->move(tl->x() - fb->width() - 6, qMax(0, qMin(H - fb->height(), tl->y() + tl->height() - fb->height())));
        const int topY = qMin(tl->y(), fb->y());
        const QRect band(fb->x(), topY, tl->x() + tl->width() - fb->x(),
                         qMax(tl->y() + tl->height(), fb->y() + fb->height()) - topY);
        if (row->isVisible() && row->geometry().intersects(band)) {
            row->move(row->x(), qMax(y0, topY - row->height() - 6));
        }
    } else if (tlOn) {
        int x0 = MARGIN;
        if (stacked) {
            fb->move(X(MARGIN, fb->width()), base - tlH - 6 - fb->height());
        } else if (fbDocked || tlShown) {
            fb->move(X(MARGIN, fb->width()), base - fb->height());
            x0 = MARGIN + fb->width() + 6;
        } else {
            QPoint fp;
            if (!parsePoint(setting(QStringLiteral("flip_pos")), &fp)) fp = fb->pos();
            keepInside(fb, fp);
        }
        if (tlShown) {
            const int tw = qMax(420, W - MARGIN - x0);
            tl->setGeometry(X(x0, tw), base - tlH, tw, tlH);
        }
    }
    top->clapper->setChecked(tlOn);

    const int freeBottom = (dockH ? qMin(ry, base - dockH) : ry) - 8;
    if (reset) setSetting(QStringLiteral("wheel_anchor"), QString());
    m_wheelDefault = QPoint(X(right - puck->width() / 2 - 16, 0), freeBottom - puck->height() / 2);
    m_wheelDefaultSet = true;
    placeWheel();
    // the closed wheel steps up off the timeline (its saved spot stays as it is)
    if (tlShown && !puck->isHidden() && puck->geometry().intersects(tl->geometry())) {
        puck->move(puck->x(), qMax(y0, tl->y() - puck->height() - 6));
    }
    const QSize lib = library->preferredSize(W, avail);
    library->resize(lib);
    if (!placed(library) || reset) {
        // drops down from the brush button, like a popover
        QWidget *b = top->brushBtn;
        const int bx = b->mapTo(top, QPoint(b->width() / 2, 0)).x() + top->x() - lib.width() / 2;
        library->move(qMax(mir ? MARGIN : left, qMin(bx, W - lib.width() - 12)), y0 + 6);
    } else {
        keepInside(library, library->pos());
    }
    if (!placed(ref) || reset) {
        ref->move(X(left + 10, ref->width()), y0 + 10);
    } else {
        keepInside(ref, ref->pos());
    }
    settings->setGeometry(X(W - settings->width() - MARGIN, settings->width()), y0, settings->width(), H - y0 - MARGIN);
    for (QWidget *w : allWidgets()) {
        if (!w->isHidden() && w != pill && w != preview && w != ref) w->raise();
    }
    if (!ref->isHidden()) ref->stackUnder(top);         // the reference window stays under the tools and layers
    if (!gallery->isHidden()) gallery->setGeometry(host->rect());
    for (QWidget *w : std::initializer_list<QWidget *>{wheel, library, layers->blend, layers->actions.data(), picker,
                                                       settings, acts, corner, dpad, gallery, newdoc, brushEditor, pad}) {
        if (w && !w->isHidden()) w->raise();
    }
}

bool Controller::isBlockedText(const QString &text) const
{
    // Words that mean "this did not happen / you must do something first". Those toasts always show;
    // plain confirmations ("Merged down", "Brush saved") only show when the setting "info_toasts" is on.
    static const QRegularExpression re(
        QStringLiteral("could not|can't|cannot|not ready|not installed|not in krita|has no |there is no |no free|"
                       "no earlier|no keyframe|no smudge|no pen button|nothing was|needs |works on|works in|"
                       "unlock|is locked|open a picture|bring the shape|choose brushes|pick move|first|"
                       "stays open|tap the picture|tap points|use krita|neighbouring"),
        QRegularExpression::CaseInsensitiveOption);
    return re.match(text).hasMatch();
}

void Controller::flash(const QString &text, const QString &button, std::function<void()> callback, bool always)
{
    // Toast. Shown when it explains a blocked action, carries an Undo button, is a live readout (always), or
    // the user turned on "Show confirmations".
    if (!pill) return;
    if (always || callback || isBlockedText(text) || settingBool(QStringLiteral("info_toasts"), false)) {
        pill->flash(text, button, callback);
    }
}

// ================================================================ sync with Krita

void Controller::syncWheel(bool force)
{
    if (colors && !colors->isHidden()) colors->sync();
    KisCanvasResourceProvider *r = rp();
    if (!view() || !r || !wheel || !(!wheel->isHidden() || force)) return;
    KisPaintOpPresetSP p = r->currentPreset();
    wheel->sync(r->size(), r->opacity(), fgColor(m_vm), p ? p->name() : QString());
}

void Controller::keepClean()
{
    // Krita brings its own menus, toolbars and dockers back (leaving the start page, opening a picture), so
    // hiding them once is not enough. Floating dockers also step aside while the gallery is open. Runs only
    // when one of them is shown or the gallery opens or closes.
    m_dirty = false;
    m_covered = gallery && !gallery->isHidden();
    for (int i = m_guarded.size() - 1; i >= 0; --i) {
        QWidget *w = m_guarded[i];
        if (!w) {
            m_guarded.removeAt(i);
            continue;
        }
        auto *d = qobject_cast<QDockWidget *>(w);
        if (w->isHidden() || (d && d->isFloating())) continue;
        w->hide();
    }
    for (const QPointer<QWidget> &w : m_guarded) {
        auto *d = qobject_cast<QDockWidget *>(w.data());
        if (m_covered && d && d->isFloating() && !d->isHidden()) {
            m_parked << d;
            d->hide();
        }
    }
    if (!m_covered && !m_parked.isEmpty()) {
        for (const QPointer<QDockWidget> &d : m_parked) {
            if (d) d->show();
        }
        m_parked.clear();
    }
}

// ================================================================ one picture at a time

void Controller::newPicture(KisDocument *d, const QString &uid)
{
    // A picture Krita opened by itself (double click on a file, Ctrl+O, Ctrl+N): it must not stay behind the
    // gallery or the new-canvas panel, and the one before it is closed like from the gallery.
    if (m_closing) return;       // keepOne is showing the old ones one by one to close them
    m_seen.insert(uid);
    if (gallery) gallery->hide();
    if (newdoc) newdoc->hide();
    keepOne(d);
}

void Controller::closeDeleted(const QString &path)
{
    // close a picture whose file was just deleted, without saving it
    auto *w = qobject_cast<KisMainWindow *>(qwin);
    QMdiArea *area = qwin ? qwin->findChild<QMdiArea *>() : nullptr;
    if (!w || !area) return;
    const QString want = QFileInfo(path).absoluteFilePath();
    for (KisView *v : windowViews(qwin)) {
        KisDocument *d = v->document();
        if (!d || d->path().isEmpty() || QFileInfo(d->path()).absoluteFilePath() != want) continue;
        stopPlayback(v);
        d->setModified(false);
        if (QMdiSubWindow *sub = subWindowOf(v)) sub->close();
    }
}

void Controller::keepOne(KisDocument *keep)
{
    // Like Procreate: close the other pictures, saving changed ones first. Nothing unsaved is closed. Each
    // picture's window is closed (closing only the document would leave the window behind).
    if (!keep || !settingBool(QStringLiteral("one_picture"), true)) return;
    auto *w = qobject_cast<KisMainWindow *>(qwin);
    QMdiArea *area = qwin ? qwin->findChild<QMdiArea *>() : nullptr;
    if (!w || !area) return;
    KisView *mine = nullptr;
    for (KisView *v : windowViews(qwin)) {
        if (v->document() == keep) {
            mine = v;
            break;
        }
    }
    if (!mine || m_closing) return;
    for (KisView *v : windowViews(qwin)) m_seen.insert(docKey(v->document()));
    m_closing = true;
    closeOthers(keep);
    m_closing = false;
    showView(w, mine);
}

void Controller::notePlayed()
{
    KisDocument *d = doc();
    if (active && d) m_played.insert(docKey(d));
}

void Controller::stopPlayback(KisView *v)
{
    // Krita crashes when a picture is closed whose animation was played (also when it is paused): its player
    // has to be stopped first. That works on the picture in front, so it is best called before another one is
    // opened; later (v) the old one has to be brought to the front for a moment.
    KisDocument *d = v ? v->document() : doc();
    const QString uid = d ? docKey(d) : QString();
    if (uid.isEmpty() || !m_played.contains(uid)) return;
    m_played.remove(uid);
    auto *w = qobject_cast<KisMainWindow *>(qwin);
    KisView *front = (v && w) ? w->activeView() : nullptr;
    if (v && w) showView(w, v);
    act(QStringLiteral("stop_playback"));
    if (front && w) showView(w, front);
}

void Controller::closePicture()
{
    // Krita's own Close, safe for a picture whose animation was played
    stopPlayback();
    act(QStringLiteral("file_close"));
}

void Controller::closeOthers(KisDocument *keep)
{
    auto *w = qobject_cast<KisMainWindow *>(qwin);
    QMdiArea *area = qwin ? qwin->findChild<QMdiArea *>() : nullptr;
    if (!w || !area) return;
    QPointer<KisView> mine;
    for (KisView *v : windowViews(qwin)) {
        if (v->document() == keep) mine = v;
    }
    if (!mine) return;
    QList<QPointer<KisView>> all;
    for (KisView *v : windowViews(qwin)) all << v;
    for (const QPointer<KisView> &v : all) {
        if (!v || !mine) continue;
        KisDocument *d = v->document();
        if (!d || d == keep) continue;
        stopPlayback(v);
        if (d->isModified() && !autosave(d)) {
            QString name = docName(d);
            if (name.isEmpty()) name = QStringLiteral("Untitled");
            flash(QStringLiteral("'%1' could not be saved, so it stays open").arg(name));
            continue;
        }
        // A window that is still closing cannot be shown again, and whatever is in front would be closed in
        // its place. So the kept picture's window is never closed, and each other one is found by its view.
        QMdiSubWindow *keepWindow = subWindowOf(mine);
        QMdiSubWindow *sub = subWindowOf(v);
        if (sub && sub != keepWindow && !d->isModified()) sub->close();
    }
}

bool Controller::autosave(KisDocument *d)
{
    // Save a .kra in place; anything else gets a new .kra in the gallery folder (the original file is never
    // overwritten or flattened).
    if (!d) return false;
    QString path = d->path();
    const bool inPlace = path.toLower().endsWith(QLatin1String(".kra"));
    if (!inPlace) {
        const QString stem = path.isEmpty()
                                 ? QDateTime::currentDateTime().toString(QStringLiteral("'Untitled 'yyyy-MM-dd HH.mm.ss"))
                                 : QFileInfo(path).completeBaseName();
        const QString folder = gallery ? gallery->folder() : QDir::homePath();
        QDir().mkpath(folder);
        path = QDir(folder).filePath(stem + QStringLiteral(".kra"));
        int n = 2;
        while (QFileInfo::exists(path)) {
            path = QDir(folder).filePath(QStringLiteral("%1 %2.kra").arg(stem).arg(n));
            ++n;
        }
    }
    d->setFileBatchMode(true);
    if (d->image()) d->image()->waitForDone();
    bool ok = false;
    if (inPlace) {
        ok = d->save(true, nullptr);
    } else {
        d->setPath(path);
        ok = d->saveAs(path, KisMimeDatabase::mimeTypeForFile(path, false).toLatin1(), true);
    }
    d->waitForSavingToComplete();
    if (d->image()) d->image()->waitForDone();
    d->setFileBatchMode(false);
    return ok && QFileInfo(path).size() > 0;
}

void Controller::layerBubble(KisDocument *d)
{
    // switching to another layer (with the layers panel closed) shows its name for a moment
    if (!d) return;
    KisNodeSP n = activeNode();
    if (!n) return;
    const QString docId = docKey(d), nodeId = nid(n);
    const bool had = m_lastLayerSet;
    const QString beforeDoc = m_lastLayerDoc, beforeNode = m_lastLayerNode;
    m_lastLayerDoc = docId;
    m_lastLayerNode = nodeId;
    m_lastLayerSet = true;
    if (!had || beforeDoc != docId || beforeNode == nodeId) return;
    if (layers && layers->isHidden() && settingBool(QStringLiteral("layer_bubble"), true)) {
        flash(n->name(), QString(), nullptr, true);
    }
}

void Controller::tick()
{
    if (!active || !top || !strip) return;
    ++ticks;
    snapshotBrush();
    if (ticks % 20 == 0 && !(watch && watch->drawing)) {     // Krita's colour scheme was changed: look again
        const QPalette pal = QApplication::palette();
        const QString sig = pal.color(QPalette::Window).name() + pal.color(QPalette::WindowText).name();
        if (!m_palSig.isEmpty() && m_palSig != sig) {
            m_palSig = sig;
            rebuild();
            return;
        }
        m_palSig = sig;
    }
    if (m_dirty || m_covered != (gallery && !gallery->isHidden())) keepClean();
    if (watch && watch->drawing) {      // leave Krita alone while a stroke is being drawn
        if (QApplication::mouseButtons() != Qt::NoButton || ticks % 20) return;
        watch->drawing = false;
    }
    const bool perf = settingBool(QStringLiteral("performance"), false);
    KisView *v = view();
    KisDocument *d = v ? v->document() : nullptr;
    // While the animation plays, leave Krita all the time it needs: only the timeline cursor moves (its own
    // fast timer, which also notices playback: see Timeline::showFrame).
    if (timeline && timeline->playing) m_playSeen = ticks;
    if (m_playSeen && ticks - m_playSeen <= 3) return;
    if (ticks % 10 == 1) {
        const bool anim = d && docIsAnimated(d);
        if (anim != m_animated) {
            m_animated = anim;
            relayout();
        }
    }
    const QColor col = v ? fgColor(m_vm) : top->colorBtn->color();
    KisCanvasResourceProvider *r = rp();
    if (v && r) {
        const qreal size = r->size(), op = r->opacity();
        KisPaintOpPresetSP p = r->currentPreset();
        const QString presetName = p ? p->name() : QString();
        QDoubleSpinBox *liq = row ? row->liquifySizeSpin() : nullptr;
        if (!strip->size->dragging() && !strip->opacity->dragging()) strip->sync(liq ? liq->value() : size, op);
        const bool off = !brushHas(presetName, QStringLiteral("opacity"));
        if (puck && wheel && off != puck->opOff) {
            puck->opOff = off;
            wheel->opOff = off;
            puck->update();
            wheel->update();
        }
        if (puck) puck->sync(size, op, col);
        syncWheel();
        if (!m_lastPresetSet || presetName != m_lastPreset) {
            applyPressure();
            strip->syncMarks();
        }
        if (m_lastPresetSet && presetName != m_lastPreset) {
            if (library) library->noteRecent(presetName);
            flash(QStringLiteral("%1   ·   %2   ·   %3%").arg(presetName, fmtSize(size)).arg(qRound(op * 100)),
                  QString(), nullptr, true);
        }
        if (!presetName.isEmpty() && (!m_lastPresetSet || presetName != m_lastPreset)) {
            if (presetEngine(presetName) == QLatin1String("colorsmudge")) {
                setSetting(QStringLiteral("smudge_preset"), presetName);
            } else if (!checked(QStringLiteral("erase_action"))) {
                setSetting(QStringLiteral("paint_preset"), presetName);
            }
        }
        m_lastPreset = presetName;
        m_lastPresetSet = true;
        // recent colours: a colour that stayed for ~0.5 s
        if (col != m_lastCol) {
            m_lastCol = col;
            m_lastColT = ticks;
        } else if (ticks - m_lastColT == 3 && wheel) {
            wheel->pushRecent(col);
        }
    }
    const QString tool = currentTool();
    if (!m_lastToolSet || tool != m_lastTool || ticks % 4 == 0) {
        m_lastTool = tool;
        m_lastToolSet = true;
        syncTool();
        if (row) {
            row->syncChecks();
            row->syncSliders();
        }
    }
    if (!active || !top) return;            // a sync above may have rebuilt or left the mode
    top->sync(d, col, m_animated);
    layerBubble(d);
    if (measure) measure->follow();
    if (onion) onion->follow();
    if (gradient) gradient->follow(tool);
    // the gallery is the start screen: it opens by itself when no picture is open
    if (!d) {
        if (!m_galleryAuto && gallery && gallery->isHidden() && settingBool(QStringLiteral("gallery_start"), true)) {
            m_galleryAuto = true;
            openGallery();
        }
    } else {
        m_galleryAuto = false;
    }
    const bool tlOn = timelineVisible();
    if (timeline && tlOn != !timeline->flip->isHidden()) relayout();
    if (timeline && tlOn && ticks % (perf ? 6 : 2) == 0) timeline->sync();
    if (layers && !layers->isHidden() && d) {
        if (m_thumbAll && ticks >= m_thumbAll) {
            m_thumbAll = thumbDirty = 0;
            layers->refresh(true, true);
        } else if (thumbDirty && ticks >= thumbDirty) {
            // only the layer that was just painted on gets a new thumbnail
            thumbDirty = 0;
            if (KisNodeSP n = activeNode()) {
                if (layers->list) layers->list->thumbs.remove(nid(n));
                layers->refresh(true);
            }
        } else if (ticks % (perf ? 10 : 4) == 0) {
            layers->refresh();
        }
    }
    // new canvases appear when documents are opened; looking for them is slow, so not every tick
    const QString uid = d ? docKey(d) : QString();
    const QString key = d ? QStringLiteral("%1|%2|%3|%4|%5")
                                .arg(d->path(), docName(d))
                                .arg(d->image() ? d->image()->width() : 0)
                                .arg(d->image() ? d->image()->height() : 0)
                                .arg(uid)
                          : QString();
    if (!uid.isEmpty() && !m_seen.contains(uid)) newPicture(d, uid);
    if (!m_docKeySet || key != m_docKey || ticks % 60 == 0) {
        if ((!m_docKeySet || m_docKey.isEmpty()) && !key.isEmpty() && settingBool(QStringLiteral("fullscreen"), true)
            && qwin && !qwin->isFullScreen()) {
            qwin->showFullScreen();
        }
        m_docKey = key;
        m_docKeySet = true;
        if (watch && qwin) watch->attach(qwin);
    }
    if (d && !m_hadDoc) m_fullScreenRetries = 0;
    m_hadDoc = d != nullptr;
#ifdef Q_OS_ANDROID
    // Android brings its status and navigation bars back when a dialog (e.g. New Image) closes, while Qt still
    // believes the window is full screen: ask again. A few tries only, so a refusal cannot flicker.
    QMainWindow *q = qwin;
    if (ticks % 10 == 0 && q && q->screen() && settingBool(QStringLiteral("fullscreen"), true)
        && !QApplication::activeModalWidget()) {
        const bool covered = q->height() < q->screen()->size().height() - 4;
        if (covered && m_fullScreenRetries < 3) {
            ++m_fullScreenRetries;
            qInfo().noquote() << QString("TabletMode: full screen again (window %1x%2)").arg(q->width()).arg(q->height());
            q->setWindowState(q->windowState() & ~Qt::WindowFullScreen);
            q->showFullScreen();
        } else if (!covered) {
            m_fullScreenRetries = 0;
        }
    }
#endif
}

}
