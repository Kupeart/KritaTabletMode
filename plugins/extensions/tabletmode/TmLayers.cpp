/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmLayers.h"
#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmLayerMenus.h"
#include "TmNodes.h"
#include "TmSettings.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabletEvent>
#include <QTouchEvent>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include <kis_image.h>
#include <kis_node.h>

namespace Tm {

int ROW_H = 56;
int THUMB = 44;

QStringList layerLabelNames()
{
    return {"None", "Blue", "Green", "Yellow", "Orange", "Brown", "Red", "Purple", "Grey"};
}

QStringList layerLabelColors()
{
    return {"", "#2980b9", "#27ae60", "#f1c40f", "#e67e22", "#8b5a2b", "#c0392b", "#8e44ad", "#7f8c8d"};
}

void setRowHeight(int h)
{
    ROW_H = h;
    THUMB = h - int(12 * sizes().scale);
}

int rowPx(int h)
{
    return int(h * qMax(sizes().scale, sizes().text));
}

namespace {
const QHash<QString, QString> &roles()
{
    static const QHash<QString, QString> r = {
        {"paintlayer", ""}, {"grouplayer", "Group"}, {"vectorlayer", "Vector"}, {"filelayer", "File"},
        {"filterlayer", "Filter layer"}, {"filllayer", "Fill"}, {"clonelayer", "Clone"},
        {"transparencymask", "Mask"}, {"filtermask", "Filter mask"}, {"transformmask", "Transform mask"},
        {"selectionmask", "Selection"}, {"colorizemask", "Colorize"}};
    return r;
}

const QPixmap &checker()
{
    static QPixmap pm;
    if (pm.isNull()) {
        pm = QPixmap(12, 12);
        pm.fill(QColor(255, 255, 255));
        QPainter qp(&pm);
        qp.fillRect(0, 0, 6, 6, QColor(204, 204, 204));
        qp.fillRect(6, 6, 6, 6, QColor(204, 204, 204));
    }
    return pm;
}

int labelOf(KisNodeSP n)
{
    return colorLabel(n);
}

QString lockIcon(int state)
{
    return state == 1 ? "lock" : (state == 2 ? "alpha" : "unlock");
}
}

QString blendLetter(const QString &mode)
{
    if (mode.isEmpty() || mode == "normal") return "N";
    const QStringList words = blendModeName(mode).split(' ', Qt::SkipEmptyParts);
    QString out;
    for (int i = 0; i < words.size() && i < 2; ++i) out += words[i].left(1);
    return out.toUpper();
}

QList<QPair<KisNodeSP, int>> rowsOf(KisNodeSP node, int depth)
{
    QList<QPair<KisNodeSP, int>> out;
    if (!node) return out;
    const KisNodeList ks = kids(node);
    for (int i = ks.size() - 1; i >= 0; --i) {
        KisNodeSP child = ks[i];
        const QString type = nodeType(child);
        if (child->name().startsWith("decorations-wrapp") || type == "decorations"
            || child->inherits("KisDecorationsWrapperLayer")) {
            continue;       // Krita's internal holder of guides and reference images is not a layer
        }
        if (depth == 0 && type == "selectionmask" && !settingBool("show_selection_mask", false)) {
            continue;       // the image's global selection: Krita's own Layers docker does not list it
        }
        out.append({child, depth});
        if (child->childCount() && !child->collapsed()) {
            out.append(rowsOf(child, depth + 1));
        }
    }
    return out;
}

// ================================================================== LayerList

LayerList::LayerList(LayersPanel *panel, QWidget *parent)
    : QWidget(parent)
    , m_panel(panel)
    , c(panel->c)
{
    setAttribute(Qt::WA_AcceptTouchEvents, true);
    setMouseTracking(false);
    setObjectName("tmLayerList");
    m_hold.setSingleShot(true);
    connect(&m_hold, &QTimer::timeout, this, &LayerList::startDrag);
    connect(&m_animTimer, &QTimer::timeout, this, &LayerList::step);
}

void LayerList::setRows(const QList<QPair<KisNodeSP, int>> &newRows, const QString &activeId, bool thumbsToo)
{
    rows = newRows;
    active = activeId;
    setProperty("tmRowH", ROW_H);       // for the tests
    QSet<QString> ids;
    bases.clear();
    for (const auto &r : rows) {
        ids.insert(nid(r.first));
        if (findBase(r.first)) bases.insert(nid(r.first));
    }
    QStringList keep;
    for (const QString &i : selected) {
        if (ids.contains(i)) keep << i;
    }
    selected = keep;
    if (thumbsToo) thumbs.clear();
    for (const auto &r : rows) {
        const QString i = nid(r.first);
        if (!thumbs.contains(i)) {
            KisNodeSP tn = r.first;
            const QImage img = tn->createThumbnail(THUMB, THUMB);
            thumbs[i] = img.isNull() ? QPixmap() : QPixmap::fromImage(img);
        }
    }
    if (!inlineId.isEmpty() && !ids.contains(inlineId) && inlineW) {
        inlineW->hide();                // its layer is gone
    }
    fit();
    for (auto it = anim.begin(); it != anim.end();) it = ids.contains(it.key()) ? std::next(it) : anim.erase(it);
    for (auto it = offsets.begin(); it != offsets.end();) it = ids.contains(it.key()) ? std::next(it) : offsets.erase(it);
    for (auto it = thumbs.begin(); it != thumbs.end();) it = ids.contains(it.key()) ? std::next(it) : thumbs.erase(it);
    if (!ids.contains(swiped)) swiped.clear();
    animate();
}

int LayerList::indexOf(KisNodeSP node) const
{
    for (int i = 0; i < rows.size(); ++i) {
        if (rows[i].first == node) return i;
    }
    return -1;
}

// ------------------------------------------------------------------ a panel opened under a row

QPair<int, int> LayerList::inlineAt() const
{
    if (!inlineId.isEmpty() && inlineW) {
        for (int i = 0; i < rows.size(); ++i) {
            if (nid(rows[i].first) == inlineId) return {i, inlineW->height() + 4};
        }
    }
    return {-1, 0};
}

int LayerList::shift(int i) const
{
    const auto at = inlineAt();
    return (at.first >= 0 && at.first < i) ? at.second : 0;
}

void LayerList::fit()
{
    const auto at = inlineAt();
    setFixedHeight(qMax(ROW_H, int(rows.size()) * ROW_H) + at.second);
    if (at.first >= 0) {
        inlineW->setGeometry(2, (at.first + 1) * ROW_H + 2, width() - 4, inlineW->height());
    }
    update();
}

void LayerList::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    const auto at = inlineAt();
    if (at.first >= 0) inlineW->setFixedWidth(width() - 4);
}

QHash<QString, qreal> LayerList::targets() const
{
    int gap = -1;
    if (m_dragging) {
        const Target t = dropTarget(m_dragY, m_dragX, m_dragXSet);
        if (t.kind == "gap" || t.kind == "gap_in") gap = t.at;
    }
    QHash<QString, qreal> out;
    for (int i = 0; i < rows.size(); ++i) {
        qreal y = i * ROW_H;
        if (gap >= 0 && i != m_dragI) y += i >= gap ? 8 : -8;
        out[nid(rows[i].first)] = y;
    }
    return out;
}

int LayerList::actW() const
{
    return int(ACTION_W * sizes().scale);
}

qreal LayerList::offTarget(const QString &id) const
{
    return id == swiped ? -N_ACTIONS * actW() - 4.0 : 0.0;
}

void LayerList::animate()
{
    if (settingBool("performance", false)) {
        anim.clear();
        const QString pulled = m_swiping ? m_swipeId : QString();
        for (auto it = offsets.begin(); it != offsets.end();) it = it.key() == pulled ? std::next(it) : offsets.erase(it);
        if (!swiped.isEmpty() && swiped != pulled) offsets[swiped] = offTarget(swiped);
    } else if (!m_animTimer.isActive()) {
        m_animTimer.start(16);
    }
    update();
}

void LayerList::step()
{
    bool moving = false;
    const QHash<QString, qreal> t = targets();
    for (auto it = t.constBegin(); it != t.constEnd(); ++it) {
        qreal y = anim.value(it.key(), it.value());
        y += (it.value() - y) * 0.35;
        if (qAbs(it.value() - y) < 0.6) {
            y = it.value();
        } else {
            moving = true;
        }
        anim[it.key()] = y;
    }
    const QString pulled = m_swiping ? m_swipeId : QString();
    QSet<QString> ids;
    for (auto it = offsets.constBegin(); it != offsets.constEnd(); ++it) ids.insert(it.key());
    if (!swiped.isEmpty()) ids.insert(swiped);
    for (const QString &i : ids) {
        if (i == pulled) continue;
        const qreal target = offTarget(i);
        qreal x = offsets.value(i, 0.0);
        x += (target - x) * 0.35;
        if (qAbs(target - x) < 0.8) {
            x = target;
        } else {
            moving = true;
        }
        if (x != 0.0) {
            offsets[i] = x;
        } else {
            offsets.remove(i);
        }
    }
    if (!moving) m_animTimer.stop();
    update();
}

