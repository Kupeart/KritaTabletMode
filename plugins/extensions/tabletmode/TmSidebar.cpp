/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmSidebar.h"
#include "TmController.h"
#include "TmDock.h"
#include "TmDPad.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmSettings.h"

#include <QDoubleSpinBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>

#include <kis_canvas_resource_provider.h>

namespace Tm {

static const qreal MAX_SIZE = 1000.0;

qreal sizeToUnit(qreal px)
{
    return qBound(0.0, qLn(qMax(1.0, px)) / qLn(MAX_SIZE), 1.0);
}

qreal unitToSize(qreal u)
{
    const qreal v = qPow(MAX_SIZE, qBound(0.0, u, 1.0));
    return qMax(1.0, qRound(v * 10.0) / 10.0);
}

QString fmtSize(qreal px)
{
    return px < 10 ? QString("%1 px").arg(px, 0, 'f', 1) : QString("%1 px").arg(qRound(px));
}

// ------------------------------------------------------------------ VSlider

VSlider::VSlider(const QString &label, QWidget *parent)
    : QWidget(parent)
    , m_label(label)
{
    m_hold.setSingleShot(true);
    connect(&m_hold, &QTimer::timeout, this, &VSlider::held);
    setMinimumHeight(int(70 * sizes().scale));
    setFixedWidth(int(34 * sizes().scale));
    setCursor(Qt::SizeVerCursor);
}

void VSlider::setValue(qreal v, const QString &text)
{
    v = qBound(0.0, v, 1.0);
    if (!m_drag && (qAbs(v - m_value) > 1e-4 || text != m_text)) {
        m_value = v;
        m_text = text;
        update();
    }
}

void VSlider::setText(const QString &text)
{
    if (text != m_text) {
        m_text = text;
        update();
    }
}

void VSlider::setOff(const QString &why)
{
    if (why != m_off) {
        m_off = why;
        setToolTip(why);
        update();
    }
}

void VSlider::setMarks(QList<qreal> marks)
{
    std::sort(marks.begin(), marks.end());
    if (marks != m_marks) {
        m_marks = marks;
        update();
    }
}

qreal VSlider::yOf(qreal v) const
{
    const qreal r = height() - 2;
    return 1 + r - r * v;
}

bool VSlider::markNear(qreal y, qreal *mark) const
{
    qreal best = -1;
    for (qreal m : m_marks) {
        const qreal d = qAbs(yOf(m) - y);
        if (d <= 9 * sizes().scale && (best < 0 || d < best)) {
            best = d;
            *mark = m;
        }
    }
    return best >= 0;
}

void VSlider::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    if (!m_off.isEmpty()) {
        Q_EMIT refused();
        return;
    }
    m_drag = true;
    m_moved = false;
    m_heldDone = false;
    m_y0 = e->pos().y();
    m_v0 = m_value;
    m_hold.start(HOLD_MS);
    Q_EMIT pressed();
}

void VSlider::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_drag) return;
    if (qAbs(e->pos().y() - m_y0) > 6) {
        m_moved = true;
        m_hold.stop();
    }
    if (!m_moved || m_heldDone) return;
    const qreal v = qBound(0.0, m_v0 - (e->pos().y() - m_y0) / qMax(80.0, height() * 0.9), 1.0);
    if (qAbs(v - m_value) > 1e-4) {
        m_value = v;
        update();
        Q_EMIT valueChanged(v);
    }
}

void VSlider::mouseReleaseEvent(QMouseEvent *)
{
    m_hold.stop();
    if (!m_drag) return;
    m_drag = false;
    if (!m_moved && !m_heldDone) {
        qreal m;
        if (markNear(m_y0, &m)) Q_EMIT markTapped(m);
    }
    Q_EMIT released();
}

