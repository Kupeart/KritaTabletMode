/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmToolGroups.h"
#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmSettings.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QVBoxLayout>

namespace Tm {

const QStringList PSEUDO_TOOLS = {"tm:smudge", "tm:eraser"};
const QStringList ALONE_TOOLS = {"SvgTextTool", "KritaShape/KisToolKnife"};

const QList<QPair<QString, QString>> &toolNames()
{
    static const QList<QPair<QString, QString>> names = {
        {"KritaShape/KisToolBrush", "Freehand brush"}, {"KritaShape/KisToolDyna", "Dynamic brush"},
        {"KritaShape/KisToolMultiBrush", "Multibrush"}, {"KritaShape/KisToolRectangle", "Rectangle"},
        {"KritaShape/KisToolEllipse", "Ellipse"}, {"KritaShape/KisToolLine", "Line"}, {"KisToolPolygon", "Polygon"},
        {"KisToolPolyline", "Polyline"}, {"KritaSelected/KisToolColorSampler", "Eyedropper"},
        {"KisToolSelectSimilar", "Similar colours"}, {"KisToolSelectOutline", "Lasso selection"},
        {"KisToolSelectRectangular", "Rectangle selection"}, {"KisToolSelectElliptical", "Ellipse selection"},
        {"KisToolSelectContiguous", "Magic wand"}, {"KisToolSelectMagnetic", "Magnetic selection"},
        {"KisToolSelectPath", "Bezier selection"}, {"KisToolSelectPolygonal", "Polygon selection"},
        {"KisToolTransform", "Transform"}, {"KritaTransform/KisToolMove", "Move"}, {"KisToolCrop", "Crop"},
        {"KritaFill/KisToolFill", "Fill"}, {"KritaFill/KisToolGradient", "Gradient"},
        {"KisToolEncloseAndFill", "Enclose and fill"}, {"KritaShape/KisToolLazyBrush", "Colorize mask"},
        {"KritaShape/KisToolSmartPatch", "Smart patch"}, {"KritaShape/KisToolMeasure", "Measure"},
        {"KisAssistantTool", "Assistants"}, {"KisToolPath", "Bezier curve"}, {"KarbonCalligraphyTool", "Calligraphy"},
        {"KisToolPencil", "Freehand path"}, {"PathTool", "Edit shapes"}, {"InteractionTool", "Select shapes"},
        {"SvgTextTool", "Text"}, {"KritaShape/KisToolKnife", "Knife"}, {"PanTool", "Pan"}, {"ZoomTool", "Zoom"},
        {"ToolReferenceImages", "Reference images"}, {"tm:smudge", "Smudge"}, {"tm:eraser", "Eraser"}};
    return names;
}

QString toolName(const QString &tool)
{
    for (const auto &n : toolNames()) {
        if (n.first == tool) return n.second;
    }
    return tool;
}

const QList<ToolFamily> &toolFamilies()
{
    static const QList<ToolFamily> f = {
        {"paint", "Brushes", "KritaShape/KisToolBrush",
         {"KritaShape/KisToolBrush", "tm:smudge", "tm:eraser", "KritaShape/KisToolDyna", "KritaShape/KisToolMultiBrush"}},
        {"shape", "Shapes and lines", "KritaShape/KisToolRectangle",
         {"KritaShape/KisToolRectangle", "KritaShape/KisToolEllipse", "KritaShape/KisToolLine", "KisToolPolygon",
          "KisToolPolyline"}},
        {"sample", "Sampling", "KritaSelected/KisToolColorSampler",
         {"KritaSelected/KisToolColorSampler", "KisToolSelectSimilar"}},
        {"select", "Selection", "KisToolSelectOutline",
         {"KisToolSelectOutline", "KisToolSelectRectangular", "KisToolSelectElliptical", "KisToolSelectContiguous",
          "KisToolSelectMagnetic", "KisToolSelectPath"}},
        {"move", "Move", "KisToolTransform", {"KisToolTransform", "KritaTransform/KisToolMove"}},
        {"fill", "Fill", "KritaFill/KisToolFill",
         {"KritaFill/KisToolFill", "KritaFill/KisToolGradient", "KisToolEncloseAndFill", "KritaShape/KisToolLazyBrush",
          "KritaShape/KisToolSmartPatch"}},
        {"measure", "Measure and plan", "KritaShape/KisToolMeasure", {"KritaShape/KisToolMeasure", "KisAssistantTool"}},
        {"vector", "Vector", "KisToolPath", {"KisToolPath", "KarbonCalligraphyTool", "KisToolPencil", "PathTool", "InteractionTool"}},
    };
    return f;
}

namespace {
QJsonObject readObj(const QString &key)
{
    const QJsonDocument d = QJsonDocument::fromJson(setting(key, "{}").toUtf8());
    return d.isObject() ? d.object() : QJsonObject();
}

void writeObj(const QString &key, const QJsonObject &o)
{
    setSetting(key, QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}
}

QString placeOf(const QString &tool)
{
    const QString moved = readObj("tool_layout").value(tool).toString();
    if (!moved.isEmpty()) return moved;
    for (const ToolFamily &f : toolFamilies()) {
        if (f.tools.contains(tool)) return f.key;
    }
    return ALONE_TOOLS.contains(tool) ? "alone" : "hidden";
}

void setPlace(const QString &tool, const QString &where)
{
    QJsonObject layout = readObj("tool_layout");
    layout[tool] = where;
    writeObj("tool_layout", layout);
}

QString defaultOf(const QString &key)
{
    const QString got = readObj("tool_default").value(key).toString();
    if (!got.isEmpty()) return got;
    for (const ToolFamily &f : toolFamilies()) {
        if (f.key == key) return f.defaultTool;
    }
    return QString();
}

void setDefault(const QString &key, const QString &tool)
{
    QJsonObject got = readObj("tool_default");
    got[key] = tool;
    writeObj("tool_default", got);
    QJsonObject last = readObj("tool_last");
    last[key] = tool;
    writeObj("tool_last", last);
}

void resetToolGroups()
{
    for (const char *key : {"tool_layout", "tool_default", "tool_last"}) setSetting(key, "{}");
}

QList<ToolColumn> toolColumns()
{
    QStringList haveTools;
    for (const auto &n : toolNames()) {
        if (has(n.first) || PSEUDO_TOOLS.contains(n.first)) haveTools << n.first;
    }
    QList<ToolColumn> out;
    for (const ToolFamily &f : toolFamilies()) {
        if (f.key == "select" && !settingBool("select_in_column", false)) {
            continue;       // the selection tools live in the top bar's selection button and the bottom bar
        }
        QStringList members;
        for (const QString &t : f.tools) {
            if (haveTools.contains(t) && placeOf(t) == f.key) members << t;
        }
        for (const QString &t : haveTools) {
            if (!f.tools.contains(t) && placeOf(t) == f.key) members << t;
        }
        if (!members.isEmpty()) out.append({f.key, f.name, members});
    }
    for (const QString &t : haveTools) {
        if (placeOf(t) == "alone") out.append({"alone:" + t, toolName(t), {t}});
    }
    return out;
}

// ================================================================== GroupButton

GroupButton::GroupButton(ToolPanel *column, const QString &k, const QString &n, const QStringList &ts, int size)
    : QToolButton(column)
    , key(k)
    , name(n)
    , tools(ts)
    , m_column(column)
{
    setObjectName("tmToolGroup_" + QString(k).replace(':', '_').replace('/', '_'));
    const QString last = readObj("tool_last").value(key).toString();
    tool = tools.contains(last) ? last : (tools.size() > 1 ? defaultOf(key) : tools.first());
    if (!tools.contains(tool)) tool = tools.first();
    setFixedSize(size, size);
    const int ic = qMin(sizes().icon, size - 8);
    setIconSize(QSize(ic, ic));
    setCheckable(true);
    setFocusPolicy(Qt::NoFocus);
    showTool(tool);
    m_hold.setSingleShot(true);
    connect(&m_hold, &QTimer::timeout, this, &GroupButton::fan);
}

void GroupButton::showTool(const QString &t)
{
    tool = t;
    const QIcon ic = Tm::icon(t);
    if (ic.isNull()) {
        setText(toolName(t).left(2));
    } else {
        setIcon(ic);
    }
    setToolTip(toolName(t) + (tools.size() > 1 ? QString("  (hold = %1)").arg(name) : QString()));
}

void GroupButton::fan()
{
    m_hold.stop();
    if (tools.size() > 1) {
        m_fanned = true;
        setDown(false);
        m_column->openFan(this);
    }
}

void GroupButton::mousePressEvent(QMouseEvent *e)
{
    e->accept();
    m_down = e->globalPos();
    m_hasDown = true;
    m_fanned = false;
    setDown(true);
    ToolFan *f = m_column->fan;
    if (f && !f->isHidden() && f->button != this) f->hide();
    if (tools.size() > 1) m_hold.start(350);
}

void GroupButton::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_hasDown) return;
    if (!m_fanned && (e->globalPos() - m_down).manhattanLength() > 14) fan();   // press and slide: one motion
    if (m_fanned && m_column->fan) m_column->fan->hover(e->globalPos());
}

