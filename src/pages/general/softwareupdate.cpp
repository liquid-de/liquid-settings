#include "general.h"

#include "controls.h"
#include "page.h"
#include "system.h"
#include "updaterunner.h"

#include <KFormat>
#include <KLocalizedString>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSysInfo>

using State = UpdateRunner::State;
using Source = UpdateRunner::Source;

// Software Update: arch-update / cachy-update. Reads the same state files the Liquid Shell top
// bar and arch-update's tray read (~/.local/state/arch-update/), installs updates in place with
// per-package status, and updates those files afterwards just like arch-update does.
class SoftwareUpdatePage : public SettingsPage
{
public:
    explicit SoftwareUpdatePage(QWidget *parent)
        : SettingsPage(parent)
        , m_runner(new UpdateRunner(this))
    {
        m_hasArchUpdate = Sys::hasProgram(QStringLiteral("arch-update"));

        Card *status = addCard();
        m_status = new Row(QString());
        m_icon = new IconTile(QStringLiteral("update-none"), QColor(142, 142, 147), 36);
        m_status->setLeading(m_icon);
        m_check = Controls::button(i18n("Check Now"));
        m_update = Controls::button(i18n("Update Now"), nullptr, true);
        m_restart = Controls::button(i18n("Restart…"), nullptr, true);
        m_restart->hide();
        m_status->setTrailing(Controls::hbox({m_check, m_update, m_restart}));
        status->addWidget(m_status, false);
        m_progress = new QProgressBar;
        m_progress->setTextVisible(false);
        m_progress->setFixedHeight(6);
        status->addWidget(m_progress, false);
        m_progress->parentWidget()->hide(); // Card wraps it in a padded row
        connect(m_check, &QPushButton::clicked, this, &SoftwareUpdatePage::check);
        connect(m_update, &QPushButton::clicked, this, &SoftwareUpdatePage::install);
        connect(m_restart, &QPushButton::clicked, this, []() {
            // Plasma's own restart confirmation.
            QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(QStringLiteral("org.kde.LogoutPrompt"), QStringLiteral("/LogoutPrompt"),
                                                                                   QStringLiteral("org.kde.LogoutPrompt"), QStringLiteral("promptReboot")));
        });

        for (Source s : {Source::Repo, Source::Aur, Source::Flatpak}) {
            m_heading[s] = addHeading(sourceName(s));
            m_card[s] = addCard();
        }
        m_doneHeading = addHeading(i18n("Recently Installed"));
        m_doneCard = addCard();

        Card *auto_ = addCard(i18n("Automatic Updates"));
        m_timer = auto_->addSwitch(i18n("Check for updates automatically"), i18n("Runs arch-update's background check (arch-update.timer)"));
        m_timer->setEnabled(m_hasArchUpdate);
        connect(m_timer, &Switch::toggled, this, [this](bool on) {
            Sys::run(QStringLiteral("systemctl"),
                     {QStringLiteral("--user"), on ? QStringLiteral("enable") : QStringLiteral("disable"), QStringLiteral("--now"), QStringLiteral("arch-update.timer")},
                     this, [this](int, const QString &, const QString &) {
                         refreshTimer();
                     });
        });
        Row *terminal = auto_->addRow(i18n("Update in Terminal"), Controls::button(i18n("Open…")),
                                      i18n("The full arch-update run: Arch news, orphan packages, pacnew files and services to restart"));
        terminal->setEnabled(m_hasArchUpdate);
        connect(static_cast<QPushButton *>(terminal->trailing()), &QPushButton::clicked, this, []() {
            Sys::runInTerminal(QStringLiteral("arch-update"));
        });
        if (!m_hasArchUpdate) {
            addFootnote(i18n("Install arch-update (or cachy-update on CachyOS) to check for and install updates here."));
        } else {
            addFootnote(i18n("Update Now asks for your password through the system's authentication dialog. AUR packages are built with %1.",
                             UpdateRunner::aurHelper().isEmpty() ? i18n("yay (not installed)") : UpdateRunner::aurHelper()));
        }
        addStretch();

