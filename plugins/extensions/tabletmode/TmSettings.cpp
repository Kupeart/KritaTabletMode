/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmSettings.h"

#include <kconfiggroup.h>
#include <ksharedconfig.h>

namespace {
KConfigGroup group()
{
    return KSharedConfig::openConfig()->group("tablet_mode");
}
}

namespace Tm {

QString setting(const QString &key, const QString &def)
{
    const QString v = group().readEntry(key, def);
    return v.isEmpty() ? def : v;          // an emptied setting means "not set"
}

void setSetting(const QString &key, const QString &value)
{
    KConfigGroup g = group();
    g.writeEntry(key, value);
}

bool settingBool(const QString &key, bool def)
{
    return setting(key, def ? "true" : "false") == "true";
}

void setSettingBool(const QString &key, bool value)
{
    setSetting(key, value ? "true" : "false");
}

int settingInt(const QString &key, int def)
{
    bool ok = false;
    const int v = setting(key, QString::number(def)).toInt(&ok);
    return ok ? v : def;
}

}