void GroupButton::mouseReleaseEvent(QMouseEvent *e)
{
    m_hold.stop();
    const bool was = m_hasDown;
    m_hasDown = false;
    setDown(false);
    if (!was) return;
    if (m_fanned) {
        const QString t = m_column->fan ? m_column->fan->toolAt(e->globalPos()) : QString();
        if (!t.isEmpty()) m_column->pick(t);
    } else if (rect().contains(e->pos())) {
        m_column->tapped(this);
    }
}

void GroupButton::paintEvent(QPaintEvent *e)
{
    QToolButton::paintEvent(e);
    if (tools.size() > 1) {         // a corner mark: there is more behind this button
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(theme().dim);
        const int w = width(), h = height(), s = qMax(5, int(7 * sizes().scale));
        p.drawPolygon(QPolygonF({QPointF(w - 2, h - 2 - s), QPointF(w - 2, h - 2), QPointF(w - 2 - s, h - 2)}));
    }
}

// ================================================================== ToolFan

ToolFan::ToolFan(ToolPanel *column, QWidget *parent)
    : Panel(parent)
    , m_column(column)
{
    setObjectName("tmToolFan");
    m_rowH = qMax(30, int(sizes().btn * 1.05));
    setFixedWidth(int(240 * qMax(sizes().scale, 0.8)));
    hide();
}

