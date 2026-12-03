#include "binding.h"
#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KLocalizedString>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>

#include <cmath>

namespace
{
const QString rc = QStringLiteral("kscreenlockerrc");
const QString daemon = QStringLiteral("Daemon");

// The screen locker re-reads kscreenlockerrc when asked, as the Screen Locking KCM does.
Reload screenLocker()
{
    return Reloads::debounced([]() {
        QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.ScreenSaver"), QStringLiteral("/ScreenSaver"),
                                                                               QStringLiteral("org.kde.screensaver"), QStringLiteral("configure")));
    });
}

QString minutes(int m)
{
    return m >= 60 ? i18np("1 hour", "%1 hours", m / 60) : i18np("1 minute", "%1 minutes", m);
}
} // namespace

// Lock Screen: when the screen locks and how soon it asks for the password again
// (kscreenlockerrc, keys from kscreenlockersettings.kcfg).
class LockScreenPage : public SettingsPage
{
public:
    explicit LockScreenPage(QWidget *parent)
        : SettingsPage(parent)
    {
        const Reload reload = screenLocker();

        Card *lock = addCard();
        // One pop-up for Autolock + Timeout, like macOS's "when inactive" menus.
        m_after = lock->addPopup(i18n("Lock the screen when inactive"));
        m_after->addItem(i18n("Never"), 0);
        for (int m : {1, 2, 3, 5, 10, 15, 20, 30, 45, 60}) {
            m_after->addItem(i18n("After %1", minutes(m)), m);
        }
        connect(m_after, &QComboBox::activated, this, [this, reload](int i) {
            const int m = m_after->itemData(i).toInt();
            Cfg{rc, daemon, QStringLiteral("Autolock"), true}.write(m > 0);
            if (m > 0) {
                Cfg{rc, daemon, QStringLiteral("Timeout"), 5.0}.write(double(m));
            }
            reload();
        });

        Binding::bind(lock->addSwitch(i18n("Lock the screen after waking from sleep")), Cfg{rc, daemon, QStringLiteral("LockOnResume"), true}, reload);
        Binding::bind(lock->addSwitch(i18n("Lock the screen when you log in"), i18n("For automatic login: the password is still asked once")),
                      Cfg{rc, daemon, QStringLiteral("LockOnStart"), false}, reload);

        Card *password = addCard({}, i18n("Within this time after the screen locks, moving the mouse or pressing a key unlocks it without the password."));
        m_lockSwitch = password->addSwitch(i18n("Require password to unlock"), i18n("When off, the screen blanks but doesn't lock"));
        Binding::bind(m_lockSwitch, Cfg{rc, daemon, QStringLiteral("Lock"), true}, reload);
        m_grace = password->addPopup(i18n("Require password after the screen locks"));
        m_grace->addItem(i18n("Immediately"), 0);
        for (int s : {5, 10, 30, 60, 300}) {
            m_grace->addItem(s >= 60 ? i18n("After %1", minutes(s / 60)) : i18np("After 1 second", "After %1 seconds", s), s);
        }
        Binding::bind(m_grace, Cfg{rc, daemon, QStringLiteral("LockGrace"), 5}, reload);
        connect(m_lockSwitch, &Switch::toggled, m_grace, &QWidget::setEnabled);

        Card *more = addCard();
        more->addNavRow(QStringLiteral("preferences-desktop-wallpaper"), QColor(50, 173, 230), i18n("Lock screen wallpaper"), [this]() {
            Q_EMIT navigateRequested(QStringLiteral("wallpaper"));
        });
        more->addNavRow(QStringLiteral("battery-full-charging-symbolic"), QColor(52, 199, 89), i18n("Turn off the screen when inactive"), [this]() {
            Q_EMIT navigateRequested(QStringLiteral("energy"));
        });
        addStretch();
        activated();
    }

    void activated() override
    {
        const bool autolock = Cfg{rc, daemon, QStringLiteral("Autolock"), true}.read().toBool();
        const int timeout = int(std::lround(Cfg{rc, daemon, QStringLiteral("Timeout"), 5.0}.read().toDouble()));
        const int wanted = autolock ? timeout : 0;
        if (m_after->findData(wanted) < 0) {
            m_after->addItem(i18n("After %1", minutes(wanted)), wanted); // set elsewhere to an odd value
        }
        m_after->setCurrentData(wanted);
        m_grace->setEnabled(m_lockSwitch->isChecked());
    }

private:
    PopupButton *m_after;
    PopupButton *m_grace;
    Switch *m_lockSwitch;
};

LIQUID_SETTINGS_PAGE(LockScreenPage, [] {
    PageInfo i;
    i.id = QStringLiteral("lockscreen");
    i.name = i18n("Lock Screen");
    i.icon = QStringLiteral("system-lock-screen");
    i.tint = QColor(58, 58, 60);
    i.category = Category::System;
    i.order = 20;
    i.keywords = {i18n("Lock"), i18n("Screen locker"), i18n("Password"), i18n("Screen saver"), i18n("Inactive"), i18n("Idle"), i18n("Grace")};
    return i;
})