void VSlider::held()
{
    if (!m_drag || m_moved) return;
    m_heldDone = true;
    qreal m;
    if (markNear(m_y0, &m)) {
        Q_EMIT heldOnMark(m);
    } else {
        Q_EMIT heldElsewhere();
    }
}

void VSlider::mouseDoubleClickEvent(QMouseEvent *)
{
    m_drag = false;
    m_hold.stop();
    Q_EMIT doubleTapped();
}

void VSlider::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r(1, 1, width() - 2, height() - 2);
    p.setPen(QPen(t.edge, 1));
    p.setBrush(t.track);
    p.drawRoundedRect(r, 5, 5);
    const qreal fh = m_off.isEmpty() ? r.height() * m_value : 0;
    if (fh > 0.5) {
        p.setPen(Qt::NoPen);
        p.setBrush(t.fill);
        p.drawRoundedRect(QRectF(r.left() + 1, r.bottom() - fh, r.width() - 2, fh), 4, 4);
    }
    for (qreal m : m_marks) {                 // presets: short lines on both edges
        const qreal y = yOf(m);
        p.setPen(QPen(t.text, 2));
        p.drawLine(QPointF(r.left() + 2, y), QPointF(r.left() + 8, y));
        p.drawLine(QPointF(r.right() - 8, y), QPointF(r.right() - 2, y));
    }
    p.setPen(m_off.isEmpty() ? t.text : t.dim);
    Tm::setText(p, -0.5);
    p.translate(width() / 2.0, height() / 2.0);
    p.rotate(-90);
    const qreal h = height();
    const QRectF box(-h / 2 + 8, -width() / 2.0, h - 16, width());
    if (!m_off.isEmpty()) {
        p.drawText(box, Qt::AlignCenter, "No " + m_label.toLower());
        return;
    }
    const QFontMetrics fm = p.fontMetrics();
    if (fm.horizontalAdvance(m_label) + fm.horizontalAdvance(m_text) + 8 <= box.width()) {
        p.drawText(box, Qt::AlignVCenter | Qt::AlignLeft, m_label);
    }
    p.drawText(box, Qt::AlignVCenter | Qt::AlignRight, m_text);     // large text: the value only
}

// ------------------------------------------------------------------ SideStrip