KisNodeSP LayerList::nodeAt(qreal y, int *index) const
{
    const int i = int(std::floor(y / ROW_H));
    if (index) *index = (i >= 0 && i < rows.size()) ? i : -1;
    return (i >= 0 && i < rows.size()) ? rows[i].first : KisNodeSP();
}

// ------------------------------------------------------------------ geometry of one row

QString LayerList::chipText(int i) const
{
    if (i < 0 || i >= rows.size()) return QString();
    KisNodeSP n = rows[i].first;
    QStringList bits;
    const QString mode = blendMode(n);
    if (!mode.isEmpty() && mode != "normal") bits << blendLetter(mode);
    if (n->opacity() < 255) bits << QString("%1%").arg(qRound(n->opacity() / 2.55));
    return bits.join(' ');
}

qreal LayerList::chipW(int i) const
{
    const QString t = chipText(i);
    return t.isEmpty() ? 0 : (14 + 8 * t.size()) * sizes().scale;
}

LayerList::Parts LayerList::parts(int i, int depth) const
{
    const qreal k = sizes().scale;
    const qreal y = i * ROW_H;
    const qreal x = 6 * k + 14 * k * depth;
    const qreal w = width();
    const qreal textX = x + 20 * k + THUMB + 8 * k;
    const int aw = actW();
    Parts p;
    p.arrow = QRectF(x, y, 18 * k, ROW_H);
    p.thumb = QRectF(x + 20 * k, y + (ROW_H - THUMB) / 2.0, THUMB, THUMB);
    p.eye = QRectF(w - 40 * k, y + 8 * k, 34 * k, ROW_H - 16 * k);
    p.blend = QRectF(w - 46 * k - chipW(i), y + 12 * k, chipW(i), ROW_H - 24 * k);
    p.text = QRectF(textX, y, w - textX - (chipText(i).isEmpty() ? 46 * k : 80 * k), ROW_H);
    p.clear = QRectF(w - 4 * aw - 2, y + 3, aw - 2, ROW_H - 6);
    p.dup = QRectF(w - 3 * aw - 2, y + 3, aw - 2, ROW_H - 6);
    p.lock = QRectF(w - 2 * aw - 2, y + 3, aw - 2, ROW_H - 6);
    p.del = QRectF(w - aw - 2, y + 3, aw - 2, ROW_H - 6);
    return p;
}

void LayerList::paintEvent(QPaintEvent *)
{
    const Theme &T = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int w = width();
    QFont f = p.font();
    f.setPointSizeF(textPt());
    p.setFont(f);
    for (int i = 0; i < rows.size(); ++i) {
        if (m_dragging && i == m_dragI) continue;
        KisNodeSP n = rows[i].first;
        const int depth = rows[i].second;
        const QString id = nid(n);
        p.save();
        p.translate(0, anim.value(id, i * ROW_H) - i * ROW_H + shift(i));
        const qreal off = offsets.value(id, 0.0);
        p.save();
        p.translate(qMax(0.0, off), 0);       // pulled right (select): the whole row moves
        paintRow(p, i, n, depth, f, w);
        p.restore();
        if (off < 0) paintActions(p, i, n, depth, off, w);   // pulled left: the buttons come in
        p.restore();
    }
    if (m_dragging && m_dragI >= 0 && m_dragI < rows.size()) {
        KisNodeSP n = rows[m_dragI].first;
        const int depth = rows[m_dragI].second;
        p.save();
        p.translate(0, m_dragY - (m_dragI * ROW_H + ROW_H / 2.0));
        p.setOpacity(0.9);
        paintRow(p, m_dragI, n, depth, f, w, true);
        p.restore();
        const Target tgt = dropTarget(m_dragY, m_dragX, m_dragXSet);
        p.setPen(pen(T.fill, 3));
        p.setBrush(Qt::NoBrush);
        if (tgt.kind == "into") {
            p.drawRoundedRect(QRectF(3, tgt.at * ROW_H + 2, w - 6, ROW_H - 4), 4, 4);
        } else if (tgt.kind == "bottom") {
            const QRectF fr(3, tgt.at * ROW_H + 2, w - 6, ROW_H - 4);
            p.drawRoundedRect(fr, 4, 4);
            const qreal ind = 6 * sizes().scale + 14 * sizes().scale * (rows[tgt.at].second + 1) + 4;
            p.drawLine(QPointF(ind, fr.bottom() - 3), QPointF(w - 8, fr.bottom() - 3));
            p.setPen(T.fill);
            p.drawText(fr.adjusted(0, 0, -10, -6), Qt::AlignRight | Qt::AlignBottom, "to the bottom");
        } else {
            const qreal yy = tgt.at * ROW_H;
            p.drawLine(QPointF(gapIndent(tgt), yy), QPointF(w - 8, yy));
        }
    }
}

void LayerList::paintActions(QPainter &p, int i, KisNodeSP n, int depth, qreal off, int w)
{
    const Theme &T = theme();
    const Parts pr = parts(i, depth);
    p.save();
    const QRectF strip(w + off, i * ROW_H + 2, -off, ROW_H - 4);
    p.setClipRect(strip);
    p.fillRect(strip, T.panel);
    p.translate(qMax(0.0, N_ACTIONS * actW() + 4 + off), 0);
    const int side = int(20 * sizes().scale);
    const struct { QRectF r; QString icon; QColor col; } btns[] = {
        {pr.clear, "clear_layer", T.chip}, {pr.lock, lockIcon(LayersPanel::lockState(n)), T.chip},
        {pr.dup, "dup", T.chip}, {pr.del, "delete", T.danger}};
    for (const auto &b : btns) {
        p.setPen(pen(T.edge, 1));
        p.setBrush(b.col);
        p.drawRoundedRect(b.r, 4, 4);
        icon(b.icon).paint(&p, int(b.r.center().x() - side / 2.0), int(b.r.center().y() - side / 2.0), side, side);
    }
    p.restore();
}

