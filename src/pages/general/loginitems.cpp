#include "general.h"

#include "binding.h"
#include "controls.h"
#include "page.h"
#include "system.h"

#include <KDesktopFile>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KOpenWithDialog>
#include <KService>

#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QStandardPaths>
#include <QToolButton>

namespace
{
QString userAutostartDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/autostart");
}

QStringList systemAutostartDirs()
{
    QStringList dirs;
    QString xdg = qEnvironmentVariable("XDG_CONFIG_DIRS");
    if (xdg.isEmpty()) {
        xdg = QStringLiteral("/etc/xdg");
    }
    for (const QString &d : xdg.split(QLatin1Char(':'), Qt::SkipEmptyParts)) {
        dirs << d + QStringLiteral("/autostart");
    }
    return dirs;
}

struct Entry {
    QString fileName;
    QString path;
    QString name;
    QString icon;
    QString comment;
    bool hidden = false;
    bool system = false;     // from /etc/xdg/autostart
    bool overridden = false; // a user copy shadows the system file
};

Entry readEntry(const QString &path, bool system)
{
    KDesktopFile f(path);
    const KConfigGroup g = f.desktopGroup();
    Entry e;
    e.fileName = QFileInfo(path).fileName();
    e.path = path;
    e.name = f.readName().isEmpty() ? QFileInfo(path).completeBaseName() : f.readName();
    e.icon = f.readIcon();
    e.comment = f.readComment();
    e.hidden = g.readEntry("Hidden", false);
    e.system = system;
    // Desktop-specific entries that never run on Plasma are left out by the caller.
    return e;
}

bool runsOnPlasma(const QString &path)
{
    KDesktopFile f(path);
    const KConfigGroup g = f.desktopGroup();
    const QStringList only = g.readXdgListEntry("OnlyShowIn");
    const QStringList not_ = g.readXdgListEntry("NotShowIn");
    if (!only.isEmpty() && !only.contains(QLatin1String("KDE"))) {
        return false;
    }
    return !not_.contains(QLatin1String("KDE"));
}
} // namespace

// Login Items & Services: what the session reopens at login (ksmserver), apps that open at
// login (XDG autostart) and systemd user services that run in the background.
class LoginItemsPage : public SettingsPage
{
public:
    explicit LoginItemsPage(QWidget *parent)
        : SettingsPage(parent)
    {
        addSessionCard();
        m_user = addCard(i18n("Open at Login"), i18n("These items open automatically when you log in."));
        auto *add = Controls::button(i18n("Add…"));
        connect(add, &QPushButton::clicked, this, &LoginItemsPage::addApp);
        auto *addRow = new QWidget;
        auto *al = new QHBoxLayout(addRow);
        al->setContentsMargins(0, 0, 0, 0);
        al->addStretch();
        al->addWidget(add);
        addWidget(addRow);

        m_system = addCard(i18n("Installed Login Items"),
                           i18n("Installed by applications for every user. Turning one off only affects your account."));
        m_services = addCard(i18n("Allow in the Background"),
                             i18n("Services (systemd user units) that run in the background while you're logged in."));
        addStretch();
    }

    void activated() override
    {
        reloadAutostart();
        reloadServices();
    }

private:
    // Plasma's session restore: ksmserverrc [General] loginMode / excludeApps
    // (values from smserversettings.kcfg). ksmserver reads them at log out and log in.
    void addSessionCard()
    {
        const QString rc = QStringLiteral("ksmserverrc");
        const QString general = QStringLiteral("General");
        Card *session = addCard(i18n("When You Log In"));
        auto *mode = session->addPopup(i18n("Reopen"), i18n("What your desktop starts with after you log in"));
        mode->addItem(i18n("Apps that were open at log out"), QStringLiteral("restorePreviousLogout"));
        mode->addItem(i18n("A manually saved session"), QStringLiteral("restoreSavedSession"));
        mode->addItem(i18n("Nothing (start with an empty session)"), QStringLiteral("emptySession"));
        Binding::bind(mode, Cfg{rc, general, QStringLiteral("loginMode"), QStringLiteral("restorePreviousLogout")});

        auto *save = Controls::button(i18n("Save Current Session"));
        m_saveRow = session->addRow(i18n("Saved session"), save, i18n("Remembers the apps open now and reopens them at every login"));
        connect(save, &QPushButton::clicked, this, [this]() {
            m_saveRow->setSubtitle(i18n("Saving…"));
            const auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.ksmserver"), QStringLiteral("/KSMServer"),
                                                            QStringLiteral("org.kde.KSMServerInterface"), QStringLiteral("saveCurrentSession"));
            Sys::call(msg, this, [this](const QDBusMessage &reply) {
                m_saveRow->setSubtitle(reply.type() == QDBusMessage::ErrorMessage ? reply.errorMessage()
                                                                                  : i18n("Saved. These apps reopen at every login."));
            });
        });

