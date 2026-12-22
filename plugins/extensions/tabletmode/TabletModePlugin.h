/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TABLETMODEPLUGIN_H
#define TABLETMODEPLUGIN_H

#include <KisActionPlugin.h>
#include <QVariantList>

class KisAction;
namespace Tm { class Controller; }

/// Settings > Tablet Mode (F9) turns Tablet Mode on and off. Krita makes one plugin object per window
/// (port of extension.TabletModeExtension).
class TabletModePlugin : public KisActionPlugin
{
    Q_OBJECT
public:
    TabletModePlugin(QObject *parent, const QVariantList &);
    ~TabletModePlugin() override;

private:
    void whenShown(bool recover, bool start, int tries);

    KisAction *m_action = nullptr;
    Tm::Controller *m_ctrl = nullptr;
};

#endif
