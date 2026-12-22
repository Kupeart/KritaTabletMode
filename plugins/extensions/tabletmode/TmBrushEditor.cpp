/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmBrushEditor.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDomDocument>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScroller>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

#include <KisResourceModel.h>
#include <KisResourceTypes.h>
#include <KoResource.h>
#include <kis_canvas_resource_provider.h>

#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmSettings.h"

namespace Tm {

// ---------------------------------------------------------------------- the settings
const QList<BrushSpec> &brushSpecs()
{
    static const QList<BrushSpec> specs = {
        {"Shape", "Size", "size", "", 1, 1000, 1, " px"},
        {"Shape", "Hardness", "fade", "", 0, 100, 100, "%"},
        {"Shape", "Roundness", "mg", "ratio", 1, 100, 100, "%"},
        {"Shape", "Angle", "angle", "", 0, 360, 1, QString::fromUtf8("°")},
        {"Shape", "Spikes", "mg", "spikes", 2, 20, 1, ""},
        {"Stroke", "Spacing", "bd", "spacing", 1, 300, 100, "%"},
        {"Stroke", "Auto spacing", "bdbool", "useAutoSpacing", 0, 1, 1, ""},
        {"Stroke", "Density", "bd", "density", 0, 100, 100, "%"},
        {"Stroke", "Scatter", "param", "ScatterValue", 0, 500, 100, "%"},
        {"Stroke", "Scatter changes (dynamics)", "bool", "PressureScatter", 0, 1, 1, ""},
        {"Opacity", "Opacity", "viewop", "", 0, 100, 100, "%"},
        {"Opacity", "Flow", "param", "FlowValue", 0, 100, 100, "%"},
        {"Opacity", "Blend mode", "choice", "CompositeOp", 0, 0, 0, ""},
        {"Pressure", "Size follows pressure (all brushes)", "global", "size", 0, 1, 1, ""},
        {"Pressure", "Opacity follows pressure (all brushes)", "global", "opacity", 0, 1, 1, ""},
        {"Pressure", "Flow follows pressure", "bool", "FlowUseCurve", 0, 1, 1, ""},
        {"Pressure", "Darken follows pressure", "bool", "DarkenUseCurve", 0, 1, 1, ""},
        {"Pressure", "Rotation changes (dynamics)", "bool", "PressureRotation", 0, 1, 1, ""},
        {"Texture", "Texture", "bool", "Texture/Pattern/Enabled", 0, 1, 1, ""},
        {"Texture", "Texture scale", "param", "Texture/Pattern/Scale", 10, 1000, 100, "%"},
        {"Texture", "Brightness", "param", "Texture/Pattern/Brightness", -100, 100, 100, ""},
        {"Texture", "Contrast", "param", "Texture/Pattern/Contrast", 0, 200, 100, "%"},
        {"Smudge", "Smudge length", "param", "SmudgeRateValue", 0, 100, 100, "%"},
        {"Smudge", "Colour rate", "param", "ColorRateValue", 0, 100, 100, "%"},
        {"Smudge", "Smudge radius", "param", "SmudgeRadiusValue", 0, 300, 100, "%"},
        {"Smudge", "Dulling instead of smearing", "bool01", "SmudgeRateMode", 0, 1, 1, ""},
        {"MyPaint", "Radius (log)", "param", "MyPaint/diameter", -200, 600, 100, ""},
        {"MyPaint", "Hardness", "param", "MyPaint/hardness", 0, 100, 100, "%"},
        {"Mirror", "Mirror left-right", "bool", "HorizontalMirrorEnabled", 0, 1, 1, ""},
        {"Mirror", "Mirror up-down", "bool", "VerticalMirrorEnabled", 0, 1, 1, ""},
    };
    return specs;
}

const BrushSpec *brushSpec(const QString &label, const QString &notCat)
{
    for (const BrushSpec &s : brushSpecs())
        if (s.label == label && (notCat.isEmpty() || s.cat != notCat)) return &s;
    return nullptr;
}

QStringList brushCategories()
{
    return {"Shape", "Stroke", "Opacity", "Pressure", "Texture", "Smudge", "MyPaint", "Mirror"};
}

QStringList brushBlends()
{
    return {"normal", "multiply", "screen", "overlay", "darken", "lighten", "color_dodge", "color_burn", "add",
            "erase", "behind"};
}

// ---------------------------------------------------------------------- reading and writing the preset XML
namespace {
QRegularExpression paramRe(const QString &name)
{
    return QRegularExpression(QString("(<param[^>]*\\bname=\"%1\"[^>]*>(?:<!\\[CDATA\\[)?)(.*?)((?:\\]\\]>)?</param>)")
                                  .arg(QRegularExpression::escape(name)),
                              QRegularExpression::DotMatchesEverythingOption);
}

QRegularExpression attrRe(const QString &tag, const QString &attr)
{
    return QRegularExpression(QString("(<%1\\b[^>]*\\b%2=\")([^\"]*)(\")")
                                  .arg(QRegularExpression::escape(tag), QRegularExpression::escape(attr)));
}

bool num(const QString &s, qreal *out)
{
    bool ok = false;
    const qreal v = s.trimmed().toDouble(&ok);
    if (ok && out) *out = v;
    return ok;
}

const QHash<QString, QString> &tipTypes()
{
    static const QHash<QString, QString> t = {{".png", "png_brush"}, {".jpg", "png_brush"},
                                              {".jpeg", "png_brush"}, {".gbr", "gbr_brush"},
                                              {".gih", "gbr_brush"}, {".svg", "svg_brush"}};
    return t;
}
}

QString getParam(const QString &xml, const QString &name, bool *found)
{
    const QRegularExpressionMatch m = paramRe(name).match(xml);
    if (found) *found = m.hasMatch();
    return m.hasMatch() ? m.captured(2) : QString();
}

QString setParam(const QString &xml, const QString &name, const QString &value)
{
    const QRegularExpressionMatch m = paramRe(name).match(xml);
    if (!m.hasMatch()) return xml;
    QString out = xml;
    out.replace(m.capturedStart(0), m.capturedLength(0), m.captured(1) + value + m.captured(3));
    return out;
}

QString getAttr(const QString &xml, const QString &tag, const QString &attr, bool *found)
{
    bool have = false;
    const QString bd = getParam(xml, "brush_definition", &have);
    if (found) *found = false;
    if (!have || bd.isEmpty()) return QString();
    const QRegularExpressionMatch m = attrRe(tag, attr).match(bd);
    if (found) *found = m.hasMatch();
    return m.hasMatch() ? m.captured(2) : QString();
}

QString setAttr(const QString &xml, const QString &tag, const QString &attr, const QString &value)
{
    bool have = false;
    const QString bd = getParam(xml, "brush_definition", &have);
    if (!have) return xml;
    const QRegularExpressionMatch m = attrRe(tag, attr).match(bd);
    QString nbd = bd;
    if (m.hasMatch()) nbd.replace(m.capturedStart(0), m.capturedLength(0), m.captured(1) + value + m.captured(3));
    return setParam(xml, "brush_definition", nbd);
}

QPair<QString, QString> currentTip(const QString &xml)
{
    const QString bd = getParam(xml, "brush_definition");
    bool have = false;
    const QString f = getAttr(xml, "Brush", "filename", &have);
    if (have && !f.isEmpty()) return {"file", f};
    if (bd.contains("type=\"auto_brush\"")) {
        const QString t = getAttr(xml, "MaskGenerator", "type");
        return {"shape", t.isEmpty() ? QString("circle") : t};
    }
    return {QString(), QString()};
}

QString setTip(const QString &xml, const QString &kind, const QString &value, const QString &ttype)
{
    bool have = false;
    const QString bd = getParam(xml, "brush_definition", &have);
    if (!have) return xml;
    const QRegularExpressionMatch m = QRegularExpression("<Brush\\b([^>]*?)/?>").match(bd);
    if (!m.hasMatch()) return xml;
    // the attributes in their order (Python 3 dicts keep it)
    QList<QPair<QString, QString>> attrs;
    auto it = QRegularExpression("(\\w+)=\"([^\"]*)\"").globalMatch(m.captured(1));
    while (it.hasNext()) {
        const QRegularExpressionMatch a = it.next();
        attrs << qMakePair(a.captured(1), a.captured(2));
    }
    auto get = [&attrs](const QString &k) {
        for (const auto &a : attrs)
            if (a.first == k) return a.second;
        return QString();
    };
    auto pop = [&attrs](const QString &k) {
        for (int i = 0; i < attrs.size(); ++i)
            if (attrs[i].first == k) {
                attrs.removeAt(i);
                return;
            }
    };
    auto put = [&attrs](const QString &k, const QString &v) {
        for (auto &a : attrs)
            if (a.first == k) {
                a.second = v;
                return;
            }
        attrs << qMakePair(k, v);
    };
    auto head = [&attrs] {
        QStringList parts;
        for (const auto &a : attrs) parts << QString("%1=\"%2\"").arg(a.first, a.second);
        return parts.join(' ');
    };
    const bool oldAuto = get("type") == "auto_brush";
    QString fresh;
    if (kind == "shape") {
        if (oldAuto) return setAttr(xml, "MaskGenerator", "type", value);
        pop("filename");
        pop("scale");
        put("type", "auto_brush");
        put("useAutoSpacing", "1");
        fresh = QString("<Brush %1><MaskGenerator ratio=\"1\" type=\"%2\" vfade=\"0\" id=\"default\" spikes=\"2\" "
                        "antialiasEdges=\"1\" hfade=\"0\" diameter=\"50\"/></Brush>")
                    .arg(head(), value);
    } else {
        if (oldAuto) {
            put("scale", "0.5");
            pop("useAutoSpacing");
            put("useAutoSpacing", "0");
        }
        put("type", ttype);
        put("filename", value);
        fresh = QString("<Brush %1/>").arg(head());
    }
    return setParam(xml, "brush_definition", fresh);
}

QString fmtNumber(qreal v)
{
    if (v == std::floor(v) && std::abs(v) < 1e15) return QString::number(qint64(v));
    QString s = QString::number(v, 'f', 6);
    while (s.endsWith('0')) s.chop(1);
    if (s.endsWith('.')) s.chop(1);
    return s;
}

QString presetXml(KisPaintOpPresetSP preset)
{
    if (!preset) return QString();
    QDomDocument doc;
    QDomElement root = doc.createElement("Preset");
    preset->toXML(doc, root);
    doc.appendChild(root);
    return doc.toString();
}

void presetFromXml(KisPaintOpPresetSP preset, const QString &xml)
{
    if (!preset) return;
    QDomDocument doc;
    if (!doc.setContent(xml)) return;
    preset->fromXML(doc.documentElement(), preset->resourcesInterface());
    preset->setDirty(true);
}

// ---------------------------------------------------------------------- tip picker
namespace {
QHash<QString, QPixmap> &tipCache()
{
    static QHash<QString, QPixmap> cache;
    return cache;
}

QIcon shapeIcon(const QString &shape)
{
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(QColor(235, 235, 235));
    p.setPen(Qt::NoPen);
    if (shape == "circle") p.drawEllipse(10, 10, 44, 44);
    else p.drawRect(12, 12, 40, 40);
    p.end();
    return QIcon(pm);
}
}

TipPicker::TipPicker(BrushEditor *editor)
    : m_ed(editor)
{
    setObjectName("tmBrushTips");
    const Theme &T = theme();
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(4);
    QLabel *lab = new QLabel("Brush tip");
    lab->setProperty("dim", QStringLiteral("true"));
    lay->addWidget(lab);
    m_area = new QScrollArea;
    m_area->setWidgetResizable(true);
    m_area->setFrameShape(QFrame::NoFrame);
    m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_area->setFixedHeight(int(190 * sizes().scale));
    m_area->setStyleSheet(QString("QScrollArea { background: %1; border-radius: 8px; }").arg(Theme::rgba(T.chip)));
    QScroller::grabGesture(m_area->viewport(), QScroller::TouchGesture);
    new ContentDrag(m_area);
    QWidget *box = new QWidget;
    m_grid = new QGridLayout(box);
    m_grid->setContentsMargins(6, 6, 6, 6);
    m_grid->setSpacing(6);
    m_area->setWidget(box);
    lay->addWidget(m_area);
    m_side = int(62 * sizes().scale);
    fill();
}

void TipPicker::add(int i, const QIcon &ic, const QString &tip, const QPair<QString, QString> &key,
                    std::function<void()> fn)
{
    const Theme &T = theme();
    auto *b = new QToolButton;
    b->setIcon(ic);
    b->setIconSize(QSize(m_side - 12, m_side - 12));
    b->setFixedSize(m_side, m_side);
    b->setToolTip(tip);
    b->setCheckable(true);
    b->setStyleSheet(QString("QToolButton { background: %1; border: 1px solid %2; border-radius: 6px; }"
                             "QToolButton:checked { background: %3; border: 2px solid %4; }")
                         .arg(Theme::rgba(T.chip), Theme::rgba(T.edge), Theme::rgba(T.sel), Theme::rgba(T.fill)));
    connect(b, &QToolButton::clicked, this, [fn] { fn(); });
    m_grid->addWidget(b, i / 6, i % 6);
    m_btns << qMakePair(key, b);
}

void TipPicker::fill()
{
    int i = 0;
    const QList<QPair<QString, QString>> shapes{{"circle", "Round"}, {"rect", "Square"}};
    for (const auto &s : shapes) {
        const QString shape = s.first;
        add(i++, shapeIcon(shape), s.second, {"shape", shape}, [this, shape] { m_ed->pickTip("shape", shape); });
    }
    KisResourceModel model(ResourceType::Brushes);
    QList<KoResourceSP> found;
    for (int r = 0; r < model.rowCount(); ++r) {
        KoResourceSP res = model.resourceForIndex(model.index(r, 0));
        if (res) found << res;
    }
    std::sort(found.begin(), found.end(), [](const KoResourceSP &a, const KoResourceSP &b) {
        return a->name().toLower() < b->name().toLower();
    });
    QSet<QString> seen;
    for (const KoResourceSP &res : found) {
        if (seen.contains(res->name())) continue;       // Python went by name: the newest one wins
        seen.insert(res->name());
        const QString fn = res->filename();
        const int dot = fn.lastIndexOf('.');
        const QString ext = dot >= 0 ? fn.mid(dot).toLower() : QString();
        if (!tipTypes().contains(ext)) continue;
        QPixmap pm = tipCache().value(res->name());
        if (pm.isNull()) {
            const QImage img = res->image();
            pm = img.isNull() ? QPixmap() : QPixmap::fromImage(img);
            tipCache().insert(res->name(), pm);
        }
        const QString ttype = tipTypes().value(ext);
        add(i++, QIcon(pm), res->name(), {"file", fn}, [this, fn, ttype] { m_ed->pickTip("file", fn, ttype); });
    }
}

void TipPicker::sync(const QString &xml)
{
    const QPair<QString, QString> cur = currentTip(xml);
    for (const auto &kb : m_btns) kb.second->setChecked(kb.first == cur);
    for (const auto &kb : m_btns) {
        if (kb.first == cur) {
            m_area->ensureWidgetVisible(kb.second);
            break;
        }
    }
}

// ---------------------------------------------------------------------- the editor
BrushEditor::BrushEditor(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmBrushEditor");
    const qreal S = sizes().scale;
    const int BTN = sizes().btn;
    cat = setting("be_cat", "Shape");
    m_applyTimer.setSingleShot(true);
    connect(&m_applyTimer, &QTimer::timeout, this, &BrushEditor::applyPending);
    connect(&m_watch, &QTimer::timeout, this, &BrushEditor::watchPreset);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 10, 14, 14);
    lay->setSpacing(8);
    m_head = new QHBoxLayout;
    title = new QLabel("Brush");
    title->setObjectName("tmBrushEditorTitle");
    title->setStyleSheet(QString("font-size: %1pt; font-weight: 600;").arg(int(textPt(3))));
    m_head->addWidget(title, 1);

