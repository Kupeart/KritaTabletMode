/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmKapi.h"

#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QMainWindow>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMenuBar>
#include <QSqlQuery>

#include <KisDocument.h>
#include <KisMainWindow.h>
#include <KisPart.h>
#include <KisResourceModel.h>
#include <KisResourceTypes.h>
#include <KisView.h>
#include <KisViewManager.h>
#include <KoCanvasResourceProvider.h>
#include <KoColor.h>
#include <KoColorModelStandardIds.h>
#include <KoColorSet.h>
#include <KoColorSpaceRegistry.h>
#include <KoToolManager.h>
#include <kactioncollection.h>
#include <kis_adjustment_layer.h>
#include <kis_canvas2.h>
#include <kis_canvas_resource_provider.h>
#include <kis_clone_layer.h>
#include <lazybrush/kis_colorize_mask.h>
#include <kis_coordinates_converter.h>
#include <kis_file_layer.h>
#include <kis_filter_mask.h>
#include <kis_generator_layer.h>
#include <kis_group_layer.h>
#include <kis_icon_utils.h>
#include <kis_image.h>
#include <kis_image_animation_interface.h>
#include <kis_raster_keyframe_channel.h>
#include <kis_time_span.h>
#include <kis_keyframe_channel.h>
#include <kis_node.h>
#include <kis_paint_device.h>
#include <kis_paint_layer.h>
#include <kis_paintop_box.h>
#include <kis_selection_mask.h>
#include <kis_shape_layer.h>
#include <kis_transform_mask.h>
#include <kis_transparency_mask.h>
#include <KisReferenceImagesLayer.h>
#include <KoDocumentInfo.h>
#include <KisSwatch.h>

