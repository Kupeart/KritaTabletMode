/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmDock.h"
#include "TmAfterStroke.h"
#include "TmBrushEditor.h"
#include "TmController.h"
#include "TmGradient.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmLasso.h"
#include "TmMeasure.h"
#include "TmPopup.h"
#include "TmSettings.h"
#include "TmSidebar.h"
#include "TmDPad.h"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QMainWindow>
#include <QSpinBox>
#include <QVBoxLayout>

#include <cmath>

#include <KisViewManager.h>
#include <kis_canvas_resource_provider.h>
#include <kis_image.h>
#include <kis_selection.h>
#include <kis_pixel_selection.h>
#include <kis_selection_filters.h>
#include <kis_undo_adapter.h>
#include <commands/kis_set_global_selection_command.h>

namespace Tm {

const QStringList BRUSH_TOOLS = {"KritaShape/KisToolBrush", "KritaShape/KisToolDyna", "KritaShape/KisToolMultiBrush"};
const QStringList FILL_TOOLS = {"KritaFill/KisToolFill", "KritaFill/KisToolGradient", "KisToolEncloseAndFill",
                                "KritaShape/KisToolLazyBrush"};

namespace {
// Tool Options prefix in Krita, name here, slider range, unit
const struct { const char *prefix, *name; int lo, hi; const char *suffix; } FILL_SLIDERS[] = {
    {"Threshold", "Threshold", 1, 100, ""}, {"Spread", "Spread", 0, 100, "%"},
    {"Close Gap", "Close gap", 0, 32, " px"}, {"Grow", "Grow / shrink", -40, 40, " px"}};

const struct { const char *icon, *action, *text; } SMOOTHING[] = {
    {"nosmooth", "set_no_brush_smoothing", "No smoothing"},
    {"basicsm", "set_simple_brush_smoothing", "Basic smoothing"},
    {"weighted", "set_weighted_brush_smoothing", "Weighted smoothing"},
    {"stabil", "set_stabilizer_brush_smoothing", "Stabilizer"}};

QPair<QString, QString> smoothLook(const QString &m)
{
    if (m == "rope") return {"stabil", "Rope"};
    if (m == "shape") return {"weighted", "Shape"};
    return {"nosmooth", "Off"};
}

const struct { const char *method, *text; } SMOOTH_MENU[] = {
    {"off", "No smoothing"}, {"rope", "Rope  (the pen drags behind a rope)"},
    {"shape", "Snap to shape  (after lifting)"}};

const struct { const char *icon, *action, *text; } SYMMETRY[] = {
    {"mirrorh", "hmirror_action", "Mirror left / right"}, {"mirrorv", "vmirror_action", "Mirror up / down"},
    {"wrap", "wrap_around_mode", "Wrap-around"}, {"mirrorview", "mirror_canvas", "Mirror the view"}};

const struct { const char *icon, *action, *text; } SEL_MODES[] = {
    {"sel_replace", "selection_tool_mode_replace", "Replace"}, {"sel_add", "selection_tool_mode_add", "Add"},
    {"sel_sub", "selection_tool_mode_subtract", "Subtract"}, {"sel_int", "selection_tool_mode_intersect", "Intersect"}};

// icon, Krita action, tip, the mode button in Krita's Tool Options
const struct { const char *icon, *action, *tip, *obj; } TRANSFORM_MODES[] = {
    {"free", "KisToolTransformFree", "Free", "freeTransformButton"},
    {"persp", "KisToolTransformPerspective", "Perspective", "perspectiveTransformButton"},
    {"warp", "KisToolTransformWarp", "Warp", "warpButton"},
    {"cage", "KisToolTransformCage", "Cage", "cageButton"},
    {"liquify", "KisToolTransformLiquify", "Liquify", "liquifyButton"},
    {"mesh", "KisToolTransformMesh", "Mesh", "meshButton"}};

// icon, the start of the tooltip of Krita's own button, tip here
const struct { const char *icon, *tipStart, *tip; } FILL_REFS[] = {
    {"fill_current", "Fill regions found from the active layer", "Look at the current layer"},
    {"fill_all", "Fill regions found from the merging of all layers", "Look at all layers"},
    {"fill_label", "Fill regions found from the merging of layers with", "Look at the colour-labelled layers"}};

const struct { const char *tool, *tip; } SHAPE_TOOLS[] = {
    {"KritaShape/KisToolRectangle", "Rectangle"}, {"KritaShape/KisToolEllipse", "Ellipse"},
    {"KisToolPolygon", "Polygon"}, {"KisToolPath", "Bezier curve"}, {"KisToolPencil", "Freehand path"}};

const QList<qreal> QUICK_SIZES = {1, 2, 3, 5, 8, 12, 20, 30, 50, 80, 120, 200};

QWidget *sepWidget()
{
    QWidget *w = new QWidget();
    w->setFixedSize(9, 28);
    w->setStyleSheet(QString("background: transparent; border-left: 1px solid %1; margin-left: 4px;")
                         .arg(Theme::rgba(theme().edge)));
    return w;
}

// Krita's option widgets are spin boxes or sliders of several kinds: read and write them all alike
qreal spinValue(QWidget *w)
{
    if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) return d->value();
    if (auto *s = qobject_cast<QSpinBox *>(w)) return s->value();
    if (auto *s = qobject_cast<QAbstractSlider *>(w)) return s->value();
    return w ? w->property("value").toDouble() : 0.0;
}

bool spinRange(QWidget *w, qreal *lo, qreal *hi)
{
    if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) {
        *lo = d->minimum();
        *hi = d->maximum();
        return true;
    }
    if (auto *s = qobject_cast<QSpinBox *>(w)) {
        *lo = s->minimum();
        *hi = s->maximum();
        return true;
    }
    if (auto *s = qobject_cast<QAbstractSlider *>(w)) {
        *lo = s->minimum();
        *hi = s->maximum();
        return true;
    }
    return false;
}

void setSpinValue(QWidget *w, qreal v)
{
    if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) {
        d->setValue(v);
    } else if (auto *s = qobject_cast<QSpinBox *>(w)) {
        s->setValue(int(std::lround(v)));
    } else if (auto *s = qobject_cast<QAbstractSlider *>(w)) {
        s->setValue(int(std::lround(v)));
    } else if (w) {
        w->setProperty("value", v);
    }
}

bool hasValue(QWidget *w)
{
    return qobject_cast<QAbstractSpinBox *>(w) || qobject_cast<QAbstractSlider *>(w);
}
}

