/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_NODES_H
#define TM_NODES_H

#include <QList>
#include <QPair>
#include <QScopedPointer>
#include <QString>

#include <kis_types.h>

class KisNodeCommandsAdapter;
class KisViewManager;

/// Layer helpers for the Tablet Mode panels. The Python plugin went through libkis Node, whose moves were
/// not undoable and dropped folder contents; here every structural change goes through Krita's own
/// undoable commands, so moves and new folders are on the normal Undo.
namespace Tm {

QString nid(KisNodeSP n);                       ///< uuid as text, stable for one node
KisNodeList kids(KisNodeSP n);                  ///< children, bottom first (like libkis childNodes)
bool hasKids(KisNodeSP n);
bool isGroup(KisNodeSP n);
bool isMask(KisNodeSP n);
bool isInside(KisNodeSP node, KisNodeSP maybeParent);
bool inFolder(KisNodeSP n);                     ///< it has a parent that is not the root

bool inheritAlpha(KisNodeSP n);
bool alphaLocked(KisNodeSP n);
bool hasPassThrough(KisNodeSP n);
bool passThrough(KisNodeSP n);
QString blendMode(KisNodeSP n);                 ///< composite op id ("normal", "multiply", ...)
int colorLabel(KisNodeSP n);

// property changes: undoable like Krita's Layers docker (a no-op when the node has no such property)
void setVisible(KisImageSP image, KisNodeSP n, bool on);
void setLocked(KisImageSP image, KisNodeSP n, bool on);
void setAlphaLocked(KisImageSP image, KisNodeSP n, bool on);
void setInheritAlpha(KisImageSP image, KisNodeSP n, bool on);
void setPassThrough(KisImageSP image, KisNodeSP n, bool on);
void setBlendMode(KisImageSP image, KisNodeSP n, const QString &mode);
void setColorLabel(KisNodeSP n, int index);
/// While a slider moves: set at once and redraw (like libkis setOpacity: not undoable).
void setOpacityLive(KisNodeSP n, int value);
/// Solo and other bulk view changes: direct, not undoable (like the Python version).
void setVisibleDirect(KisNodeSP n, bool on);
void refreshImage(KisImageSP image);

/// One undo step of layer moves / new folders / deletes ("Move layer" in Edit > Undo).
class NodeOps
{
public:
    NodeOps(KisViewManager *vm, const QString &undoText);
    ~NodeOps();
    bool ok() const { return m_ok; }
    /// Put node in parent, directly above 'above' (null = the bottom).
    void place(KisNodeSP node, KisNodeSP parent, KisNodeSP above);
    void top(KisNodeSP node, KisNodeSP parent);
    void bottom(KisNodeSP node, KisNodeSP parent);
    /// Directly under ref (in ref's parent).
    void under(KisNodeSP node, KisNodeSP ref);
    /// A new folder where anchor is (just above it); nodes (top-down) go into it in the same order.
    KisNodeSP makeFolder(const QList<KisNodeSP> &nodes, KisNodeSP anchor, const QString &name = QStringLiteral("Folder"));
    /// A new node in parent, directly above 'above' (null = on top).
    void add(KisNodeSP node, KisNodeSP parent, KisNodeSP above);
    void remove(KisNodeSP node);
    void rename(KisNodeSP node, const QString &name);
private:
    void begin();
    KisImageSP m_image;
    QString m_text;
    bool m_begun = false;
    QScopedPointer<KisNodeCommandsAdapter> m_adapter;
    bool m_ok = false;
};

}

#endif
