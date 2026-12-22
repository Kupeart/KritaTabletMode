/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmActions.h"
#include "TmController.h"
#include "TmDocks.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmLayers.h"
#include "TmReference.h"
#include "TmSettings.h"
#include "TmTimeline.h"
#include "TmTopBar.h"

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QScrollArea>
#include <QScroller>
#include <QSizePolicy>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

#include <KisDocument.h>
#include <KisView.h>
#include <kis_canvas_controller.h>
#include <kis_coordinates_converter.h>
#include <kis_image.h>
#include <kis_image_animation_interface.h>
#include <KoZoomMode.h>

namespace Tm {

namespace {
const QList<QPair<QString, QString>> TABS = {{"file", "File"}, {"edit", "Edit"}, {"image", "Image"},
                                             {"view", "View"}, {"anim", "Animation"}, {"settings", "Settings"}};
// the Krita menus of "All Krita menus…" (the last row of Settings): menu-bar key, title
const QList<QPair<QString, QString>> KRITA_MENUS = {
    {"file", "File"}, {"edit", "Edit"}, {"view", "View"}, {"image", "Image"}, {"layer", "Layer"},
    {"select", "Select"}, {"filter", "Filter"}, {"tools", "Tools"}, {"settings", "Settings"},
    {"window", "Window"}, {"help", "Help"}};
}

ActionsPanel::ActionsPanel(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmActions");
    tab = setting("actions_tab", "file");
    for (const auto &t : TABS) m_tabOrder << t.first;
    if (!m_tabOrder.contains(tab)) tab = "file";
    QVBoxLayout *outer = new QVBoxLayout(this);
    outer->setContentsMargins(8, 8, 8, 8);
    outer->setSpacing(6);
    QHBoxLayout *head = new QHBoxLayout();
    head->setSpacing(4);
    for (const auto &t : TABS) {
        TextButton *b = new TextButton(t.second, t.second, nullptr, qMax(34, sizes().btn - 6));
        b->setObjectName("tmActionsTab_" + t.first);
        b->setCheckable(true);
        b->setMinimumWidth(b->fontMetrics().horizontalAdvance(t.second) + 26);
        const QString key = t.first;
        connect(b, &QToolButton::clicked, this, [this, key] { showTab(key); });
        head->addWidget(b);
        m_tabBtns[key] = b;
    }
    outer->addLayout(head);
    m_area = new QScrollArea();
    m_area->setWidgetResizable(true);
    m_area->setFrameShape(QFrame::NoFrame);
    m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_area->setStyleSheet("QScrollArea { background: transparent; }");
    QScroller::grabGesture(m_area->viewport(), QScroller::TouchGesture);
    new ContentDrag(m_area);
    outer->addWidget(m_area, 1);
    hide();
}

// ------------------------------------------------------------------ open / close

void ActionsPanel::toggle(QWidget *btn)
{
    if (!isHidden()) {
        hide();
        return;
    }
    c->only(this);
    showTab(tab);
    place(btn);
    show();
    raise();
}

void ActionsPanel::place(QWidget *)
{
    QWidget *host = parentWidget();
    if (!host) return;
    int tabsW = 20 + 4 * (int(m_tabBtns.size()) - 1);
    for (TextButton *b : m_tabBtns) tabsW += b->minimumWidth();
    const int w = qMin(host->width() - 16, qMax(int(430 * qMax(sizes().scale, 0.85)), tabsW));
    const int y = c->top ? c->top->y() + c->top->height() + 6 : 8;
    const int h = qMax(260, qMin(host->height() - y - 12, wantH()));
    resize(w, h);
    const int x = c->mirrored() ? host->width() - w - 8 : 8;
    move(qMax(4, x), y);
}

int ActionsPanel::wantH() const
{
    const int inner = m_body ? m_body->sizeHint().height() : 300;
    return inner + sizes().btn + 40;
}

void ActionsPanel::showTab(const QString &key)
{
    tab = key;
    setSetting("actions_tab", key);
    for (auto it = m_tabBtns.begin(); it != m_tabBtns.end(); ++it) it.value()->setChecked(it.key() == key);
    m_live.clear();
    QWidget *body = new QWidget();
    body->setStyleSheet("background: transparent;");
    m_lay = new QVBoxLayout(body);
    m_lay->setContentsMargins(0, 0, 4, 0);
    m_lay->setSpacing(3);
    if (key == "file") tabFile();
    else if (key == "edit") tabEdit();
    else if (key == "image") tabImage();
    else if (key == "view") tabView();
    else if (key == "anim") tabAnim();
    else tabSettings();
    m_lay->addStretch(1);
    QWidget *old = m_area->takeWidget();
    m_area->setWidget(body);
    m_body = body;
    if (old) {
        old->hide();
        old->deleteLater();
    }
    if (!isHidden()) place();
}

void ActionsPanel::refresh()
{
    const auto live = m_live;
    for (const auto &fn : live) fn();
}

// ------------------------------------------------------------------ row kinds

QToolButton *ActionsPanel::button(QIcon ic, const QString &text)
{
    const Theme &T = theme();
    QToolButton *b = new QToolButton();
    b->setText(text);
    const int sz = sizes().icon - 4;
    if (ic.isNull()) {
        QPixmap blank(sz, sz);          // keeps the text of rows without an icon in line with the others
        blank.fill(Qt::transparent);
        ic = QIcon(blank);
    }
    b->setIcon(ic);
    b->setIconSize(QSize(sz, sz));
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setFocusPolicy(Qt::NoFocus);
    b->setMinimumHeight(sizes().btn - 2);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    b->setStyleSheet(QString("QToolButton { text-align: left; padding: 0 10px; border-radius: 7px; border: none; }"
                             "QToolButton:checked { background: %1; border: 1px solid %2; } "
                             "QToolButton:pressed { background: %3; }")
                         .arg(Theme::rgba(T.sel), Theme::rgba(T.fill), Theme::rgba(T.chip)));
    m_lay->addWidget(b);
    return b;
}

QToolButton *ActionsPanel::action(const QIcon &ic, const QString &text, std::function<void()> fn, bool enabled)
{
    // a normal row: does it and closes the popover
    QToolButton *b = button(ic, text);
    b->setEnabled(enabled);
    connect(b, &QToolButton::clicked, this, [this, fn] {
        hide();
        QTimer::singleShot(0, this, fn);    // after the popover is gone (a dialog or a window may open)
    });
    return b;
}

QToolButton *ActionsPanel::krita(const QString &name, const QString &text, const QString &iconKey)
{
    // a row for a Krita action by its id (skipped when this Krita does not have it)
    QAction *a = Tm::action(name);
    if (!a) return nullptr;
    QString label = text;
    if (label.isEmpty()) {
        label = a->text().remove('&').remove(QString::fromUtf8("…")).remove("...").trimmed();
    }
    const QIcon ic = iconKey.isEmpty() ? a->icon() : icon(iconKey);
    QToolButton *b = action(ic, label, [name] { act(name); }, a->isEnabled());
    b->setObjectName("tmAct_" + name);
    return b;
}

QToolButton *ActionsPanel::switchRow(const QIcon &ic, const QString &text, std::function<bool()> get,
                                     std::function<void(bool)> put)
{
    // a row with a tick: it stays open
    QToolButton *b = button(ic, text);
    b->setCheckable(true);
    b->setChecked(get());
    QPointer<QToolButton> g = b;
    connect(b, &QToolButton::clicked, this, [this, g, put] {
        if (!g) return;
        put(g->isChecked());
        QTimer::singleShot(60, this, [this] { refresh(); });
    });
    m_live.append([g, get] {
        if (g) g->setChecked(get());
    });
    return b;
}

QToolButton *ActionsPanel::kritaSwitch(const QString &name, const QString &text, const QString &iconKey)
{
    QAction *a = Tm::action(name);
    if (!a) return nullptr;
    if (!a->isCheckable()) return krita(name, text, iconKey);
    QToolButton *b = switchRow(iconKey.isEmpty() ? a->icon() : icon(iconKey), text, [name] { return checked(name); },
                               [name](bool) { act(name); });
    b->setObjectName("tmAct_" + name);
    return b;
}

ThickSlider *ActionsPanel::slider(const QString &name, int lo, int hi, int value, const QString &suffix,
                                  std::function<void(int)> changed, std::function<int()> get)
{
    ThickSlider *s = new ThickSlider(name, lo, hi, value, suffix, nullptr, 260);
    s->setFixedHeight(sizes().btn - 2);
    connect(s, &ThickSlider::released, this, [changed](int v) { changed(v); });
    m_lay->addWidget(s);
    if (get) {
        QPointer<ThickSlider> g = s;
        m_live.append([g, get] {
            if (g && !g->busy()) g->setValue(get());
        });
    }
    return s;
}

QToolButton *ActionsPanel::menuRow(const QIcon &ic, const QString &text, std::function<void(QMenu *)> filler)
{
    // a row that opens a menu beside it (Open recent, All Krita menus…); a choice there closes the popover
    QToolButton *b = button(ic, text + QString::fromUtf8("   ›"));
    QMenu *m = touchMenu(new QMenu(b));
    connect(m, &QMenu::aboutToShow, this, [m, filler] {
        m->clear();
        filler(m);
    });
    connect(m, &QMenu::triggered, this, [this] { hide(); });
    QPointer<QToolButton> g = b;
    connect(b, &QToolButton::clicked, this, [g, m] {
        if (g) m->popup(g->mapToGlobal(QPoint(g->width() - 8, 0)));
    });
    return b;
}

void ActionsPanel::heading(const QString &text)
{
    QLabel *lab = new QLabel(text);
    lab->setProperty("dim", "true");
    lab->setContentsMargins(6, 8, 0, 0);
    m_lay->addWidget(lab);
}

// ------------------------------------------------------------------ tabs

void ActionsPanel::tabFile()
{
    action(icon("gallery"), "Gallery", [this] { c->openGallery(); });
    action(icon("new_doc"), QString::fromUtf8("New canvas…"), [this] { c->openNewDoc(); });
    krita("file_open", QString::fromUtf8("Open…"));
    if (has("file_open_recent")) menuRow(actionIcon("file_open_recent"), "Open recent", [this](QMenu *m) { fillRecent(m); });
    krita("file_save", "Save");
    krita("file_save_as", QString::fromUtf8("Save as…"));
    krita("file_export_file", QString::fromUtf8("Export…"));
    krita("import_layer_from_file", QString::fromUtf8("Import an image as a layer…"));
    action(actionIcon("file_close"), "Close the picture", [this] { c->closePicture(); }, c->view() != nullptr);
    if (c->findDock("RecorderDocker")) {
        action(icon("timelapse"), "Time-lapse recorder", [this] {
            if (c->docksMgr) c->docksMgr->open("RecorderDocker");
        });
    }
    menuRow(icon("more"), "More file actions", [this](QMenu *m) { fillMoreFile(m); });
    heading("");
    // later, not inside the tap: the whole tablet UI goes away, and a touch still being delivered to it left
    // Krita's canvas without pen input
    QToolButton *exit = action(icon("exit"), "Exit Tablet Mode  (F9)", [this] {
        QPointer<Controller> cp(c);
        QTimer::singleShot(0, cp, [cp] { if (cp) cp->requestExit(); });
    });
    exit->setObjectName("tmActExit");
}

void ActionsPanel::fillRecent(QMenu *m)
{
    QMenu *src = menubarMenu(c->qwin, "file");
    QMenu *sub = nullptr;
    if (src) {
        for (QAction *a : src->actions()) {
            if (a->objectName() == "file_open_recent" && a->menu()) sub = a->menu();
        }
    }
    if (!sub || sub->actions().isEmpty()) {
        m->addAction("(nothing opened lately)")->setEnabled(false);
        return;
    }
    for (QAction *a : sub->actions()) m->addAction(a);
}

void ActionsPanel::fillMoreFile(QMenu *m)
{
    QMenu *src = menubarMenu(c->qwin, "file");
    const QStringList keep = {"file_new", "file_open", "file_open_recent", "file_save", "file_save_as",
                              "file_export_file", "file_close", "file_quit", "import_layer_from_file"};
    if (!src) {
        m->addAction("(Krita's File menu is not available)")->setEnabled(false);
        return;
    }
    for (QAction *a : src->actions()) {
        if (keep.contains(a->objectName())) continue;
        if (a->menu()) c->styleKritaMenu(a->menu());
        m->addAction(a);
    }
}

void ActionsPanel::tabEdit()
{
    krita("edit_undo", "Undo");
    krita("edit_redo", "Redo");
    heading("");
    krita("edit_cut", "Cut");
    krita("edit_copy", "Copy");
    krita("copy_merged", "Copy merged");
    krita("edit_paste", "Paste");
    krita("paste_new", "Paste as a new image");
    heading("");
    krita("select_all", "Select all", "selectall");
    krita("deselect", "Deselect", "deselect");
    krita("invert_selection", "Invert the selection", "invert");
    krita("reselect", "Reselect", "reselect");
    heading("");
    action(icon("adjust"), QString::fromUtf8("Adjustments and filters…"), [this] {
        if (c->top) c->top->adjustBtn->click();
    });
}

void ActionsPanel::tabImage()
{
    krita("imagesize", QString::fromUtf8("Image size…"));
    krita("canvassize", QString::fromUtf8("Canvas size…"));
    if (has("KisToolCrop")) action(actionIcon("KisToolCrop"), "Crop", [this] { c->pickTool("KisToolCrop"); });
    krita("trim_to_image", "Trim to the image size");
    heading("");
    krita("mirrorImageHorizontal", "Flip the image horizontally");
    krita("mirrorImageVertical", "Flip the image vertically");
    krita("rotateImageCW90", QString::fromUtf8("Rotate the image 90° right"));
    krita("rotateImageCCW90", QString::fromUtf8("Rotate the image 90° left"));
    krita("rotateImage180", QString::fromUtf8("Rotate the image 180°"));
    heading("");
    krita("flatten_image", "Flatten the image");
    krita("image_properties", QString::fromUtf8("Image properties…"));
}

int ActionsPanel::zoomGet() const
{
    KisView *v = c->view();
    if (!v || !v->viewConverter()) return 100;
    return int(std::lround(v->viewConverter()->zoom() * 100));
}

void ActionsPanel::zoomSet(int val)
{
    KisView *v = c->view();
    if (v && v->canvasController()) v->canvasController()->setZoom(KoZoomMode::ZOOM_CONSTANT, qMax(0.05, val / 100.0));
}

int ActionsPanel::rotGet() const
{
    KisView *v = c->view();
    if (!v || !v->canvasController()) return 0;
    const int r = int(std::lround(v->canvasController()->rotation()));
    return r > 180 ? r - 360 : r;
}

void ActionsPanel::rotSet(int val)
{
    KisView *v = c->view();
    if (v && v->canvasController()) v->canvasController()->rotateCanvas(val - v->canvasController()->rotation());
}

void ActionsPanel::tabView()
{
    if (c->view()) {
        slider("Zoom", 5, 800, zoomGet(), "%", [this](int v) { zoomSet(v); }, [this] { return zoomGet(); });
        slider("Rotation", -180, 180, rotGet(), QString::fromUtf8("°"), [this](int v) { rotSet(v); }, [this] { return rotGet(); });
    }
    krita("zoom_to_fit", "Zoom to fit");
    krita("zoom_to_100pct", "Zoom to 100 %");
    krita("reset_canvas_rotation", "Reset the rotation");
    heading("");
    kritaSwitch("mirror_canvas", "Mirror the view", "mirrorview");
    kritaSwitch("wrap_around_mode", "Wrap-around mode", "wrap");
    kritaSwitch("view_grid", "Grid");
    kritaSwitch("view_snap_to_grid", "Snap to the grid", "snap");
    kritaSwitch("view_pixel_grid", "Pixel grid");
    kritaSwitch("view_ruler", "Rulers");
    kritaSwitch("view_show_guides", "Guides");
    kritaSwitch("view_toggle_painting_assistants", "Painting assistants");
    heading("");
    switchRow(icon("ref"), "Reference window", [this] { return c->ref && !c->ref->isHidden(); },
              [this](bool) { c->toggleReference(); });
    kritaSwitch("view_toggle_reference_images", "Reference images on the canvas");
    krita("fullscreen", "Full screen");
}

void ActionsPanel::tabAnim()
{
    switchRow(icon("timeline"), "Timeline", [this] { return c->timelineVisible(); }, [this](bool on) {
        c->timelineToggled(on);
        refresh();
    });
    switchRow(actionIcon("toggle_onion_skin"), "Onion skin", [this] { return c->timeline && c->timeline->onionOn(); },
              [this](bool) {
                  if (c->timeline) c->timeline->toggleOnion();
              });
    KisImageSP image = c->image();
    if (image) {
        KisImageWSP weak = image;
        slider("FPS", 1, 60, image->animationInterface()->framerate(), QString(), [weak](int v) {
            KisImageSP im = weak.toStrongRef();
            if (im) im->animationInterface()->setFramerate(v);
        }, [weak] {
            KisImageSP im = weak.toStrongRef();
            return im ? im->animationInterface()->framerate() : 24;
        });
    }
    heading("");
    krita("toggle_playback", "Play / pause", "tl_play");
    krita("previous_frame", "Previous frame", "tl_prevkey");
    krita("next_frame", "Next frame", "tl_nextkey");
    krita("previous_keyframe", "Previous drawing", "tl_prevdraw");
    krita("next_keyframe", "Next drawing", "tl_nextdraw");
    heading("");
    krita("add_blank_frame", "New blank frame", "addkey");
    krita("add_duplicate_frame", "Duplicate the frame", "dupkey");
    krita("file_import_animation", QString::fromUtf8("Import an animation…"));
}

void ActionsPanel::tabSettings()
{
    action(icon("settings"), QString::fromUtf8("Tablet Mode settings…"), [this] { c->toggleSettings(); });
    action(icon("workspace"), QString::fromUtf8("Panels…  (dockers)"), [this] { c->togglePicker(); });
    action(icon("mywheel"), "Brush wheel", [this] { c->setWheelOpen(true); });
    heading("");
    auto get = [](const QString &key, bool def = false) { return [key, def] { return settingBool(key, def); }; };
    switchRow(icon("lockpos"), "Left-handed layout (mirror the panels)", get("mirror_ui"), [this](bool on) {
        setSettingBool("mirror_ui", on);
        c->setMirrored(on, true);
        place();
    });
    switchRow(icon("mywheel"), "Floating wheel on the canvas", get("puck_always", true), [this](bool on) {
        setSettingBool("puck_always", on);
        c->syncPuck();
    });
    switchRow(icon("mask_sel"), "Show the selection mask in layers", get("show_selection_mask"), [this](bool on) {
        setSettingBool("show_selection_mask", on);
        if (c->layers) c->layers->refresh(true);
    });
    switchRow(icon("auto"), "Performance mode (no animations)", get("performance"),
              [](bool on) { setSettingBool("performance", on); });
    switchRow(icon("view"), "Show the gallery when no picture is open", get("gallery_start", true),
              [](bool on) { setSettingBool("gallery_start", on); });
    heading("");
    krita("options_configure", QString::fromUtf8("Krita settings…"));
    krita("manage_bundles", "Import brushes / bundles");
    krita("manage_resources", "Manage resources");
    menuRow(icon("menu"), QString::fromUtf8("All Krita menus…"), [this](QMenu *m) { fillAllMenus(m); });
}

void ActionsPanel::fillAllMenus(QMenu *m)
{
    for (const auto &km : KRITA_MENUS) {
        QMenu *sub = touchMenu(m->addMenu(km.second));
        if (c->top) c->top->fillKritaMenu(sub, km.first);
    }
}

}
