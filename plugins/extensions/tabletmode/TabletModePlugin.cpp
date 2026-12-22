/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TabletModePlugin.h"
#include "TmController.h"
#include "TmSettings.h"
#ifdef TM_TEST_BRIDGE
#include "TmTestBridge.h"
#endif

#include <QMainWindow>
#include <QTimer>

#include <KisViewManager.h>
#include <kis_action.h>
#include <kis_action_manager.h>
#include <kpluginfactory.h>

K_PLUGIN_FACTORY_WITH_JSON(TabletModePluginFactory, "kritatabletmode.json", registerPlugin<TabletModePlugin>();)

TabletModePlugin::TabletModePlugin(QObject *parent, const QVariantList &)
    : KisActionPlugin(parent)
{
    m_action = viewManager()->actionManager()->createAction("tablet_mode_toggle");
    m_action->setCheckable(true);
    m_action->setObjectName("tablet_mode_toggle");
    m_action->setProperty("menulocation", QStringLiteral("settings"));
#ifdef TM_TEST_BRIDGE
    Tm::TestBridge::ensure();
#endif
    m_ctrl = new Tm::Controller(viewManager(), m_action, this);
    connect(m_action, &QAction::toggled, m_ctrl, [this](bool on) {
        if (on) {
            m_ctrl->enable();
        } else {
            m_ctrl->disable();
        }
    });

    const bool recover = Tm::settingBool("active", false);
    const bool start = Tm::settingBool("start_on", true);
    if (recover || start) {
        whenShown(recover, start, 0);
    }
}

TabletModePlugin::~TabletModePlugin()
{
}

void TabletModePlugin::whenShown(bool recover, bool start, int tries)
{
    // Run as soon as the window is on screen (and Krita has put its own layout back).
    QTimer::singleShot(400, this, [this, recover, start, tries] {
        QMainWindow *q = m_ctrl->window();
        if ((!q || !q->isVisible()) && tries < 100) {
            whenShown(recover, start, tries + 1);
            return;
        }
        if (!q) return;
        // Krita saved its layout while Tablet Mode was on: put the normal layout back first.
        if (recover) m_ctrl->recoverLayout();
        if (start) m_action->setChecked(true);
    });
}

#include "TabletModePlugin.moc"
