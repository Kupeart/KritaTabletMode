/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_SETTINGS_H
#define TM_SETTINGS_H

#include <QString>

/// Tablet Mode settings: the "tablet_mode" group of kritarc, the same keys as the Python plugin.
namespace Tm {
QString setting(const QString &key, const QString &def = QString());
void setSetting(const QString &key, const QString &value);
bool settingBool(const QString &key, bool def = false);
void setSettingBool(const QString &key, bool value);
int settingInt(const QString &key, int def);
}

#endif
