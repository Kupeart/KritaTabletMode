/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <cmath>

#include "TmMeasure.h"
#include "TmController.h"
#include "TmDock.h"
#include "TmKapi.h"
#include "TmNodes.h"

#include <QMouseEvent>
#include <QPainter>
#include <QTabletEvent>
#include <QtMath>

#include <kis_image.h>
#include <kis_node.h>

namespace Tm {

namespace {
bool eventPos(QEvent *ev, QPointF *pos, Qt::MouseButton *button)
{
    switch (ev->type()) {
    case QEvent::TabletPress: case QEvent::TabletMove: case QEvent::TabletRelease: {
        QTabletEvent *te = static_cast<QTabletEvent *>(ev);
        *pos = te->posF();
        *button = te->button();
        return true;
    }
    case QEvent::MouseButtonPress: case QEvent::MouseMove: case QEvent::MouseButtonRelease: {
        QMouseEvent *me = static_cast<QMouseEvent *>(ev);
        *pos = me->localPos();
        *button = me->button();
        return true;
    }
    default:
        return false;
    }
}
}

MeasureOverlay::MeasureOverlay(Controller *ctrl, QWidget *parent)
    : QWidget(parent)
    , c(ctrl)
{
    setObjectName("tmMeasure");
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    hide();
}

bool MeasureOverlay::toImage(const QPointF &pos, QPointF *out) const
{
    KisView *v = c->view();
    if (!v) return false;
    *out = widgetToImage(v, pos);
    return true;
}

bool MeasureOverlay::toHost(const QPointF &img, QPointF *out) const
{
    KisView *v = c->view();
    if (!v || !m_canvas || !parentWidget()) return false;
    const QPointF w = imageToWidget(v, img);
    *out = QPointF(m_canvas->mapTo(parentWidget(), w.toPoint())) + (w - QPointF(w.toPoint()));
    return true;
}

qreal MeasureOverlay::length(qreal *angle) const
{
    if (!m_has) {
        if (angle) *angle = 0;
        return 0;
    }
    const qreal dx = m_b.x() - m_a.x(), dy = m_b.y() - m_a.y();
    if (angle) {
        qreal a = std::fmod(-qRadiansToDegrees(std::atan2(dy, dx)), 360.0);
        if (a < 0) a += 360;
        *angle = a;
    }
    return std::hypot(dx, dy);
}

QString MeasureOverlay::text() const
{
    if (!m_has) return QString();
    qreal ang = 0;
    const qreal px = length(&ang);
    return QString::fromUtf8("%1 px   %2°").arg(qRound(px)).arg(ang <= 180 ? ang : ang - 360, 0, 'f', 1);
}

void MeasureOverlay::handle(QObject *canvas, QEvent *ev)
{
    QPointF pos;
    Qt::MouseButton button = Qt::NoButton;
    if (!eventPos(ev, &pos, &button)) return;
    const QEvent::Type t = ev->type();
    if ((t == QEvent::TabletPress || t == QEvent::MouseButtonPress) && button == Qt::LeftButton) {
        QPointF p;
        if (toImage(pos, &p)) {
            m_canvas = qobject_cast<QWidget *>(canvas);
            m_a = m_b = p;
            m_has = true;
            m_down = true;
            setGeometry(parentWidget()->rect());
            show();
            raise();
            update();
        }
    } else if ((t == QEvent::TabletMove || t == QEvent::MouseMove) && m_down) {
        QPointF p;
        if (toImage(pos, &p)) {
            m_b = p;
            update();
        }
    } else if ((t == QEvent::TabletRelease || t == QEvent::MouseButtonRelease) && m_down) {
        m_down = false;
        if (c->row) c->row->refreshMeasure();
    }
}

void MeasureOverlay::clear()
{
    m_has = false;
    m_down = false;
    hide();
    if (c->row) c->row->refreshMeasure();
}

bool MeasureOverlay::hasLine() const
{
    return m_has && length() >= 1;
}

void MeasureOverlay::follow()
{
    KisImageSP image = c->image();
    const QString did = image ? nid(image->root()) : QString();
    if (did != m_docId) {
        const bool had = !m_docId.isEmpty() && m_has;
        m_docId = did;
        if (had) {
            clear();            // another picture: the old line means nothing here
            return;
        }
    }
    if (!isHidden()) {
        if (geometry() != parentWidget()->rect()) setGeometry(parentWidget()->rect());
        update();
    }
}

void MeasureOverlay::paintEvent(QPaintEvent *)
{
    if (!m_has) return;
    QPointF a, b;
    if (!toHost(m_a, &a) || !toHost(m_b, &b)) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(pen(QColor(0, 0, 0, 170), 4));
    p.drawLine(a, b);
    p.setPen(pen(QColor(255, 255, 255), 1.6));
    p.drawLine(a, b);
    for (const QPointF &pt : {a, b}) {
        p.setPen(pen(QColor(0, 0, 0, 170), 2));
        p.setBrush(QColor(255, 255, 255));
        p.drawEllipse(pt, 5, 5);
    }
    const QString t = text();
    if (!t.isEmpty()) {
        QFont f = p.font();
        f.setPointSizeF(textPt(0));
        p.setFont(f);
        const QFontMetrics fm = p.fontMetrics();
        const QPointF mid = (a + b) / 2;
        const qreal w = fm.horizontalAdvance(t) + 16, h = fm.height() + 8;
        const QRectF box(mid.x() - w / 2, mid.y() - h - 10, w, h);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(20, 20, 20, 200));
        p.drawRoundedRect(box, 6, 6);
        p.setPen(QColor(255, 255, 255));
        p.drawText(box, Qt::AlignCenter, t);
    }
}

}
