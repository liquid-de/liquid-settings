#include "binding.h"
#include "controls.h"
#include "registry.h"

#include <KApplicationTrader>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KService>
#include <KSharedConfig>

#include <QDateTime>
#include <QIcon>

namespace
{
const QString rc = QStringLiteral("plasmanotifyrc");

QString appGroup(const QString &desktopEntry)
{
    return QStringLiteral("Applications/") + desktopEntry;
}

// Apps that send notifications: the ones Plasma has already seen plus those that declare it.
QList<KService::Ptr> notifyingApps()
{
    QList<KService::Ptr> out;
    QSet<QString> seen;
    auto add = [&](const KService::Ptr &s) {
        if (s && !s->noDisplay() && !seen.contains(s->desktopEntryName())) {
            seen.insert(s->desktopEntryName());
            out << s;
        }
    };
    const KConfigGroup apps = KSharedConfig::openConfig(rc, KConfig::NoGlobals)->group(QStringLiteral("Applications"));
    for (const QString &id : apps.groupList()) {
        add(KService::serviceByDesktopName(id));
    }
    const auto declared = KApplicationTrader::query([](const KService::Ptr &s) {
        return s->property<bool>(QStringLiteral("X-GNOME-UsesNotifications")) || s->property<bool>(QStringLiteral("X-KDE-UsesNotifications"));
    });
    for (const auto &s : declared) {
        add(s);
    }
    std::sort(out.begin(), out.end(), [](const auto &a, const auto &b) {
        return a->name().localeAwareCompare(b->name()) < 0;
    });
    return out;
}

class AppPage : public SettingsPage
{
public:
    AppPage(const KService::Ptr &app, QWidget *parent)
        : SettingsPage(parent)
    {
        setTitle(app->name());
        Card *card = addCard();
        Row *head = card->addRow(app->name(), nullptr, app->comment());
        auto *icon = new QLabel;
        icon->setPixmap(QIcon::fromTheme(app->icon(), QIcon::fromTheme(QStringLiteral("application-x-executable"))).pixmap(32, 32));
        head->setLeading(icon);
        const QString group = appGroup(app->desktopEntryName());
        auto *popups = card->addSwitch(i18n("Show pop-ups"));
        Binding::bind(popups, Cfg{rc, group, QStringLiteral("ShowPopups"), true});
        auto *dnd = card->addSwitch(i18n("Show pop-ups in Do Not Disturb"));
        Binding::bind(dnd, Cfg{rc, group, QStringLiteral("ShowPopupsInDndMode"), false});
        auto *history = card->addSwitch(i18n("Keep in notification history"));
        Binding::bind(history, Cfg{rc, group, QStringLiteral("ShowInHistory"), true});
        auto *badges = card->addSwitch(i18n("Badge app icon"), i18n("Show the number of unread notifications on its dock icon"));
        Binding::bind(badges, Cfg{rc, group, QStringLiteral("ShowBadges"), true});
        addStretch();
    }
};
} // namespace