QString transformTouch()
{
    return setting("tr_touch", "procreate");
}

ActionRow::ActionRow(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmActionRow");
    m_lay = new QHBoxLayout(this);
    m_lay->setContentsMargins(6, 3, 6, 3);
    m_lay->setSpacing(4);
    m_cur = m_lay;
    setFixedHeight(sizes().btn + 4);
}

QString ActionRow::kindFor(const QString &tool)
{
    if (tool.isEmpty()) return "none";
    if (tool == "KisToolTransform") return "transform";
    if (tool == "KritaTransform/KisToolMove") return "move";
    if (tool == "KisToolCrop") return "crop";
    if (tool == "KritaShape/KisToolMeasure") return "measure";
    if (tool.startsWith("KisToolSelect")) return "select";
    if (tool == "KritaSelected/KisToolColorSampler") return "sampler";
    for (const auto &s : SHAPE_TOOLS) {
        if (tool == s.tool) return "shape";
    }
    if (tool == "KisAssistantTool") return "assist";
    if (BRUSH_TOOLS.contains(tool)) return "brush";
    return FILL_TOOLS.contains(tool) ? "fill" : "other";
}

void ActionRow::clearRow()
{
    while (m_lay->count()) {
        QLayoutItem *it = m_lay->takeAt(0);
        if (QWidget *w = it->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete it;
    }
    m_checks.clear();
    m_live.clear();
    m_sliders.clear();
    m_cur = m_lay;
    rowsUsed = 1;
    smoothBtn = nullptr;
    if (c->popup) c->popup->hide();
}

QDockWidget *ActionRow::optionsDock() const
{
    return c->qwin ? c->qwin->findChild<QDockWidget *>("sharedtooldocker") : nullptr;
}

QList<ActionRow::FillSpin> ActionRow::fillSpins() const
{
    // Krita's own fill settings: they live in the Tool Options docker, shown or not
    QList<FillSpin> out;
    QDockWidget *dock = optionsDock();
    if (!dock) return out;
    QList<QSpinBox *> spins;
    for (QSpinBox *s : dock->findChildren<QSpinBox *>()) {
        if (s->isVisibleTo(dock)) spins << s;
    }
    for (const auto &fs : FILL_SLIDERS) {
        for (QSpinBox *s : spins) {
            if (s->prefix().startsWith(fs.prefix)) {
                out.append({fs.name, s, fs.lo, fs.hi, QString::fromUtf8(fs.suffix)});
                break;
            }
        }
    }
    return out;
}

void ActionRow::fillSliders()
{
    for (const FillSpin &f : fillSpins()) {
        ThickSlider *s = new ThickSlider(f.name, f.lo, f.hi, int(spinValue(f.spin)), f.suffix, nullptr, 150);
        s->setFixedHeight(sizes().btn - 4);
        QPointer<QWidget> spin = f.spin;
        connect(s, &ThickSlider::changed, this, [spin](int v) {
            if (spin) setSpinValue(spin, v);
        });
        m_cur->addWidget(s);
        s->show();
        m_sliders.append({s, spin});
    }
}

void ActionRow::syncSliders()
{
    if (kind != "fill" || settingBool("row_collapsed", false)) return;
    if (m_sliders.isEmpty()) {
        if (!fillSpins().isEmpty()) {       // Krita built the options a moment after the tool change
            rebuild();
            c->relayout();
        }
        return;
    }
    QDockWidget *dock = optionsDock();
    for (const auto &p : m_sliders) {
        if (!p.first || !p.second || !dock || !p.second->isVisibleTo(dock)) {
            rebuild();
            c->relayout();
            return;
        }
        if (!p.first->busy()) p.first->setValue(spinValue(p.second));
    }
}

void ActionRow::cropRatio(qreal ratio)
{
    // Lock the crop to a shape through the crop tool's own options. Follows the image: tall picture, tall frame.
    QDockWidget *dock = optionsDock();
    QDoubleSpinBox *spin = dock ? dock->findChild<QDoubleSpinBox *>("doubleRatio") : nullptr;
    QAbstractButton *lock = dock ? dock->findChild<QAbstractButton *>("lockRatioButton") : nullptr;
    if (!spin || !lock) {
        c->flash("The crop options are not ready yet");
        return;
    }
    if (ratio == 0) {
        if (lock->isChecked()) lock->click();
        return;
    }
    KisImageSP image = c->image();
    if (image && image->height() > image->width()) ratio = 1 / ratio;
    spin->setValue(ratio);
    if (!lock->isChecked()) lock->click();
}

IconButton *ActionRow::btn(const QString &key, const QString &action, const QString &tip, bool checkable,
                           std::function<void()> fn, const QString &text)
{
    if (!action.isEmpty() && !has(action)) return nullptr;
    IconButton *b = new IconButton(key.isEmpty() ? QIcon() : icon(key), tip, nullptr, text, checkable, sizes().btn - 4);
    if (checkable && !action.isEmpty()) m_checks.append({b, action});
    if (fn) {
        connect(b, &QToolButton::clicked, this, [fn] { fn(); });
    } else if (!action.isEmpty()) {
        connect(b, &QToolButton::clicked, this, [action] { act(action); });
    }
    m_cur->addWidget(b);
    b->show();
    return b;
}

void ActionRow::addSep()
{
    QWidget *w = sepWidget();
    m_cur->addWidget(w);
    w->show();
}

IconButton *ActionRow::keyBtn(const QString &iconKey, int key, const QString &tip)
{
    return btn(iconKey, QString(), tip, false, [this, key] { sendKey(c->qwin, key); });
}

void ActionRow::setTool(const QString &t)
{
    const QString k = kindFor(t);
    if (k == kind && ((k != "fill" && k != "shape") || t == tool)) return;
    if (kind == "measure" && k != "measure" && c->measure) c->measure->clear();   // the line belongs to Measure
    kind = k;
    tool = t;
    rebuild();
}

void ActionRow::toggleCollapsed()
{
    setSettingBool("row_collapsed", !settingBool("row_collapsed", false));
    rebuild();
    c->relayout();
}

void ActionRow::rebuildNow()
{
    m_rebuildQueued = false;
    rebuild();
    c->relayout();
}

void ActionRow::rebuild()
{
    clearRow();
    if (kind.isEmpty() || kind == "none") return;
    const bool collapsed = settingBool("row_collapsed", false);
    IconButton *col = btn(collapsed ? "chevr" : "chevl", QString(), "Show / hide the tool options row", false,
                          [this] { toggleCollapsed(); });
    col->setObjectName("tmRowCollapse");
    if (!collapsed) fill(kind);
    setFixedHeight(rowsUsed * (sizes().btn - 4) + (rowsUsed - 1) * 3 + 8);
    adjustSize();
    syncChecks();
}

// ------------------------------------------------------------------ transform modes

QAbstractButton *ActionRow::modeButton(const QString &obj) const
{
    QDockWidget *dock = optionsDock();
    return dock ? dock->findChild<QAbstractButton *>(obj) : nullptr;
}

QString ActionRow::transformMode() const
{
    for (const auto &m : TRANSFORM_MODES) {
        QAbstractButton *b = modeButton(m.obj);
        if (b && b->isChecked()) return m.obj;
    }
    return QString();
}

void ActionRow::setTransformMode(const QString &action, const QString &obj)
{
    // Switch the mode with the tool's own button. Tapping the mode that is already on does nothing:
    // Krita's action would start the transform again (the perspective box was reset).
    if (transformMode() == obj) {
        syncChecks();
        return;
    }
    QAbstractButton *b = modeButton(obj);
    if (b && b->isEnabled()) {
        b->click();
    } else {
        act(action);
    }
    QTimer::singleShot(150, this, [this] { syncChecks(); });
}

QDoubleSpinBox *ActionRow::liquifySizeSpin() const
{
    if (kind != "transform" || transformMode() != "liquifyButton") return nullptr;
    QDockWidget *dock = optionsDock();
    if (!dock) return nullptr;
    QDoubleSpinBox *spin = dock->findChild<QDoubleSpinBox *>("liquifySizeSlider");
    return (spin && spin->isVisibleTo(dock)) ? spin : nullptr;
}

int ActionRow::smoothingMode() const
{
    QDockWidget *dock = optionsDock();
    if (dock) {
        for (QComboBox *cb : dock->findChildren<QComboBox *>()) {
            if (cb->isVisibleTo(dock) && cb->count() == 4) return cb->currentIndex();
        }
    }
    return settingInt("smoothing_mode", 1);
}

QList<QDoubleSpinBox *> ActionRow::strengthSpins() const
{
    // the two speed settings that make weighted / stabilizer smoothing stronger
    QList<QDoubleSpinBox *> out;
    QDockWidget *dock = optionsDock();
    if (!dock) return out;
    for (QDoubleSpinBox *s : dock->findChildren<QDoubleSpinBox *>()) {
        if (s->isVisibleTo(dock) && s->minimum() == 3 && s->maximum() == 1000) out << s;
    }
    return out;
}

QDoubleSpinBox *ActionRow::delaySpin(QCheckBox **box) const
{
    // the stabilizer's own Delay setting (0-500 px) and its on / off box
    *box = nullptr;
    QDockWidget *dock = optionsDock();
    if (!dock) return nullptr;
    QDoubleSpinBox *sp = nullptr;
    for (QDoubleSpinBox *s : dock->findChildren<QDoubleSpinBox *>()) {
        if (s->isVisibleTo(dock) && s->minimum() == 0 && s->maximum() == 500) {
            sp = s;
            break;
        }
    }
    if (!sp) return nullptr;
    for (QCheckBox *cb : dock->findChildren<QCheckBox *>()) {
        if (cb->isVisibleTo(dock) && cb->text().isEmpty() && cb->parentWidget() == sp->parentWidget()) {
            *box = cb;
            break;
        }
    }
    return sp;
}

void ActionRow::setDelay(int v)
{
    QCheckBox *cb = nullptr;
    QDoubleSpinBox *sp = delaySpin(&cb);
    if (!sp) return;
    v = qMin(v, DELAY_MAX);
    if (cb && cb->isChecked() != (v > 0)) cb->setChecked(v > 0);
    if (v > 0) sp->setValue(v);
}

void ActionRow::setSmoothing(int i)
{
    act(SMOOTHING[i].action);
    setSetting("smoothing_mode", QString::number(i));
    QTimer::singleShot(250, this, [this] { syncChecks(); });
}

QString ActionRow::smoothMethod() const
{
    const int mode = smoothingMode();
    if (mode == 3) return "rope";
    return (mode == 0 && afterStrokeEnabled()) ? "shape" : "off";
}

void ActionRow::setSmoothMethod(const QString &method)
{
    setSettingBool("smooth_after", method == "shape");
    setSmoothing(method == "rope" ? 3 : 0);
}

void ActionRow::toggleSmoothing()
{
    const QString now = smoothMethod();
    if (now != "off") {
        setSetting("smooth_last", now);
        setSmoothMethod("off");
    } else {
        const QString last = setting("smooth_last", "rope");
        const QStringList shapes = {"shape", "after", "curve", "average", "small"};
        setSmoothMethod(shapes.contains(last) ? "shape" : "rope");
    }
}

void ActionRow::fillSmoothing(Popup *pop)
{
    for (const auto &m : SMOOTH_MENU) {
        const QString method = m.method;
        pop->item(icon(smoothLook(method).first), m.text, [this, method] { setSmoothMethod(method); },
                  [this, method] { return smoothMethod() == method; });
    }
}

void ActionRow::fillSymmetry(Popup *pop)
{
    QList<Popup::IconEntry> entries;
    for (const auto &s : SYMMETRY) {
        if (!has(s.action)) continue;
        const QString a = s.action;
        entries.append({icon(s.icon), s.text, [this, a] {
                            act(a);
                            QTimer::singleShot(60, this, [this] { syncChecks(); });
                        },
                        [a] { return checked(a); }});
    }
    pop->iconRow(entries);
}

QString ActionRow::selMode() const
{
    // which selection mode is on: read from the selection tool's own buttons
    QDockWidget *dock = optionsDock();
    if (dock) {
        for (QAbstractButton *b : dock->findChildren<QAbstractButton *>()) {
            if (!b->isChecked() || !b->isVisibleTo(dock)) continue;
            const QString tip = b->toolTip().split('<').first().trimmed();
            for (const auto &m : SEL_MODES) {
                if (tip.startsWith(m.text)) return m.action;
            }
        }
    }
    return setting("sel_mode", SEL_MODES[0].action);
}

void ActionRow::fillAdjust(Popup *pop, const QString &key)
{
    // one slider: feather, grow or shrink the selection, from how it was when the panel opened
    KisSelectionSP sel = c->vm() ? c->vm()->selection() : KisSelectionSP();
    if (!sel) {
        pop->item(QIcon(), "Select something first", [] {});
        return;
    }
    KisSelectionSP start = new KisSelection(*sel);
    auto apply = [this, start, key](int v) {
        KisImageSP image = c->image();
        if (!image) return;
        KisSelectionSP s = new KisSelection(*start);
        if (v) {
            KisPixelSelectionSP ps = s->pixelSelection();
            QScopedPointer<KisSelectionFilter> f;
            if (key == "grow") {
                f.reset(new KisGrowSelectionFilter(v, v));
            } else if (key == "shrink") {
                f.reset(new KisShrinkSelectionFilter(v, v, false));
            } else {
                f.reset(new KisFeatherSelectionFilter(v));
            }
            const QRect rc = f->changeRect(s->selectedExactRect(), ps->defaultBounds());
            f->process(ps, rc);
            s->updateProjection();
        }
        image->undoAdapter()->addCommand(new KisSetGlobalSelectionCommand(image, s));
        image->refreshGraphAsync();
    };
    const QString name = key == "grow" ? "Grow" : (key == "shrink" ? "Shrink" : "Feather");
    ThickSlider *sl = pop->slider(name, 0, key == "feather" ? 60 : 40, 0, " px", [](int) {}, apply);
    QPointer<ThickSlider> guard(sl);
    pop->item(icon("reselect"), "Back to how it was", [guard, apply] {
        if (guard) guard->setValue(0);
        apply(0);
    });
}

void ActionRow::refreshMeasure()
{
    if (kind == "measure") {
        rebuild();
        c->relayout();
    }
}

void ActionRow::refreshLasso()
{
    if (kind == "select") rebuild();
}

// ------------------------------------------------------------------ helpers for Krita's own option widgets

QWidget *ActionRow::opt(const char *className, const QString &name) const
{
    QDockWidget *dock = optionsDock();
    if (!dock) return nullptr;
    for (QWidget *w : dock->findChildren<QWidget *>(name)) {
        if (w->inherits(className)) return w;
    }
    return nullptr;
}

QList<QAbstractButton *> ActionRow::visibleButtons() const
{
    QList<QAbstractButton *> out;
    QDockWidget *dock = optionsDock();
    if (!dock) return out;
    for (QAbstractButton *b : dock->findChildren<QAbstractButton *>()) {
        if (b->isVisibleTo(dock)) out << b;
    }
    return out;
}

QAbstractButton *ActionRow::groupButton(const QString &tipStart) const
{
    for (QAbstractButton *b : visibleButtons()) {
        if (b->toolTip().startsWith(tipStart)) return b;
    }
    return nullptr;
}

ThickSlider *ActionRow::spinSlider(const QString &name, QWidget *spin, int lo, int hi, const QString &suffix, int width,
                                   qreal scale)
{
    // a thick slider that drives one of Krita's spin boxes (kept in sync)
    if (!spin) return nullptr;
    qreal slo = 0, shi = 0;
    if (spinRange(spin, &slo, &shi)) {
        lo = int(slo * scale);
        hi = int(shi * scale);
    }
    ThickSlider *s = new ThickSlider(name, lo, hi, int(spinValue(spin) * scale), suffix, nullptr, width);
    s->setFixedHeight(sizes().btn - 4);
    QPointer<QWidget> sp = spin;
    connect(s, &ThickSlider::changed, this, [sp, scale](int v) {
        if (sp) setSpinValue(sp, v / scale);
    });
    m_cur->addWidget(s);
    s->show();
    m_sliders.append({s, sp});
    QPointer<ThickSlider> sg = s;
    m_live.append([sg, sp, scale] {
        if (sg && sp && !sg->busy()) sg->setValue(spinValue(sp) * scale);
    });
    return s;
}

int ActionRow::comboIndex(const QString &name) const
{
    QComboBox *cb = qobject_cast<QComboBox *>(opt("QComboBox", name));
    return cb ? cb->currentIndex() : -1;
}

void ActionRow::setCombo(const QString &name, int i)
{
    QComboBox *cb = qobject_cast<QComboBox *>(opt("QComboBox", name));
    if (cb && i >= 0 && i < cb->count()) {
        cb->setCurrentIndex(i);
        Q_EMIT cb->activated(i);
    }
    QTimer::singleShot(80, this, [this] { syncChecks(); });
}

QLabel *ActionRow::label(const QString &text, bool bold)
{
    QLabel *lab = new QLabel(text);
    lab->setStyleSheet(QString("padding: 0 8px;") + (bold ? " font-weight: 600;" : ""));
    m_cur->addWidget(lab);
    lab->show();
    return lab;
}

QList<QHBoxLayout *> ActionRow::twoRows()
{
    // selection: everything shows, in two rows (no menus)
    QWidget *box = new QWidget();
    QVBoxLayout *v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(3);
    QList<QHBoxLayout *> rows = {new QHBoxLayout(), new QHBoxLayout()};
    for (QHBoxLayout *r : rows) {
        r->setSpacing(4);
        v->addLayout(r);
    }
    m_lay->addWidget(box);
    box->show();
    rowsUsed = 2;
    return rows;
}

// ------------------------------------------------------------------ the rows

void ActionRow::fill(const QString &k)
{
    if (k == "select") {
        fillSelect();
        return;
    } else if (k == "brush") {
        fillBrush();
    } else if (k == "sampler") {
        const struct { const char *key; int idx; const char *tip; } srcs[] = {
            {"sample_layer", 1, "Sample the current layer"}, {"sample_all", 0, "Sample all visible layers"}};
        for (const auto &s : srcs) {
            const int idx = s.idx;
            IconButton *sb = btn(s.key, QString(), s.tip, true, [this, idx] { setCombo("cmbSources", idx); });
            QPointer<IconButton> g = sb;
            m_live.append([this, g, idx] {
                if (g) g->setChecked(comboIndex("cmbSources") == idx);
            });
        }
    } else if (k == "transform") {
        fillTransform();
    } else if (k == "move") {
        IconButton *mo = btn("move_only", QString(), "Move only. Tap to go back to the transform box", true,
                             [this] { c->pickTool("KisToolTransform"); });
        mo->setChecked(true);
        QPointer<IconButton> g = mo;
        m_live.append([g] {
            if (g) g->setChecked(true);
        });
        addSep();
        dpadButton();
    } else if (k == "measure") {
        MeasureOverlay *m = c->measure;
        if (m && m->hasLine()) {
            label(m->text(), true);
            btn("cancel", QString(), "Take the measure line away", false, [m] { m->clear(); });
        } else {
            label("Draw a line on the canvas to measure it");
        }
    } else if (k == "fill" && tool == "KritaFill/KisToolGradient" && c->gradient) {
        GradientOverlay *g = c->gradient;
        IconButton *lin = btn("gradient_lin", QString(), "Straight gradient", true, [this, g] {
            g->setRadial(false);
            syncChecks();
        });
        IconButton *rad = btn("gradient_rad", QString(), "Round gradient", true, [this, g] {
            g->setRadial(true);
            syncChecks();
        });
        QPointer<IconButton> lg = lin, rg = rad;
        QPointer<GradientOverlay> gg = g;
        m_live.append([lg, rg, gg] {
            if (lg && rg && gg) {
                lg->setChecked(!gg->radial);
                rg->setChecked(gg->radial);
            }
        });
        addSep();
        label("Colours: tap a handle to change it, tap the line twice to add one");
        btn("plus", QString(), "Add a colour handle", false, [g] { g->addStop(); });
        btn("minus", QString(), "Remove the selected colour handle", false, [g] { g->removeStop(); });
        addSep();
        btn("cancel", QString(), "Start the gradient again", false, [g] { g->reset(); });
        btn("apply", QString(), "Put the gradient on a new layer", false, [g] { g->apply(); });
    } else if (k == "fill") {
        bool found = false;
        for (const auto &f : FILL_REFS) {
            if (!groupButton(f.tipStart)) continue;
            found = true;
            const QString ts = f.tipStart;
            IconButton *rb = btn(f.icon, QString(), f.tip, true, [this, ts] { clickGroup(ts); });
            QPointer<IconButton> g = rb;
            m_live.append([this, g, ts] {
                QAbstractButton *gb = groupButton(ts);
                if (g) g->setChecked(gb && gb->isChecked());
            });
        }
        if (found) addSep();
        fillSliders();
    } else if (k == "shape") {
        for (const auto &s : SHAPE_TOOLS) {
            if (!has(s.tool)) continue;
            const QString t = s.tool;
            IconButton *tb = btn(t, QString(), s.tip, true, [this, t] { c->pickTool(t); });
            QPointer<IconButton> g = tb;
            m_live.append([this, g, t] {
                if (g) g->setChecked(tool == t);
            });
        }
        addSep();
        IconButton *fb = btn("shape_fill", QString(), "Fill the shape with the colour", true,
                             [this] { setCombo("cmbFill", comboIndex("cmbFill") > 0 ? 0 : 1); });
        IconButton *ob = btn("shape_outline", QString(), "Draw the outline with the brush", true,
                             [this] { setCombo("cmbOutline", comboIndex("cmbOutline") > 0 ? 0 : 1); });
        QPointer<IconButton> fg = fb, og = ob;
        m_live.append([this, fg] {
            if (fg) fg->setChecked(comboIndex("cmbFill") > 0);
        });
        m_live.append([this, og] {
            if (og) og->setChecked(comboIndex("cmbOutline") > 0);
        });
    } else if (k == "assist") {
        fillAssist();
    } else if (k == "crop") {
        const struct { const char *text; qreal ratio; const char *tip; } ratios[] = {
            {"1:1", 1.0, "Square"}, {"16:9", 16.0 / 9.0, "16 : 9"}, {"A4", std::sqrt(2.0), "A4 paper"}, {"Free", 0, "Any shape"}};
        for (const auto &r : ratios) {
            const qreal ratio = r.ratio;
            btn(QString(), QString(), r.tip, false, [this, ratio] { cropRatio(ratio); }, r.text);
        }
        addSep();
        keyBtn("apply", Qt::Key_Return, "Crop (Enter)");
        keyBtn("cancel", Qt::Key_Escape, "Cancel (Esc)");
    }
    addSep();
    IconButton *o = btn("options", QString(), "Tool options of this tool", false, [this] { Q_EMIT optionsRequested(); });
    o->setObjectName("tmRowOptions");
}

void ActionRow::clickGroup(const QString &tipStart)
{
    QAbstractButton *g = groupButton(tipStart);
    if (g && !g->isChecked()) g->click();
    QTimer::singleShot(80, this, [this] { syncChecks(); });
}

IconButton *ActionRow::dpadButton()
{
    IconButton *db = btn("dpad", QString(), "D-pad: nudge with four arrows", true, [this] { c->toggleDpad(); });
    QPointer<IconButton> g = db;
    m_live.append([this, g] {
        if (g) g->setChecked(c->dpad && !c->dpad->isHidden());
    });
    return db;
}

void ActionRow::fillSelect()
{
    const QList<QHBoxLayout *> rows = twoRows();
    QHBoxLayout *top = rows[0], *bottom = rows[1];
    Lasso *lasso = c->lasso;
    m_cur = top;
    if (lasso && lasso->pending()) {
        btn("apply", QString(), "Close the shape and select it", false, [lasso] { lasso->close(); });
        btn("cancel", QString(), "Throw this shape away", false, [lasso] { lasso->cancel(); });
        addSep();
    }
    for (const auto &m : SEL_MODES) {
        const QString a = m.action;
        IconButton *mb = btn(m.icon, QString(), m.text, true, [this, a] {
            act(a);
            setSetting("sel_mode", a);
            QTimer::singleShot(80, this, [this] { syncChecks(); });
        });
        QPointer<IconButton> g = mb;
        m_live.append([this, g, a] {
            if (g) g->setChecked(selMode() == a);
        });
    }
    top->addStretch(1);
    btn("options", QString(), "Tool options of this tool", false, [this] { Q_EMIT optionsRequested(); });
    m_cur = bottom;
    const struct { const char *key, *action, *text; } sels[] = {
        {"selectall", "select_all", "Select all"}, {"deselect", "deselect", "Deselect"},
        {"invert", "invert_selection", "Invert"}, {"reselect", "reselect", "Reselect"}};
    for (const auto &s : sels) btn(s.key, s.action, s.text);
    addSep();
    const struct { const char *key, *tip; } adjusts[] = {
        {"feather", "Feather (soft edge)"}, {"grow", "Grow"}, {"shrink", "Shrink"}};
    for (const auto &a : adjusts) {
        IconButton *ab = btn(a.key, QString(), a.tip);
        const QString key = a.key;
        QPointer<IconButton> g = ab;
        connect(ab, &QToolButton::clicked, this, [this, g, key] {
            if (g && c->popup) c->popup->toggle("adjust_" + key, g, [this, key](Popup *pop) { fillAdjust(pop, key); });
        });
    }
    addSep();
    const struct { const char *key, *action, *text; } clip[] = {
        {"copy", "edit_copy", "Copy"}, {"cut", "edit_cut", "Cut"}, {"paste", "edit_paste", "Paste"}};
    for (const auto &s : clip) btn(s.key, s.action, s.text);
    addSep();
    btn("fill_sel", "fill_selection_foreground_color", "Fill the selection with the colour");
    btn("move_only", QString(), "Move what is selected (the Move tool; its D-pad nudges it)", false,
        [this] { c->pickTool("KritaTransform/KisToolMove"); });
    bottom->addStretch(1);
    m_cur = m_lay;
}

void ActionRow::fillBrush()
{
    IconButton *eb = btn("editbrush", QString(), QString::fromUtf8("Quick brush settings (size, opacity, flow, spacing…); inside: all settings"));
    eb->setObjectName("tmQuickBrush");
    QPointer<IconButton> ebg = eb;
    connect(eb, &QToolButton::clicked, this, [this, ebg] {
        if (ebg && c->popup) c->popup->toggle("quick_brush", ebg, [this](Popup *pop) { fillQuickBrush(pop); });
    });
    addSep();
    IconButton *sm = btn("stabil", QString(), "Smoothing: tap = on / off, hold = choose Rope or Snap to shape", true);
    sm->setObjectName("tmSmoothBtn");
    sm->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    sm->setMinimumSize(0, 0);
    sm->setMaximumSize(16777215, 16777215);
    sm->setFixedHeight(sizes().btn - 4);
    tapHold(sm, [this] { toggleSmoothing(); }, "smooth", [this](Popup *pop) { fillSmoothing(pop); });
    smoothBtn = sm;
    QPointer<IconButton> smg = sm;
    auto showMethod = [this, smg] {
        if (!smg) return;
        const int mode = smoothingMode();
        if (mode == 1 || mode == 2) setSmoothing(0);    // Krita's own basic / weighted are not offered here
        const QString m = smoothMethod();
        const auto look = smoothLook(m);
        smg->setIcon(icon(look.first));
        smg->setChecked(m != "off");
        const QString text = m != "off" ? look.second : QString();
        const QString shown = text.isEmpty() ? QString() : "  " + text;
        if (smg->text() != shown) {
            smg->setText(shown);
            if (!text.isEmpty()) {
                smg->setMaximumWidth(16777215);
                smg->setMinimumWidth(sizes().btn + 8 * text.size());
            } else {
                smg->setFixedWidth(sizes().btn - 4);
            }
            adjustSize();
            c->relayout();
        }
    };
    m_live.append(showMethod);
    showMethod();

    auto slider = [this](const QString &name, int lo, int hi, int start, const QString &suffix, std::function<void(int)> put) {
        ThickSlider *sl = new ThickSlider(name, lo, hi, start, suffix, nullptr, 110);
        sl->setFixedHeight(sizes().btn - 4);
        connect(sl, &ThickSlider::changed, this, [put](int v) { put(v); });
        m_cur->addWidget(sl);
        return sl;
    };
    // Rope (Krita's stabilizer): its strength and the delay radius
    const QList<QDoubleSpinBox *> spins = strengthSpins();
    ThickSlider *st = slider("Strength", 3, 200, spins.isEmpty() ? 50 : int(spins.first()->value()), QString(), [this](int v) {
        for (QDoubleSpinBox *s : strengthSpins()) s->setValue(v);
    });
    strength = st;
    ThickSlider *dl = slider("Delay radius", 0, DELAY_MAX, 50, QString(), [this](int v) { setDelay(v); });
    delay = dl;
    // Smooth after the stroke: how many rounds, and the corners that stay sharp
    int amount = 0, corner = 0;
    afterStrokeSettings(&amount, &corner);
    ThickSlider *ps = slider("Strength", 0, 20, amount, QString(), [](int v) { setSetting("smooth_amount", QString::number(v)); });
    ThickSlider *cn = slider("Corners", 0, 150, corner, QString::fromUtf8("°"), [](int v) { setSetting("smooth_sharp", QString::number(v)); });
    passes = ps;
    cornerSl = cn;
    QPointer<ThickSlider> stg = st, dlg = dl, psg = ps, cng = cn;
    auto follow = [this, stg, dlg, psg, cng] {
        if (!stg || !dlg || !psg || !cng) return;
        const QString m = smoothMethod();
        QCheckBox *cb = nullptr;
        QDoubleSpinBox *sp = delaySpin(&cb);
        const bool ours = m == "shape";
        const QList<QDoubleSpinBox *> ss = strengthSpins();
        const QList<QPair<ThickSlider *, bool>> want = {
            {stg, m == "rope" && !ss.isEmpty()}, {dlg, m == "rope" && sp}, {psg, ours}, {cng, ours}};
        if (ours && !psg->busy()) {
            int a = 0, k = 0;
            afterStrokeSettings(&a, &k);
            psg->setValue(a);
        }
        bool changed = false;
        for (const auto &w : want) {
            if (w.first->isVisible() != w.second) {
                w.first->setVisible(w.second);
                changed = true;
            }
        }
        if (want[0].second && !ss.isEmpty() && !stg->busy()) stg->setValue(ss.first()->value());
        if (sp && m == "rope" && sp->value() > DELAY_MAX) sp->setValue(DELAY_MAX);     // set higher in Krita's options
        if (sp && m == "rope" && !dlg->busy()) dlg->setValue((!cb || cb->isChecked()) ? sp->value() : 0);
        if (changed) {
            adjustSize();
            c->relayout();
        }
    };
    m_live.append(follow);
    for (ThickSlider *w : {st, dl, ps, cn}) w->setVisible(false);
    follow();
    addSep();
    IconButton *sym = btn("sym_icon", QString(), "Symmetry: tap = on / off, hold = mirror, wrap-around, mirror view", true);
    sym->setObjectName("tmSymmetryBtn");
    tapHold(sym, [this] { toggleSymmetry(); }, "symmetry", [this](Popup *pop) { fillSymmetry(pop); });
    QPointer<IconButton> symg = sym;
    m_live.append([symg] {
        if (!symg) return;
        bool any = false;
        for (const auto &s : SYMMETRY) any = any || checked(s.action);
        symg->setChecked(any);
    });
}

void ActionRow::fillQuickBrush(Popup *pop)
{
    // The quick brush card: size chips (the sizes saved on the slider are starred), a few sliders, and a way
    // into the full brush editor.
    BrushEditor *be = c->brushEditor;
    KisPaintOpPresetSP preset;
    QString xml;
    if (!c->view() || !be || !be->currentXml(&preset, &xml) || !c->rp()) {
        pop->item(QIcon(), "Open a picture first", [] {});
        return;
    }
    QList<qreal> marks;
    if (c->strip) {
        for (const QJsonValue &v : c->strip->presets().value(c->strip->presetKey()).toArray()) {
            marks << std::round(v.toDouble() * 10) / 10;
        }
    }
    QList<qreal> values = QUICK_SIZES;
    for (qreal m : marks) {
        if (!values.contains(m)) values << m;
    }
    std::sort(values.begin(), values.end());
    KisCanvasResourceProvider *rp = c->rp();
    pop->chipGrid(values, rp->size(), [rp](qreal val) { rp->setSize(val); }, 6, marks);
    const QString name = preset->name();
    QStringList missing;
    for (const char *w : {"opacity", "flow"}) {
        if (!brushHas(name, w)) missing << w;
    }
    if (!missing.isEmpty()) pop->item(QIcon(), QString("This brush type ignores %1").arg(missing.join(" and ")), [] {});
    for (const char *lab : {"Opacity", "Flow", "Hardness", "Spacing", "Smudge length"}) {
        const BrushSpec *spec = brushSpec(lab, "MyPaint");
        qreal cur = 0;
        if (!spec || !be->read(*spec, xml, &cur)) continue;
        const BrushSpec sp = *spec;
        QPointer<BrushEditor> bg = be;
        pop->slider(lab, sp.lo, sp.hi, int(std::lround(cur)), sp.unit, [bg, sp](int val) {
            if (!bg) return;
            if (sp.kind == "viewop" || sp.kind == "size") {
                bg->write(sp, val);
            } else {
                bg->queue(sp, val);
            }
        }, [bg](int) {
            if (bg) bg->applyPending();
        });
    }
    pop->item(icon("editbrush"), QString::fromUtf8("All brush settings…"), [this] { c->openBrushEditor(); });
}

void ActionRow::tapHold(IconButton *button, std::function<void()> tap, const QString &name,
                        std::function<void(Popup *)> fillFn)
{
    // a tap switches the thing on or off, a long press opens its choices
    QPointer<IconButton> bg = button;
    LongPress *hold = new LongPress(button, [this, bg, name, fillFn] {
        if (bg && c->popup) c->popup->toggle(name, bg, fillFn);
    });
    connect(button, &QToolButton::clicked, this, [this, hold, tap] {
        if (!hold->fired()) {
            if (c->popup) c->popup->hide();
            tap();
        }
        syncChecks();           // the button shows what is on, not what was pressed
    });
}

void ActionRow::toggleSymmetry()
{
    // off if anything is on (and remembered); else the last ones, or left / right mirroring
    QStringList on;
    for (const auto &s : SYMMETRY) {
        if (has(s.action) && checked(s.action)) on << s.action;
    }
    if (!on.isEmpty()) {
        setSetting("sym_last", on.join(','));
    } else {
        const QStringList last = setting("sym_last", "").split(',');
        for (const auto &s : SYMMETRY) {
            if (last.contains(s.action) && has(s.action)) on << s.action;
        }
        if (on.isEmpty()) on << SYMMETRY[0].action;
    }
    for (const QString &a : on) act(a);
    QTimer::singleShot(80, this, [this] { syncChecks(); });
}

void ActionRow::fillTransform()
{
    for (const auto &m : TRANSFORM_MODES) {
        const QString a = m.action, obj = m.obj;
        IconButton *mb = btn(m.icon, QString(), m.tip, true, [this, a, obj] { setTransformMode(a, obj); });
        QPointer<IconButton> g = mb;
        m_live.append([this, g, obj] {
            if (g) g->setChecked(transformMode() == obj);
        });
    }
    btn("move_only", QString(), "Move only: no box, every drag moves the layer", false,
        [this] { c->pickTool("KritaTransform/KisToolMove"); });
    dpadButton();
    addSep();
    const QString mode = transformMode();
    m_live.append([this, mode] {
        const bool warpNow = transformMode() == "warpButton";
        if (kind == "transform" && warpNow != (mode == "warpButton") && !m_rebuildQueued) {
            m_rebuildQueued = true;
            QTimer::singleShot(0, this, [this] { rebuildNow(); });
        }
    });
    if (mode == "warpButton") {
        spinSlider("Flexibility", opt("QWidget", "alphaBox"), 0, 100, QString(), 120, 10.0);
        spinSlider("Subdivide", opt("QWidget", "densityBox"), 2, 30, QString(), 120);
        IconButton *wa = btn("warp_add", QString(), "Draw your own points: tap to add points, tap this again to start warping",
                             true, [this] { toggleWarpPoints(); });
        QPointer<IconButton> wag = wa;
        m_live.append([this, wag] {
            if (wag) wag->setChecked(warpDrawing());
        });
        IconButton *wm = btn("warp_multi", QString(), "Select several points: tap each point, then drag one to move them all",
                             true, [this] { toggleWarpMulti(); });
        QPointer<IconButton> wmg = wm;
        m_live.append([this, wmg] {
            if (wmg && c->mods && c->mods->buttons.size() > 1) wmg->setChecked(c->mods->buttons[1]->isChecked());
        });
        addSep();
    } else {
        btn("fliph", "mirrorNodeX", "Mirror the layer horizontally");
        btn("flipv", "mirrorNodeY", "Mirror the layer vertically");
        btn("rot90", "rotateLayerCW90", QString::fromUtf8("Rotate 90°"));
        addSep();
    }
    IconButton *touch = btn("pen_mode", QString(), QString(), false, [this] { toggleTouchMode(); });
    touch->setObjectName("tmTouchMode");
    touch->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    touch->setIconSize(QSize(sizes().icon - 4, sizes().icon - 4));
    QPointer<IconButton> tg = touch;
    auto touchText = [tg] {
        if (!tg) return;
        const bool procreate = transformTouch() == "procreate";
        tg->setText(procreate ? "Combined" : "Pen / finger");
        tg->setToolTip(procreate ? "Fingers: one drags the layer, two turn and resize it (combined)"
                                 : "The pen changes the box, a finger only moves the layer");
        tg->setFixedWidth(tg->sizeHint().width() + 12);
    };
    touchText();
    m_live.append(touchText);
    IconButton *sn = btn("snap", QString(), QString::fromUtf8("Snap: to the middle and the edges, turning in 15° steps"), true,
                         [this] { toggleSnap(); });
    QPointer<IconButton> sng = sn;
    m_live.append([sng] {
        if (sng) sng->setChecked(settingBool("tr_snap", false));
    });
    addSep();
    keyBtn("apply", Qt::Key_Return, "Apply the transform (Enter)");
    keyBtn("cancel", Qt::Key_Escape, "Cancel the transform (Esc)");
}

void ActionRow::fillAssist()
{
    QComboBox *combo = qobject_cast<QComboBox *>(opt("QComboBox", "availableAssistantsComboBox"));
    if (combo) {
        IconButton *kindBtn = new IconButton(QIcon(), "Which kind of guide to add", nullptr,
                                             combo->currentText(), false, sizes().btn - 4);
        setDropMark(kindBtn);
        const QFontMetrics fm = kindBtn->fontMetrics();
        int longest = 80;
        if (combo->count()) {
            longest = 0;
            for (int i = 0; i < combo->count(); ++i) longest = qMax(longest, fm.horizontalAdvance(combo->itemText(i)));
        }
        kindBtn->setFixedWidth(longest + 14 + 8 + 30);
        QPointer<QComboBox> cg = combo;
        auto fillFn = [this, cg](Popup *pop) {
            if (!cg) return;
            for (int i = 0; i < cg->count(); ++i) {
                pop->item(QIcon(), cg->itemText(i), [this, i] { setCombo("availableAssistantsComboBox", i); },
                          [this, i] { return comboIndex("availableAssistantsComboBox") == i; });
            }
        };
        QPointer<IconButton> kg = kindBtn;
        connect(kindBtn, &QToolButton::clicked, this, [this, kg, fillFn] {
            if (kg && c->popup) c->popup->toggle("assist", kg, fillFn);
        });
        m_cur->addWidget(kindBtn);
        kindBtn->show();
        m_live.append([kg, cg] {
            if (kg && cg) kg->setText(cg->currentText());
        });
    }
    addSep();
    spinSlider("Opacity", opt("QWidget", "assistantsGlobalOpacitySlider"), 0, 100, "%", 130);
    QWidget *dens = nullptr;
    for (QWidget *w : assistWidgets()) {
        QString text = w->objectName();
        if (auto *s = qobject_cast<QSpinBox *>(w)) text += s->prefix();
        if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) text += d->prefix();
        if (text.contains("ensity")) {
            dens = w;
            break;
        }
    }
    spinSlider("Density", dens, 1, 100, QString(), 130, 1.0);
    addSep();
    QAbstractButton *dl = qobject_cast<QAbstractButton *>(opt("QAbstractButton", "deleteAllAssistantsButton"));
    if (dl) {
        QPointer<QAbstractButton> dg = dl;
        btn("tl_del", QString(), "Remove all the guides", false, [dg] {
            if (dg) dg->click();
        });
    }
}

