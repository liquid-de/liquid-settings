#pragma once

#include "binding.h"

// The liquidglass KWin effect from liquid-shell reads [Effect-liquidglass] in kwinrc.
namespace LiquidShell
{
inline Cfg effectKey(const char *key, const QVariant &def)
{
    return Cfg{QStringLiteral("kwinrc"), QStringLiteral("Effect-liquidglass"), QString::fromLatin1(key), def};
}

inline const QString effectId = QStringLiteral("liquidglass");
inline const QString dockBinary = QStringLiteral("liquid-dock");
inline const QString dockDesktopFile = QStringLiteral("org.kde.liquiddock.desktop");
}