SideStrip::SideStrip(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setProperty("tmName", QStringLiteral("tmSideStrip"));
    QVBoxLayout *lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 8, 6, 8);
    lay->setSpacing(4);
    mods = new IconButton(icon("shift"), "Shift / Ctrl / Alt", nullptr, QString(), true);
    mods->setObjectName("tmMods");
    lay->addWidget(mods, 0, Qt::AlignHCenter);
    size = new VSlider("Size");
    size->setObjectName("tmSizeSlider");
    lay->addWidget(size, 3, Qt::AlignHCenter);
    pressSize = new IconButton(icon("press"), "Pen pressure changes the size (all brushes)", nullptr, QString(), true);
    pressSize->setObjectName("tmPressSize");
    lay->addWidget(pressSize, 0, Qt::AlignHCenter);
    picker = new IconButton(icon("KritaSelected/KisToolColorSampler"),
                            "Eyedropper: tap = pick once, hold = pick while held");
    picker->setObjectName("tmPicker");
    lay->addWidget(picker, 0, Qt::AlignHCenter);
    eraser = new IconButton(icon("eraser_side"), "Eraser: tap = on / off, hold = erase while held", nullptr,
                            QString(), true);
    eraser->setObjectName("tmSideEraser");
    lay->addWidget(eraser, 0, Qt::AlignHCenter);
    opmode = new IconButton(icon("edit_b2"), "The lower slider: opacity or flow (tap to switch)");
    opmode->setObjectName("tmOpMode");
    lay->addWidget(opmode, 0, Qt::AlignHCenter);
    flowMode = setting("side_op_mode", "opacity") == "flow";
    opacity = new VSlider(flowMode ? "Flow" : "Opacity");
    opacity->setObjectName("tmOpacitySlider");
    connect(opacity, &VSlider::refused, this, [this] { c->flashAlways(opacity->off()); });
    lay->addWidget(opacity, 3, Qt::AlignHCenter);
    pressOp = new IconButton(icon("press"), "Pen pressure changes the opacity (all brushes)", nullptr, QString(), true);
    pressOp->setObjectName("tmPressOpacity");
    lay->addWidget(pressOp, 0, Qt::AlignHCenter);
    clear = new IconButton(icon("clear_layer"), "Clear the layer (Undo appears)");
    clear->hide();                       // Clear lives in the layer card now
    undo = new IconButton(icon("edit_undo"), "Undo (hold = repeat)", nullptr, QString::fromUtf8("↶"));
    undo->setObjectName("tmUndo");
    redo = new IconButton(icon("edit_redo"), "Redo (hold = repeat)", nullptr, QString::fromUtf8("↷"));
    redo->setObjectName("tmRedo");
    for (IconButton *b : {undo, redo}) {
        b->setAutoRepeat(true);
        b->setAutoRepeatDelay(500);
    }
    applyRepeat();
    tools = new IconButton(icon("tools"), "All tools", nullptr, QString(), true);
    tools->setObjectName("tmToolsSwitch");
    lay->addWidget(undo, 0, Qt::AlignHCenter);
    lay->addWidget(redo, 0, Qt::AlignHCenter);
    lay->addSpacing(6);
    lay->addWidget(tools, 0, Qt::AlignHCenter);
    setFixedWidth(sizes().btn + 12);

    connect(size, &VSlider::valueChanged, this, [this](qreal u) { sizeChanged(u); });
    connect(size, &VSlider::pressed, this, [this] { sizeChanged(size->value(), true); });
    connect(size, &VSlider::released, this, [this] { c->sizePreview(-1); });
    connect(size, &VSlider::doubleTapped, this, &SideStrip::typeSize);
    connect(size, &VSlider::markTapped, this, &SideStrip::presetTapped);
    connect(size, &VSlider::heldElsewhere, this, &SideStrip::presetSave);
    connect(size, &VSlider::heldOnMark, this, &SideStrip::presetDelete);
    connect(opmode, &QToolButton::clicked, this, &SideStrip::swapOpMode);
    connect(opacity, &VSlider::valueChanged, this, &SideStrip::opacityChanged);
    connect(opacity, &VSlider::doubleTapped, this, &SideStrip::typeOpacity);
    m_pickHold = new LongPress(picker, [this] { c->startSampling(false); }, 350, true);
    connect(picker, &QToolButton::released, this, &SideStrip::pickerReleased);
    m_eraseHold = new LongPress(eraser, [this] { eraseHoldStart(); }, 350, true);
    connect(eraser, &QToolButton::released, this, &SideStrip::eraserReleased);
    connect(eraser, &QToolButton::clicked, this, [this] { syncEraser(); });
    connect(pressSize, &QToolButton::clicked, this, [this](bool on) { c->setPressure("size", on); });
    connect(pressOp, &QToolButton::clicked, this, [this](bool on) { c->setPressure("opacity", on); });
    connect(clear, &QToolButton::clicked, this, [this] { c->clearLayer(); });
    connect(undo, &QToolButton::clicked, this, [] { act("edit_undo"); });
    connect(redo, &QToolButton::clicked, this, [] { act("edit_redo"); });
    connect(tools, &QToolButton::toggled, this, &SideStrip::toolsToggled);
    connect(mods, &QToolButton::toggled, this, &SideStrip::modsToggled);
}

int SideStrip::preferredHeight() const
{
    return layout()->sizeHint().height() + int(160 * sizes().scale);
}