void ToolFan::openFor(GroupButton *b)
{
    button = b;
    m_hot.clear();
    m_rows.clear();
    for (int i = 0; i < b->tools.size(); ++i) m_rows.append({b->tools[i], 6 + i * m_rowH, 6 + (i + 1) * m_rowH});
    setFixedHeight(12 + m_rows.size() * m_rowH);
    QWidget *host = parentWidget();
    const QPoint at = b->mapTo(host, QPoint(b->width() + 8, 0));
    int x = at.x();
    if (x + width() > host->width() - 4) x = b->mapTo(host, QPoint(0, 0)).x() - width() - 8;   // left-handed layout
    x = qMax(4, qMin(x, host->width() - width() - 4));
    move(x, qMax(4, qMin(at.y() - 6, host->height() - height() - 4)));
    show();
    raise();
    update();
}

QString ToolFan::toolAt(const QPoint &gpos) const
{
    const QPoint p = mapFromGlobal(gpos);
    if (!rect().contains(p)) return QString();
    for (const Row &r : m_rows) {
        if (r.top <= p.y() && p.y() < r.bottom) return r.tool;
    }
    return QString();
}

void ToolFan::hover(const QPoint &gpos)
{
    const QString t = toolAt(gpos);
    if (t != m_hot) {
        m_hot = t;
        update();
    }
}

void ToolFan::mousePressEvent(QMouseEvent *e) { hover(e->globalPos()); }
void ToolFan::mouseMoveEvent(QMouseEvent *e) { hover(e->globalPos()); }

