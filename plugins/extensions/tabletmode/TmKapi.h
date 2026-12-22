/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_KAPI_H
#define TM_KAPI_H

#include <QColor>
#include <QHash>
#include <QImage>
#include <QRect>
#include <QIcon>
#include <QList>
#include <QPair>
#include <QPoint>
#include <QString>
#include <QStringList>

#include <kis_types.h>
#include <kis_paintop_preset.h>

class QAction;
class QMainWindow;
class QMenu;
class QWidget;
class KisDocument;
class KisView;
class KisViewManager;

/// Small helpers around Krita used by every Tablet Mode widget (port of kapi.py). The Python plugin went
/// through libkis (View, Document, Node); here Krita's own classes are used directly.
namespace Tm {

// ---------------------------------------------------------------- actions and tools
QAction *action(const QString &name);       ///< a Krita action of the current window, by its id
bool act(const QString &name);              ///< trigger it; true when it exists
bool has(const QString &name);
bool checked(const QString &name);
QString currentTool();                      ///< id of the active tool ("KritaShape/KisToolBrush", ...)
QMenu *menubarMenu(QMainWindow *w, const QString &key);
QList<QWidget *> canvasWidgets(QWidget *root);
bool sendKey(QMainWindow *w, int key, bool press = true, bool release = true,
             Qt::KeyboardModifiers mods = Qt::NoModifier);
QIcon actionIcon(const QString &name, const QString &fallback = QString());
QIcon kritaIcon(const QString &name);

// ---------------------------------------------------------------- colours
QColor fgColor(KisViewManager *vm);
void setFg(KisViewManager *vm, const QColor &c);
/// Colour of the merged image under a canvas-widget point (invalid QColor when outside).
QColor sampleProjection(KisView *view, const QPointF &widgetPos);

// ---------------------------------------------------------------- brush presets and tags
QList<QPair<QString, QStringList>> presetTags();     ///< (tag name, preset names) from Krita's database
QHash<QString, QString> presetMd5s();                 ///< preset name -> checksum of its newest version
QStringList presetNames();                            ///< every brush preset, sorted
KisPaintOpPresetSP preset(const QString &name);
QString presetEngine(const QString &name);            ///< paint engine id ("colorsmudge", "mypaintbrush"...)
bool brushHas(const QString &name, const QString &what);
QStringList presetNamesForTag(const QString &tag);
void activatePreset(KisViewManager *vm, KisPaintOpPresetSP preset);
QStringList paletteNames();
QList<QColor> paletteColors(const QString &name, int max = 200);

// ---------------------------------------------------------------- nodes
QString nodeType(KisNodeSP node);                     ///< "paintlayer", "grouplayer", ... like libkis
/// Top-down list of (node, depth) like the Layers docker shows them.
QList<QPair<KisNodeSP, int>> walkNodes(KisNodeSP node, int depth = 0);
QList<KisNodeSP> animatedNodes(KisImageSP image);
bool nodeAnimated(KisNodeSP node);
/// Image pixel under a canvas-widget point; false when outside the image.
bool imagePoint(KisView *view, const QPointF &widgetPos, QPoint *out);
QPointF widgetToImage(KisView *view, const QPointF &widgetPos);
QPointF imageToWidget(KisView *view, const QPointF &imagePos);
/// Why Krita would not change this layer ("" = it would): it or a folder around it is locked or hidden.
QString blockedReason(KisNodeSP node);
bool opaqueAt(KisNodeSP node, int x, int y);
QString docKey(KisDocument *doc);

// ---------------------------------------------------------------- animation (like libkis Document / Node)
int curTime(KisImageSP image);                        ///< Document.currentTime()
void setCurTime(KisImageSP image, int frame);         ///< Document.setCurrentTime() (a time switch with undo)
int clipStart(KisImageSP image);
int clipEnd(KisImageSP image);
void setClipEnd(KisImageSP image, int frame);
int fps(KisImageSP image);
void setFps(KisImageSP image, int value);
bool hasKey(KisNodeSP node, int frame);               ///< a raster keyframe at this frame
QList<int> keyTimes(KisNodeSP node);                  ///< every raster keyframe, sorted
/// A copy of the layer's drawing at a keyframe (an empty image when there is none).
QImage frameImage(KisNodeSP node, int frame, const QRect &rect);                     ///< stays the same for one open picture
QString docName(KisDocument *doc);                    ///< the title, like libkis Document.name()

}

#endif