void SideStrip::fit(int height)
{
    // On a short screen the buttons get a little smaller, so that they never lie on the sliders.
    const QList<IconButton *> buttons = {mods, pressSize, picker, eraser, opmode, pressOp, clear, undo, redo, tools};
    QVBoxLayout *lay = static_cast<QVBoxLayout *>(layout());
    const QMargins m = lay->contentsMargins();
    const int other = m.top() + m.bottom() + 6 + lay->spacing() * (lay->count() - 1)
        + size->minimumHeight() + opacity->minimumHeight();
    const int side = qMax(20, qMin(sizes().btn, (height - other) / int(buttons.size())));
    if (side != tools->width()) {
        for (IconButton *b : buttons) {
            b->setFixedSize(side, side);
            const int ic = qMin(sizes().icon, side - 8);
            b->setIconSize(QSize(ic, ic));
        }
        lay->activate();
    }
}

// ------------------------------------------------------------ eyedropper / eraser

void SideStrip::pickerReleased()
{
    if (m_pickHold->fired()) {
        c->stopSampling();
    } else {
        c->startSampling(true);
    }
}

void SideStrip::eraseHoldStart()
{
    // Held: erase only while the button is held.
    m_heldEraser = !checked("erase_action");
    if (m_heldEraser) c->eraserTapped();
    syncEraser();
}

void SideStrip::eraserReleased()
{
    if (m_eraseHold->fired()) {
        if (m_heldEraser && checked("erase_action")) c->eraserTapped();
        m_heldEraser = false;
    } else {
        if (c->currentTool() != BRUSH) c->pickTool(BRUSH);
        c->eraserTapped();
    }
    QTimer::singleShot(120, this, &SideStrip::syncEraser);
}

void SideStrip::syncEraser()
{
    const bool on = checked("erase_action");
    if (eraser->isChecked() != on && !eraser->isDown()) eraser->setChecked(on);
}

// ------------------------------------------------------------ size and its presets

SideStrip::Target SideStrip::sizeTarget() const
{
    // the brush, or Liquify's own size while Liquify is on
    Target t;
    if (c->row) {
        if (QDoubleSpinBox *liq = c->row->liquifySizeSpin()) {
            QPointer<QDoubleSpinBox> p(liq);
            t.value = liq->value();
            t.set = [p](qreal v) { if (p) p->setValue(v); };
            t.lo = liq->minimum();
            t.hi = liq->maximum();
            t.ok = true;
            return t;
        }
    }
    KisCanvasResourceProvider *rp = c->rp();
    if (!rp || !c->view()) return t;
    t.value = rp->size();
    Controller *ctrl = c;
    t.set = [ctrl](qreal v) { if (ctrl->rp()) ctrl->rp()->setSize(v); };
    t.lo = 1;
    t.hi = 10000;
    t.ok = true;
    return t;
}

void SideStrip::sizeChanged(qreal u, bool previewOnly)
{
    qreal px = unitToSize(u);
    if (!previewOnly) {
        const Target t = sizeTarget();
        if (t.ok) {
            px = qBound(t.lo, px, t.hi);
            t.set(px);
        }
    }
    size->setText(fmtSize(px));
    c->sizePreview(px);
}

QString SideStrip::presetKey() const
{
    KisCanvasResourceProvider *rp = c->rp();
    if (!rp || !rp->currentPreset() || !c->view()) return QString();
    return rp->currentPreset()->name();
}

QJsonObject SideStrip::presets() const
{
    return QJsonDocument::fromJson(setting("size_presets", "{}").toUtf8()).object();
}

void SideStrip::store(const QJsonObject &data)
{
    setSetting("size_presets", QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)));
    syncMarks();
}

static QList<qreal> sizesOf(const QJsonObject &data, const QString &key)
{
    QList<qreal> out;
    for (const QJsonValue &v : data.value(key).toArray()) out << v.toDouble();
    return out;
}

static QJsonArray toArray(QList<qreal> list)
{
    std::sort(list.begin(), list.end());
    QJsonArray a;
    for (qreal v : list) a.append(v);
    return a;
}

