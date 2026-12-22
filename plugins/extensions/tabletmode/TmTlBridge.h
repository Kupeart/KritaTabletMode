/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_TLBRIDGE_H
#define TM_TLBRIDGE_H

#include <QColor>
#include <QList>

#include <kis_types.h>

class QMainWindow;
class KisCanvas2;

/// Things the timeline needs from Krita (port of tlbridge.py). The Python plugin went through Krita's
/// hidden Timeline and Onion Skins dockers because libkis could not do them; here Krita's own classes are
/// used: keyframe moves and deletes are one undoable command, the per-layer onion switch is the layer
/// property. The onion-skin options still go through the Onion Skins docker when it exists (so the docker
/// keeps showing the same values), else straight into Krita's settings.
namespace Tm {
namespace Tl {

/// The frame on screen (during playback Krita shows frames from its cache while the image time stays).
int shownFrame(KisCanvas2 *canvas, KisImageSP image);

/// 1 / 0 for the layer's onion-skin switch, -1 when the layer has none.
int onionState(KisNodeSP node);
/// Flip it (undoable, like Krita's lightbulb). The new state, or -1.
int toggleOnion(KisImageSP image, KisNodeSP node);

/// Move the keyframes at frames by delta (one undo step). True when done.
bool moveKeys(KisImageSP image, KisNodeSP node, QList<int> frames, int delta);
/// Delete several keyframes as ONE undo step.
bool removeKeys(KisImageSP image, KisNodeSP node, QList<int> frames);

struct OnionOptions {
    bool valid = false;
    int before = 0, after = 0;
    int opacity = 100;          ///< 0-100, 100 = Krita's own fall-off
    int tint = 75;              ///< 0-100
};
OnionOptions onionOptions(QMainWindow *qwin);
/// -1 = leave as it is.
bool setOnionOptions(QMainWindow *qwin, int before = -1, int after = -1, int opacity = -1, int tint = -1);
/// Open Krita's colour dialog of the past ("back") or future ("fwd") tint.
bool pickOnionColor(QMainWindow *qwin, const QString &which);
QColor onionColor(const QString &which);

}
}

#endif
