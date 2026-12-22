/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmOnion.h"

#include <QMainWindow>
#include <QPainter>
#include <QSet>

#include <KisView.h>
#include <kis_canvas2.h>
#include <kis_coordinates_converter.h>
#include <kis_image.h>
#include <kis_node.h>

#include "TmController.h"
#include "TmKapi.h"
#include "TmNodes.h"
#include "TmTopBar.h"

namespace Tm {

namespace {
QString ghostKey(const QString &node, int t)
{
    return node + "|" + QString::number(t);
}
}

OnionOverlay::OnionOverlay(Controller *ctrl, QWidget *parent)
    : QWidget(parent)
    , c(ctrl)
{
    setObjectName("tmOnion");
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    hide();
}

// ------------------------------------------------------------ outside events
void OnionOverlay::setOn(bool o)
{
    on = o;
    changed();
    follow();
}

void OnionOverlay::changed()
{
    m_ghosts.clear();
    m_keysOfSet = false;
    m_opts = Tl::OnionOptions();
    gen += 1;
    m_compSig.clear();
}

void OnionOverlay::edited()
{
    KisImageSP image = c->image();
    KisNodeSP node = c->activeNode();
    if (!node || !image || !on) {
        m_keysOfSet = false;
        return;
    }
    const QString id = nid(node);
    const int cur = curTime(image);
    // painting on a held frame with auto-key on makes a new key: read the keys again
    m_keysOfSet = false;
    const int act = activeKey(keys(node, image), cur);
    bool dropped = false;
    for (int t : {act, cur}) {
        if (m_ghosts.remove(ghostKey(id, t))) dropped = true;
    }
    if (dropped) gen += 1;
}

void OnionOverlay::optionsChanged()
{
    m_opts = Tl::OnionOptions();
    follow();
}

void OnionOverlay::setPlaying(bool p)
{
    if (p != playing) {
        playing = p;
        follow();
    }
}

// ------------------------------------------------------------ data
QList<int> OnionOverlay::keys(KisNodeSP node, KisImageSP image)
{
    const QString who = QString::number(quintptr(image.data())) + "|" + nid(node);
    const int cur = curTime(image);
    if (!m_keysOfSet || m_keysOf != who || (!m_keys.isEmpty() && cur > m_keys.last() && cur != m_keysAt)) {
        m_keys = keyTimes(node);
        m_keysOf = who;
        m_keysOfSet = true;
        m_keysAt = cur;
    }
    return m_keys;
}

int OnionOverlay::activeKey(const QList<int> &keys, int cur)
{
    int best = -1;
    for (int t : keys)
        if (t <= cur) best = t;
    return best;
}

void OnionOverlay::neighbours(KisNodeSP node, KisImageSP image, const Tl::OnionOptions &opts, int *act,
                              QList<int> *before, QList<int> *after)
{
    const QList<int> ks = keys(node, image);
    const int cur = curTime(image);
    *act = activeKey(ks, cur);
    before->clear();
    after->clear();
    for (int i = ks.size() - 1; i >= 0 && before->size() < opts.before; --i)
        if (*act >= 0 && ks[i] < *act) *before << ks[i];
    for (int t : ks) {
        if (after->size() >= opts.after) break;
        if (t > cur) *after << t;
    }
}

QImage OnionOverlay::ghost(KisNodeSP node, KisImageSP image, int t, const QColor &color)
{
    const QString k = ghostKey(nid(node), t);
    auto it = m_ghosts.constFind(k);
    if (it != m_ghosts.constEnd() && it->color == color.rgb()) return it->img;
    const int w = image->width(), h = image->height();
    QImage res;
    const QImage src = frameImage(node, t, QRect(0, 0, w, h));
    if (!src.isNull()) {
        QImage paper(w, h, QImage::Format_RGB32);
        paper.fill(Qt::white);
        QPainter qp(&paper);
        qp.drawImage(0, 0, src);
        qp.end();
        QImage gray = paper.convertToFormat(QImage::Format_Grayscale8);
        gray.invertPixels();                    // lines light, paper dark -> becomes the opacity
        QImage img(w, h, QImage::Format_ARGB32);
        img.fill(color);
        img.setAlphaChannel(gray);
        res = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    m_ghosts.insert(k, Ghost{res, color.rgb()});
    return res;
}

Tl::OnionOptions OnionOverlay::options()
{
    m_optsAge += 1;
    if (!m_opts.valid || m_optsAge > 8) {        // reading Krita's docker is slow: about once a second
        m_optsAge = 0;
        m_opts = Tl::onionOptions(c->qwin);
    }
    return m_opts;
}

// ------------------------------------------------------------ geometry
QWidget *OnionOverlay::canvasWidget() const
{
    for (QWidget *w : canvasWidgets(c->qwin))
        if (w->isVisible()) return w;
    return nullptr;
}

bool OnionOverlay::transform(QTransform *out) const
{
    KisView *v = c->view();
    if (!v || !v->canvasBase()) return false;
    *out = v->canvasBase()->coordinatesConverter()->imageToWidgetTransform();
    return true;
}

void OnionOverlay::follow()
{
    KisImageSP image = c->image();
    KisNodeSP node = image ? c->activeNode() : KisNodeSP();
    QWidget *cv = image ? canvasWidget() : nullptr;
    const bool show = on && !playing && node && cv && parentWidget();
    if (!show) {
        if (!isHidden()) hide();
        return;
    }
    if (geometry() != parentWidget()->rect()) setGeometry(parentWidget()->rect());
    if (isHidden()) {
        QWidget::show();
        lowerUnderBars();
    }
    if (compose(image, node, cv)) update();
}

bool OnionOverlay::compose(KisImageSP image, KisNodeSP node, QWidget *cv)
{
    const Tl::OnionOptions opts = options();
    QTransform tr;
    if (!opts.valid || !opts.opacity || !transform(&tr)) {
        const bool was = !m_comp.isNull();
        m_comp = QImage();
        m_compSig.clear();
        return was;
    }
    int act = -1;
    QList<int> before, after;
    neighbours(node, image, opts, &act, &before, &after);
    const QColor cols[2] = {Tl::onionColor("back"), Tl::onionColor("fwd")};
    const QPoint tl = cv->mapTo(parentWidget(), QPoint(0, 0));
    const QSize size = cv->size();
    QStringList parts{nid(node), QString::number(act)};
    for (int t : before) parts << "b" + QString::number(t);
    for (int t : after) parts << "a" + QString::number(t);
    parts << QString::number(opts.opacity) << QString::number(cols[0].rgb()) << QString::number(cols[1].rgb());
    for (qreal v : {tr.m11(), tr.m12(), tr.m21(), tr.m22(), tr.dx(), tr.dy()}) parts << QString::number(v, 'g', 10);
    parts << QString::number(tl.x()) << QString::number(tl.y()) << QString::number(size.width())
          << QString::number(size.height()) << QString::number(gen);
    const QString sig = parts.join(',');
    if (sig == m_compSig) return false;
    m_compSig = sig;
    if (before.isEmpty() && after.isEmpty()) {
        m_comp = QImage();
        return true;
    }
    const qreal dpr = devicePixelRatioF();
    QImage img(int(size.width() * dpr), int(size.height() * dpr), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setTransform(tr);
    const qreal base = opts.opacity / 100.0;
    const QList<int> *groups[2] = {&before, &after};
    for (int gi = 0; gi < 2; ++gi) {
        const QList<int> &group = *groups[gi];
        for (int i = group.size() - 1; i >= 0; --i) {
            const QImage g = ghost(node, image, group[i], cols[gi]);
            if (!g.isNull()) {
                p.setOpacity(qMax(0.1, base * (1.0 - 0.3 * i)));
                p.drawImage(0, 0, g);
            }
        }
    }
    p.end();
    m_comp = img;
    m_compAt = tl;
    // ghosts of drawings that are not neighbours any more are let go (memory: 8 MB each at 1920x1080)
    QSet<QString> keep;
    for (int t : before + after) keep.insert(ghostKey(nid(node), t));
    if (m_ghosts.size() > keep.size() + 6) {
        for (auto it = m_ghosts.begin(); it != m_ghosts.end();) {
            if (keep.contains(it.key())) ++it;
            else it = m_ghosts.erase(it);
        }
    }
    return true;
}

void OnionOverlay::lowerUnderBars()
{
    if (c->top) stackUnder(c->top);
}

void OnionOverlay::paintEvent(QPaintEvent *)
{
    if (!on || playing || m_comp.isNull()) return;
    QPainter p(this);
    p.drawImage(m_compAt, m_comp);
}

}