        connect(m_runner, &UpdateRunner::stateChanged, this, [this](const QString &name, State s) {
            if (Row *r = m_rows.value(name)) {
                r->setTrailing(stateWidget(s));
            }
            updateProgress();
        });
        connect(m_runner, &UpdateRunner::problemFound, this, [this](const QString &name, const QString &) {
            if (Row *r = m_rows.value(name)) {
                r->setSubtitle(subtitle(name));
            }
        });
        connect(m_runner, &UpdateRunner::stageStarted, this, [this](Source s) {
            m_message = i18n("Installing %1…", sourceName(s).toLower());
            reloadStatus();
        });
        connect(m_runner, &UpdateRunner::message, this, [this](const QString &text) {
            m_message = text;
            reloadStatus();
        });
        connect(m_runner, &UpdateRunner::stageFinished, this, &SoftwareUpdatePage::stageFinished);
        connect(m_runner, &UpdateRunner::finished, this, [this](bool ok, bool cancelled, const QString &error) {
            m_message.clear();
            m_result = cancelled ? i18n("The update was cancelled.") : ok ? QString() : error;
            m_resultOk = ok;
            reload();
        });

        const QString dir = stateDir();
        QDir().mkpath(dir);
        m_watcher.addPath(dir);
        connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &SoftwareUpdatePage::reload);
        connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &SoftwareUpdatePage::reload);
        reload();
    }

    void activated() override
    {
        reload();
        refreshTimer();
    }

    // "update": the same as clicking Update Now (the Liquid Shell top bar's Update Now opens
    // this page with it). Does nothing while checking or installing, or with nothing to install.
    bool runAction(const QString &action) override
    {
        if (action != QLatin1String("update")) {
            return false;
        }
        if (m_update->isEnabled()) {
            install();
        }
        return true;
    }

