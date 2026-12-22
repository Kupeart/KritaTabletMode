/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmPreviews.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTextStream>

#include <cmath>

#include <KoCanvasResourceProvider.h>
#include <KoCanvasResourcesIds.h>
#include <KoColor.h>
#include <KoColorSpaceRegistry.h>
#include <KoCompositeOpRegistry.h>
#include <kis_canvas_resource_provider.h>
#include <kis_image.h>
#include <kis_group_layer.h>
#include <kis_paint_device.h>
#include <kis_paint_information.h>
#include <kis_paint_layer.h>
#include <kis_paintop_settings.h>
#include <kis_resources_snapshot.h>
#include <KisViewManager.h>
#include <strokes/freehand_stroke.h>
#include <strokes/KisFreehandStrokeInfo.h>
#include "KisAsynchronousStrokeUpdateHelper.h"

#include "TmController.h"
#include "TmKapi.h"
#include "TmTheme.h"

namespace Tm {

PreviewMaker::PreviewMaker(Controller *ctrl, QObject *parent)
    : QObject(parent)
    , c(ctrl)
{
    m_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/tablet_mode_previews";
    QDir().mkpath(m_dir);
    m_timer.setInterval(40);
    connect(&m_timer, &QTimer::timeout, this, &PreviewMaker::step);
    readBad();
}

PreviewMaker::~PreviewMaker()
{
    m_timer.stop();
    if (m_image) m_image->waitForDone();
}

// a brush whose engine took Krita down is remembered and never painted again
void PreviewMaker::readBad()
{
    QFile bad(m_dir + "/skip.txt");
    if (bad.open(QIODevice::ReadOnly | QIODevice::Text)) {
        for (const QString &l : QString::fromUtf8(bad.readAll()).split('\n'))
            if (!l.isEmpty()) m_bad.insert(l);
        bad.close();
    }
    QFile marker(m_dir + "/painting.txt");
    if (marker.open(QIODevice::ReadOnly)) {
        m_bad.insert(QString::fromUtf8(marker.readAll()));
        marker.close();
        marker.remove();
        QStringList all = m_bad.values();
        all.sort();
        if (bad.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            bad.write(all.join('\n').toUtf8());
            bad.close();
        }
    }
}

QString PreviewMaker::path(const QString &name)
{
    if (!m_md5Read) {
        m_md5 = presetMd5s();
        m_md5Read = true;
    }
    const QString key = QString("%1|%2|%3|%4").arg(VERSION).arg(name, m_md5.value(name), theme().text.name());
    return m_dir + "/" + QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Md5).toHex() + ".png";
}

QPixmap PreviewMaker::get(const QString &name)
{
    auto it = m_pix.constFind(name);
    if (it != m_pix.constEnd()) return it.value();
    const QString p = path(name);
    if (QFile::exists(p)) {
        QPixmap pm(p);
        m_pix.insert(name, pm);
        return pm;
    }
    if (!m_bad.contains(name)) {
        m_queue.removeAll(name);
        m_queue.append(name);                 // newest request first: the rows on screen
        while (m_queue.size() > 24) m_queue.removeFirst();
        if (!m_timer.isActive()) m_timer.start();
    }
    return QPixmap();
}

bool PreviewMaker::failed(const QString &name) const
{
    if (m_bad.contains(name)) return true;
    auto it = m_pix.constFind(name);
    return it != m_pix.constEnd() && it.value().isNull();
}

void PreviewMaker::forget()
{
    QDir d(m_dir);
    for (const QString &f : d.entryList(QDir::Files))
        if (f.endsWith(".png") || f == "skip.txt") d.remove(f);
    m_pix.clear();
    m_queue.clear();
    m_bad.clear();
    m_md5Read = false;
}

void PreviewMaker::stale()
{
    m_md5Read = false;
    m_pix.clear();
}

void PreviewMaker::stop()
{
    m_timer.stop();
    m_queue.clear();
}

void PreviewMaker::step()
{
    if (painting) return;
    if (m_queue.isEmpty()) {
        stop();
        return;
    }
    // the stroke runs while the UI waits: never while a pen or finger is down
    if (QApplication::mouseButtons() != Qt::NoButton || busy() || (c && c->isDrawing())) return;
    const QString name = m_queue.takeLast();
    KisPaintOpPresetSP res = preset(name);
    QImage img;
    if (res) {
        QFile marker(m_dir + "/painting.txt");
        if (marker.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            marker.write(name.toUtf8());
            marker.close();
        }
        img = render(res);
        marker.remove();
    }
    if (!img.isNull()) {
        const bool saved = img.save(path(name), "PNG");
        qWarning("tablet_mode preview '%s': painted%s", qPrintable(name), saved ? "" : " (not saved)");
        m_pix.insert(name, QPixmap::fromImage(img));
    } else {
        qWarning("tablet_mode preview '%s': empty (%s)", qPrintable(name), qPrintable(m_why));
        m_pix.insert(name, QPixmap());
    }
    Q_EMIT ready(name);
}

QImage PreviewMaker::render(KisPaintOpPresetSP preset)
{
    if (!preset || !preset->settings()) return QImage();
    painting = true;
    QImage img = stroke(preset, false);
    if (img.isNull()) img = stroke(preset, true);     // erasers, smudge and blur need something underneath
    painting = false;
    return img;
}