QList<QWidget *> ActionRow::assistWidgets() const
{
    QList<QWidget *> out;
    QDockWidget *dock = optionsDock();
    if (!dock) return out;
    for (QWidget *w : dock->findChildren<QWidget *>()) {
        if (hasValue(w) && w->isVisibleTo(dock)) out << w;
    }
    return out;
}

// ------------------------------------------------------------------ transform extras

void ActionRow::toggleTouchMode()
{
    const QString fresh = transformTouch() == "procreate" ? "split" : "procreate";
    setSetting("tr_touch", fresh);
    c->flash(fresh == "procreate" ? "Fingers drag, two fingers turn and resize (combined)"
                                  : "The pen changes the box, a finger only moves");
    syncChecks();
}

void ActionRow::toggleSnap()
{
    const bool on = !settingBool("tr_snap", false);
    setSettingBool("tr_snap", on);
    for (const char *a : {"view_snap_image_center", "view_snap_image_bounds"}) {
        if (has(a) && checked(a) != on) act(a);
    }
    c->flash(on ? QString::fromUtf8("Snapping on: middle, edges, 15° turns") : QString("Snapping off"));
    syncChecks();
}

bool ActionRow::warpDrawing() const
{
    QAbstractButton *r = qobject_cast<QAbstractButton *>(opt("QAbstractButton", "customRadioButton"));
    QAbstractButton *lock = qobject_cast<QAbstractButton *>(opt("QAbstractButton", "lockUnlockPointsButton"));
    if (!r || !r->isChecked()) return false;
    return lock && lock->text().contains("Lock") && !lock->text().contains("Unlock");
}