namespace Tm {

// ---------------------------------------------------------------- actions and tools

QAction *action(const QString &name)
{
    KisMainWindow *w = KisPart::instance()->currentMainwindow();
    if (!w) return nullptr;
    return w->actionCollection()->action(name);
}

bool act(const QString &name)
{
    QAction *a = action(name);
    if (!a) return false;
    a->trigger();
    return true;
}

bool has(const QString &name)
{
    return action(name) != nullptr;
}

bool checked(const QString &name)
{
    QAction *a = action(name);
    return a && a->isCheckable() && a->isChecked();
}

QString currentTool()
{
    return KoToolManager::instance()->activeToolId();
}

QMenu *menubarMenu(QMainWindow *w, const QString &key)
{
    if (!w || !w->menuBar()) return nullptr;
    const QString k = key.toLower();
    for (QAction *a : w->menuBar()->actions()) {
        QMenu *m = a->menu();
        if (!m) continue;
        if (m->objectName().toLower() == k || a->text().remove('&').toLower() == k) return m;
    }
    return nullptr;
}

static bool isCanvas(QObject *o)
{
    const char *cls = o->metaObject()->className();
    return qstrcmp(cls, "KisOpenGLCanvas2") == 0 || qstrcmp(cls, "KisQPainterCanvas") == 0;
}

QList<QWidget *> canvasWidgets(QWidget *root)
{
    // only the views' own sub-windows are searched: looking through every object of the window is slow
    QList<QWidget *> out;
    if (!root) return out;
    QList<QMdiArea *> areas;
    if (QMainWindow *mw = qobject_cast<QMainWindow *>(root)) {
        if (QWidget *central = mw->centralWidget()) {
            for (QObject *c : central->children()) {
                if (QMdiArea *a = qobject_cast<QMdiArea *>(c)) areas << a;
            }
        }
    }
    if (areas.isEmpty()) areas = root->findChildren<QMdiArea *>();
    if (areas.isEmpty()) {
        for (QWidget *w : root->findChildren<QWidget *>()) {
            if (isCanvas(w)) out << w;
        }
        return out;
    }
    for (QMdiArea *area : areas) {
        for (QMdiSubWindow *sub : area->subWindowList()) {
            for (QWidget *w : sub->findChildren<QWidget *>()) {
                if (isCanvas(w)) out << w;
            }
        }
    }
    return out;
}

bool sendKey(QMainWindow *w, int key, bool press, bool release, Qt::KeyboardModifiers mods)
{
    for (QWidget *c : canvasWidgets(w)) {
        if (!c->isVisible()) continue;
        c->setFocus();
        if (press) {
            QKeyEvent e(QEvent::KeyPress, key, mods);
            QApplication::sendEvent(c, &e);
        }
        if (release) {
            QKeyEvent e(QEvent::KeyRelease, key, mods);
            QApplication::sendEvent(c, &e);
        }
        return true;
    }
    return false;
}

QIcon actionIcon(const QString &name, const QString &fallback)
{
    QAction *a = action(name);
    if (a && !a->icon().isNull()) return a->icon();
    if (!fallback.isEmpty()) return KisIconUtils::loadIcon(fallback);
    return QIcon();
}

QIcon kritaIcon(const QString &name)
{
    return KisIconUtils::loadIcon(name);
}

// ---------------------------------------------------------------- colours

QColor fgColor(KisViewManager *vm)
{
    if (!vm || !vm->canvasResourceProvider()) return QColor(0, 0, 0);
    QColor c = vm->canvasResourceProvider()->fgColor().toQColor();
    c.setAlpha(255);
    return c;
}

void setFg(KisViewManager *vm, const QColor &c)
{
    if (!vm || !vm->canvasResourceProvider() || !c.isValid()) return;
    const KoColorSpace *cs = KoColorSpaceRegistry::instance()->rgb8();
    KisImageWSP image = vm->image();
    if (image && image->colorSpace()->colorModelId() == RGBAColorModelID) cs = image->colorSpace();
    QColor opaque(c);
    opaque.setAlpha(255);
    vm->canvasResourceProvider()->setFGColor(KoColor(opaque, cs));
}

QColor sampleProjection(KisView *view, const QPointF &widgetPos)
{
    QPoint p;
    if (!imagePoint(view, widgetPos, &p)) return QColor();
    KisImageSP image = view->image();
    KoColor kc;
    image->projection()->pixel(p.x(), p.y(), &kc);
    QColor c = kc.toQColor();
    c.setAlpha(255);
    return c;
}

// ---------------------------------------------------------------- brush presets and tags

QList<QPair<QString, QStringList>> presetTags()
{
    QList<QPair<QString, QStringList>> out;
    QHash<QString, int> index;
    QSqlQuery q;
    if (!q.exec("select t.name, r.name from tags t "
                "join resource_types ty on t.resource_type_id = ty.id "
                "join resource_tags rt on rt.tag_id = t.id and rt.active = 1 "
                "join resources r on r.id = rt.resource_id and r.status = 1 "
                "where ty.name = 'paintoppresets' and t.active = 1 order by t.id, r.name")) {
        return out;
    }
    while (q.next()) {
        const QString tag = q.value(0).toString();
        if (!index.contains(tag)) {
            index[tag] = out.size();
            out.append(qMakePair(tag, QStringList()));
        }
        out[index[tag]].second << q.value(1).toString();
    }
    return out;
}

QHash<QString, QString> presetMd5s()
{
    QHash<QString, QString> out;
    QSqlQuery q;
    if (!q.exec("select r.name, v.md5sum from versioned_resources v join resources r on r.id = v.resource_id "
                "join resource_types ty on r.resource_type_id = ty.id "
                "where ty.name = 'paintoppresets' order by v.version")) {
        return out;
    }
    while (q.next()) out[q.value(0).toString()] = q.value(1).toString();
    return out;
}

QStringList presetNames()
{
    QStringList out;
    QSqlQuery q;
    if (q.exec("select r.name from resources r join resource_types ty on r.resource_type_id = ty.id "
               "where ty.name = 'paintoppresets' and r.status = 1")) {
        while (q.next()) out << q.value(0).toString();
    }
    out.removeDuplicates();
    std::sort(out.begin(), out.end());
    return out;
}

KisPaintOpPresetSP preset(const QString &name)
{
    if (name.isEmpty()) return KisPaintOpPresetSP();
    KisResourceModel model(ResourceType::PaintOpPresets);
    const QVector<KoResourceSP> found = model.resourcesForName(name);
    for (const KoResourceSP &r : found) {
        KisPaintOpPresetSP p = r.dynamicCast<KisPaintOpPreset>();
        if (p && p->valid()) return p;
    }
    return KisPaintOpPresetSP();
}

QString presetEngine(const QString &name)
{
    static QHash<QString, QString> engines;
    if (engines.contains(name)) return engines[name];
    QString eng;
    if (KisPaintOpPresetSP p = preset(name)) eng = p->paintOp().id();
    engines[name] = eng;
    return eng;
}

bool brushHas(const QString &name, const QString &what)
{
    // measured: MyPaint brushes ignore opacity and flow, colour-smudge brushes ignore flow
    const QString engine = name.isEmpty() ? QString() : presetEngine(name);
    if (engine == "mypaintbrush") return false;
    return !(what == "flow" && engine == "colorsmudge");
}

QStringList presetNamesForTag(const QString &tag)
{
    if (!tag.isEmpty()) {
        for (const auto &t : presetTags()) {
            if (t.first == tag) return t.second;
        }
    }
    return presetNames();
}

void activatePreset(KisViewManager *vm, KisPaintOpPresetSP p)
{
    if (!vm || !p || !vm->paintOpBox()) return;
    vm->paintOpBox()->resourceSelected(p);
}

QStringList paletteNames()
{
    QStringList out;
    KisResourceModel model(ResourceType::Palettes);
    for (int i = 0; i < model.rowCount(); ++i) {
        KoResourceSP r = model.resourceForIndex(model.index(i, 0));
        if (r) out << r->name();
    }
    out.removeDuplicates();
    std::sort(out.begin(), out.end());
    return out;
}

QList<QColor> paletteColors(const QString &name, int max)
{
    QList<QColor> out;
    KisResourceModel model(ResourceType::Palettes);
    const QVector<KoResourceSP> found = model.resourcesForName(name);
    if (found.isEmpty()) return out;
    KoColorSetSP set = found.first().dynamicCast<KoColorSet>();
    if (!set) return out;
    const int cols = set->columnCount();
    const int rows = set->rowCount();
    for (int r = 0; r < rows && out.size() < max; ++r) {
        for (int c = 0; c < cols && out.size() < max; ++c) {
            const KisSwatch sw = set->getColorGlobal(c, r);
            if (sw.isValid()) out << sw.color().toQColor();
        }
    }
    return out;
}

// ---------------------------------------------------------------- nodes

QString nodeType(KisNodeSP node)
{
    const KisNode *n = node.data();
    if (!n) return QString();
    if (qobject_cast<const KisPaintLayer *>(n)) return "paintlayer";
    if (qobject_cast<const KisGroupLayer *>(n)) return "grouplayer";
    if (qobject_cast<const KisFileLayer *>(n)) return "filelayer";
    if (qobject_cast<const KisAdjustmentLayer *>(n)) return "filterlayer";
    if (qobject_cast<const KisGeneratorLayer *>(n)) return "filllayer";
    if (qobject_cast<const KisCloneLayer *>(n)) return "clonelayer";
    if (qobject_cast<const KisReferenceImagesLayer *>(n)) return "referenceimageslayer";
    if (qobject_cast<const KisShapeLayer *>(n)) return "vectorlayer";
    if (qobject_cast<const KisTransparencyMask *>(n)) return "transparencymask";
    if (qobject_cast<const KisFilterMask *>(n)) return "filtermask";
    if (qobject_cast<const KisTransformMask *>(n)) return "transformmask";
    if (qobject_cast<const KisSelectionMask *>(n)) return "selectionmask";
    if (qobject_cast<const KisColorizeMask *>(n)) return "colorizemask";
    return QString();
}

QList<QPair<KisNodeSP, int>> walkNodes(KisNodeSP node, int depth)
{
    QList<QPair<KisNodeSP, int>> out;
    if (!node) return out;
    for (KisNodeSP child = node->lastChild(); child; child = child->prevSibling()) {
        out.append(qMakePair(child, depth));
        if (nodeType(child) == "grouplayer") out += walkNodes(child, depth + 1);
    }
    return out;
}

bool nodeAnimated(KisNodeSP node)
{
    return node && node->isAnimated();
}

QList<KisNodeSP> animatedNodes(KisImageSP image)
{
    QList<KisNodeSP> out;
    if (!image) return out;
    for (const auto &p : walkNodes(image->root())) {
        if (nodeAnimated(p.first)) out << p.first;
    }
    return out;
}

QPointF widgetToImage(KisView *view, const QPointF &widgetPos)
{
    if (!view || !view->canvasBase()) return QPointF();
    return view->canvasBase()->coordinatesConverter()->widgetToImage(widgetPos);
}

QPointF imageToWidget(KisView *view, const QPointF &imagePos)
{
    if (!view || !view->canvasBase()) return QPointF();
    return view->canvasBase()->coordinatesConverter()->imageToWidget(imagePos);
}

bool imagePoint(KisView *view, const QPointF &widgetPos, QPoint *out)
{
    if (!view || !view->image() || !view->canvasBase()) return false;
    const QPointF p = widgetToImage(view, widgetPos);
    const int x = int(p.x());
    const int y = int(p.y());
    KisImageSP image = view->image();
    if (p.x() < 0 || p.y() < 0 || x >= image->width() || y >= image->height()) return false;
    *out = QPoint(x, y);
    return true;
}

QString blockedReason(KisNodeSP node)
{
    KisNodeSP n = node;
    bool inside = false;
    while (n && n->parent()) {        // the image's own root does not count
        const QString what = inside ? QString("folder '%1'").arg(n->name()) : QString("layer");
        if (n->userLocked()) return QString("The %1 is locked").arg(what);
        if (!n->visible()) return QString("The %1 is hidden: it needs to be visible first").arg(what);
        n = n->parent();
        inside = true;
    }
    return QString();
}

bool opaqueAt(KisNodeSP node, int x, int y)
{
    const QString t = nodeType(node);
    if (t != "paintlayer" && t != "vectorlayer" && t != "clonelayer" && t != "filelayer") return false;
    KisPaintDeviceSP dev = node->projection();
    if (!dev) return false;
    KoColor c;
    dev->pixel(x, y, &c);
    return c.opacityU8() > 0;
}

QString docKey(KisDocument *doc)
{
    if (!doc || !doc->image() || !doc->image()->root()) return QString();
    return doc->image()->root()->uuid().toString();
}

QString docName(KisDocument *doc)
{
    if (!doc || !doc->documentInfo()) return QString();
    return doc->documentInfo()->aboutInfo("title");
}


// ---------------------------------------------------------------- animation
int curTime(KisImageSP image)
{
    return image ? image->animationInterface()->currentTime() : 0;
}

void setCurTime(KisImageSP image, int frame)
{
    if (image && image->animationInterface()->currentTime() != frame)
        image->animationInterface()->requestTimeSwitchWithUndo(frame);
}

int clipStart(KisImageSP image)
{
    return image ? image->animationInterface()->documentPlaybackRange().start() : 0;
}

int clipEnd(KisImageSP image)
{
    return image ? image->animationInterface()->documentPlaybackRange().end() : 0;
}

void setClipEnd(KisImageSP image, int frame)
{
    if (image) image->animationInterface()->setDocumentRangeEndFrame(frame);
}

int fps(KisImageSP image)
{
    return image ? image->animationInterface()->framerate() : 24;
}

void setFps(KisImageSP image, int value)
{
    if (image) image->animationInterface()->setFramerate(value);
}

static KisRasterKeyframeChannel *rasterChannel(KisNodeSP node)
{
    if (!node || !node->isAnimated()) return nullptr;
    return dynamic_cast<KisRasterKeyframeChannel *>(node->getKeyframeChannel(KisKeyframeChannel::Raster.id()));
}

bool hasKey(KisNodeSP node, int frame)
{
    KisRasterKeyframeChannel *ch = rasterChannel(node);
    return ch && ch->keyframeAt(frame);
}

QList<int> keyTimes(KisNodeSP node)
{
    KisRasterKeyframeChannel *ch = rasterChannel(node);
    if (!ch) return QList<int>();
    QList<int> out = ch->allKeyframeTimes().values();
    std::sort(out.begin(), out.end());
    return out;
}

QImage frameImage(KisNodeSP node, int frame, const QRect &rect)
{
    KisRasterKeyframeChannel *ch = rasterChannel(node);
    if (!ch || !node->paintDevice()) return QImage();
    KisRasterKeyframeSP key = ch->keyframeAt<KisRasterKeyframe>(frame);
    if (!key) return QImage();
    KisPaintDeviceSP dev = new KisPaintDevice(*node->paintDevice(), KritaUtils::DeviceCopyMode::CopySnapshot);
    key->writeFrameToDevice(dev);
    return dev->convertToQImage(nullptr, rect.x(), rect.y(), rect.width(), rect.height());
}

}