void SideStrip::presetSave()
{
    const Target t = sizeTarget();
    if (!t.ok) return;
    QJsonObject data = presets();
    const QString key = presetKey();
    QList<qreal> keep;
    for (qreal x : sizesOf(data, key)) {
        if (qAbs(x - t.value) > 0.05) keep << x;
    }
    keep << qRound(t.value * 10) / 10.0;
    data[key] = toArray(keep);
    store(data);
    c->flash(QString("Size preset saved: %1  (hold it to delete)").arg(fmtSize(t.value)));
}

void SideStrip::presetDelete(qreal u)
{
    QJsonObject data = presets();
    const QString key = presetKey();
    const QList<qreal> all = sizesOf(data, key);
    if (all.isEmpty()) return;
    qreal px = all.first();
    for (qreal x : all) {
        if (qAbs(sizeToUnit(x) - u) < qAbs(sizeToUnit(px) - u)) px = x;
    }
    QList<qreal> keep;
    for (qreal x : all) {
        if (x != px) keep << x;
    }
    data[key] = toArray(keep);
    store(data);
    QPointer<SideStrip> self(this);
    c->flash(QString("Size preset %1 deleted").arg(fmtSize(px)), "Undo", [self, key, px] {
        if (!self) return;
        QJsonObject d = self->presets();
        QList<qreal> back = sizesOf(d, key);
        back << px;
        d[key] = toArray(back);
        self->store(d);
    });
}

void SideStrip::presetTapped(qreal u)
{
    const QList<qreal> data = sizesOf(presets(), presetKey());
    if (data.isEmpty()) return;
    qreal px = data.first();
    for (qreal x : data) {
        if (qAbs(sizeToUnit(x) - u) < qAbs(sizeToUnit(px) - u)) px = x;
    }
    const Target t = sizeTarget();
    if (!t.ok) return;
    t.set(px);
    size->setValue(sizeToUnit(px), fmtSize(px));
    c->sizePreview(px);
    QPointer<Controller> ctrl(c);
    QTimer::singleShot(500, this, [ctrl] { if (ctrl) ctrl->sizePreview(-1); });
}

void SideStrip::applyRepeat()
{
    for (IconButton *b : {undo, redo}) b->setAutoRepeatInterval(repeatMs() + 50);
}

void SideStrip::syncMarks()
{
    QList<qreal> marks;
    for (qreal x : sizesOf(presets(), presetKey())) marks << sizeToUnit(x);
    size->setMarks(marks);
}

// ------------------------------------------------------------ opacity, typing

void SideStrip::opacityChanged(qreal u)
{
    if (KisCanvasResourceProvider *rp = c->rp()) {
        if (flowMode) {
            rp->setFlow(qRound(u * 100) / 100.0);
        } else {
            rp->setOpacity(qRound(u * 100) / 100.0);
        }
    }
    opacity->setText(QString("%1%").arg(qRound(u * 100)));
}

void SideStrip::swapOpMode()
{
    flowMode = !flowMode;
    setSetting("side_op_mode", flowMode ? "flow" : "opacity");
    opacity->setLabel(flowMode ? "Flow" : "Opacity");
    pressOp->setEnabled(!flowMode);
    if (KisCanvasResourceProvider *rp = c->rp()) sync(rp->size(), rp->opacity());
    opacity->update();
    c->flash(flowMode ? "The lower slider now changes the flow" : "The lower slider now changes the opacity");
}

void SideStrip::typeSize()
{
    const Target t = sizeTarget();
    if (t.ok) c->numberPad("Brush size (px)", t.value, t.lo, t.hi, t.set);
}