    auto tb = [this, BTN](const QString &name, const QString &text, const QString &tip, std::function<void()> fn,
                          const QString &ic) {
        auto *b = new TextButton(text, tip, nullptr, BTN);
        b->setObjectName(name);
        if (!ic.isEmpty()) {
            b->setIcon(icon(ic));
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        }
        connect(b, &QToolButton::clicked, this, [fn] { fn(); });
        m_head->addWidget(b);
        return b;
    };
    tb("tmBeReset", "Reset", "Back to the brush as it was saved", [this] { reset(); }, "reload");
    tb("tmBeSave", "Save", "Save the changes into this brush", [this] { save(); }, "apply");
    tb("tmBeKrita", "Krita's editor", "Krita's full brush editor (everything else)", [this] { openKrita(); },
       "editbrush");
    tb("tmBeCancel", "Cancel", "Close and take back the changes made in this window", [this] { cancel(); }, "cancel");
    tb("tmBeDone", "Done", "Close and keep the changes (Save keeps them for good)", [this] { closeEditor(); }, "apply");
    lay->addLayout(m_head);

    auto *body = new QHBoxLayout;
    body->setSpacing(12);
    auto *catBox = new QVBoxLayout;
    catBox->setSpacing(4);
    for (const QString &cc : brushCategories()) {
        auto *b = new TextButton(cc, cc, nullptr, BTN + 4);
        b->setObjectName("tmBeCat_" + cc);
        b->setCheckable(true);
        b->setMinimumWidth(int(130 * S));
        connect(b, &QToolButton::clicked, this, [this, cc] { showCategory(cc); });
        catBox->addWidget(b);
        m_catBtns.insert(cc, b);
    }
    catBox->addStretch(1);
    body->addLayout(catBox);

