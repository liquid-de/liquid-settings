#pragma once

#include "binding.h"

// The liquidglass KWin effect from liquid-shell reads [Effect-liquidglass] in kwinrc.
namespace LiquidShell
{
inline Cfg effectKey(const char *key, const QVariant &def)
{
    return Cfg{QStringLiteral("kwinrc"), QStringLiteral("Effect-liquidglass"), QString::fromLatin1(key), def};
}

// liquid-dock reads [Dock] in liquidshellrc and follows it live (KConfigWatcher), so writing
// with KConfig::Notify (as Binding does) is enough.
inline Cfg dockKey(const char *key, const QVariant &def)
{
    return Cfg{QStringLiteral("liquidshellrc"), QStringLiteral("Dock"), QString::fromLatin1(key), def};
}

inline const QString effectId = QStringLiteral("liquidglass");
inline const QString dockBinary = QStringLiteral("liquid-dock");
inline const QString dockDesktopFile = QStringLiteral("org.kde.liquiddock.desktop");
}