void ToolFan::mouseReleaseEvent(QMouseEvent *e)
{
    const QString t = toolAt(e->globalPos());
    if (!t.isEmpty()) m_column->pick(t);
}

void ToolFan::paintEvent(QPaintEvent *e)
{
    Panel::paintEvent(e);
    const Theme &T = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    setText(p);
    const int side = qMin(sizes().icon, m_rowH - 10);
    for (const Row &r : m_rows) {
        const QRectF rr(5, r.top + 1, width() - 10, r.bottom - r.top - 2);
        if (r.tool == m_hot || (button && r.tool == button->tool)) {
            p.setPen(Qt::NoPen);
            p.setBrush(r.tool == m_hot ? T.hi : T.sel);
            p.drawRoundedRect(rr, 6, 6);
        }
        icon(r.tool).paint(&p, 12, int(r.top + (m_rowH - side) / 2.0), side, side);
        p.setPen(T.text);
        p.drawText(rr.adjusted(side + 18, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft, toolName(r.tool));
    }
}

// ================================================================== ToolPanel

ToolPanel::ToolPanel(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmTools");
    m_lay = new QVBoxLayout(this);
    m_lay->setContentsMargins(4, 6, 4, 6);
    m_lay->setSpacing(3);
    m_size = sizes().btn;
    fan = new ToolFan(this, parent);
    setFixedWidth(sizes().btn + 8);
    build();
}

void ToolPanel::build()
{
    for (GroupButton *b : groups) {
        b->hide();
        b->deleteLater();
    }
    groups.clear();
    while (m_lay->count()) delete m_lay->takeAt(0);
    for (const ToolColumn &col : toolColumns()) {
        GroupButton *b = new GroupButton(this, col.key, col.name, col.tools, m_size);
        groups << b;
        m_lay->addWidget(b, 0, Qt::AlignHCenter);
        b->show();
    }
    m_lay->addStretch(1);
    if (!current.isEmpty()) sync(current);
}

int ToolPanel::fullHeight() const
{
    return groups.size() * (m_size + 3) + 14;
}

void ToolPanel::fit(int avail)
{
    // smaller buttons rather than a scrolling column on a short screen
    const int n = qMax(1, int(groups.size()));
    const int size = qMax(24, qMin(sizes().btn, int((avail - 14) / n) - 3));
    if (size != m_size) {
        m_size = size;
        build();
    }
}

GroupButton *ToolPanel::buttonFor(const QString &tool) const
{
    for (GroupButton *b : groups) {
        if (b->tools.contains(tool)) return b;
    }
    return nullptr;
}

void ToolPanel::openFan(GroupButton *button)
{
    if (fan) fan->openFor(button);
}

void ToolPanel::tapped(GroupButton *button)
{
    if (fan && !fan->isHidden()) fan->hide();
    if (c->effectiveTool() == button->tool) {
        sync(button->tool);
        c->toolOptions();
    } else {
        pick(button->tool);
    }
}

void ToolPanel::pick(const QString &tool)
{
    if (fan) fan->hide();
    if (GroupButton *b = buttonFor(tool)) remember(b, tool);
    if (tool == "KritaShape/KisToolBrush" && (c->inSmudge() || checked("erase_action"))) {
        c->backToPaint();       // the Brush entry of the family: back to the painting brush
    } else {
        c->pickTool(tool);
    }
    Q_EMIT toolPicked(tool);
}

void ToolPanel::remember(GroupButton *button, const QString &tool)
{
    button->showTool(tool);
    if (button->tools.size() > 1) {
        QJsonObject last = readObj("tool_last");
        if (last.value(button->key).toString() != tool) {
            last[button->key] = tool;
            writeObj("tool_last", last);
        }
    }
}

void ToolPanel::sync(const QString &tool)
{
    current = tool;
    for (GroupButton *b : groups) {
        const bool on = b->tools.contains(tool);
        if (on && b->tool != tool) remember(b, tool);
        if (b->isChecked() != on) b->setChecked(on);
    }
}

void ToolPanel::hideEvent(QHideEvent *e)
{
    if (fan) fan->hide();
    Panel::hideEvent(e);
}

}