    m_area = new QScrollArea;
    m_area->setWidgetResizable(true);
    m_area->setFrameShape(QFrame::NoFrame);
    m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_area->setStyleSheet("QScrollArea { background: transparent; }");
    m_sliders = new QWidget;
    m_sl = new QVBoxLayout(m_sliders);
    m_sl->setContentsMargins(0, 0, 6, 0);
    m_sl->setSpacing(10);
    m_area->setWidget(m_sliders);
    m_area->setMinimumWidth(int(380 * S));
    QScroller::grabGesture(m_area->viewport(), QScroller::TouchGesture);
    new ContentDrag(m_area);
    body->addWidget(m_area, 3);

    auto *right = new QVBoxLayout;
    right->setSpacing(6);
    QLabel *pl = new QLabel("Test pad: draw here");
    pl->setProperty("dim", QStringLiteral("true"));
    right->addWidget(pl);
    m_padBox = new QVBoxLayout;
    m_padBox->setContentsMargins(0, 0, 0, 0);
    right->addLayout(m_padBox, 1);
    m_noPad = new QLabel("Krita's test pad could not be borrowed.\nDraw on the canvas to try the brush.");
    m_noPad->setAlignment(Qt::AlignCenter);
    m_noPad->setProperty("dim", QStringLiteral("true"));
    m_noPad->hide();
    right->addWidget(m_noPad, 1);
    auto *clear = new TextButton("Clear the pad", "Clear the test pad", nullptr, BTN);
    clear->setObjectName("tmBeClearPad");
    connect(clear, &QToolButton::clicked, this, &BrushEditor::clearPad);
    right->addWidget(clear);
    body->addLayout(right, 4);
    lay->addLayout(body, 1);
    hide();
}

