/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmNodes.h"
#include "TmKapi.h"

#include <QUuid>

#include <KisViewManager.h>
#include <kis_group_layer.h>
#include <kis_image.h>
#include <kis_layer.h>
#include <kis_layer_properties_icons.h>
#include <kis_node.h>
#include <kis_node_commands_adapter.h>
#include <kis_paint_layer.h>
#include <kis_processing_applicator.h>
#include <commands/kis_node_compositeop_command.h>
#include <kundo2magicstring.h>

namespace Tm {

QString nid(KisNodeSP n)
{
    return n ? n->uuid().toString() : QString();
}

KisNodeList kids(KisNodeSP n)
{
    KisNodeList out;
    if (!n) return out;
    for (KisNodeSP k = n->firstChild(); k; k = k->nextSibling()) {
        out.append(k);
    }
    return out;
}

bool hasKids(KisNodeSP n)
{
    return n && n->childCount() > 0;
}

bool isGroup(KisNodeSP n)
{
    return n && n->inherits("KisGroupLayer");
}

bool isMask(KisNodeSP n)
{
    return n && nodeType(n).endsWith(QLatin1String("mask"));
}

bool isInside(KisNodeSP node, KisNodeSP maybeParent)
{
    if (!node || !maybeParent) return false;
    for (KisNodeSP p = node->parent(); p; p = p->parent()) {
        if (p == maybeParent) return true;
    }
    return false;
}

bool inFolder(KisNodeSP n)
{
    return n && n->parent() && n->parent()->parent();
}

bool inheritAlpha(KisNodeSP n)
{
    const KisLayer *l = n ? qobject_cast<const KisLayer *>(n.data()) : nullptr;
    return l && l->alphaChannelDisabled();
}

bool alphaLocked(KisNodeSP n)
{
    const KisPaintLayer *l = n ? qobject_cast<const KisPaintLayer *>(n.data()) : nullptr;
    return l && l->alphaLocked();
}

bool hasPassThrough(KisNodeSP n)
{
    return isGroup(n);
}

bool passThrough(KisNodeSP n)
{
    const KisGroupLayer *g = n ? qobject_cast<const KisGroupLayer *>(n.data()) : nullptr;
    return g && g->passThroughMode();
}

QString blendMode(KisNodeSP n)
{
    return n ? n->compositeOpId() : QString();
}

int colorLabel(KisNodeSP n)
{
    return n ? n->colorLabelIndex() : 0;
}

namespace {
void setProp(KisImageSP image, KisNodeSP n, const KoID &id, bool on)
{
    if (!n || !image) return;
    const QVariant old = KisLayerPropertiesIcons::nodeProperty(n, id, QVariant());
    if (!old.isValid() || old.toBool() == on) return;
    KisLayerPropertiesIcons::setNodePropertyAutoUndo(n, id, on, image);
}
}

void setVisible(KisImageSP image, KisNodeSP n, bool on) { setProp(image, n, KisLayerPropertiesIcons::visible, on); }
void setLocked(KisImageSP image, KisNodeSP n, bool on) { setProp(image, n, KisLayerPropertiesIcons::locked, on); }
void setAlphaLocked(KisImageSP image, KisNodeSP n, bool on) { setProp(image, n, KisLayerPropertiesIcons::alphaLocked, on); }
void setInheritAlpha(KisImageSP image, KisNodeSP n, bool on) { setProp(image, n, KisLayerPropertiesIcons::inheritAlpha, on); }
void setPassThrough(KisImageSP image, KisNodeSP n, bool on) { setProp(image, n, KisLayerPropertiesIcons::passThrough, on); }

void setBlendMode(KisImageSP image, KisNodeSP n, const QString &mode)
{
    if (!n || !image || n->compositeOpId() == mode) return;
    KisProcessingApplicator::runSingleCommandStroke(image, new KisNodeCompositeOpCommand(n, mode));
    image->waitForDone();
}

void setColorLabel(KisNodeSP n, int index)
{
    if (n) n->setColorLabelIndex(index);
}

void setOpacityLive(KisNodeSP n, int value)
{
    if (!n) return;
    n->setOpacity(quint8(qBound(0, value, 255)));
    n->setDirty();
}

void setVisibleDirect(KisNodeSP n, bool on)
{
    if (n && n->visible() != on) n->setVisible(on);
}

void refreshImage(KisImageSP image)
{
    if (image) image->refreshGraphAsync();
}

// ------------------------------------------------------------------ NodeOps

NodeOps::NodeOps(KisViewManager *vm, const QString &undoText)
{
    if (!vm || !vm->image()) return;
    m_image = vm->image();
    m_image->waitForDone();
    m_adapter.reset(new KisNodeCommandsAdapter(vm));
    m_text = undoText;
    m_ok = true;
}

NodeOps::~NodeOps()
{
    if (m_begun) {
        m_adapter->endMacro();
        m_image->refreshGraphAsync();
    }
}

void NodeOps::begin()
{
    // the undo step starts with the first real change: nothing moved = nothing on the Undo list
    if (!m_begun) {
        m_adapter->beginMacro(kundo2_noi18n(m_text));
        m_begun = true;
    }
}

void NodeOps::place(KisNodeSP node, KisNodeSP parent, KisNodeSP above)
{
    if (!m_ok || !node || !parent || node == above || node == parent || isInside(parent, node)) return;
    if (above && above->parent() != parent) return;
    if (node->parent() == parent) {
        // already there? (directly above 'above', or at the bottom)
        const int at = parent->index(node);
        if ((above && at == parent->index(above) + 1) || (!above && at == 0)) return;
    }
    begin();
    m_adapter->moveNode(node, parent, above);
}

void NodeOps::top(KisNodeSP node, KisNodeSP parent)
{
    if (!parent) return;
    KisNodeSP last = parent->lastChild();
    if (last == node) return;
    place(node, parent, last);
}

void NodeOps::bottom(KisNodeSP node, KisNodeSP parent)
{
    place(node, parent, KisNodeSP());
}

void NodeOps::under(KisNodeSP node, KisNodeSP ref)
{
    if (!ref || !ref->parent()) return;
    KisNodeSP parent = ref->parent();
    KisNodeList others;
    for (KisNodeSP k : kids(parent)) {
        if (k != node) others.append(k);
    }
    const int j = others.indexOf(ref);
    if (j > 0) {
        place(node, parent, others[j - 1]);
    } else {
        bottom(node, parent);
    }
}

KisNodeSP NodeOps::makeFolder(const QList<KisNodeSP> &nodes, KisNodeSP anchor, const QString &name)
{
    if (!m_ok || !anchor || !anchor->parent()) return KisNodeSP();
    KisNodeSP group(new KisGroupLayer(m_image, name, OPACITY_OPAQUE_U8));
    begin();
    m_adapter->addNode(group, anchor->parent(), anchor);
    for (int i = nodes.size() - 1; i >= 0; --i) {       // bottom first, so the order is kept
        top(nodes[i], group);
    }
    return group;
}

void NodeOps::add(KisNodeSP node, KisNodeSP parent, KisNodeSP above)
{
    if (!m_ok || !node || !parent) return;
    begin();
    m_adapter->addNode(node, parent, above ? above : parent->lastChild());
}

void NodeOps::remove(KisNodeSP node)
{
    if (m_ok && node && node->parent()) {
        begin();
        m_adapter->removeNode(node);
    }
}

void NodeOps::rename(KisNodeSP node, const QString &name)
{
    if (m_ok && node && node->name() != name) {
        begin();
        m_adapter->setNodeName(node, name);
    }
}

}