void LayerList::paintRow(QPainter &p, int i, KisNodeSP n, int depth, const QFont &font, int w, bool lifted)
{
    const Theme &T = theme();
    const qreal k = sizes().scale;
    const QString id = nid(n);
    const qreal y = i * ROW_H;
    const QRectF r(2, y + 2, w - 4, ROW_H - 4);
    const int lab = labelOf(n);
    const QStringList labelColors = layerLabelColors();
    p.setPen(lifted ? pen(T.edge, 1) : QPen(Qt::NoPen));
    if (id == active) {
        p.setBrush(T.sel);
    } else if (selected.contains(id)) {
        p.setBrush(QColor(T.hi.red(), T.hi.green(), T.hi.blue(), 110));
    } else if (lifted) {
        p.setBrush(T.panel);
    } else {
        p.setBrush(Qt::NoBrush);
    }
    p.drawRoundedRect(r, 4, 4);
    const bool labelled = lab > 0 && lab < labelColors.size();
    if (labelled) {                         // the colour label paints the whole row, over the highlight
        QColor tint(labelColors[lab]);
        tint.setAlpha(id == active ? 150 : 120);
        p.setPen(Qt::NoPen);
        p.setBrush(tint);
        p.drawRoundedRect(r, 4, 4);
        if (id == active) {                 // the active layer keeps a clear frame
            p.setPen(pen(T.text, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(1, 1, -1, -1), 4, 4);
        }
    }
    const Parts pr = parts(i, depth);
    const bool clipped = inheritAlpha(n);
    const bool base = isBase(n);
    if (depth && (clipped || base)) {       // the line that ties a clipping group together
        const qreal lx = 6 * k + 14 * k * (depth - 1) + 9 * k;
        p.setPen(pen(T.fill, 2));
        p.drawLine(QPointF(lx, y), QPointF(lx, y + (base ? ROW_H / 2.0 : ROW_H)));
        p.drawLine(QPointF(lx, y + ROW_H / 2.0), QPointF(lx + 10 * k, y + ROW_H / 2.0));
    }
    if (labelled) p.fillRect(QRectF(2, y + 6, 5, ROW_H - 12), QColor(labelColors[lab]));
    if (n->childCount()) {
        p.setPen(T.text);
        drawMark(p, pr.arrow, n->collapsed() ? Mark::Right : Mark::Down, T.text);
    } else if (clipped) {
        p.setPen(T.fill);
        drawMark(p, pr.arrow, Mark::Hook, T.fill);
    }
    const QRectF tr = pr.thumb;
    const bool group = isGroup(n);
    p.setPen(pen(T.edge, 1));
    if (group) {
        p.setBrush(T.chip);
        p.drawRect(tr);
    } else {                                // transparency shows as a checkerboard
        p.drawTiledPixmap(tr, checker());
        p.setBrush(Qt::NoBrush);
        p.drawRect(tr);
    }
    const QPixmap pm = thumbs.value(id);
    if (!pm.isNull()) {
        p.drawPixmap(tr.toRect(), pm);
    } else if (group) {
        p.setPen(pen(T.dim, 1.4));
        p.setBrush(Qt::NoBrush);
        const qreal fx = tr.left() + 9, fy = tr.top() + 12;
        p.drawRoundedRect(QRectF(fx, fy + 4, 26, 18), 2, 2);
        p.drawLine(QPointF(fx, fy + 4), QPointF(fx, fy));
        p.drawLine(QPointF(fx, fy), QPointF(fx + 10, fy));
        p.drawLine(QPointF(fx + 10, fy), QPointF(fx + 13, fy + 4));
    }
    if (selected.contains(id)) {
        p.setPen(Qt::NoPen);
        p.setBrush(T.fill);
        p.drawEllipse(QPointF(tr.right() - 2, tr.top() + 2), 7, 7);
        p.setPen(QColor(255, 255, 255));
        drawMark(p, QRectF(tr.right() - 9, tr.top() - 5, 14, 14), Mark::Check, QColor(255, 255, 255));
    }
    // name and sub line
    const QRectF tx = pr.text;
    p.setPen(n->visible() ? T.text : T.dim);
    QFont f2 = p.font();
    f2.setPointSizeF(font.pointSizeF());
    p.setFont(f2);
    const bool locked = n->userLocked();
    const int lockSide = locked ? int(14 * qMax(sizes().scale, sizes().text)) : 0;
    const QString name = p.fontMetrics().elidedText(n->name(), Qt::ElideRight, int(tx.width()) - lockSide - 4);
    const QRectF nameBox = tx.adjusted(0, 6 * k, 0, -ROW_H / 2.0 + 2);
    p.drawText(nameBox, Qt::AlignLeft | Qt::AlignBottom, name);
    if (lockSide) {
        icon("lock").paint(&p, int(nameBox.left() + p.fontMetrics().horizontalAdvance(name) + 5),
                           int(nameBox.bottom() - lockSide), lockSide, lockSide);
    }
    QStringList sub;
    const QString type = nodeType(n);
    const QString role = roles().value(type, type);
    if (!role.isEmpty()) sub << role;
    if (clipped) sub << "Inherit Alpha";
    if (base) sub << "BASE";
    const bool aLocked = alphaLocked(n);
    if (aLocked) sub << QString::fromUtf8("α locked");
    if (locked) sub << "Locked";
    if (nodeAnimated(n)) sub << "Animated";
    QFont f3 = p.font();
    f3.setPointSizeF(qMax(7.0, font.pointSizeF() - 1.5));
    p.setFont(f3);
    p.setPen(T.dim);
    p.drawText(tx.adjusted(0, ROW_H / 2.0 + 1, 0, 0), Qt::AlignLeft | Qt::AlignTop, sub.join(QString::fromUtf8(" · ")));
    p.setFont(font);
    if (sliderRow == id) {
        const QRectF bar = sliderRect(i);
        p.setPen(pen(T.edge, 1));
        p.setBrush(T.track);
        p.drawRoundedRect(bar, 5, 5);
        p.setPen(Qt::NoPen);
        p.setBrush(T.fill);
        p.drawRoundedRect(QRectF(bar.left(), bar.top(), bar.width() * n->opacity() / 255.0, bar.height()), 5, 5);
        p.setPen(T.text);
        p.drawText(bar, Qt::AlignCenter, QString("Opacity %1%").arg(qRound(n->opacity() / 2.55)));
        return;
    }
    if (aLocked) {      // a small "α" badge on the thumbnail
        const QRectF badge(tr.right() - 16, tr.bottom() - 16, 16, 16);
        p.setPen(Qt::NoPen);
        p.setBrush(T.fill);
        p.drawRoundedRect(badge, 4, 4);
        p.setPen(QColor(255, 255, 255));
        p.drawText(badge, Qt::AlignCenter, QString::fromUtf8("α"));
    }
    // blend letter / opacity (only when not the default) and eye
    const QString chip = chipText(i);
    if (!chip.isEmpty()) {
        p.setPen(pen(T.edge, 1));
        p.setBrush(T.chip);
        p.drawRoundedRect(pr.blend, 4, 4);
        p.setPen(T.text);
        p.drawText(pr.blend, Qt::AlignCenter, chip);
    }
    const int side = int(20 * k);
    p.save();
    if (!n->visible()) p.setOpacity(0.55);
    icon(n->visible() ? "eye" : "eyeoff").paint(&p, int(pr.eye.center().x() - side / 2.0),
                                                int(pr.eye.center().y() - side / 2.0), side, side);
    p.restore();
}

bool LayerList::isBase(KisNodeSP n) const
{
    return bases.contains(nid(n));
}

bool LayerList::findBase(KisNodeSP n)
{
    KisNodeSP par = n->parent();
    if (!par || !par->parent() || inheritAlpha(n)) return false;
    const KisNodeList ks = kids(par);
    if (ks.size() < 2 || ks.first() != n) return false;
    for (int i = 1; i < ks.size(); ++i) {
        if (inheritAlpha(ks[i])) return true;
    }
    return false;
}

// ------------------------------------------------------------------ one pointer (mouse, pen, one finger)

void LayerList::down(const QPointF &pos)
{
    m_hasPress = true;
    m_press = pos;
    m_global0 = mapToGlobal(pos.toPoint());
    nodeAt(pos.y(), &m_row0);
    m_moved = false;
    m_held.clear();
    m_sliding = false;
    m_swiping = false;
    m_scrolling = false;
    m_clock.start();
    if (m_row0 >= 0 && !sliderRow.isEmpty()) {
        if (nid(rows[m_row0].first) == sliderRow && sliderRect(m_row0).contains(pos)) {
            m_sliding = true;
            slide(pos);
            return;
        }
        sliderRow.clear();
        update();
    }
    if (m_row0 >= 0) m_hold.start(m_touching ? FINGER_MS : HOLD_MS_LAYERS);
}

void LayerList::move(const QPointF &pos)
{
    if (!m_hasPress) return;
    if (m_sliding) {
        slide(pos);
        return;
    }
    const QPointF d = pos - m_press;
    if (m_dragging) {
        if (qAbs(d.x()) + qAbs(d.y()) > 10) m_moved = true;
        m_dragY = pos.y();
        m_dragX = pos.x();
        m_dragXSet = true;
        autoscroll(pos);
        animate();
        return;
    }
    if (m_scrolling) {          // a finger moving up / down scrolls the list
        const int gy = mapToGlobal(pos.toPoint()).y();
        m_panel->scroll->verticalScrollBar()->setValue(m_scroll0 - (gy - m_global0.y()));
        return;
    }
    if (m_swiping) {
        const qreal low = -N_ACTIONS * actW() - 4.0;
        offsets[m_swipeId] = qMax(low - 12, qMin(SWIPE_PX + 20.0, m_swipeBase + d.x()));
        update();
        return;
    }
    if (qAbs(d.x()) + qAbs(d.y()) <= 10) return;
    m_moved = true;
    m_hold.stop();
    if (m_row0 < 0) return;
    KisNodeSP n = rows[m_row0].first;
    const int depth = rows[m_row0].second;
    if (qAbs(d.x()) > qAbs(d.y())) {
        const QString i = nid(n);
        if (!swiped.isEmpty() && swiped != i) swiped.clear();
        m_swiping = true;
        m_swipeId = i;
        m_swipeBase = offsets.value(i, 0.0);
        animate();
    } else if (m_touching) {
        m_scrolling = true;
        m_scroll0 = m_panel->scroll->verticalScrollBar()->value();
    } else {
        lift(n, depth);
    }
}

void LayerList::lift(KisNodeSP n, int depth)
{
    if (parts(m_row0, depth).eye.contains(m_press)) return;
    if (n->userLocked()) {
        c->flash(QString("'%1' is locked: unlock it to move it").arg(n->name()));
        return;
    }
    swiped.clear();
    m_dragging = true;
    m_dragI = m_row0;
    m_dragY = m_press.y();
    m_dragX = m_press.x();
    m_dragXSet = true;
    animate();
}

void LayerList::up(const QPointF &pos)
{
    m_hold.stop();
    if (!m_hasPress) return;
    const bool heldLong = m_clock.isValid() && m_clock.elapsed() >= HOLD_MS_LAYERS;
    if (m_sliding) {
        m_sliding = false;
        m_panel->changed();
    } else if (m_swiping) {
        m_swiping = false;
        const QString i = m_swipeId;
        const qreal off = offsets.value(i, 0.0);
        if (off > SWIPE_PX * 0.8) {
            swiped.clear();
            for (const auto &r : rows) {
                if (nid(r.first) == i) {
                    m_panel->toggleSelected(r.first);
                    break;
                }
            }
        } else if (off < -1.5 * actW() || (m_swipeBase < -1 && off - m_swipeBase < -10)) {
            swiped = i;
        } else {
            swiped.clear();
        }
        animate();
    } else if (m_scrolling) {
        m_scrolling = false;
    } else if (m_dragging) {
        const int i = m_dragI;
        const Target target = dropTarget(m_dragY, m_dragX, m_dragXSet);
        m_dragging = false;
        m_dragI = -1;
        if (i >= 0 && i < rows.size()) {
            KisNodeSP n = rows[i].first;
            if (m_moved) {
                m_panel->drop(n, target.kind, target.at);
            } else if (m_held == "thumb" && heldLong) {
                m_panel->selectContents(n);
            } else if (!heldLong) {
                tap(pos);           // a slow tap is still a tap
            } else if (m_panel->actions) {
                m_panel->actions->openFor(n, mapToGlobal(pos.toPoint()));
            }
        }
        animate();
    } else if (!m_moved && m_held == "thumb") {
        if (m_row0 >= 0 && m_row0 < rows.size() && rows[m_row0].first->userLocked()) {
            m_panel->selectContents(rows[m_row0].first);
        }
    } else if (!m_moved && m_held.isEmpty()) {
        tap(pos);
    }
    m_hasPress = false;
}

void LayerList::startDrag()
{
    if (inlineW && !inlineId.isEmpty()) inlineW->hide();
    if (m_row0 < 0 || m_row0 >= rows.size() || m_moved) return;
    KisNodeSP n = rows[m_row0].first;
    const Parts pr = parts(m_row0, rows[m_row0].second);
    if (pr.eye.contains(m_press)) {
        const int left = HOLD_MS_LAYERS - int(m_clock.elapsed());
        if (left > 0) {
            m_hold.start(left);
            return;
        }
        m_held = "eye";
        m_panel->solo(n);
        return;
    }
    if (pr.thumb.contains(m_press)) m_held = "thumb";
    if (!n->userLocked()) {
        swiped.clear();
        m_dragging = true;
        m_dragI = m_row0;
        m_dragY = m_press.y();
        m_dragX = m_press.x();
        m_dragXSet = true;
        animate();
    }
}

QRectF LayerList::sliderRect(int i) const
{
    const qreal k = sizes().scale;
    return QRectF(60 * k, i * ROW_H + 8 * k, width() - 72 * k, ROW_H - 16 * k);
}

void LayerList::slide(const QPointF &pos)
{
    if (m_row0 < 0 || m_row0 >= rows.size()) return;
    const QRectF r = sliderRect(m_row0);
    const qreal t = qBound(0.0, (pos.x() - r.left()) / r.width(), 1.0);
    setOpacityLive(rows[m_row0].first, qRound(t * 255));
    update();
}

LayerList::Target LayerList::dropTarget(qreal y, qreal x, bool useX) const
{
    const int i = int(std::floor(y / ROW_H));
    const qreal off = y - i * ROW_H;
    const int dragged = m_dragging ? m_dragI : -1;
    if (i >= 0 && i < rows.size() && i != dragged) {
        const bool group = isGroup(rows[i].first);
        if (group && off >= ROW_H * 0.55 && off < ROW_H * 0.88) return {"bottom", i};
        if (off > ROW_H * 0.28 && off < ROW_H * (group ? 0.55 : 0.72)) return {"into", i};
    }
    const int g = qBound(0, int(std::lround(y / ROW_H)), int(rows.size()));
    if (g > 0 && useX) {
        int aboveD = rows[g - 1].second;
        const int belowD = g < rows.size() ? rows[g].second : 0;
        if (g - 1 == dragged && g >= 2) aboveD = rows[g - 2].second;
        const qreal k = sizes().scale;
        if (aboveD > belowD && x > 6 * k + 14 * k * aboveD + 10 * k) return {"gap_in", g};
    }
    return {"gap", g};
}

qreal LayerList::gapIndent(const Target &t) const
{
    const qreal k = sizes().scale;
    if (t.kind == "gap_in") {
        const int j = (t.at - 1 != (m_dragging ? m_dragI : -1)) ? t.at - 1 : t.at - 2;
        if (j >= 0 && j < rows.size()) return 6 * k + 14 * k * rows[j].second + 18 * k;
    }
    if (t.at < rows.size()) return 6 * k + 14 * k * rows[t.at].second + 4;
    return 8;
}

void LayerList::autoscroll(const QPointF &pos)
{
    QScrollArea *sa = m_panel->scroll;
    const QPoint vp = mapTo(sa->viewport(), pos.toPoint());
    QScrollBar *bar = sa->verticalScrollBar();
    if (vp.y() < 30) {
        bar->setValue(bar->value() - 12);
    } else if (vp.y() > sa->viewport()->height() - 30) {
        bar->setValue(bar->value() + 12);
    }
}

void LayerList::tap(const QPointF &pos)
{
    int i = -1;
    KisNodeSP n = nodeAt(pos.y(), &i);
    if (!n) return;
    const Parts pr = parts(i, rows[i].second);
    const QPoint gp = mapToGlobal(pos.toPoint());
    if (!swiped.isEmpty()) {
        if (swiped == nid(n)) {
            const QPair<QRectF, QString> keys[] = {{pr.clear, "clear"}, {pr.lock, "lock"}, {pr.dup, "dup"}, {pr.del, "del"}};
            for (const auto &kk : keys) {
                if (kk.first.contains(pos)) {
                    swiped.clear();
                    offsets.clear();
                    m_panel->rowAction(n, kk.second);
                    return;
                }
            }
        }
        swiped.clear();
        animate();
        return;
    }
    if (pr.eye.contains(pos)) {
        m_panel->toggleVisible(n);
    } else if (!chipText(i).isEmpty() && pr.blend.contains(pos)) {
        m_panel->blend->openFor(n, gp);
    } else if (pr.arrow.contains(pos) && n->childCount()) {
        n->setCollapsed(!n->collapsed());
        m_panel->refresh(true);
    } else if (pr.thumb.contains(pos)) {
        m_panel->clearSelection();
        m_panel->activate(n);
        if (m_panel->actions) m_panel->actions->openFor(n, gp);
    } else {
        const bool twice = m_lastTapId == nid(n) && m_lastTap.isValid() && m_lastTap.elapsed() < 450;
        m_lastTapId = nid(n);
        m_lastTap.start();
        if (twice && pr.text.contains(pos)) {
            m_lastTapId.clear();
            if (m_panel->actions) m_panel->actions->hide();
            startRename(n);
            return;
        }
        const bool again = selected.isEmpty() && c->activeNode() == n;
        m_panel->clearSelection();
        m_panel->activate(n);
        if (again) {
            if (m_panel->actions) m_panel->actions->openFor(n, gp);
        } else if (m_panel->actions) {
            m_panel->actions->hide();
        }
    }
}

// ------------------------------------------------------------------ rename in the row

bool LayerList::startRename(KisNodeSP node)
{
    const int i = indexOf(node);
    if (i < 0) return false;
    const QRectF tx = parts(i, rows[i].second).text;
    if (!m_editor) {
        const Theme &T = theme();
        m_editor = new QLineEdit(this);
        m_editor->setObjectName("tmLayerRename");
        m_editor->setStyleSheet(QString("QLineEdit { background: %1; color: %2; border: 2px solid %3; border-radius: 5px; "
                                        "padding: 0 6px; }")
                                    .arg(Theme::rgba(T.chip), Theme::rgba(T.text), Theme::rgba(T.fill)));
        connect(m_editor, &QLineEdit::returnPressed, this, &LayerList::finishRename);
        connect(m_editor, &QLineEdit::editingFinished, this, &LayerList::finishRename);
    }
    m_renaming = node;
    m_editor->setText(node->name());
    m_editor->setGeometry(int(tx.left()), int(tx.top() + ROW_H * 0.15 + shift(i)),
                          int(tx.width() + 30 * sizes().scale), int(ROW_H * 0.7));
    m_editor->show();
    m_editor->raise();
    m_editor->setFocus(Qt::OtherFocusReason);
    m_editor->selectAll();
    // the on-screen keyboard comes up on Android / tablets when the field gets focus
    if (QGuiApplication::inputMethod()) QGuiApplication::inputMethod()->show();
    m_panel->scroll->ensureVisible(0, int(i * ROW_H + ROW_H / 2.0 + shift(i)), 0, ROW_H);
    return true;
}

void LayerList::finishRename()
{
    KisNodeSP node = m_renaming;
    m_renaming = nullptr;
    if (!m_editor || !node) return;
    const QString text = m_editor->text().trimmed();
    m_editor->hide();
    if (!text.isEmpty() && text != node->name()) {
        NodeOps ops(c->vm(), "Rename layer");
        ops.rename(node, text);
    }
    m_panel->refresh(true);
}

void LayerList::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape && m_renaming) {
        m_renaming = nullptr;
        m_editor->hide();
        return;
    }
    QWidget::keyPressEvent(e);
}

