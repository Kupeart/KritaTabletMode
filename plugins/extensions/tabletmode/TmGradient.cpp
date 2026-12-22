/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmGradient.h"
#include "TmController.h"
#include "TmKapi.h"
#include "TmNodes.h"
#include "TmTheme.h"
#include "TmTopBar.h"
#include "TmWheel.h"

#include <QImage>
#include <QLinearGradient>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>
#include <vector>

#include <KisViewManager.h>
#include <kis_canvas_resource_provider.h>
#include <kis_image.h>
#include <kis_node.h>
#include <kis_paint_device.h>
#include <kis_paint_layer.h>
#include <kis_pixel_selection.h>
#include <kis_selection.h>

namespace Tm {

namespace {
const QString TOOL = QStringLiteral("KritaFill/KisToolGradient");
qreal hit()
{
    return 26 * sizes().scale;
}
}

GradientOverlay::GradientOverlay(Controller *ctrl, QWidget *parent)
    : QWidget(parent)
    , c(ctrl)
{
    setObjectName("tmGradient");
    setMouseTracking(false);
    hide();
}

// ------------------------------------------------------------------ geometry

QWidget *GradientOverlay::canvasWidget() const
{
    for (QWidget *w : canvasWidgets(c->qwin)) {
        if (w->isVisible()) return w;
    }
    return nullptr;
}

bool GradientOverlay::toWidget(const QPointF &img, QPointF *out) const
{
    KisView *v = c->view();
    QWidget *cv = canvasWidget();
    if (!v || !cv || !parentWidget()) return false;
    const QPointF w = imageToWidget(v, img);
    const QPoint off = cv->mapTo(parentWidget(), w.toPoint()) - pos();
    *out = QPointF(off) + (w - QPointF(w.toPoint()));
    return true;
}

bool GradientOverlay::toImage(const QPointF &p, QPointF *out) const
{
    KisView *v = c->view();
    QWidget *cv = canvasWidget();
    if (!v || !cv || !parentWidget()) return false;
    const QPointF local = QPointF(cv->mapFrom(parentWidget(), p.toPoint() + pos())) + (p - QPointF(p.toPoint()));
    *out = widgetToImage(v, local);
    return true;
}

bool GradientOverlay::stopPos(int i, QPointF *out) const
{
    return toWidget(a + (b - a) * stops[i].t, out);
}

// ------------------------------------------------------------------ switching on and off

void GradientOverlay::follow(const QString &tool)
{
    KisImageSP image = c->image();
    QWidget *cv = canvasWidget();
    const bool want = tool == TOOL && image && cv;
    if (!want) {
        if (on) {
            on = false;
            editing = -1;
            hide();
        }
        return;
    }
    QWidget *top = parentWidget();
    const QRect rect(cv->mapTo(top, cv->rect().topLeft()), cv->size());
    if (!on) {
        on = true;
        if (!hasLine) makeDefault();
    }
    if (geometry() != rect) setGeometry(rect);
    if (isHidden()) {
        show();
        if (c->top) stackUnder(c->top);
    }
    // the colour window changes the colour of the handle that was tapped
    if (editing >= 0) {
        if (!c->colors || c->colors->isHidden() || editing >= stops.size()) {
            editing = -1;
        } else {
            const QColor col = fgColor(c->vm());
            if (col != stops[editing].color) stops[editing].color = col;
        }
    }
    update();
}

void GradientOverlay::makeDefault()
{
    KisImageSP image = c->image();
    if (!image) return;
    const qreal w = image->width(), h = image->height();
    a = QPointF(w * 0.3, h * 0.5);
    b = QPointF(w * 0.7, h * 0.5);
    hasLine = true;
    QColor bg(255, 255, 255);
    if (c->rp()) bg = c->rp()->bgColor().toQColor();
    stops = {{0.0, fgColor(c->vm())}, {1.0, bg}};
    sel = -1;
}

void GradientOverlay::reset()
{
    if (c->image()) {
        makeDefault();
        editing = -1;
        update();
    }
}

void GradientOverlay::setRadial(bool v)
{
    radial = v;
    update();
}

void GradientOverlay::sortStops()
{
    std::stable_sort(stops.begin(), stops.end(), [](const Stop &x, const Stop &y) { return x.t < y.t; });
}

void GradientOverlay::addStop()
{
    // one more colour in the middle of the biggest gap
    if (!hasLine || stops.size() < 2) return;
    sortStops();
    int best = 0;
    qreal gap = -1;
    for (int i = 0; i + 1 < stops.size(); ++i) {
        const qreal g = stops[i + 1].t - stops[i].t;
        if (g >= gap) {
            gap = g;
            best = i;
        }
    }
    insert((stops[best].t + stops[best + 1].t) / 2);
}

void GradientOverlay::insert(qreal t)
{
    if (stops.isEmpty()) return;
    sortStops();
    Stop lo = stops.first(), hi = stops.last();
    for (const Stop &s : stops) {
        if (s.t <= t && s.t >= lo.t) lo = s;
    }
    for (int i = stops.size() - 1; i >= 0; --i) {
        if (stops[i].t >= t && stops[i].t <= hi.t) hi = stops[i];
    }
    qreal span = hi.t - lo.t;
    if (span == 0) span = 1.0;
    const qreal k = (t - lo.t) / span;
    const QColor col = QColor::fromRgbF(lo.color.redF() + (hi.color.redF() - lo.color.redF()) * k,
                                        lo.color.greenF() + (hi.color.greenF() - lo.color.greenF()) * k,
                                        lo.color.blueF() + (hi.color.blueF() - lo.color.blueF()) * k);
    stops.append({t, col});
    sortStops();
    for (int i = 0; i < stops.size(); ++i) {
        if (stops[i].t == t) {
            sel = i;
            break;
        }
    }
    update();
}

void GradientOverlay::removeStop()
{
    if (sel > 0 && sel < stops.size() - 1) {
        stops.removeAt(sel);
        sel = -1;
        editing = -1;
        update();
    }
}

// ------------------------------------------------------------------ gradient itself

QBrush GradientOverlay::brush() const
{
    QList<Stop> sorted = stops;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Stop &x, const Stop &y) { return x.t < y.t; });
    if (radial) {
        QRadialGradient g(a, qMax(1.0, std::hypot(b.x() - a.x(), b.y() - a.y())));
        for (const Stop &s : sorted) g.setColorAt(qBound(0.0, s.t, 1.0), s.color);
        return QBrush(g);
    }
    QLinearGradient g(a, b);
    for (const Stop &s : sorted) g.setColorAt(qBound(0.0, s.t, 1.0), s.color);
    return QBrush(g);
}