// ------------------------------------------------------------ the preset
bool BrushEditor::currentXml(KisPaintOpPresetSP *preset, QString *xml) const
{
    if (!c || !c->view() || !c->rp()) return false;
    KisPaintOpPresetSP p = c->rp()->currentPreset();
    if (!p) return false;
    if (preset) *preset = p;
    if (xml) *xml = presetXml(p);
    return true;
}

void BrushEditor::writeXml(const QString &xml)
{
    KisPaintOpPresetSP p;
    QString old;
    if (!currentXml(&p, &old) || xml == old) return;
    KisCanvasResourceProvider *rp = c->rp();
    const qreal size = rp->size(), op = rp->opacity();
    presetFromXml(p, xml);
    rp->setSize(size);
    rp->setOpacity(op);
}

bool BrushEditor::read(const BrushSpec &s, const QString &xml, qreal *out) const
{
    KisCanvasResourceProvider *rp = c ? c->rp() : nullptr;
    KisPaintOpPresetSP p = rp && c->view() ? rp->currentPreset() : KisPaintOpPresetSP();
    if (p && (s.kind == "viewop" || s.key == "FlowValue") &&
        !brushHas(p->name(), s.kind == "viewop" ? "opacity" : "flow"))
        return false;
    qreal n = 0;
    bool found = false;
    if (s.kind == "size") {
        if (!rp || !c->view()) return false;
        *out = rp->size();
        return true;
    }
    if (s.kind == "viewop") {               // the preset's opacity is the side bar's opacity
        if (!rp || !c->view()) return false;
        *out = rp->opacity() * s.mul;
        return true;
    }
    if (s.kind == "global") {
        *out = c->pressureOn(s.key) ? 1 : 0;
        return true;
    }
    if (s.kind == "choice") {
        readChoice(s, xml, &found);
        *out = 0;
        return found;
    }
    if (s.kind == "param" || s.kind == "bool" || s.kind == "bool01") {
        const QString raw = getParam(xml, s.key, &found);
        if (!found) return false;
        if (s.kind == "bool") {
            *out = raw.trimmed() == "true" ? 1 : 0;
            return true;
        }
        if (s.kind == "bool01") {
            *out = num(raw, &n) && n != 0 ? 1 : 0;
            return true;
        }
        if (!num(raw, &n)) return false;
        *out = n * s.mul;
        return true;
    }
    if (s.kind == "bd" || s.kind == "bdbool") {
        if (!num(getAttr(xml, "Brush", s.key, &found), &n) || !found) return false;
        *out = s.kind == "bdbool" ? n : n * s.mul;
        return true;
    }
    if (s.kind == "mg") {
        if (!num(getAttr(xml, "MaskGenerator", s.key, &found), &n) || !found) return false;
        *out = n * s.mul;
        return true;
    }
    if (s.kind == "fade") {
        if (!num(getAttr(xml, "MaskGenerator", "hfade", &found), &n) || !found) return false;
        *out = n * s.mul;
        return true;
    }
    if (s.kind == "angle") {
        if (!num(getAttr(xml, "Brush", "angle", &found), &n) || !found) return false;
        *out = std::fmod(std::fmod(n * 180.0 / M_PI, 360.0) + 360.0, 360.0);
        return true;
    }
    return false;
}

