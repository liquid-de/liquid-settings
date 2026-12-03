#include "energy.h"

#include "binding.h"
#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KLocalizedString>
#include <Solid/Battery>
#include <Solid/Device>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QRegularExpression>

namespace Energy
{
QString durationText(int seconds)
{
    if (seconds < 60) {
        return i18np("1 second", "%1 seconds", seconds);
    }
    const int minutes = seconds / 60;
    if (minutes < 60) {
        return i18np("1 minute", "%1 minutes", minutes);
    }
    const QString hours = i18np("1 hour", "%1 hours", minutes / 60);
    return minutes % 60 ? i18nc("1 hour 30 minutes", "%1 %2", hours, i18np("1 minute", "%1 minutes", minutes % 60)) : hours;
}
}

namespace
{
const QString rc = QStringLiteral("powerdevilrc");

// PowerDevil::PowerButtonAction (daemon/powerdevilenums.h).
enum Action : uint {
    NoAction = 0,
    Sleep = 1,
    Hibernate = 2,
    Shutdown = 8,
    PromptLogoutDialog = 16,
    LockScreen = 32,
    TurnOffScreen = 64,
};

// What the Energy Saving KCM does after saving: the daemon re-reads powerdevilrc.
Reload powerDevil()
{
    return Reloads::debounced([]() {
        QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(QStringLiteral("org.kde.Solid.PowerManagement"),
                                                                               QStringLiteral("/org/kde/Solid/PowerManagement"),
                                                                               QStringLiteral("org.kde.Solid.PowerManagement"), QStringLiteral("refreshStatus")));
    });
}

bool login1Can(const QString &what)
{
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                              QStringLiteral("org.freedesktop.login1.Manager"), what);
    const QDBusMessage reply = QDBusConnection::systemBus().call(msg, QDBus::Block, 1500);
    return reply.type() == QDBusMessage::ReplyMessage && reply.arguments().value(0).toString() == QLatin1String("yes");
}

bool hasPrimaryBattery()
{
    const auto devices = Solid::Device::listFromType(Solid::DeviceInterface::Battery);
    for (const Solid::Device &d : devices) {
        if (const auto *b = d.as<Solid::Battery>(); b && b->type() == Solid::Battery::PrimaryBattery) {
            return true;
        }
    }
    return false;
}

// Profiles power-profiles-daemon offers, in the order of the segmented control.
QStringList powerProfiles()
{
    const QString out = Sys::output(QStringLiteral("powerprofilesctl"), {QStringLiteral("list")}, 2000);
    static const QRegularExpression profile(QStringLiteral("^\\*?\\s*([a-z-]+):\\s*$"));
    QStringList found;
    for (const QString &line : out.split(QLatin1Char('\n'))) {
        if (const auto m = profile.match(line); m.hasMatch()) {
            found << m.captured(1);
        }
    }
    QStringList ordered;
    for (const QString &p : {QStringLiteral("power-saver"), QStringLiteral("balanced"), QStringLiteral("performance")}) {
        if (found.contains(p)) {
            ordered << p;
        }
    }
    return ordered;
}

QString profileName(const QString &id)
{
    if (id == QLatin1String("power-saver")) {
        return i18n("Power Saver");
    }
    if (id == QLatin1String("performance")) {
        return i18n("Performance");
    }
    return i18n("Balanced");
}
} // namespace