void LayerList::mousePressEvent(QMouseEvent *e)
{
    if (m_penDown || penRecent()) return;           // the mouse copy of a pen press we already took
    if (e->button() == Qt::LeftButton) {
        m_touching = false;
        down(e->localPos());
    }
}

void LayerList::mouseMoveEvent(QMouseEvent *e)
{
    if (m_penDown) return;
    move(e->localPos());
}

void LayerList::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_penDown || penRecent()) return;
    up(e->localPos());
}

// ------------------------------------------------------------------ touch: one finger = pointer, two = gestures

int LayerList::upShift(qreal y) const
{
    const auto at = inlineAt();
    return (at.first >= 0 && y >= (at.first + 1) * ROW_H + at.second) ? at.second : 0;
}

bool LayerList::event(QEvent *ev)
{
    const QEvent::Type t = ev->type();
    // The pen is taken as tablet events: on Android its copies come as touches (a vertical move then
    // scrolls instead of lifting the layer) or not at all, so dragging layers with the pen did nothing.
    if (t == QEvent::TabletPress || t == QEvent::TabletMove || t == QEvent::TabletRelease) {
        QTabletEvent *te = static_cast<QTabletEvent *>(ev);
        const QPointF pos = te->posF() - QPointF(0, upShift(te->posF().y()));
        if (t == QEvent::TabletPress) {
            if (te->button() == Qt::LeftButton || te->buttons() & Qt::LeftButton || te->pressure() > 0) {
                m_penDown = true;
                m_touching = false;
                m_two = false;
                down(pos);
            }
        } else if (t == QEvent::TabletMove) {
            if (!m_penDown) {
                ev->ignore();           // hovering: nothing to do
                return false;
            }
            move(pos);
        } else if (m_penDown) {
            m_penDown = false;
            up(pos);
        }
        ev->accept();
        return true;
    }
    // below an opened panel the pointer is moved back up, so all the row arithmetic stays the same
    if (t == QEvent::MouseButtonPress || t == QEvent::MouseMove || t == QEvent::MouseButtonRelease
        || t == QEvent::MouseButtonDblClick) {
        QMouseEvent *me = static_cast<QMouseEvent *>(ev);
        const int h = upShift(me->localPos().y());
        if (h) {
            QMouseEvent moved(t, me->localPos() - QPointF(0, h), me->windowPos(), me->screenPos(), me->button(),
                              me->buttons(), me->modifiers(), me->source());
            const bool done = QWidget::event(&moved);
            ev->setAccepted(moved.isAccepted());
            return done;
        }
    }
    if (t == QEvent::TouchBegin || t == QEvent::TouchUpdate || t == QEvent::TouchEnd || t == QEvent::TouchCancel) {
        QTouchEvent *te = static_cast<QTouchEvent *>(ev);
        const auto pts = te->touchPoints();
        if (m_penDown || (t == QEvent::TouchBegin && penRecent())) {      // a pen's touch copy
            ev->accept();
            return true;
        }
        if (t == QEvent::TouchCancel) {
            m_hold.stop();
            m_hasPress = false;
            m_dragging = false;
            m_swiping = false;
            m_two = false;
            animate();
        } else if (pts.size() >= 2) {
            m_hold.stop();
            m_hasPress = false;
            m_dragging = false;
            m_swiping = false;
            twoFinger(te);
        } else if (!m_two && !pts.isEmpty()) {
            const QPointF pos = pts.first().pos() - QPointF(0, upShift(pts.first().pos().y()));
            if (t == QEvent::TouchBegin) {
                m_touching = true;
                down(pos);
            } else if (t == QEvent::TouchUpdate) {
                move(pos);
            } else {
                up(pos);
            }
        }
        if (t == QEvent::TouchEnd) {
            if (m_two && !m_twoDone && m_twoClock.elapsed() < 320 && m_twoMoved < 20) {
                KisNodeSP n = nodeAt((m_a0.y() + m_b0.y()) / 2);
                if (n) {
                    sliderRow = sliderRow == nid(n) ? QString() : nid(n);
                    update();
                }
            }
            m_two = false;
        }
        ev->accept();
        return true;
    }
    return QWidget::event(ev);
}