void ActionRow::toggleWarpPoints()
{
    QAbstractButton *r = qobject_cast<QAbstractButton *>(opt("QAbstractButton", "customRadioButton"));
    QAbstractButton *lock = qobject_cast<QAbstractButton *>(opt("QAbstractButton", "lockUnlockPointsButton"));
    if (!r || !lock) {
        c->flash("Krita's warp options are not ready yet");
        return;
    }
    if (!r->isChecked()) {
        r->click();
        c->flash("Tap the picture to add points, then tap the button again");
    } else {
        lock->click();
        c->flash(!warpDrawing() ? "Points are set: drag them to warp" : "Tap the picture to add points");
    }
    QTimer::singleShot(120, this, [this] { syncChecks(); });
}

void ActionRow::toggleWarpMulti()
{
    if (!c->mods || c->mods->buttons.size() < 2) return;
    IconButton *ctrlBtn = c->mods->buttons[1];
    ctrlBtn->setChecked(!ctrlBtn->isChecked());
    c->flash(ctrlBtn->isChecked() ? "Tap points to select several; tap the button again when done"
                                  : "One point at a time");
    syncChecks();
}

void ActionRow::syncChecks()
{
    for (const auto &p : m_checks) {
        if (!p.first) continue;
        const bool on = checked(p.second);
        if (p.first->isChecked() != on) p.first->setChecked(on);
    }
    const auto live = m_live;       // a rebuild may run from inside one of them
    for (const auto &update : live) update();
}

int ActionRow::itemCount() const
{
    return m_lay ? m_lay->count() : 0;
}

}