// Notifications: Do Not Disturb, where pop-ups appear and for how long, and per-app settings.
class NotificationsPage : public SettingsPage
{
public:
    explicit NotificationsPage(QWidget *parent)
        : SettingsPage(parent)
    {
        Card *dndCard = addCard(i18n("Do Not Disturb"));
        m_dnd = dndCard->addPopup(i18n("Do Not Disturb"));
        m_dnd->addItem(i18n("Off"), 0);
        m_dnd->addItem(i18n("For 1 hour"), 1);
        m_dnd->addItem(i18n("Until tomorrow morning"), 2);
        m_dnd->addItem(i18n("Until I turn it off"), 3);
        connect(m_dnd, &PopupButton::activated, this, [this]() {
            const QDateTime now = QDateTime::currentDateTime();
            QDateTime until;
            switch (m_dnd->currentData().toInt()) {
            case 1:
                until = now.addSecs(3600);
                break;
            case 2:
                until = QDateTime(now.date().addDays(1), QTime(8, 0));
                break;
            case 3:
                // What Plasma's own "until manually disabled" stores.
                until = QDateTime(QDate(2100, 12, 31), QTime(0, 0));
                break;
            }
            const Cfg cfg{rc, QStringLiteral("DoNotDisturb"), QStringLiteral("Until"), QDateTime()};
            if (until.isValid()) {
                cfg.write(until);
            } else {
                cfg.reset();
            }
            m_dndUntil->setText(untilText());
        });
        m_dndUntil = Controls::secondaryLabel(QString());
        dndCard->addWidget(m_dndUntil, false);
        auto *mirrored = dndCard->addSwitch(i18n("When screens are mirrored"), i18n("Turn on Do Not Disturb automatically, e.g. while presenting"));
        Binding::bind(mirrored, Cfg{rc, QStringLiteral("DoNotDisturb"), QStringLiteral("WhenScreensMirrored"), true});
        auto *sharing = dndCard->addSwitch(i18n("When sharing the screen"));
        Binding::bind(sharing, Cfg{rc, QStringLiteral("DoNotDisturb"), QStringLiteral("WhenScreenSharing"), true});
        auto *fullscreen = dndCard->addSwitch(i18n("When a full-screen app is in front"));
        Binding::bind(fullscreen, Cfg{rc, QStringLiteral("DoNotDisturb"), QStringLiteral("WhenFullscreen"), false});
        auto *muted = dndCard->addSwitch(i18n("Mute notification sounds"));
        Binding::bind(muted, Cfg{rc, QStringLiteral("DoNotDisturb"), QStringLiteral("NotificationSoundsMuted"), false});

        Card *popups = addCard(i18n("Pop-ups"));
        auto *position = popups->addPopup(i18n("Position"));
        position->addItem(i18n("Near the notification icon"), 0);
        position->addItem(i18n("Top left"), 1);
        position->addItem(i18n("Top center"), 2);
        position->addItem(i18n("Top right"), 3);
        position->addItem(i18n("Bottom left"), 4);
        position->addItem(i18n("Bottom center"), 5);
        position->addItem(i18n("Bottom right"), 6);
        Binding::bind(position, Cfg{rc, QStringLiteral("Notifications"), QStringLiteral("PopupPosition"), 0});
        auto *timeout = popups->addSlider(i18n("Hide after"), 2, 30);
        timeout->setFormatter([](int s) {
            return i18np("1 second", "%1 seconds", s);
        });
        Binding::bind(timeout, Cfg{rc, QStringLiteral("Notifications"), QStringLiteral("PopupTimeout"), 5000}, {}, 0.001);
        auto *low = popups->addSwitch(i18n("Show low-priority notifications"));
        Binding::bind(low, Cfg{rc, QStringLiteral("Notifications"), QStringLiteral("LowPriorityPopups"), true});
        auto *critical = popups->addSwitch(i18n("Show critical notifications in Do Not Disturb"));
        Binding::bind(critical, Cfg{rc, QStringLiteral("Notifications"), QStringLiteral("CriticalInDndMode"), true});
        auto *jobs = popups->addSwitch(i18n("Show progress of file transfers and other jobs"));
        Binding::bind(jobs, Cfg{rc, QStringLiteral("Jobs"), QStringLiteral("InNotifications"), true});
        auto *badges = popups->addSwitch(i18n("Show badges on dock icons"));
        Binding::bind(badges, Cfg{rc, QStringLiteral("Badges"), QStringLiteral("InTaskManager"), true});

        m_apps = addCard(i18n("Application Notifications"));
        addStretch();
    }

    void activated() override
    {
        // DND state changes from the tray while we're open.
        const QDateTime until = Cfg{rc, QStringLiteral("DoNotDisturb"), QStringLiteral("Until"), QDateTime()}.read().toDateTime();
        const QDateTime now = QDateTime::currentDateTime();
        int index = 0;
        if (until.isValid() && until > now) {
            index = until.date().year() >= 2100 ? 3 : (until <= now.addSecs(3600) ? 1 : 2);
        }
        m_dnd->setCurrentIndex(index);
        m_dndUntil->setText(untilText());
        m_dndUntil->setVisible(index == 1 || index == 2);

        m_apps->clear();
        for (const KService::Ptr &app : notifyingApps()) {
            const QString id = app->desktopEntryName();
            Row *row = m_apps->addNavRow(QString(), QColor(), app->name(), [this, id]() {
                openSubPage(id);
            });
            auto *icon = new QLabel;
            icon->setPixmap(QIcon::fromTheme(app->icon(), QIcon::fromTheme(QStringLiteral("application-x-executable"))).pixmap(24, 24));
            row->setLeading(icon);
            if (!Cfg{rc, appGroup(id), QStringLiteral("ShowPopups"), true}.read().toBool()) {
                row->setSubtitle(i18n("Pop-ups off"));
            }
        }
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        const KService::Ptr app = KService::serviceByDesktopName(id);
        return app ? new AppPage(app, this) : nullptr;
    }

private:
    QString untilText() const
    {
        const QDateTime until = Cfg{rc, QStringLiteral("DoNotDisturb"), QStringLiteral("Until"), QDateTime()}.read().toDateTime();
        if (!until.isValid() || until <= QDateTime::currentDateTime() || until.date().year() >= 2100) {
            return {};
        }
        return i18n("On until %1", QLocale().toString(until, QLocale::ShortFormat));
    }

    PopupButton *m_dnd;
    QLabel *m_dndUntil;
    Card *m_apps;
};

LIQUID_SETTINGS_PAGE(NotificationsPage, [] {
    PageInfo i;
    i.id = QStringLiteral("notifications");
    i.name = i18n("Notifications");
    i.icon = QStringLiteral("notifications");
    i.tint = QColor(255, 59, 48);
    i.category = Category::Notifications;
    i.order = 0;
    i.keywords = {i18n("Do Not Disturb"), i18n("Focus"), i18n("Pop-ups"), i18n("Banners"), i18n("Badges"), i18n("Alerts")};
    return i;
})