void LayerList::twoFinger(QTouchEvent *ev)
{
    const auto pts = ev->touchPoints();
    const QTouchEvent::TouchPoint &a = pts[0];
    const QTouchEvent::TouchPoint &b = pts[1];
    if (!m_two) {
        m_a0 = a.startPos() - QPointF(0, upShift(a.startPos().y()));
        m_b0 = b.startPos() - QPointF(0, upShift(b.startPos().y()));
        m_two = true;
        m_twoDone = false;
        m_twoClock.start();
        m_twoMoved = 0;
        return;
    }
    if (m_twoDone) return;
    const QPointF na = a.pos() - QPointF(0, upShift(a.pos().y()));
    const QPointF nb = b.pos() - QPointF(0, upShift(b.pos().y()));
    const QPointF da = na - m_a0, db = nb - m_b0;
    m_twoMoved = qMax(m_twoMoved, qMax(da.manhattanLength(), db.manhattanLength()));
    const qreal gap0 = qAbs(m_a0.y() - m_b0.y());
    const qreal gap = qAbs(na.y() - nb.y());
    if (da.x() > SWIPE_PX && db.x() > SWIPE_PX && qAbs(da.y()) < 40 && qAbs(db.y()) < 40) {
        m_twoDone = true;
        KisNodeSP n = nodeAt((m_a0.y() + m_b0.y()) / 2);
        if (n) m_panel->toggleAlphaLock(n);
    } else if (gap0 > ROW_H * 0.8 && gap < gap0 * 0.45) {
        m_twoDone = true;
        int i1 = -1, i2 = -1;
        KisNodeSP n1 = nodeAt(qMin(m_a0.y(), m_b0.y()), &i1);
        KisNodeSP n2 = nodeAt(qMax(m_a0.y(), m_b0.y()), &i2);
        if (n1 && n2 && i1 != i2) m_panel->mergeRows(i1, i2);
    }
}

// ================================================================== LayersPanel

LayersPanel::LayersPanel(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmLayers");
    QVBoxLayout *lay = new QVBoxLayout(this);
    lay->setContentsMargins(8, 2, 8, 8);
    lay->setSpacing(6);
    grip = new DragArea(this, this);
    connect(grip, &DragArea::moved, this, [this] { c->savePos("layers", this); });
    lay->addWidget(grip);
    QHBoxLayout *head = new QHBoxLayout();
    head->setSpacing(4);
    head->addWidget(new QLabel("Layers"), 1);
    addBtn = new IconButton(icon("plus"), "New layer: tap = paint layer, hold = folder, vector, fill, masks…");
    addBtn->setObjectName("tmLayersAdd");
    m_addHold = new LongPress(addBtn, [this] { addMenu(); });
    connect(addBtn, &QToolButton::clicked, this, [this] {
        if (!m_addHold->fired()) act("add_new_paint_layer");
    });
    moreBtn = new IconButton(icon("more"), "More");
    moreBtn->setObjectName("tmLayersMore");
    connect(moreBtn, &QToolButton::clicked, this, [this] { moreMenu(); });
    pinBtn = new IconButton(icon("pin"), "Pin: stay open", nullptr, QString(), true);
    pinBtn->setObjectName("tmLayersPin");
    connect(pinBtn, &QToolButton::clicked, this, [this](bool on) { setPinned(on); });
    clipBtn = new IconButton(icon("clip"), "Clip to the layer below (hold = new clipping group)", this, QString(), true);
    m_clipHold = new LongPress(clipBtn, [this] { clippingGroup(); });
    connect(clipBtn, &QToolButton::clicked, this, [this] {
        if (!m_clipHold->fired()) toggleClip();
    });
    clipBtn->hide();        // Clipping, Clear and Folder moved: the card (thumbnail tap) and the + button
    head->addWidget(addBtn);
    head->addWidget(moreBtn);
    head->addWidget(pinBtn);
    lay->addLayout(head);
    scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list = new LayerList(this);
    scroll->setWidget(list);
    lay->addWidget(scroll, 1);
    // multi-selection bar
    m_bar = new QWidget();
    m_bar->setObjectName("tmLayersBar");
    QHBoxLayout *bl = new QHBoxLayout(m_bar);
    bl->setContentsMargins(0, 0, 0, 0);
    m_barLabel = new QLabel("");
    bl->addWidget(m_barLabel, 1);
    const struct { const char *key; const char *tip; std::function<void()> fn; } barBtns[] = {
        {"group", "Group", [this] { groupSelected(); }}, {"merge", "Merge", [this] { mergeSelected(); }},
        {"delete", "Delete", [this] { deleteSelected(); }}, {"cancel", "Cancel", [this] { clearSelection(); }}};
    for (const auto &bb : barBtns) {
        IconButton *b = new IconButton(icon(bb.key), bb.tip);
        auto fn = bb.fn;
        connect(b, &QToolButton::clicked, this, [fn] { fn(); });
        bl->addWidget(b);
    }
    m_bar->hide();
    lay->addWidget(m_bar);
    blend = new BlendPanel(this, list);         // opens between the rows
    actions = new LayerActionsPanel(this, parent);
    setRowHeight(rowPx(settingInt("layer_row", 56)));
    const QStringList wh = setting("layers_size", "330,520").split(',');
    const qreal k = qMax(0.75, sizes().scale);
    const int w = int((wh.value(0).toInt() > 0 ? wh.value(0).toInt() : 330) * k);
    const int h = int((wh.value(1).toInt() > 0 ? wh.value(1).toInt() : 520) * k);
    resize(w, h);
    wantedH = h;
    m_corner = new LayersCorner(this);
    setPinned(settingBool("layers_pinned", false));
}