QString BrushEditor::readChoice(const BrushSpec &s, const QString &xml, bool *found) const
{
    bool have = false;
    const QString raw = getParam(xml, s.key, &have);
    if (found) *found = have;
    return raw.trimmed();
}

void BrushEditor::write(const BrushSpec &s, qreal shown)
{
    if (s.kind == "size") {
        if (c->view() && c->rp()) c->rp()->setSize(shown);
        return;
    }
    if (s.kind == "viewop") {
        if (c->view() && c->rp()) c->rp()->setOpacity(shown / s.mul);
        return;
    }
    if (s.kind == "global") {
        c->setPressure(s.key, shown != 0);
        return;
    }
    QString xml;
    if (!currentXml(nullptr, &xml)) return;
    if (s.kind == "param") xml = setParam(xml, s.key, fmtNumber(shown / s.mul));
    else if (s.kind == "bool") xml = setParam(xml, s.key, shown ? "true" : "false");
    else if (s.kind == "bool01") xml = setParam(xml, s.key, shown ? "1" : "0");
    else if (s.kind == "bd") xml = setAttr(xml, "Brush", s.key, fmtNumber(shown / s.mul));
    else if (s.kind == "bdbool") xml = setAttr(xml, "Brush", s.key, shown ? "1" : "0");
    else if (s.kind == "mg") xml = setAttr(xml, "MaskGenerator", s.key, fmtNumber(shown / s.mul));
    else if (s.kind == "fade") {
        const QString val = fmtNumber(shown / s.mul);
        xml = setAttr(setAttr(xml, "MaskGenerator", "hfade", val), "MaskGenerator", "vfade", val);
    } else if (s.kind == "angle") {
        xml = setAttr(xml, "Brush", "angle", fmtNumber(shown * M_PI / 180.0));
    }
    writeXml(xml);
}