// Energy: screen dimming and turning off, sleep, the power button and power mode
// (PowerDevil's powerdevilrc per profile, power-profiles-daemon for the live mode).
class EnergyPage : public SettingsPage
{
public:
    explicit EnergyPage(QWidget *parent)
        : SettingsPage(parent)
        , m_reload(powerDevil())
    {
        m_canHibernate = login1Can(QStringLiteral("CanHibernate"));
        const bool battery = hasPrimaryBattery();

        addProfile(QStringLiteral("AC"), battery ? i18n("On Power Adapter") : QString());
        if (battery) {
            addProfile(QStringLiteral("Battery"), i18n("On Battery"));
        }

        Card *buttons = addCard(i18n("Power Button"));
        auto *power = buttons->addPopup(i18n("When the power button is pressed"));
        power->addItem(i18n("Show logout screen"), uint(PromptLogoutDialog));
        power->addItem(i18n("Sleep"), uint(Sleep));
        if (m_canHibernate) {
            power->addItem(i18n("Hibernate"), uint(Hibernate));
        }
        power->addItem(i18n("Shut down"), uint(Shutdown));
        power->addItem(i18n("Lock screen"), uint(LockScreen));
        power->addItem(i18n("Turn off screen"), uint(TurnOffScreen));
        power->addItem(i18n("Do nothing"), uint(NoAction));
        Binding::bind(power, Cfg{rc, QStringLiteral("AC/SuspendAndShutdown"), QStringLiteral("PowerButtonAction"), uint(PromptLogoutDialog)}, m_reload);
        if (m_canHibernate) {
            // PowerDevil::SleepMode
            auto *mode = buttons->addPopup(i18n("Sleep mode"), i18n("Hybrid sleep also saves to disk, in case power is lost"));
            mode->addItem(i18n("Standard sleep"), 1u);
            mode->addItem(i18n("Hybrid sleep"), 2u);
            mode->addItem(i18n("Sleep, then hibernate"), 3u);
            Binding::bind(mode, Cfg{rc, QStringLiteral("AC/SuspendAndShutdown"), QStringLiteral("SleepMode"), 1u}, m_reload);
        }

        // Power mode: applied live through power-profiles-daemon, and stored so PowerDevil
        // keeps it for this profile.
        m_profiles = powerProfiles();
        if (m_profiles.size() > 1) {
            Card *perf = addCard(i18n("Performance"), i18n("Power Saver lowers performance to save energy; Performance uses more energy and runs warmer."));
            QStringList names;
            for (const QString &p : std::as_const(m_profiles)) {
                names << profileName(p);
            }
            m_mode = new SegmentedControl(names);
            perf->addRow(i18n("Power mode"), m_mode);
            connect(m_mode, &SegmentedControl::activated, this, [this](int i) {
                const QString id = m_profiles.value(i);
                Sys::setProperty(QStringLiteral("net.hadess.PowerProfiles"), QStringLiteral("/net/hadess/PowerProfiles"), QStringLiteral("net.hadess.PowerProfiles"),
                                 QStringLiteral("ActiveProfile"), id, true);
                Cfg{rc, QStringLiteral("AC/Performance"), QStringLiteral("PowerProfile"), QString()}.write(id);
                m_reload();
            });
        }

        Card *more = addCard();
        more->addNavRow(QStringLiteral("system-lock-screen"), QColor(58, 58, 60), i18n("Lock Screen"), [this]() {
            Q_EMIT navigateRequested(QStringLiteral("lockscreen"));
        });
        addStretch();
        activated();
    }