void LayersPanel::setPinned(bool on)
{
    pinned = on;
    setSettingBool("layers_pinned", pinned);
    pinBtn->setChecked(pinned);
    pinBtn->setIcon(icon(pinned ? "pinned" : "pin"));
}

void LayersPanel::resizeEvent(QResizeEvent *e)
{
    Panel::resizeEvent(e);
    if (m_corner) {
        m_corner->move(width() - 22, height() - 22);
        m_corner->raise();
    }
}

void LayersPanel::selectContents(KisNodeSP node)
{
    activate(node);
    act("selectopaque");
    c->flash(QString("Selected the contents of '%1'").arg(node->name()));
}

void LayersPanel::solo(KisNodeSP node)
{
    KisImageSP image = c->image();
    if (!image) return;
    const QString key = nid(image->root());
    const Solo was = m_solos.take(key);
    for (const auto &s : was.saved) {     // also when going from one solo to another: the eyes as they really were
        if (s.first) setVisibleDirect(s.first, s.second);
    }
    if (was.id == nid(node)) {
        c->flash("Solo off");
    } else {
        QSet<KisNodeSP> keep;
        keep.insert(node);
        for (KisNodeSP p = node->parent(); p; p = p->parent()) keep.insert(p);
        Solo s;
        s.id = nid(node);
        for (const auto &r : walkNodes(image->root())) {
            s.saved.append({r.first, r.first->visible()});
            setVisibleDirect(r.first, keep.contains(r.first) || isInside(r.first, node));
        }
        m_solos[key] = s;
        c->flash(QString("Solo: %1 (hold the eye again to leave)").arg(node->name()));
    }
    refreshImage(image);
    changed();
}

// ------------------------------------------------------------------ refresh

QStringList LayersPanel::signature() const
{
    QStringList out;
    KisImageSP image = c->image();
    if (!image) return out;
    for (const auto &r : rowsOf(image->root())) {
        KisNodeSP n = r.first;
        out << QString("%1|%2|%3|%4|%5|%6|%7|%8|%9|%10|%11|%12")
                   .arg(nid(n), n->name())
                   .arg(n->visible())
                   .arg(n->userLocked())
                   .arg(nodeAnimated(n))
                   .arg(n->collapsed())
                   .arg(inheritAlpha(n))
                   .arg(alphaLocked(n))
                   .arg(blendMode(n))
                   .arg(n->opacity())
                   .arg(r.second)
                   .arg(labelOf(n));
    }
    out << nid(c->activeNode());
    return out;
}

void LayersPanel::refresh(bool force, bool thumbs)
{
    KisImageSP image = c->image();
    const QStringList sig = signature();
    KisNodeSP node = image ? c->activeNode() : KisNodeSP();
    const bool clipped = node && inheritAlpha(node);
    if (clipBtn->isChecked() != clipped) clipBtn->setChecked(clipped);
    if (m_sigSet && sig == m_sig && !force && !thumbs) return;
    m_sig = sig;
    m_sigSet = true;
    if (!image) {
        list->setRows({}, QString());
        return;
    }
    QList<QPair<KisNodeSP, int>> rows = rowsOf(image->root());
    if (list->filterLabel) {
        QList<QPair<KisNodeSP, int>> keep;
        for (const auto &r : rows) {
            if (labelOf(r.first) == list->filterLabel) keep << r;
        }
        rows = keep;
    }
    list->setRows(rows, node ? nid(node) : QString(), thumbs);
    updateBar();
}

void LayersPanel::changed()
{
    refreshImage(c->image());
    refresh(true);
}

// ------------------------------------------------------------------ simple actions

void LayersPanel::activate(KisNodeSP node)
{
    if (c->image() && node) {
        c->setActiveNode(node);
        refresh(true);
    }
}

void LayersPanel::toggleVisible(KisNodeSP node)
{
    Tm::setVisible(c->image(), node, !node->visible());
    changed();
}

void LayersPanel::toggleAlphaLock(KisNodeSP node)
{
    if (!node->inherits("KisPaintLayer")) {
        c->flash(QString("Alpha lock works on paint layers: '%1' is not one").arg(node->name()));
        return;
    }
    setAlphaLocked(c->image(), node, !alphaLocked(node));
    c->flash(QString("Alpha lock %1: %2").arg(alphaLocked(node) ? "on" : "off", node->name()));
    refresh(true);
}

void LayersPanel::toggleSelected(KisNodeSP node)
{
    const QString i = nid(node);
    if (list->selected.contains(i)) {
        list->selected.removeAll(i);
    } else {
        list->selected.append(i);
    }
    updateBar();
    list->update();
}

void LayersPanel::clearSelection()
{
    list->selected.clear();
    updateBar();
    list->update();
}

void LayersPanel::updateBar()
{
    const int n = list->selected.size();
    m_bar->setVisible(n > 0);
    m_barLabel->setText(QString("%1 selected").arg(n));
}

QList<KisNodeSP> LayersPanel::selectedNodes() const
{
    QList<KisNodeSP> out;
    for (const auto &r : list->rows) {
        if (list->selected.contains(nid(r.first))) out << r.first;
    }
    return out;
}

int LayersPanel::lockState(KisNodeSP node)
{
    return node->userLocked() ? 1 : (alphaLocked(node) ? 2 : 0);
}

void LayersPanel::cycleLock(KisNodeSP node)
{
    int s = (lockState(node) + 1) % 3;
    if (s == 2 && !node->inherits("KisPaintLayer")) s = 0;      // only paint layers have an alpha lock
    KisImageSP image = c->image();
    setLocked(image, node, s == 1);
    setAlphaLocked(image, node, s == 2);
    const char *names[] = {"Unlocked", "Locked", "Alpha locked"};
    c->flash(QString("%1: %2").arg(names[s], node->name()));
    refresh(true);
}

void LayersPanel::rowAction(KisNodeSP node, const QString &key)
{
    if (key == "clear") {
        activate(node);
        c->clearLayer();
    } else if (key == "lock") {
        cycleLock(node);
    } else if (key == "dup") {
        activate(node);
        act("duplicatelayer");
    } else if (key == "del") {
        activate(node);
        act("remove_layer");
    }
    refresh(true);
}

// ------------------------------------------------------------------ move / folder