QImage PreviewMaker::stroke(KisPaintOpPresetSP original, bool withBase)
{
    const KoColorSpace *cs = KoColorSpaceRegistry::instance()->rgb8();
    if (!m_image) {
        m_image = new KisImage(nullptr, W, H, cs, "tablet mode preview");
        m_layer = new KisPaintLayer(m_image, "stroke", OPACITY_OPAQUE_U8, cs);
        m_image->addNode(m_layer, m_image->rootLayer());
    }
    if (!m_res) {
        // a resource manager of our own: the user's eraser mode, mirrors and alpha lock stay out of it
        m_res = new KoCanvasResourceProvider(this);
        m_res->setResource(KoCanvasResource::MirrorHorizontal, false);
        m_res->setResource(KoCanvasResource::MirrorVertical, false);
        m_res->setResource(KoCanvasResource::EraserMode, false);
        m_res->setResource(KoCanvasResource::GlobalAlphaLock, false);
        m_res->setResource(KoCanvasResource::HdrExposure, 0.0);
        m_res->setResource(KoCanvasResource::EffectiveZoom, 1.0);
        m_res->setResource(KoCanvasResource::EffectiveLodAvailability, false);
    }
    // the user's pattern and gradient: some brushes take their texture or colours from them
    if (c && c->rp()) {
        KoCanvasResourceProvider *user = c->rp()->resourceManager();
        if (user) {
            for (int key : {int(KoCanvasResource::CurrentPattern), int(KoCanvasResource::CurrentGradient),
                            int(KoCanvasResource::BackgroundColor)}) {
                const QVariant v = user->resource(key);
                if (v.isValid()) m_res->setResource(key, v);
            }
        }
    }
    KisPaintOpPresetSP p = original->clone().dynamicCast<KisPaintOpPreset>();
    if (!p) return QImage();
    KisPaintOpSettingsSP settings = p->settings();
    settings->setPaintOpSize(qMin(settings->paintOpSize(), H * 0.42));
    QString op = settings->paintOpCompositeOp();
    if (op.isEmpty()) op = COMPOSITE_OVER;
    m_res->setResource(KoCanvasResource::CurrentEffectiveCompositeOp, op);
    m_res->setResource(KoCanvasResource::Opacity, settings->paintOpOpacity());
    const KoColor ink(theme().text, cs);
    m_res->setResource(KoCanvasResource::ForegroundColor, QVariant::fromValue(ink));

    KisPaintDeviceSP dev = m_layer->paintDevice();
    dev->clear();
    QByteArray before;
    if (withBase) {
        QImage base(W, H, QImage::Format_ARGB32);
        base.fill(Qt::transparent);
        const QRgb col = theme().text.rgba();
        // erasers cut through a solid block; smudge and blur need edges, so they get bars
        const int step = p->name().toLower().contains("eraser") ? 24 : 48;
        for (int x0 = 0; x0 < W; x0 += step)
            for (int x = x0; x < qMin(x0 + 24, W); ++x)
                for (int y = H / 4; y < H * 3 / 4; ++y) base.setPixel(x, y, col);
        dev->convertFromQImage(base, nullptr, 0, 0);
        before = QByteArray(reinterpret_cast<const char *>(base.constBits()), base.sizeInBytes());
    }
    m_layer->setDirty();
    m_image->waitForDone();

    KisResourcesSnapshotSP resources = new KisResourcesSnapshot(m_image, m_layer, m_res, nullptr, {}, p);
    resources->setOpacity(settings->paintOpOpacity());
    resources->setMirroring(false, false);
    resources->setFGColorOverride(ink);
    KisStrokeStrategy *strategy =
        new FreehandStrokeStrategy(resources, new KisFreehandStrokeInfo(), kundo2_noi18n("tablet_mode_preview"));
    KisStrokeId id = m_image->startStroke(strategy);

    // an S curve with a light-heavy-light pressure, like a real stroke
    QList<KisPaintInformation> points;
    for (int i = 0; i <= 20; ++i) {
        const qreal u = i / 20.0;
        const QPointF pos(W * 0.05 + u * W * 0.9, H / 2.0 - std::sin(u * 2 * M_PI) * H * 0.22);
        KisPaintInformation pi(pos, qMax(0.05, std::pow(std::sin(u * M_PI), 0.7)));
        pi.setCurrentTime(i * 16);
        points << pi;
    }
    for (int i = 0; i + 1 < points.size(); ++i)
        m_image->addJob(id, new FreehandStrokeStrategy::Data(0, points[i], points[i + 1]));
    m_image->addJob(id, new KisAsynchronousStrokeUpdateHelper::UpdateData(true));
    m_image->endStroke(id);
    m_image->waitForDone();

    QImage out = dev->convertToQImage(nullptr, 0, 0, W, H).convertToFormat(QImage::Format_ARGB32);
    m_why = QString("%1 base=%2 extent=%3,%4 %5x%6 size=%7 op=%8")
                .arg(p->paintOp().id()).arg(withBase)
                .arg(dev->exactBounds().x()).arg(dev->exactBounds().y())
                .arg(dev->exactBounds().width()).arg(dev->exactBounds().height())
                .arg(settings->paintOpSize()).arg(op);
    dev->clear();
    if (out.isNull()) return QImage();
    const QByteArray data(reinterpret_cast<const char *>(out.constBits()), out.sizeInBytes());
    if (withBase && data == before) return QImage();
    bool any = false;
    for (int y = 0; y < H && !any; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(out.constScanLine(y));
        for (int x = 0; x < W; ++x)
            if (qAlpha(line[x])) {
                any = true;
                break;
            }
    }
    return any ? out : QImage();
}

}