private:
    struct Package {
        QString name;
        QString versions;
    };

    static QString stateDir()
    {
        QString base = qEnvironmentVariable("XDG_STATE_HOME");
        if (base.isEmpty()) {
            base = QDir::homePath() + QStringLiteral("/.local/state");
        }
        return base + QStringLiteral("/arch-update");
    }

    static QString stateFile(Source s)
    {
        switch (s) {
        case Source::Repo:
            return stateDir() + QStringLiteral("/last_updates_check_packages");
        case Source::Aur:
            return stateDir() + QStringLiteral("/last_updates_check_aur");
        case Source::Flatpak:
            return stateDir() + QStringLiteral("/last_updates_check_flatpak");
        }
        return {};
    }

    static QString sourceName(Source s)
    {
        switch (s) {
        case Source::Repo:
            return i18n("System Packages");
        case Source::Aur:
            return i18n("AUR Packages");
        case Source::Flatpak:
            return i18n("Flatpak Apps");
        }
        return {};
    }

    static QStringList readLines(const QString &path)
    {
        QStringList out;
        QFile file(path);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            for (const QString &line : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'))) {
                if (!line.trimmed().isEmpty()) {
                    out << line.trimmed();
                }
            }
        }
        return out;
    }

    static Package parse(const QString &line)
    {
        // "name 1.0-1 -> 1.1-1", AUR adds " [4h4m]", Flatpak is "app.id 1.2".
        QStringList parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (!parts.isEmpty() && parts.last().startsWith(QLatin1Char('['))) {
            parts.removeLast();
        }
        const QString versions = parts.size() >= 4 && parts[2] == QLatin1String("->") ? parts[1] + QStringLiteral(" → ") + parts[3]
                                                                                       : parts.mid(1).join(QLatin1Char(' '));
        return {parts.value(0), versions};
    }

    // "1.0-1 → 1.1-1", plus why pacman refused it when it did.
    QString subtitle(const QString &name) const
    {
        QString versions;
        for (const auto &list : m_packages) {
            for (const Package &p : list) {
                if (p.name == name) {
                    versions = p.versions;
                }
            }
        }
        const QString problem = m_runner->problem(name);
        return problem.isEmpty() ? versions : versions + QStringLiteral(" · ") + problem;
    }

    QWidget *stateWidget(State s) const
    {
        switch (s) {
        case State::Pending:
            return nullptr;
        case State::Waiting:
            return Controls::status(i18n("Waiting"), QColor(142, 142, 147));
        case State::Downloading:
            return Controls::status(i18n("Downloading…"), QColor(0, 122, 255));
        case State::Downloaded:
            return Controls::status(i18n("Downloaded"), QColor(90, 200, 250));
        case State::Building:
            return Controls::status(i18n("Building…"), QColor(175, 82, 222));
        case State::Installing:
            return Controls::status(i18n("Installing…"), QColor(255, 149, 0));
        case State::Done:
            return Controls::status(i18n("Updated"), QColor(52, 199, 89));
        case State::Failed:
            return Controls::status(i18n("Failed"), QColor(255, 59, 48));
        case State::NotInstalled:
            return Controls::status(i18n("Not installed"), QColor(142, 142, 147));
        }
        return nullptr;
    }

    void refreshTimer()
    {
        int code = 0;
        const QString state = Sys::output(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("is-enabled"), QStringLiteral("arch-update.timer")}, 2000, &code).trimmed();
        m_timer->setCheckedSilently(state == QLatin1String("enabled"));
    }

    // arch-update writes the per-source files since 3.x; older ones only the combined list.
    QHash<Source, QList<Package>> readPackages()
    {
        QHash<Source, QList<Package>> out;
        const bool split = QFile::exists(stateFile(Source::Repo));
        for (Source s : {Source::Repo, Source::Aur, Source::Flatpak}) {
            const QString path = split || s != Source::Repo ? stateFile(s) : stateDir() + QStringLiteral("/last_updates_check");
            if (QFile::exists(path) && !m_watcher.files().contains(path)) {
                m_watcher.addPath(path);
            }
            for (const QString &line : readLines(path)) {
                out[s].append(parse(line));
            }
        }
        return out;
    }

    static bool rebootNeeded()
    {
        // As arch-update's kernel check: the running kernel's modules are gone after an update.
        return !QFile::exists(QStringLiteral("/usr/lib/modules/%1/vmlinuz").arg(QSysInfo::kernelVersion()));
    }

    void reloadStatus()
    {
        int total = 0;
        for (const auto &list : std::as_const(m_packages)) {
            total += list.size();
        }
        QDateTime checked;
        const QStringList time = readLines(stateDir() + QStringLiteral("/last_updates_check_time"));
        if (!time.isEmpty() && time.first().toLongLong() > 0) {
            checked = QDateTime::fromSecsSinceEpoch(time.first().toLongLong());
        }
        const QString lastChecked = checked.isValid() ? i18n("Last checked %1", KFormat().formatRelativeDateTime(checked, QLocale::ShortFormat)) : QString();
        const bool running = m_runner->isRunning();
        const bool reboot = !running && m_hasArchUpdate && rebootNeeded();

        QString icon = QStringLiteral("update-none");
        QColor tint(142, 142, 147);
        if (!m_hasArchUpdate) {
            m_status->setText(i18n("Software Update isn't available"));
            m_status->setSubtitle(i18n("arch-update is not installed."));
        } else if (running) {
            icon = QStringLiteral("update-high");
            tint = QColor(0, 122, 255);
            m_status->setText(i18n("Installing updates…"));
            m_status->setSubtitle(m_message);
        } else if (m_checking) {
            m_status->setText(i18n("Checking for updates…"));
            m_status->setSubtitle(QString());
        } else if (!m_result.isEmpty()) {
            icon = QStringLiteral("dialog-warning");
            tint = QColor(255, 59, 48);
            m_status->setText(m_installed.isEmpty() ? i18n("The updates couldn't be installed") : i18n("Some updates couldn't be installed"));
            m_status->setSubtitle(m_result);
        } else if (reboot) {
            icon = QStringLiteral("system-reboot");
            tint = QColor(255, 149, 0);
            m_status->setText(i18n("Restart to finish updating"));
            m_status->setSubtitle(i18n("A new kernel was installed. It's used after a restart."));
        } else if (total == 0) {
            if (m_resultOk) {
                tint = QColor(52, 199, 89);
            }
            m_status->setText(i18n("Your system is up to date"));
            m_status->setSubtitle(lastChecked);
        } else {
            icon = QStringLiteral("update-medium");
            tint = QColor(0, 122, 255);
            m_status->setText(i18np("1 update is available", "%1 updates are available", total));
            m_status->setSubtitle(lastChecked);
        }
        m_icon->setIcon(icon, tint);
        m_check->setEnabled(m_hasArchUpdate && !m_checking && !running);
        m_update->setEnabled(m_hasArchUpdate && total > 0 && !m_checking && !running);
        m_update->setVisible(!reboot || total > 0);
        m_restart->setVisible(reboot);
        updateProgress();
    }

    void updateProgress()
    {
        if (!m_runner->isRunning()) {
            m_progress->parentWidget()->hide();
            return;
        }
        int total = 0;
        int score = 0; // two steps per package: fetched, installed
        for (const auto &list : std::as_const(m_packages)) {
            for (const Package &p : list) {
                total += 2;
                switch (m_runner->state(p.name)) {
                case State::Downloaded:
                case State::Building:
                case State::Installing:
                    score += 1;
                    break;
                case State::Done:
                case State::Failed:
                    score += 2;
                    break;
                default:
                    break;
                }
            }
        }
        m_progress->setRange(0, qMax(total, 1));
        m_progress->setValue(score);
        m_progress->parentWidget()->show();
    }

    void reload()
    {
        if (m_runner->isRunning()) {
            reloadStatus(); // keep the rows (and their states) while installing
            return;
        }
        m_packages = readPackages();
        m_rows.clear();
        for (Source s : {Source::Repo, Source::Aur, Source::Flatpak}) {
            Card *card = m_card[s];
            card->clear();
            for (const Package &p : std::as_const(m_packages[s])) {
                Row *r = card->addRow(p.name, stateWidget(m_runner->state(p.name)), subtitle(p.name));
                m_rows.insert(p.name, r);
            }
            card->setVisible(!m_packages[s].isEmpty());
            m_heading[s]->setVisible(!m_packages[s].isEmpty());
        }
        m_doneCard->clear();
        for (const Package &p : std::as_const(m_installed)) {
            m_doneCard->addRow(p.name, stateWidget(State::Done), p.versions);
        }
        m_doneCard->setVisible(!m_installed.isEmpty());
        m_doneHeading->setVisible(!m_installed.isEmpty());
        reloadStatus();
    }

    void check()
    {
        m_checking = true;
        m_result.clear();
        m_resultOk = false;
        reloadStatus();
        Sys::run(QStringLiteral("arch-update"), {QStringLiteral("--check")}, this, [this](int, const QString &, const QString &) {
            m_checking = false;
            reload();
        });
    }

    void install()
    {
        m_packages = readPackages();
        QHash<Source, QStringList> names;
        for (auto it = m_packages.cbegin(); it != m_packages.cend(); ++it) {
            for (const Package &p : it.value()) {
                names[it.key()] << p.name;
            }
        }
        m_result.clear();
        m_resultOk = false;
        m_message.clear();
        m_runner->start(names);
        reloadStatus();
    }

    // Same bookkeeping as arch-update's update step: clear the source's list, rebuild the
    // combined one, and switch the tray icon to "up to date" once nothing is left.
    void stageFinished(Source source, bool)
    {
        // A failed stage can still have installed some packages (yay keeps going after a
        // failed build); drop those from arch-update's list and keep the rest.
        bool anyDone = false;
        for (const Package &p : std::as_const(m_packages[source])) {
            if (m_runner->state(p.name) == State::Done) {
                m_installed.prepend(p);
                anyDone = true;
            }
        }
        if (!anyDone) {
            return;
        }
        QStringList left;
        for (const QString &line : readLines(stateFile(source))) {
            if (m_runner->state(line.section(QLatin1Char(' '), 0, 0)) != State::Done) {
                left << line;
            }
        }
        if (QFile f(stateFile(source)); !f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            return;
        } else if (!left.isEmpty()) {
            f.write((left.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
        }
        QStringList all;
        for (Source s : {Source::Repo, Source::Aur, Source::Flatpak}) {
            all += readLines(stateFile(s));
        }
        QFile combined(stateDir() + QStringLiteral("/last_updates_check"));
        if (combined.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            combined.write(all.isEmpty() ? QByteArray() : (all.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
        }
        if (all.isEmpty()) {
            QFile tray(stateDir() + QStringLiteral("/tray_icon"));
            QString icon;
            if (tray.open(QIODevice::ReadOnly | QIODevice::Text)) {
                icon = QString::fromUtf8(tray.readAll()).trimmed();
                tray.close();
            }
            // "cachy-update_updates-available-blue-cb" → "cachy-update-blue"
            static const QRegularExpression available(QStringLiteral("^(.+)_updates-available-([a-z]+)(-cb)?$"));
            const auto m = available.match(icon);
            if (m.hasMatch() && tray.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
                tray.write((m.captured(1) + QLatin1Char('-') + m.captured(2) + QLatin1Char('\n')).toUtf8());
            }
        }
    }

    UpdateRunner *m_runner;
    bool m_hasArchUpdate = false;
    bool m_checking = false;
    bool m_resultOk = false;
    QString m_message;
    QString m_result;
    Row *m_status;
    IconTile *m_icon;
    QPushButton *m_check;
    QPushButton *m_update;
    QPushButton *m_restart;
    QProgressBar *m_progress;
    QHash<Source, QLabel *> m_heading;
    QHash<Source, Card *> m_card;
    QLabel *m_doneHeading;
    Card *m_doneCard;
    QList<Package> m_installed;
    QHash<Source, QList<Package>> m_packages;
    QHash<QString, Row *> m_rows;
    Switch *m_timer;
    QFileSystemWatcher m_watcher;
};

SettingsPage *createSoftwareUpdatePage(QWidget *parent)
{
    return new SoftwareUpdatePage(parent);
}