    void activated() override
    {
        for (const auto &load : std::as_const(m_loaders)) {
            load();
        }
        if (m_mode) {
            const QString active = Sys::property(QStringLiteral("net.hadess.PowerProfiles"), QStringLiteral("/net/hadess/PowerProfiles"),
                                                 QStringLiteral("net.hadess.PowerProfiles"), QStringLiteral("ActiveProfile"), true)
                                       .toString();
            m_mode->setCurrentIndex(int(m_profiles.indexOf(active)));
        }
    }

private:
    // A "when inactive" pop-up: Never (the on/off key false, or action NoAction) or a time.
    void addIdlePopup(Card *card, const QString &label, const Cfg &enabled, const Cfg &seconds, const QList<int> &choices)
    {
        auto *popup = card->addPopup(label);
        popup->addItem(i18n("Never"), 0);
        for (int s : choices) {
            popup->addItem(i18n("After %1", Energy::durationText(s)), s);
        }
        const bool isAction = enabled.def.typeId() != QMetaType::Bool;
        m_loaders.append([popup, enabled, seconds, isAction]() {
            const bool on = isAction ? enabled.read().toUInt() != NoAction : enabled.read().toBool();
            const int s = on ? seconds.read().toInt() : 0;
            if (popup->findData(s) < 0) {
                popup->addItem(i18n("After %1", Energy::durationText(s)), s);
            }
            popup->setCurrentData(s);
        });
        connect(popup, &QComboBox::activated, this, [this, popup, enabled, seconds, isAction](int i) {
            const int s = popup->itemData(i).toInt();
            if (isAction) {
                // Keep Hibernate/Shut down if that was chosen elsewhere; Never is NoAction.
                const uint current = enabled.read().toUInt();
                enabled.write(s > 0 ? (current != NoAction ? current : uint(Sleep)) : uint(NoAction));
            } else {
                enabled.write(s > 0);
            }
            if (s > 0) {
                seconds.write(s);
            }
            m_reload();
        });
    }

    void addProfile(const QString &profile, const QString &heading)
    {
        // PowerDevil's defaults (daemon/powerdevilsettingsdefaults.cpp, desktop values).
        const bool ac = profile == QLatin1String("AC");
        const QString display = profile + QStringLiteral("/Display");
        const QString suspend = profile + QStringLiteral("/SuspendAndShutdown");

        Card *card = addCard(heading);
        addIdlePopup(card, i18n("Turn off the screen when inactive"), Cfg{rc, display, QStringLiteral("TurnOffDisplayWhenIdle"), true},
                     Cfg{rc, display, QStringLiteral("TurnOffDisplayIdleTimeoutSec"), ac ? 600 : 300},
                     {60, 120, 300, 600, 900, 1200, 1800, 2700, 3600, 7200, 10800});
        addIdlePopup(card, i18n("Dim the screen when inactive"), Cfg{rc, display, QStringLiteral("DimDisplayWhenIdle"), true},
                     Cfg{rc, display, QStringLiteral("DimDisplayIdleTimeoutSec"), ac ? 300 : 120}, {30, 60, 120, 300, 600, 900, 1800});
        auto *locked = card->addPopup(i18n("When locked, turn off the screen after"));
        for (int s : {10, 20, 30, 60, 120, 300}) {
            locked->addItem(Energy::durationText(s), s);
        }
        Binding::bind(locked, Cfg{rc, display, QStringLiteral("TurnOffDisplayIdleTimeoutWhenLockedSec"), 60}, m_reload);

        addIdlePopup(card, i18n("Put the computer to sleep when inactive"), Cfg{rc, suspend, QStringLiteral("AutoSuspendAction"), uint(Sleep)},
                     Cfg{rc, suspend, QStringLiteral("AutoSuspendIdleTimeoutSec"), ac ? 900 : 600},
                     {300, 600, 900, 1200, 1800, 2700, 3600, 7200, 10800});
    }

    Reload m_reload;
    bool m_canHibernate = false;
    QStringList m_profiles;
    SegmentedControl *m_mode = nullptr;
    QList<std::function<void()>> m_loaders;
};

LIQUID_SETTINGS_PAGE(EnergyPage, [] {
    PageInfo i;
    i.id = QStringLiteral("energy");
    i.name = i18n("Energy");
    i.icon = QStringLiteral("battery-full-charging-symbolic");
    i.tint = QColor(52, 199, 89);
    i.category = Category::System;
    i.order = 10;
    i.keywords = {i18n("Power"), i18n("Battery"), i18n("Sleep"), i18n("Suspend"), i18n("Hibernate"), i18n("Screen off"), i18n("Dim"),
                  i18n("Power button"), i18n("Power profile"), i18n("Performance"), i18n("Power saver"), QStringLiteral("PowerDevil")};
    return i;
})
