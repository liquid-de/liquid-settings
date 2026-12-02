#pragma once

#include <QDBusMessage>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <functional>

#include "liquidsettings_export.h"

class QObject;

// Small wrappers around the D-Bus calls and programs pages use to apply settings.
namespace Sys
{
// KGlobalSettings::ChangeType values.
enum GlobalChange {
    PaletteChanged = 0,
    FontChanged = 1,
    StyleChanged = 2,
    SettingsChanged = 3,
    IconChanged = 4,
    CursorChanged = 5,
};

LIQUIDSETTINGS_EXPORT void kwinReconfigure();
LIQUIDSETTINGS_EXPORT void reconfigureEffect(const QString &name);
LIQUIDSETTINGS_EXPORT void setEffectLoaded(const QString &name, bool loaded);
LIQUIDSETTINGS_EXPORT QStringList loadedEffects();
LIQUIDSETTINGS_EXPORT void notifyGlobalSettings(int changeType, int arg = 0);

// Plasma shell scripting (wallpaper etc.).
LIQUIDSETTINGS_EXPORT void plasmaScript(const QString &js);

// Asynchronous call; `done` gets the reply (may be an error message). `context` owns the callback.
LIQUIDSETTINGS_EXPORT void call(const QDBusMessage &msg, QObject *context, std::function<void(const QDBusMessage &)> done = {}, bool system = false);
// Blocking property read (short timeout); invalid QVariant on error.
LIQUIDSETTINGS_EXPORT QVariant property(const QString &service, const QString &path, const QString &iface, const QString &name, bool system = false);
LIQUIDSETTINGS_EXPORT void setProperty(const QString &service, const QString &path, const QString &iface, const QString &name, const QVariant &value, bool system = false);

// Runs a program; `done(exitCode, stdout, stderr)`; exitCode -1 = failed to start.
LIQUIDSETTINGS_EXPORT void run(const QString &program, const QStringList &args, QObject *context,
                               std::function<void(int, const QString &, const QString &)> done = {});
LIQUIDSETTINGS_EXPORT bool runDetached(const QString &program, const QStringList &args = {});
// Synchronous, for quick read-only queries (timeout in ms). Returns stdout.
LIQUIDSETTINGS_EXPORT QString output(const QString &program, const QStringList &args, int timeout = 3000, int *exitCode = nullptr);
LIQUIDSETTINGS_EXPORT bool hasProgram(const QString &program);

// Opens a terminal running the command (KTerminalLauncherJob).
LIQUIDSETTINGS_EXPORT void runInTerminal(const QString &command);

// The desktop wallpaper image of the first screen (empty if it isn't an image wallpaper).
LIQUIDSETTINGS_EXPORT QString currentWallpaper();

// Contents of /etc/os-release etc. as key → value.
LIQUIDSETTINGS_EXPORT QHash<QString, QString> keyValueFile(const QString &path);
}