void BrushEditor::writeChoice(const BrushSpec &s, const QString &value)
{
    QString xml;
    if (!currentXml(nullptr, &xml)) return;
    writeXml(setParam(xml, s.key, value));
}

// ------------------------------------------------------------ the page of one category
QStringList BrushEditor::categoriesWithSettings(const QString &xml) const
{
    QStringList out;
    for (const QString &cc : brushCategories()) {
        for (const BrushSpec &s : brushSpecs()) {
            qreal v;
            if (s.cat == cc && read(s, xml, &v)) {
                out << cc;
                break;
            }
        }
    }
    return out;
}

void BrushEditor::showCategory(const QString &cc)
{
    applyPending();
    cat = cc;
    setSetting("be_cat", cc);
    build();
}

void BrushEditor::build()
{
    KisPaintOpPresetSP p;
    QString xml;
    const bool have = currentXml(&p, &xml);
    while (m_sl->count()) {
        QLayoutItem *it = m_sl->takeAt(0);
        if (it->widget()) {
            it->widget()->hide();
            it->widget()->deleteLater();
        }
        delete it;
    }
    controls.clear();
    m_tips = nullptr;
    if (!have) {
        title->setText("No brush");
        return;
    }
    const QString name = p->name();
    if (!m_origSet || !m_presetNameSet || name != m_presetName) {
        m_orig = xml;                     // what Cancel goes back to: the brush as it was when shown
        m_origSet = true;
    }
    m_presetName = name;
    m_presetNameSet = true;
    title->setText(name);
    const QStringList haveCats = categoriesWithSettings(xml);
    if (!haveCats.contains(cat)) cat = haveCats.isEmpty() ? QString("Shape") : haveCats.first();
    for (auto it = m_catBtns.constBegin(); it != m_catBtns.constEnd(); ++it) {
        it.value()->setVisible(haveCats.contains(it.key()));
        it.value()->setChecked(it.key() == cat);
    }
    if (cat == "Shape") {
        m_tips = new TipPicker(this);
        m_tips->sync(xml);
        m_sl->addWidget(m_tips);
    }
    const int BTN = sizes().btn;
    for (const BrushSpec &spec : brushSpecs()) {
        if (spec.cat != cat) continue;
        qreal val = 0;
        if (!read(spec, xml, &val)) continue;
        QWidget *w = nullptr;
        const BrushSpec s = spec;
        if (s.kind == "bool" || s.kind == "bool01" || s.kind == "bdbool" || s.kind == "global") {
            auto *b = new TextButton(s.label, s.label, nullptr, BTN + 4);
            b->setCheckable(true);
            b->setChecked(val != 0);
            connect(b, &QToolButton::clicked, this, [this, s](bool on) { write(s, on ? 1 : 0); });
            w = b;
        } else if (s.kind == "choice") {
            auto *b = new TextButton(QString("%1:  %2").arg(s.label, readChoice(s, xml)), s.label, nullptr, BTN + 4);
            connect(b, &QToolButton::clicked, this, [this, s, b] { nextChoice(s, b); });
            w = b;
        } else {
            auto *sl = new ThickSlider(s.label, s.lo, s.hi, int(std::round(val)), s.unit, nullptr, 360);
            sl->setMinimumHeight(int(48 * sizes().scale));
            connect(sl, &ThickSlider::changed, this, [this, s](int v) { queue(s, v); });
            connect(sl, &ThickSlider::released, this, [this, s](int v) {
                queue(s, v);
                applyPending();
            });
            w = sl;
        }
        w->setObjectName("tmBe_" + QString(s.label).replace(' ', '_'));
        controls.insert(s.label, w);
        m_sl->addWidget(w);
    }
    if (cat == "Pressure") {
        QLabel *note = new QLabel("Size and opacity pressure are the two buttons in the side bar: they count for "
                                  "every brush.");
        note->setWordWrap(true);
        note->setProperty("dim", QStringLiteral("true"));
        m_sl->addWidget(note);
    }
    m_sl->addStretch(1);
}

