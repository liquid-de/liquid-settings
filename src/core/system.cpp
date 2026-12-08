#include "system.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <KTerminalLauncherJob>

#include <QUrl>

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusVariant>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>

namespace Sys
{
static QDBusConnection bus(bool system)
{
    return system ? QDBusConnection::systemBus() : QDBusConnection::sessionBus();
}

void kwinReconfigure()
{
    QDBusConnection::sessionBus().asyncCall(
        QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/KWin"), QStringLiteral("org.kde.KWin"), QStringLiteral("reconfigure")));
}

void reconfigureEffect(const QString &name)
{
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"), QStringLiteral("org.kde.kwin.Effects"),
                                              QStringLiteral("reconfigureEffect"));
    msg << name;
    QDBusConnection::sessionBus().asyncCall(msg);
}

void setEffectLoaded(const QString &name, bool loaded)
{
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"), QStringLiteral("org.kde.kwin.Effects"),
                                              loaded ? QStringLiteral("loadEffect") : QStringLiteral("unloadEffect"));
    msg << name;
    QDBusConnection::sessionBus().asyncCall(msg);
}

QStringList loadedEffects()
{
    return property(QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"), QStringLiteral("org.kde.kwin.Effects"), QStringLiteral("loadedEffects"))
        .toStringList();
}

void notifyGlobalSettings(int changeType, int arg)
{
    QDBusMessage msg = QDBusMessage::createSignal(QStringLiteral("/KGlobalSettings"), QStringLiteral("org.kde.KGlobalSettings"), QStringLiteral("notifyChange"));
    msg << changeType << arg;
    QDBusConnection::sessionBus().send(msg);
}

void plasmaScript(const QString &js)
{
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.plasmashell"), QStringLiteral("/PlasmaShell"), QStringLiteral("org.kde.PlasmaShell"),
                                              QStringLiteral("evaluateScript"));
    msg << js;
    QDBusConnection::sessionBus().asyncCall(msg);
}

void call(const QDBusMessage &msg, QObject *context, std::function<void(const QDBusMessage &)> done, bool system)
{
    auto *watcher = new QDBusPendingCallWatcher(bus(system).asyncCall(msg), context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context, [watcher, done]() {
        watcher->deleteLater();
        if (done) {
            done(watcher->reply());
        }
    });
}

QVariant property(const QString &service, const QString &path, const QString &iface, const QString &name, bool system)
{
    auto msg = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    msg << iface << name;
    const QDBusMessage reply = bus(system).call(msg, QDBus::Block, 1500);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return {};
    }
    return reply.arguments().constFirst().value<QDBusVariant>().variant();
}

void setProperty(const QString &service, const QString &path, const QString &iface, const QString &name, const QVariant &value, bool system)
{
    auto msg = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
    msg << iface << name << QVariant::fromValue(QDBusVariant(value));
    bus(system).asyncCall(msg);
}

void run(const QString &program, const QStringList &args, QObject *context, std::function<void(int, const QString &, const QString &)> done)
{
    // Not a child of `context`: a QWidget deletes its children before QObject disconnects
    // them, so a process still running then would call `done` on a half-destroyed page.
    auto *p = new QProcess;
    if (context) {
        QObject::connect(context, &QObject::destroyed, p, [p]() {
            p->disconnect();
            p->kill();
            p->deleteLater();
        });
    }
    QObject::connect(p, &QProcess::finished, context, [p, done](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        if (done) {
            done(status == QProcess::NormalExit ? code : -1, QString::fromUtf8(p->readAllStandardOutput()), QString::fromUtf8(p->readAllStandardError()));
        }
    });
    QObject::connect(p, &QProcess::errorOccurred, context, [p, done](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            p->deleteLater();
            if (done) {
                done(-1, QString(), p->errorString());
            }
        }
    });
    p->start(program, args);
}

bool runDetached(const QString &program, const QStringList &args)
{
    return QProcess::startDetached(program, args);
}

QString output(const QString &program, const QStringList &args, int timeout, int *exitCode)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForFinished(timeout)) {
        p.kill();
        if (exitCode) {
            *exitCode = -1;
        }
        return {};
    }
    if (exitCode) {
        *exitCode = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    }
    return QString::fromUtf8(p.readAllStandardOutput());
}

bool hasProgram(const QString &program)
{
    return !QStandardPaths::findExecutable(program).isEmpty();
}

void runInTerminal(const QString &command)
{
    auto *job = new KTerminalLauncherJob(command);
    job->start();
}

QHash<QString, QString> keyValueFile(const QString &path)
{
    QHash<QString, QString> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return out;
    }
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        const int eq = line.indexOf(QLatin1Char('='));
        if (line.startsWith(QLatin1Char('#')) || eq <= 0) {
            continue;
        }
        QString v = line.mid(eq + 1).trimmed();
        if (v.size() >= 2 && (v.startsWith(QLatin1Char('"')) || v.startsWith(QLatin1Char('\'')))) {
            v = v.mid(1, v.size() - 2);
        }
        out.insert(line.left(eq).trimmed(), v);
    }
    return out;
}

QString currentWallpaper()
{
    KSharedConfig::Ptr rc = KSharedConfig::openConfig(QStringLiteral("plasma-org.kde.plasma.desktop-appletsrc"), KConfig::NoGlobals);
    rc->reparseConfiguration(); // plasmashell rewrites it behind our back
    const KConfigGroup containments = rc->group(QStringLiteral("Containments"));
    QStringList ids = containments.groupList();
    std::sort(ids.begin(), ids.end(), [](const QString &a, const QString &b) {
        return a.toInt() < b.toInt();
    });
    for (const QString &id : std::as_const(ids)) {
        const KConfigGroup c = containments.group(id);
        if (c.readEntry("wallpaperplugin", QString()) != QLatin1String("org.kde.image")) {
            continue;
        }
        const QString image = c.group(QStringLiteral("Wallpaper")).group(QStringLiteral("org.kde.image")).group(QStringLiteral("General")).readEntry("Image", QString());
        if (!image.isEmpty()) {
            const QUrl url(image);
            return url.isLocalFile() ? url.toLocalFile() : image;
        }
    }
    // No Image key: Plasma shows the global theme's default wallpaper (or Next).
    KSharedConfig::Ptr globals = KSharedConfig::openConfig(QStringLiteral("kdeglobals"), KConfig::NoGlobals);
    globals->reparseConfiguration();
    const QString lnf = globals->group(QStringLiteral("KDE")).readEntry("LookAndFeelPackage", QString());
    QString name = QStringLiteral("Next");
    if (!lnf.isEmpty()) {
        const QString defaults = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("plasma/look-and-feel/%1/contents/defaults").arg(lnf));
        if (!defaults.isEmpty()) {
            KConfig cfg(defaults, KConfig::SimpleConfig);
            name = cfg.group(QStringLiteral("Wallpaper")).readEntry("Image", name);
        }
    }
    if (name.startsWith(QLatin1Char('/')) || name.startsWith(QLatin1String("file:"))) {
        const QUrl url(name);
        return url.isLocalFile() ? url.toLocalFile() : name;
    }
    return QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("wallpapers/") + name, QStandardPaths::LocateDirectory);
}
}