void SideStrip::typeOpacity()
{
    KisCanvasResourceProvider *rp = c->rp();
    if (!rp || !c->view()) return;
    if (!opacity->off().isEmpty()) {
        c->flashAlways(opacity->off());
        return;
    }
    Controller *ctrl = c;
    if (flowMode) {
        c->numberPad("Flow %", qRound(rp->flow() * 100), 0, 100,
                     [ctrl](qreal x) { if (ctrl->rp()) ctrl->rp()->setFlow(x / 100.0); });
    } else {
        c->numberPad("Opacity %", qRound(rp->opacity() * 100), 0, 100,
                     [ctrl](qreal x) { if (ctrl->rp()) ctrl->rp()->setOpacity(x / 100.0); });
    }
}

void SideStrip::sync(qreal sizePx, qreal op)
{
    size->setValue(sizeToUnit(sizePx), fmtSize(sizePx));
    KisCanvasResourceProvider *rp = c->view() ? c->rp() : nullptr;
    if (flowMode && rp) op = rp->flow();
    const QString what = flowMode ? "flow" : "opacity";
    const bool ok = !rp || !rp->currentPreset() || brushHas(rp->currentPreset()->name(), what);
    opacity->setOff(ok ? QString() : QString("This brush type ignores %1").arg(what));
    pressOp->setEnabled(!flowMode);        // a setting for all brushes
    opacity->setValue(op, QString("%1%").arg(qRound(op * 100)));
    syncEraser();
    if (pressSize->isChecked() != c->pressureOn("size")) pressSize->setChecked(c->pressureOn("size"));
    if (pressOp->isChecked() != c->pressureOn("opacity")) pressOp->setChecked(c->pressureOn("opacity"));
}

// ------------------------------------------------------------------ ModifierDrawer

ModifierDrawer::ModifierDrawer(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    QVBoxLayout *lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 8, 6, 8);
    lay->setSpacing(6);
    const struct { const char *name; int key; } keys[] = {
        {"Shift", Qt::Key_Shift}, {"Ctrl", Qt::Key_Control}, {"Alt", Qt::Key_Alt}};
    for (const auto &k : keys) {
        const QString name = k.name;
        IconButton *b = new IconButton(icon(name.toLower()), QString("Hold %1 (tap again to release)").arg(name),
                                       nullptr, QString(), true);
        b->setObjectName("tmMod" + name);
        const int key = k.key;
        connect(b, &QToolButton::toggled, this, [this, key](bool on) {
            sendKey(c->qwin, key, on, !on, mods());
        });
        lay->addWidget(b);
        buttons << b;
    }
    adjustSize();
}

Qt::KeyboardModifiers ModifierDrawer::mods() const
{
    const Qt::KeyboardModifier flags[] = {Qt::ShiftModifier, Qt::ControlModifier, Qt::AltModifier};
    Qt::KeyboardModifiers m = Qt::NoModifier;
    for (int i = 0; i < buttons.size(); ++i) {
        if (buttons[i]->isChecked()) m |= flags[i];
    }
    return m;
}

void ModifierDrawer::releaseAll()
{
    for (IconButton *b : buttons) {
        if (b->isChecked()) b->setChecked(false);
    }
}

// ------------------------------------------------------------------ SizePreview

SizePreview::SizePreview(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    hide();
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &QWidget::hide);
}

void SizePreview::showSize(qreal d)
{
    QWidget *par = parentWidget();
    d = qMax(4.0, qMin(qreal(qMin(par->width(), par->height()) - 40), d));
    m_d = d;
    const int s = int(d) + 8;
    setGeometry((par->width() - s) / 2, (par->height() - s) / 2, s, s);
    show();
    raise();
    update();
    m_timer.start(700);
}

void SizePreview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF ctr(width() / 2.0, height() / 2.0);
    p.setBrush(Qt::NoBrush);
    p.setPen(pen(QColor(0, 0, 0, 160), 3));
    p.drawEllipse(ctr, m_d / 2, m_d / 2);
    p.setPen(pen(QColor(255, 255, 255, 230), 1.4));
    p.drawEllipse(ctr, m_d / 2, m_d / 2);
}

}