bool GradientOverlay::apply()
{
    KisImageSP image = c->image();
    if (!image || !hasLine) return false;
    const int w = image->width(), h = image->height();
    QImage img(w, h, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        p.fillRect(0, 0, w, h, brush());
        KisSelectionSP selection = c->vm() ? c->vm()->selection() : KisSelectionSP();
        if (selection && !selection->selectedExactRect().isEmpty()) {
            std::vector<quint8> bytes(size_t(w) * size_t(h));
            selection->projection()->readBytes(bytes.data(), 0, 0, w, h);
            const QImage m(bytes.data(), w, h, w, QImage::Format_Alpha8);
            p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            p.drawImage(0, 0, m);
        }
    }
    KisPaintLayerSP layer = new KisPaintLayer(image, "Gradient", OPACITY_OPAQUE_U8, image->colorSpace());
    layer->paintDevice()->convertFromQImage(img, nullptr, 0, 0);
    KisNodeSP act = c->activeNode();
    while (act && isMask(act)) act = act->parent();
    KisNodeSP parent = (act && act->parent()) ? act->parent() : image->root();
    if (!act || act == image->root()) act = parent->lastChild();
    {
        NodeOps ops(c->vm(), "Gradient");
        ops.add(layer, parent, act);
    }
    c->setActiveNode(layer);
    c->flash("Gradient added as a new layer");
    return true;
}

// ------------------------------------------------------------------ painting