void BrushEditor::pickTip(const QString &kind, const QString &value, const QString &ttype)
{
    applyPending();          // first: the tip goes onto the brush with the slider's last value in it
    QString xml;
    if (!currentXml(nullptr, &xml)) return;
    writeXml(setTip(xml, kind, value, ttype));
    if (m_tips && currentXml(nullptr, &xml)) m_tips->sync(xml);
    previewStroke();
}

void BrushEditor::nextChoice(const BrushSpec &s, QToolButton *w)
{
    QString xml;
    currentXml(nullptr, &xml);
    QString cur = readChoice(s, xml);
    if (cur.isEmpty()) cur = "normal";
    const QStringList blends = brushBlends();
    const int i = blends.indexOf(cur);
    const QString next = i >= 0 ? blends[(i + 1) % blends.size()] : blends.first();
    writeChoice(s, next);
    w->setText(QString("%1:  %2").arg(s.label, next));
}

void BrushEditor::queue(const BrushSpec &s, qreal v)
{
    // while a slider moves, the brush is updated a few times a second (fromXML is not free)
    m_pending.insert(s.label, qMakePair(s, v));
    if (!m_applyTimer.isActive()) m_applyTimer.start(180);
}

void BrushEditor::applyPending()
{
    m_applyTimer.stop();
    const auto pend = m_pending;
    m_pending.clear();
    for (const auto &sv : pend) write(sv.first, sv.second);
    if (!pend.isEmpty()) QTimer::singleShot(60, this, &BrushEditor::previewStroke);
}

void BrushEditor::watchPreset()
{
    // another brush was picked while the editor is open: show its settings
    KisPaintOpPresetSP p;
    const QString name = currentXml(&p, nullptr) ? p->name() : QString();
    if ((name != m_presetName || !m_presetNameSet) && m_pending.isEmpty()) {
        build();
        QTimer::singleShot(150, this, &BrushEditor::previewStroke);
    }
}

// ------------------------------------------------------------ Krita's buttons
QWidget *BrushEditor::kritaEditor() const
{
    for (QWidget *w : QApplication::allWidgets())
        if (qstrcmp(w->metaObject()->className(), "KisPaintOpPresetsEditor") == 0) return w;
    return nullptr;
}

void BrushEditor::reset()
{
    m_pending.clear();
    act("reload_preset_action");
    QTimer::singleShot(120, this, &BrushEditor::build);
    c->flash("Brush back as it was saved");
}

void BrushEditor::save()
{
    applyPending();
    QWidget *ed = kritaEditor();
    QAbstractButton *btn = nullptr;
    if (ed) {
        for (QAbstractButton *b : ed->findChildren<QAbstractButton *>()) {
            if (b->text().remove('&').toLower().contains("overwrite")) {
                btn = b;
                break;
            }
        }
    }
    if (!btn) {
        c->flash("Use Krita's editor to save this brush");
        return;
    }
    btn->click();
    c->flash("Brush saved");
}

void BrushEditor::openKrita()
{
    closeEditor();
    act("show_brush_editor");
}

// ------------------------------------------------------------ the borrowed test pad
QWidget *BrushEditor::findPad()
{
    QWidget *ed = kritaEditor();
    if (!ed) {
        // Krita makes its editor the first time it is shown: show it once, hidden right away
        act("show_brush_editor");
        QApplication::processEvents();
        ed = kritaEditor();
        if (ed) ed->window()->hide();
    }
    if (!ed) return nullptr;
    for (QWidget *w : ed->findChildren<QWidget *>())
        if (qstrcmp(w->metaObject()->className(), "KisScratchPad") == 0) return w;
    return nullptr;
}