void LayersPanel::drop(KisNodeSP node, const QString &kind, int i)
{
    KisImageSP image = c->image();
    if (!image || !node) return;
    const auto rows = list->rows;
    if (kind == "gap" && landsInPlace(node, i)) return;    // dropped where it already was: nothing moved
    const bool hadAlpha = inheritAlpha(node);
    const bool wasInClip = hadAlpha && isClippingFolder(node->parent());
    QString text;
    {
        NodeOps ops(c->vm(), "Move layer");
        if (!ops.ok()) return;
        if (kind == "bottom") {
            KisNodeSP folder = rows[i].first;
            if (folder == node || isInside(folder, node)) return;
            ops.bottom(node, folder);
            text = QString("Moved to the bottom of '%1'").arg(folder->name());
        } else if (kind == "gap_in") {
            const int j = rows[i - 1].first != node ? i - 1 : i - 2;
            if (j < 0) return;
            KisNodeSP above = rows[j].first;
            if (isInside(above, node) || !above->parent()) return;
            ops.under(node, above);
            text = QString("Moved into '%1'").arg(above->parent()->name());
        } else if (kind == "into") {
            KisNodeSP other = rows[i].first;
            if (other == node || isInside(other, node)) return;
            const bool nodeIn = inFolder(node);
            const bool otherIn = inFolder(other);
            if (isGroup(other)) {
                ops.top(node, other);
                text = QString("Moved into '%1'").arg(other->name());
            } else if (otherIn && !nodeIn) {
                // a loose layer dropped on a layer in a folder joins that folder: no extra folder
                ops.place(node, other->parent(), other);
                text = QString("Moved into '%1'").arg(other->parent()->name());
            } else {
                ops.makeFolder({other, node}, other);
                text = "Folder made";
            }
        } else {
            if (i < rows.size()) {
                KisNodeSP below = rows[i].first;
                if (below == node || isInside(below, node)) return;
                ops.place(node, below->parent(), below);        // just above 'below'
            } else {
                KisNodeSP last = rows.last().first;
                if (last == node) return;
                ops.under(node, last);
            }
            text = "Layer moved";
        }
        // in or out of a clipping group: clip to match
        KisNodeSP np = node->parent();
        if (np && np->parent() && (isClippingFolder(np) || clipFolders.contains(nid(np))) && kids(np).first() != node) {
            setInheritAlpha(image, node, true);
        } else if (wasInClip) {
            setInheritAlpha(image, node, false);
        }
    }
    c->flash(text, "Undo", [] { act("edit_undo"); });
    c->setActiveNode(node);
    changed();
}

bool LayersPanel::landsInPlace(KisNodeSP node, int gap) const
{
    const auto &rows = list->rows;
    const int j = list->indexOf(node);
    if (j < 0) return false;
    if (gap == j) return true;
    if (gap == j + 1) {
        if (gap >= rows.size()) return true;
        KisNodeSP below = rows[gap].first;
        return below->parent() && node->parent() && below->parent() == node->parent();
    }
    return false;
}

QList<KisNodeSP> LayersPanel::outermostSelected() const
{
    const QList<KisNodeSP> nodes = selectedNodes();
    QList<KisNodeSP> out;
    for (KisNodeSP n : nodes) {
        bool inside = false;
        for (KisNodeSP p = n->parent(); p && !inside; p = p->parent()) inside = nodes.contains(p);
        if (!inside) out << n;
    }
    return out;
}

void LayersPanel::groupSelected()
{
    const QList<KisNodeSP> nodes = outermostSelected();
    if (!c->image() || nodes.isEmpty()) return;
    {
        NodeOps ops(c->vm(), "Group layers");
        ops.makeFolder(nodes, nodes.first());
    }
    clearSelection();
    changed();
    c->flash(QString("Grouped %1 layers").arg(nodes.size()));
}

// ------------------------------------------------------------------ clipping

void LayersPanel::toggleClip()
{
    KisNodeSP node = c->activeNode();
    if (!node) return;
    const bool on = !inheritAlpha(node);
    QList<KisNodeSP> nodes = selectedNodes();
    if (nodes.isEmpty()) nodes << node;
    for (KisNodeSP n : nodes) setInheritAlpha(c->image(), n, on);
    changed();
    c->flash(on ? "Clipped to the layer below" : "Clipping off");
}

void LayersPanel::clippingGroup()
{
    if (!has("create_quick_clipping_group")) {
        c->flash("This Krita has no clipping group command");
        return;
    }
    clearSelection();
    act("create_quick_clipping_group");
    QTimer::singleShot(300, this, [this] { changed(); });
}

bool LayersPanel::isClippingFolder(KisNodeSP node)
{
    if (!isGroup(node)) return false;
    const KisNodeList ks = kids(node);
    bool clips = false;
    for (int i = 1; i < ks.size(); ++i) clips = clips || inheritAlpha(ks[i]);   // bottom first
    if (clips) clipFolders.insert(nid(node));     // still one after its upper layers are dragged out
    return clips;
}

void LayersPanel::clipFolder(KisNodeSP node, bool on)
{
    KisNodeList ks;
    for (KisNodeSP k : kids(node)) {
        if (!isMask(k)) ks << k;
    }
    if (ks.size() < 2) {
        c->flash("A clipping group needs two layers in the folder");
        return;
    }
    KisImageSP image = c->image();
    for (int i = 1; i < ks.size(); ++i) setInheritAlpha(image, ks[i], on);
    if (on) {
        clipFolders.insert(nid(node));
        setPassThrough(image, node, false);
        setInheritAlpha(image, ks[0], false);
    } else {
        clipFolders.remove(nid(node));
    }
    changed();
}

void LayersPanel::setClippingGroup(KisNodeSP node)
{
    KisImageSP image = c->image();
    if (!image || !node->parent()) return;
    KisNodeSP parent = node->parent();
    const KisNodeList ks = kids(parent);
    const int j = ks.indexOf(node);
    if (j <= 0) {
        c->flash(QString("There is no layer under '%1' to clip to").arg(node->name()));
        return;
    }
    {
        NodeOps ops(c->vm(), "Clipping group");
        if (!parent->parent()) {            // not in a folder yet: the two layers become one
            KisNodeSP group = ops.makeFolder({node, ks[j - 1]}, node, "Clipping group");
            setPassThrough(image, group, false);
        }
        clipFolders.insert(nid(node->parent()));
        setInheritAlpha(image, node, true);
    }
    c->setActiveNode(node);
    changed();
}

void LayersPanel::deleteHidden(KisNodeSP node)
{
    KisNodeList gone;
    for (KisNodeSP k : kids(node)) {
        if (!k->visible()) gone << k;
    }
    {
        NodeOps ops(c->vm(), "Delete hidden layers");
        for (KisNodeSP k : gone) ops.remove(k);
    }
    c->flash(QString("Deleted %1 hidden layers").arg(gone.size()));
    changed();
}

// ------------------------------------------------------------------ merge / delete

void LayersPanel::mergeRows(int i1, int i2)
{
    const auto &rows = list->rows;
    if (i1 < 0 || i2 < 0 || i1 >= rows.size() || i2 >= rows.size()) return;
    KisNodeSP top = rows[i1].first, bottom = rows[i2].first;
    if (top->parent() != bottom->parent()) {
        c->flash("Merge works on layers in the same folder");
        return;
    }
    KisNodeSP par = top->parent();
    const int count = par->index(top) - par->index(bottom);
    if (count <= 0) return;
    activate(top);
    for (int k = 0; k < count; ++k) {
        act("merge_layer");
        if (c->image()) c->image()->waitForDone();
    }
    c->flash(QString("Merged %1 layers").arg(count + 1));
    refresh(true, true);
}

void LayersPanel::mergeSelected()
{
    const QList<KisNodeSP> nodes = selectedNodes();
    if (nodes.isEmpty()) return;
    if (nodes.size() == 1) {
        mergeDown(nodes.first());
        return;
    }
    KisNodeSP par = nodes.first()->parent();
    QList<int> idx;
    for (KisNodeSP n : nodes) {
        if (n->parent() != par) {
            c->flash("Merge works on layers in the same folder");
            return;
        }
        idx << par->index(n);
    }
    std::sort(idx.begin(), idx.end());
    for (int k = 1; k < idx.size(); ++k) {
        if (idx[k] != idx[0] + k) {
            c->flash("Merge works on neighbouring layers: move them together first");
            return;
        }
    }
    clearSelection();
    mergeRows(list->indexOf(nodes.first()), list->indexOf(nodes.last()));
}

void LayersPanel::mergeDown(KisNodeSP node)
{
    KisNodeSP par = node->parent();
    if (!par) return;
    const KisNodeList ks = kids(par);
    const int j = ks.indexOf(node);
    if (j <= 0) {
        c->flash(QString("There is no layer under '%1'").arg(node->name()));
        return;
    }
    if (ks[j - 1]->userLocked() || node->userLocked()) {
        c->flash(QString("Unlock '%1' to merge").arg((node->userLocked() ? node : ks[j - 1])->name()));
        return;
    }
    clearSelection();
    activate(node);
    act("merge_layer");
    c->flash("Merged down", "Undo", [] { act("edit_undo"); });
    refresh(true, true);
}

void LayersPanel::deleteSelected()
{
    const QList<KisNodeSP> nodes = outermostSelected();
    clearSelection();
    {
        NodeOps ops(c->vm(), "Delete layers");
        for (KisNodeSP n : nodes) ops.remove(n);
    }
    refresh(true);
}

// ------------------------------------------------------------------ menus