void GradientOverlay::paintEvent(QPaintEvent *)
{
    if (!on || !hasLine) return;
    KisImageSP image = c->image();
    if (!image || !canvasWidget()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPointF p0, px, py;
    if (toWidget(QPointF(0, 0), &p0) && toWidget(QPointF(1, 0), &px) && toWidget(QPointF(0, 1), &py)) {
        const QTransform tr(px.x() - p0.x(), px.y() - p0.y(), py.x() - p0.x(), py.y() - p0.y(), p0.x(), p0.y());
        p.save();
        p.setTransform(tr);
        p.setOpacity(0.85);
        p.setClipRect(0, 0, image->width(), image->height());
        p.fillRect(0, 0, image->width(), image->height(), brush());
        p.restore();
    }
    QPointF wa, wb;
    if (!toWidget(a, &wa) || !toWidget(b, &wb)) return;
    p.setPen(pen(QColor(0, 0, 0, 170), 5));
    p.drawLine(wa, wb);
    p.setPen(pen(QColor(255, 255, 255), 2.4));
    p.drawLine(wa, wb);
    if (radial) {
        const qreal r = std::hypot(wb.x() - wa.x(), wb.y() - wa.y());
        p.setPen(pen(QColor(255, 255, 255, 160), 1.5, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(wa, r, r);
    }
    for (int i = 0; i < stops.size(); ++i) {
        QPointF q;
        if (!stopPos(i, &q)) continue;
        const qreal rad = (i == sel ? 17 : 13) * sizes().scale;
        p.setPen(pen(QColor(0, 0, 0, 200), 5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(q, rad, rad);
        p.setPen(pen(QColor(255, 255, 255), 3));
        p.setBrush(stops[i].color);
        p.drawEllipse(q, rad, rad);
    }
}

// ------------------------------------------------------------------ touch / pen / mouse

int GradientOverlay::hitStop(const QPointF &pos) const
{
    int best = -1;
    qreal bestD = 0;
    for (int i = 0; i < stops.size(); ++i) {
        QPointF q;
        if (!stopPos(i, &q)) continue;
        const qreal dd = std::hypot(q.x() - pos.x(), q.y() - pos.y());
        if (dd <= hit() && (best < 0 || dd < bestD)) {
            best = i;
            bestD = dd;
        }
    }
    return best;
}

qreal GradientOverlay::lineT(const QPointF &pos, qreal *t) const
{
    // distance to the line in pixels; t = position along it 0..1
    *t = 0;
    QPointF wa, wb;
    if (!toWidget(a, &wa) || !toWidget(b, &wb)) return 1e9;
    const qreal vx = wb.x() - wa.x(), vy = wb.y() - wa.y();
    const qreal ln = vx * vx + vy * vy;
    if (ln < 1) return 1e9;
    *t = ((pos.x() - wa.x()) * vx + (pos.y() - wa.y()) * vy) / ln;
    const qreal tc = qBound(0.0, *t, 1.0);
    return std::hypot(pos.x() - (wa.x() + vx * tc), pos.y() - (wa.y() + vy * tc));
}

void GradientOverlay::mousePressEvent(QMouseEvent *e)
{
    const QPointF pos = e->localPos();
    m_moved = false;
    m_press = pos;
    const int i = hitStop(pos);
    if (i >= 0) {
        sel = i;
        m_drag = "stop";
        m_dragI = i;
    } else {
        qreal t = 0;
        const qreal dist = lineT(pos, &t);
        if (dist <= hit() * 0.7 && t > 0.0 && t < 1.0) {
            if (m_tap.isValid() && m_tap.elapsed() < 450 && m_lastTapOnLine) {
                insert(std::round(t * 10000) / 10000);
                m_tap.invalidate();
                m_drag.clear();
                return;
            }
            m_tap.restart();
            m_lastTapOnLine = true;
            m_drag.clear();
            return;
        }
        m_lastTapOnLine = false;
        QPointF img;
        if (!toImage(pos, &img)) return;
        m_newAt = img;          // a tap changes nothing: the new line starts when the pen moves
        m_hasNewAt = true;
        m_drag = "new";
    }
    update();
}

void GradientOverlay::mouseMoveEvent(QMouseEvent *e)
{
    if (m_drag.isEmpty()) return;
    const QPointF pos = e->localPos();
    if (!m_moved && std::hypot(pos.x() - m_press.x(), pos.y() - m_press.y()) < 6) return;
    m_moved = true;
    QPointF img;
    if (!toImage(pos, &img)) return;
    if (m_drag == "new") {
        if (m_hasNewAt) {
            a = m_newAt;
            m_hasNewAt = false;
            const QColor first = stops.isEmpty() ? fgColor(c->vm()) : stops.first().color;
            const QColor last = stops.isEmpty() ? QColor(255, 255, 255) : stops.last().color;
            stops = {{0.0, first}, {1.0, last}};
            sel = -1;
            editing = -1;
            hasLine = true;
        }
        b = img;
    } else {
        const int last = stops.size() - 1;
        if (m_dragI == 0) {
            a = img;
        } else if (m_dragI == last) {
            b = img;
        } else if (m_dragI > 0 && m_dragI < stops.size()) {
            qreal t = 0;
            lineT(pos, &t);
            stops[m_dragI].t = qBound(0.02, t, 0.98);
        }
    }
    update();
}

void GradientOverlay::mouseReleaseEvent(QMouseEvent *)
{
    const QString drag = m_drag;
    const int i = m_dragI;
    m_drag.clear();
    if (drag == "stop" && !m_moved && i >= 0 && i < stops.size()) {
        // a tap on a handle: change its colour in the colour window
        editing = -1;
        c->editColor(stops[i].color);
        editing = i;
    }
    m_hasNewAt = false;
    update();
}

}