void BrushEditor::borrowPad()
{
    QWidget *pad = findPad();
    if (!pad) {
        m_noPad->show();
        return;
    }
    QWidget *par = pad->parentWidget();
    QLayout *lay = par ? par->layout() : nullptr;
    m_padParent = par;
    m_padLayout = lay;
    m_padIndex = lay ? lay->indexOf(pad) : -1;
    if (auto *grid = qobject_cast<QGridLayout *>(lay)) {
        if (m_padIndex >= 0) grid->getItemPosition(m_padIndex, &m_padRow, &m_padCol, &m_padRowSpan, &m_padColSpan);
    }
    m_padMin = pad->minimumSize();
    m_padMax = pad->maximumSize();
    m_pad = pad;
    const int side = int(300 * sizes().scale);
    pad->setMinimumSize(QSize(side, side));
    pad->setMaximumSize(QSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX));
    m_padBox->addWidget(pad, 1);
    pad->show();
    m_noPad->hide();
}

void BrushEditor::returnPad()
{
    QPointer<QWidget> pad = m_pad;
    m_pad = nullptr;
    if (!pad) return;
    m_padBox->removeWidget(pad);
    pad->setMinimumSize(m_padMin);
    pad->setMaximumSize(m_padMax);
    if (auto *box = qobject_cast<QBoxLayout *>(m_padLayout.data())) {
        box->insertWidget(qMax(0, m_padIndex), pad);
    } else if (auto *grid = qobject_cast<QGridLayout *>(m_padLayout.data())) {
        grid->addWidget(pad, m_padRow, m_padCol, m_padRowSpan, m_padColSpan);
    } else if (m_padLayout) {
        pad->setParent(m_padParent);
        m_padLayout->addWidget(pad);
    } else {
        pad->setParent(m_padParent);
    }
    pad->show();
}

void BrushEditor::previewStroke()
{
    // clear the test pad and draw one wavy sample stroke with the brush as it is now, so every change shows
    QWidget *pad = m_pad;
    if (!pad || !isVisible()) return;
    if (QApplication::mouseButtons() != Qt::NoButton) {         // somebody is drawing on it right now
        QTimer::singleShot(150, this, &BrushEditor::previewStroke);
        return;
    }
    clearPad();
    const qreal w = pad->width(), h = pad->height();
    QList<QPointF> pts;
    for (int t = 0; t <= 40; ++t)
        pts << QPointF(w * (0.14 + 0.72 * t / 40.0), h * (0.5 + 0.2 * std::sin(t / 40.0 * 2 * M_PI * 1.1)));
    auto send = [pad](QEvent::Type type, const QPointF &pt, bool down) {
        QMouseEvent ev(type, pt, pad->mapToGlobal(pt.toPoint()), Qt::LeftButton,
                       down ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(pad, &ev);
    };
    send(QEvent::MouseButtonPress, pts.first(), true);
    for (int i = 1; i < pts.size(); ++i) {
        if (!m_pad) return;
        send(QEvent::MouseMove, pts[i], true);
    }
    if (m_pad) send(QEvent::MouseButtonRelease, pts.last(), false);
}

void BrushEditor::clearPad()
{
    if (!m_pad) return;
    for (const char *slot : {"fillDefault", "fillTransparent", "clear"})
        if (QMetaObject::invokeMethod(m_pad, slot)) return;
}

// ------------------------------------------------------------ open / close
void BrushEditor::openEditor()
{
    if (!c->view()) {
        c->flash("Open a picture first");
        return;
    }
    QWidget *par = parentWidget();
    if (par) {
        const qreal S = sizes().scale;
        const int w = qMin(par->width() - 40, int(1240 * S));
        const int h = qMin(par->height() - 120, int(720 * S));
        setGeometry((par->width() - w) / 2, qMax(60, (par->height() - h) / 2), w, h);
    }
    m_origSet = false;
    build();
    if (!m_pad) borrowPad();
    show();
    raise();
    m_watch.start(500);
    QTimer::singleShot(250, this, &BrushEditor::previewStroke);
}

void BrushEditor::cancel()
{
    // back to the brush as it was when this window showed it (only if that brush is still the current one)
    m_pending.clear();
    m_applyTimer.stop();
    KisPaintOpPresetSP p;
    if (m_origSet && currentXml(&p, nullptr) && p->name() == m_presetName) writeXml(m_orig);
    closeEditor();
}

void BrushEditor::closeEditor()
{
    applyPending();
    m_watch.stop();
    returnPad();
    hide();
}

void BrushEditor::hideEvent(QHideEvent *e)
{
    Panel::hideEvent(e);
    if (m_pad) {
        m_watch.stop();
        returnPad();
    }
}

}