void LayersPanel::execMenu(QMenu *m, const QPoint &gpos)
{
    touchMenu(m);
    m->exec(gpos);
    m->deleteLater();
}

namespace {
void addActs(QMenu *m, const QList<QPair<QString, QString>> &items, bool withIcons)
{
    for (const auto &it : items) {
        if (!has(it.second)) continue;
        const QString a = it.second;
        if (withIcons) {
            m->addAction(actionIcon(a), it.first, [a] { act(a); });
        } else {
            m->addAction(it.first, [a] { act(a); });
        }
    }
}
}

void LayersPanel::addMenu()
{
    QMenu *m = new QMenu(this);
    addActs(m, {{"Paint layer", "add_new_paint_layer"}, {"Group (folder)", "add_new_group_layer"},
                {"Vector layer", "add_new_shape_layer"}, {"Fill layer", "add_new_fill_layer"},
                {"Filter layer", "add_new_adjustment_layer"}, {"Clone layer", "add_new_clone_layer"},
                {"File layer", "add_new_file_layer"}, {"New layer from visible", "new_from_visible"}}, true);
    m->addSeparator();
    addActs(m, {{"Transparency mask", "add_new_transparency_mask"}, {"Filter mask", "add_new_filter_mask"},
                {"Transform mask", "add_new_transform_mask"}, {"Colorize mask", "add_new_colorize_mask"},
                {"Selection mask", "add_new_selection_mask"}}, true);
    execMenu(m, addBtn->mapToGlobal(QPoint(0, addBtn->height())));
}

void LayersPanel::moreMenu()
{
    QMenu *m = new QMenu(this);
    addActs(m, {{"New layer from visible", "new_from_visible"}, {"Merge down", "merge_layer"},
                {"Flatten image", "flatten_image"}, {"Group with the layer below (quick group)", "create_quick_group"},
                {"Quick clipping group", "create_quick_clipping_group"}, {"Ungroup", "quick_ungroup"},
                {"Paste as new layer", "paste_layer_from_clipboard"}}, false);
    m->addSeparator();
    QMenu *size = touchMenu(m->addMenu("Row size"));
    const QPair<QString, int> sizesList[] = {{"Small", 48}, {"Medium", 56}, {"Large", 76}};
    for (const auto &s : sizesList) {
        const int h = s.second;
        QAction *a = size->addAction(s.first, this, [this, h] { rowSize(h); });
        a->setCheckable(true);
        a->setChecked(settingInt("layer_row", 56) == h);
    }
    QMenu *flt = touchMenu(m->addMenu("Show only colour"));
    const QStringList names = layerLabelNames();
    for (int i = 0; i < names.size(); ++i) {
        QAction *a = flt->addAction(i ? names[i] : QString("All layers"), this, [this, i] { setFilter(i); });
        a->setCheckable(true);
        a->setChecked(list->filterLabel == i);
    }
    m->addAction("Krita's full Layers docker", this, [this] { Q_EMIT openFullDocker(); });
    execMenu(m, moreBtn->mapToGlobal(QPoint(0, moreBtn->height())));
}

void LayersPanel::rowSize(int h)
{
    setRowHeight(rowPx(h));
    setSetting("layer_row", QString::number(h));
    list->anim.clear();
    refresh(true, true);
}

void LayersPanel::setFilter(int label)
{
    list->filterLabel = label;
    refresh(true);
}

void LayersPanel::setLabel(KisNodeSP node, int i)
{
    setColorLabel(node, i);
    refresh(true);
}

void LayersPanel::settingsMenu(KisNodeSP node, const QPoint &gpos)
{
    const Theme &T = theme();
    KisImageSP image = c->image();
    QMenu *m = new QMenu(this);
    m->addAction(icon("rename"), "Rename…", this, [this, node] { renameNode(node); });
    QMenu *labels = touchMenu(m->addMenu("Colour label"));
    const QStringList names = layerLabelNames();
    const QStringList cols = layerLabelColors();
    for (int i = 0; i < names.size(); ++i) {
        QPixmap sw(20, 20);
        sw.fill(i ? QColor(cols[i]) : T.chip);
        labels->addAction(QIcon(sw), names[i], this, [this, node, i] { setLabel(node, i); });
    }
    QAction *a = m->addAction(icon("clip"), "Clipping mask (clip to the layer below)");
    a->setCheckable(true);
    a->setChecked(inheritAlpha(node));
    connect(a, &QAction::toggled, this, [this, node, image](bool on) {
        setInheritAlpha(image, node, on);
        changed();
    });
    if (node->inherits("KisPaintLayer")) {
        a = m->addAction(icon("alpha"), "Alpha lock");
        a->setCheckable(true);
        a->setChecked(alphaLocked(node));
        connect(a, &QAction::toggled, this, [this, node, image](bool on) {
            setAlphaLocked(image, node, on);
            refresh(true);
        });
    }
    a = m->addAction(icon("lock"), "Lock");
    a->setCheckable(true);
    a->setChecked(node->userLocked());
    connect(a, &QAction::toggled, this, [this, node, image](bool on) {
        setLocked(image, node, on);
        refresh(true);
    });
    m->addAction(icon("blend"), "Opacity and blend mode…", this, [this, node, gpos] { blend->openFor(node, gpos); });
    m->addSeparator();
    QMenu *masks = touchMenu(m->addMenu(icon("masks"), "Add mask"));
    addActs(masks, {{"Transparency mask", "add_new_transparency_mask"}, {"Filter mask", "add_new_filter_mask"},
                    {"Transform mask", "add_new_transform_mask"}, {"Colorize mask", "add_new_colorize_mask"},
                    {"Selection mask", "add_new_selection_mask"}}, false);
    QMenu *conv = touchMenu(m->addMenu(icon("convert"), "Convert to"));
    addActs(conv, {{"Paint layer", "convert_to_paint_layer"}, {"Transparency mask", "convert_to_transparency_mask"},
                   {"Filter mask", "convert_to_filter_mask"}, {"Selection mask", "convert_to_selection_mask"},
                   {"File layer", "convert_to_file_layer"}}, false);
    QMenu *tr = touchMenu(m->addMenu(icon("xform"), "Transform the layer"));
    addActs(tr, {{"Mirror horizontally", "mirrorNodeX"}, {"Mirror vertically", "mirrorNodeY"},
                 {QString::fromUtf8("Rotate 90° right"), "rotateLayerCW90"}}, false);
    QMenu *more = touchMenu(m->addMenu("More"));
    addActs(more, {{"Split alpha into mask", "split_alpha_into_mask"}, {"Split layer by colour", "layersplit"},
                   {"Copy layer", "copy_layer_clipboard"}, {"Cut layer", "cut_layer_clipboard"},
                   {"Paste layer", "paste_layer_from_clipboard"}}, false);
    m->addSeparator();
    m->addAction(icon("dup"), "Duplicate", [] { act("duplicatelayer"); });
    m->addAction(icon("merge"), "Merge down", [] { act("merge_layer"); });
    m->addAction(icon("delete"), "Delete", [] { act("remove_layer"); });
    m->addSeparator();
    m->addAction(icon("props"), "Properties…", [] { act("layer_properties"); });
    execMenu(m, gpos);
}

void LayersPanel::renameNode(KisNodeSP node)
{
    if (!node) return;
    if (!isHidden() && list->startRename(node)) return;
    bool ok = false;
    const QString text = QInputDialog::getText(c->host, "Rename layer", "Name:", QLineEdit::Normal, node->name(), &ok);
    if (ok && !text.isEmpty()) {
        NodeOps ops(c->vm(), "Rename layer");
        ops.rename(node, text);
    }
    refresh(true);
}

// ================================================================== LayersCorner

LayersCorner::LayersCorner(LayersPanel *target)
    : QWidget(target)
    , m_t(target)
{
    setFixedSize(22, 22);
    setCursor(Qt::SizeFDiagCursor);
}

void LayersCorner::mousePressEvent(QMouseEvent *e)
{
    m_down = true;
    m_p = e->globalPos();
    m_s = m_t->size();
}

void LayersCorner::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    const QPoint d = e->globalPos() - m_p;
    m_t->resize(qMax(int(280 * qMax(0.75, sizes().scale)), m_s.width() + d.x()), qMax(240, m_s.height() + d.y()));
}

void LayersCorner::mouseReleaseEvent(QMouseEvent *)
{
    m_down = false;
    m_t->wantedH = m_t->height();
    const qreal k = qMax(0.75, sizes().scale);
    setSetting("layers_size", QString("%1,%2").arg(qRound(m_t->width() / k)).arg(qRound(m_t->height() / k)));
}

void LayersCorner::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setPen(pen(theme().dim, 2));
    for (int i : {7, 13}) p.drawLine(19, i, i, 19);
}

}
