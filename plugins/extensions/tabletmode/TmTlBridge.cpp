/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmTlBridge.h"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QApplication>
#include <QDockWidget>
#include <QMainWindow>
#include <QMap>

#include <memory>

#include <KisCanvasAnimationState.h>
#include <animation/KisFrameDisplayProxy.h>
#include <kis_canvas2.h>
#include <kis_command_utils.h>
#include <kis_image.h>
#include <kis_image_animation_interface.h>
#include <kis_image_config.h>
#include <kis_keyframe_channel.h>
#include <kis_layer_properties_icons.h>
#include <kis_node.h>
#include <kis_onion_skin_compositor.h>
#include <kis_processing_applicator.h>
#include <kis_raster_keyframe_channel.h>
#include <kis_time_span.h>
#include <kundo2command.h>

#include "TmKapi.h"

namespace Tm {
namespace Tl {

namespace {
// Krita's own fall-off of the opacity, for 1..10 frames away (0 = the current frame)
const int FALLOFF[] = {70, 68, 64, 58, 51, 42, 34, 26, 19, 14, 9};

KisKeyframeChannel *raster(KisNodeSP node)
{
    if (!node || !node->isAnimated()) return nullptr;
    return node->getKeyframeChannel(KisKeyframeChannel::Raster.id());
}

QList<int> uniqueSorted(QList<int> frames)
{
    std::sort(frames.begin(), frames.end());
    frames.erase(std::unique(frames.begin(), frames.end()), frames.end());
    return frames;
}

QDockWidget *dock(QMainWindow *qwin, const QString &name)
{
    if (!qwin) return nullptr;
    for (QDockWidget *d : qwin->findChildren<QDockWidget *>())
        if (d->objectName() == name) return d;
    return nullptr;
}

struct OnionWidgets {
    QMap<int, QPair<QAbstractButton *, QAbstractSlider *>> offsets;
    QWidget *tint = nullptr;
    QAbstractButton *back = nullptr;
    QAbstractButton *fwd = nullptr;
};

bool isOffsetText(const QString &t)
{
    QString s = t;
    while (s.startsWith('-')) s.remove(0, 1);
    if (s.isEmpty()) return false;
    for (const QChar ch : s)
        if (!ch.isDigit()) return false;
    return true;
}

bool onionWidgets(QMainWindow *qwin, OnionWidgets *out)
{
    QDockWidget *d = dock(qwin, "OnionSkinsDocker");
    if (!d) return false;
    QList<QAbstractButton *> btns;
    for (QAbstractButton *b : d->findChildren<QAbstractButton *>())
        if (isOffsetText(b->text())) btns << b;
    const QList<QAbstractSlider *> sliders = d->findChildren<QAbstractSlider *>();
    // they come in pairs: the button "-10" and its opacity slider in one parent
    for (QAbstractButton *b : btns) {
        QWidget *par = b->parentWidget();
        QList<QAbstractSlider *> s;
        for (QAbstractSlider *x : sliders)
            if (x->parentWidget() == par) s << x;
        int same = 0;
        for (QAbstractButton *x : btns)
            if (x->parentWidget() == par) ++same;
        if (s.size() == 1 && same == 1) out->offsets.insert(b->text().toInt(), qMakePair(b, s.first()));
    }
    if (out->offsets.size() < 3) {               // fallback: pair by order
        out->offsets.clear();
        for (int i = 0; i < btns.size() && i < sliders.size(); ++i)
            out->offsets.insert(btns[i]->text().toInt(), qMakePair(btns[i], sliders[i]));
    }
    for (QWidget *w : d->findChildren<QWidget *>()) {
        const QString n = w->objectName();
        if (n == "doubleTintFactor") out->tint = w;
        else if (n == "btnBackwardColor") out->back = qobject_cast<QAbstractButton *>(w);
        else if (n == "btnForwardColor") out->fwd = qobject_cast<QAbstractButton *>(w);
    }
    return !out->offsets.isEmpty();
}
}

int shownFrame(KisCanvas2 *canvas, KisImageSP image)
{
    if (canvas && canvas->animationState() && canvas->animationState()->displayProxy())
        return canvas->animationState()->displayProxy()->activeFrame();
    return curTime(image);
}

// ---------------------------------------------------------------- onion skin on / off for one layer
int onionState(KisNodeSP node)
{
    if (!node) return -1;
    const QVariant v = KisLayerPropertiesIcons::nodeProperty(node, KisLayerPropertiesIcons::onionSkins, QVariant());
    return v.isValid() ? (v.toBool() ? 1 : 0) : -1;
}

int toggleOnion(KisImageSP image, KisNodeSP node)
{
    const int st = onionState(node);
    if (st < 0 || !image) return -1;
    KisLayerPropertiesIcons::setNodePropertyAutoUndo(node, KisLayerPropertiesIcons::onionSkins, st == 0, image);
    return onionState(node);
}

// ---------------------------------------------------------------- moving and deleting keyframes
bool moveKeys(KisImageSP image, KisNodeSP node, QList<int> frames, int delta)
{
    KisKeyframeChannel *ch = raster(node);
    if (!image || !ch) return false;
    QList<int> have;
    for (int f : uniqueSorted(frames))
        if (ch->keyframeAt(f)) have << f;
    if (have.isEmpty() || !delta) return false;
    if (have.first() + delta < 0) {
        delta = -have.first();
        if (!delta) return false;
    }
    const int last = have.last() + delta;
    if (last > clipEnd(image)) setClipEnd(image, last);        // the animation grows
    // moving right: the last one first, so no key lands on one that has not moved yet
    if (delta > 0) std::reverse(have.begin(), have.end());
    KisNodeSP keep = node;
    KUndo2Command *cmd = new KisCommandUtils::LambdaCommand(
        kundo2_noi18n(have.size() == 1 ? "Move Keyframe" : "Move Keyframes"), [keep, have, delta]() -> KUndo2Command * {
            KisKeyframeChannel *c = keep->getKeyframeChannel(KisKeyframeChannel::Raster.id());
            if (!c) return nullptr;
            std::unique_ptr<KUndo2Command> parent(new KUndo2Command());
            bool done = false;
            for (int f : have) {
                if (!c->keyframeAt(f)) continue;
                KisKeyframeChannel::moveKeyframe(c, f, c, f + delta, parent.get());
                done = true;
            }
            return done ? parent.release() : nullptr;
        });
    KisProcessingApplicator::runSingleCommandStroke(image, cmd, KisStrokeJobData::BARRIER, KisStrokeJobData::EXCLUSIVE);
    image->waitForDone();
    return true;
}

bool removeKeys(KisImageSP image, KisNodeSP node, QList<int> frames)
{
    KisKeyframeChannel *ch = raster(node);
    if (!image || !ch) return false;
    QList<int> have;
    for (int f : uniqueSorted(frames))
        if (ch->keyframeAt(f)) have << f;
    if (have.isEmpty()) return false;
    KisNodeSP keep = node;
    KUndo2Command *cmd = new KisCommandUtils::LambdaCommand(
        kundo2_noi18n(have.size() == 1 ? "Remove Keyframe" : "Remove Keyframes"), [keep, have]() -> KUndo2Command * {
            KisKeyframeChannel *c = keep->getKeyframeChannel(KisKeyframeChannel::Raster.id());
            if (!c) return nullptr;
            std::unique_ptr<KUndo2Command> parent(new KUndo2Command());
            bool done = false;
            for (int f : have) {
                if (!c->keyframeAt(f)) continue;
                c->removeKeyframe(f, parent.get());
                done = true;
            }
            return done ? parent.release() : nullptr;
        });
    KisProcessingApplicator::runSingleCommandStroke(image, cmd, KisStrokeJobData::BARRIER, KisStrokeJobData::EXCLUSIVE);
    image->waitForDone();
    return true;
}

// ---------------------------------------------------------------- onion-skin options
OnionOptions onionOptions(QMainWindow *qwin)
{
    OnionOptions o;
    OnionWidgets w;
    if (onionWidgets(qwin, &w)) {
        const auto &off = w.offsets;
        while (off.contains(-(o.before + 1)) && off.value(-(o.before + 1)).first->isChecked()) ++o.before;
        while (off.contains(o.after + 1) && off.value(o.after + 1).first->isChecked()) ++o.after;
        // the slider of a frame that is switched on (an off frame keeps an old value)
        QAbstractSlider *s1 = nullptr;
        for (int i : {-1, 1})
            if (!s1 && off.contains(i) && off.value(i).first->isChecked()) s1 = off.value(i).second;
        o.opacity = s1 ? qRound(s1->value() * 100.0 / FALLOFF[1]) : 100;
        if (w.tint) {
            bool ok = false;
            const double t = w.tint->property("value").toDouble(&ok);
            if (ok) o.tint = qRound(t);
        }
    } else {
        KisImageConfig cfg(true);
        while (o.before < 10 && cfg.onionSkinState(-(o.before + 1))) ++o.before;
        while (o.after < 10 && cfg.onionSkinState(o.after + 1)) ++o.after;
        int i = cfg.onionSkinState(-1) ? -1 : (cfg.onionSkinState(1) ? 1 : 0);
        o.opacity = i ? qRound(cfg.onionSkinOpacity(i) * 100.0 / 255.0 * 100.0 / FALLOFF[1]) : 100;
        o.tint = qRound(cfg.onionSkinTintFactor() * 100.0 / 255.0);
    }
    o.opacity = qBound(0, o.opacity, 100);
    o.valid = true;
    return o;
}

bool setOnionOptions(QMainWindow *qwin, int before, int after, int opacity, int tint)
{
    OnionWidgets w;
    const bool docker = onionWidgets(qwin, &w);
    const OnionOptions cur = onionOptions(qwin);
    if (before >= 0 || after >= 0) {
        if (before < 0) before = cur.before;
        if (after < 0) after = cur.after;
        if (opacity < 0) opacity = cur.opacity;      // newly switched on frames get the opacity the others have
    }
    if (docker) {
        if (before >= 0) {
            for (auto it = w.offsets.constBegin(); it != w.offsets.constEnd(); ++it) {
                const int i = it.key();
                QAbstractButton *b = it.value().first;
                const bool want = (i < 0 && -i <= before) || (i > 0 && i <= after) || (i == 0 && b->isChecked());
                if (b->isChecked() != want) b->click();
            }
        }
        if (opacity >= 0) {
            // only the frames that are on: moving a slider in Krita's docker switches its frame on
            for (auto it = w.offsets.constBegin(); it != w.offsets.constEnd(); ++it) {
                const int i = it.key();
                if (i && it.value().first->isChecked())
                    it.value().second->setValue(qRound(FALLOFF[qMin(10, std::abs(i))] * opacity / 100.0));
            }
        }
        if (tint >= 0 && w.tint) w.tint->setProperty("value", double(tint));
        return true;
    }
    KisImageConfig cfg(false);
    for (int i = -10; i <= 10; ++i) {
        if (!i) continue;
        const bool on = before >= 0 ? ((i < 0 && -i <= before) || (i > 0 && i <= after)) : cfg.onionSkinState(i);
        if (before >= 0) cfg.setOnionSkinState(i, on);
        if (opacity >= 0 && on) cfg.setOnionSkinOpacity(i, qRound(FALLOFF[qMin(10, std::abs(i))] * opacity / 100.0 * 255.0 / 100.0));
    }
    if (before >= 0) cfg.setNumberOfOnionSkins(qMax(before, after));
    if (tint >= 0) cfg.setOnionSkinTintFactor(qRound(tint * 255.0 / 100.0));
    KisOnionSkinCompositor::instance()->configChanged();
    return true;
}

bool pickOnionColor(QMainWindow *qwin, const QString &which)
{
    OnionWidgets w;
    onionWidgets(qwin, &w);
    QAbstractButton *b = which == "back" ? w.back : w.fwd;
    if (!b) return false;
    b->click();
    return true;
}

QColor onionColor(const QString &which)
{
    KisImageConfig cfg(true);
    return which == "back" ? cfg.onionSkinTintColorBackward() : cfg.onionSkinTintColorForward();
}

}
}