        auto *exclude = Controls::field();
        exclude->setPlaceholderText(i18n("App names, comma separated"));
        exclude->setMinimumWidth(220);
        m_excludeRow = session->addRow(i18n("Never reopen"), exclude);
        Binding::bind(exclude, Cfg{rc, general, QStringLiteral("excludeApps"), QString()});

        auto update = [this, mode]() {
            const QString m = mode->currentData().toString();
            m_saveRow->setVisible(m == QLatin1String("restoreSavedSession"));
            m_excludeRow->setVisible(m != QLatin1String("emptySession"));
        };
        update();
        connect(mode, &QComboBox::activated, this, update);
        addFootnote(i18n("On Wayland, only apps that support session restore reopen where you left them."));
    }

    void reloadAutostart()
    {
        m_user->clear();
        m_system->clear();
        const QDir userDir(userAutostartDir());
        QHash<QString, Entry> userEntries;
        for (const QString &f : userDir.entryList({QStringLiteral("*.desktop")}, QDir::Files, QDir::Name)) {
            userEntries.insert(f, readEntry(userDir.filePath(f), false));
        }
        QSet<QString> systemNames;
        for (const QString &dir : systemAutostartDirs()) {
            const QDir d(dir);
            for (const QString &f : d.entryList({QStringLiteral("*.desktop")}, QDir::Files, QDir::Name)) {
                if (systemNames.contains(f) || !runsOnPlasma(d.filePath(f))) {
                    continue;
                }
                systemNames.insert(f);
                Entry e = readEntry(d.filePath(f), true);
                if (userEntries.contains(f)) {
                    e.overridden = true;
                    e.hidden = userEntries.value(f).hidden;
                }
                addSystemRow(e);
            }
        }
        for (const Entry &e : std::as_const(userEntries)) {
            if (!systemNames.contains(e.fileName)) {
                addUserRow(e);
            }
        }
        if (m_user->isEmpty()) {
            m_user->addRow(i18n("No login items"))->setEnabled(false);
        }
    }

    Row *rowFor(Card *card, const Entry &e)
    {
        Row *row = card->addRow(e.name, nullptr, e.comment);
        auto *icon = new QLabel;
        icon->setPixmap(QIcon::fromTheme(e.icon, QIcon::fromTheme(QStringLiteral("application-x-executable"))).pixmap(24, 24));
        row->setLeading(icon);
        return row;
    }

    void addUserRow(const Entry &e)
    {
        Row *row = rowFor(m_user, e);
        auto *sw = new Switch;
        sw->setCheckedSilently(!e.hidden);
        auto *remove = Controls::button(i18n("Remove"));
        row->setTrailing(Controls::hbox({remove, sw}));
        const QString path = e.path;
        connect(sw, &Switch::toggled, this, [path](bool on) {
            KDesktopFile f(path);
            f.desktopGroup().writeEntry("Hidden", !on);
            f.sync();
        });
        connect(remove, &QPushButton::clicked, this, [this, path]() {
            QFile::remove(path);
            reloadAutostart();
        });
    }

    void addSystemRow(const Entry &e)
    {
        Row *row = rowFor(m_system, e);
        auto *sw = new Switch;
        sw->setCheckedSilently(!e.hidden);
        row->setTrailing(sw);
        const QString fileName = e.fileName;
        const QString systemPath = e.path;
        connect(sw, &Switch::toggled, this, [fileName, systemPath](bool on) {
            // Shadow the system file with a user copy that says Hidden=true; turning it
            // back on removes the copy again.
            const QString userPath = userAutostartDir() + QLatin1Char('/') + fileName;
            if (on) {
                QFile::remove(userPath);
                return;
            }
            QDir().mkpath(userAutostartDir());
            QFile::remove(userPath);
            QFile::copy(systemPath, userPath);
            QFile(userPath).setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            KDesktopFile f(userPath);
            f.desktopGroup().writeEntry("Hidden", true);
            f.sync();
        });
    }

    void addApp()
    {
        auto *dialog = new KOpenWithDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->hideNoCloseOnExit();
        dialog->hideRunInTerminal();
        dialog->setWindowTitle(i18n("Add Login Item"));
        connect(dialog, &QDialog::accepted, this, [this, dialog]() {
            const KService::Ptr service = dialog->service();
            if (!service || service->entryPath().isEmpty()) {
                return;
            }
            QDir().mkpath(userAutostartDir());
            const QString target = userAutostartDir() + QLatin1Char('/') + QFileInfo(service->entryPath()).fileName();
            QFile::remove(target);
            QFile::copy(service->entryPath(), target);
            QFile(target).setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            reloadAutostart();
        });
        dialog->open();
    }

    void reloadServices()
    {
        // Unit files the user can switch: enabled/disabled ones, not generated (autostart),
        // transient (app scopes) or static ones.
        Sys::run(QStringLiteral("systemctl"),
                 {QStringLiteral("--user"), QStringLiteral("list-unit-files"), QStringLiteral("--type=service,timer"), QStringLiteral("--state=enabled,disabled"),
                  QStringLiteral("--no-legend"), QStringLiteral("--no-pager")},
                 this, [this](int code, const QString &out, const QString &) {
                     m_services->clear();
                     if (code != 0) {
                         m_services->addRow(i18n("systemd user services aren't available"))->setEnabled(false);
                         return;
                     }
                     const QString active = Sys::output(QStringLiteral("systemctl"),
                                                        {QStringLiteral("--user"), QStringLiteral("list-units"), QStringLiteral("--type=service,timer"),
                                                         QStringLiteral("--state=active"), QStringLiteral("--no-legend"), QStringLiteral("--no-pager"),
                                                         QStringLiteral("--plain")});
                     QSet<QString> running;
                     for (const QString &l : active.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                         running.insert(l.section(QLatin1Char(' '), 0, 0, QString::SectionSkipEmpty));
                     }
                     for (const QString &line : out.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                         const QStringList parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                         if (parts.size() < 2 || parts[0].contains(QLatin1Char('@'))) {
                             continue; // templates need an instance name
                         }
                         addServiceRow(parts[0], parts[1] == QLatin1String("enabled"), running.contains(parts[0]));
                     }
                     if (m_services->isEmpty()) {
                         m_services->addRow(i18n("No background services"))->setEnabled(false);
                     }
                 });
    }

    void addServiceRow(const QString &unit, bool enabled, bool running)
    {
        QString name = unit;
        name.remove(QStringLiteral(".service"));
        Row *row = m_services->addRow(name, nullptr, running ? i18n("Running") : i18n("Not running"));
        row->setLeading(new IconTile(unit.endsWith(QLatin1String(".timer")) ? QStringLiteral("chronometer-symbolic") : QStringLiteral("system-run-symbolic"),
                                     QColor(142, 142, 147), 22));
        auto *sw = new Switch;
        sw->setCheckedSilently(enabled);
        sw->setToolTip(i18n("Start %1 at login", name));
        row->setTrailing(sw);
        QPointer<Row> guard(row);
        connect(sw, &Switch::toggled, this, [this, unit, guard](bool on) {
            Sys::run(QStringLiteral("systemctl"), {QStringLiteral("--user"), on ? QStringLiteral("enable") : QStringLiteral("disable"), QStringLiteral("--now"), unit},
                     this, [guard, on](int code, const QString &, const QString &err) {
                         if (guard) {
                             guard->setSubtitle(code == 0 ? (on ? i18n("Running") : i18n("Not running")) : err.trimmed());
                         }
                     });
        });
    }

    Row *m_saveRow = nullptr;
    Row *m_excludeRow = nullptr;
    Card *m_user;
    Card *m_system;
    Card *m_services;
};

SettingsPage *createLoginItemsPage(QWidget *parent)
{
    return new LoginItemsPage(parent);
}
