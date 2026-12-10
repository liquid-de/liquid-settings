#include "netcommon.h"
#include "connectioneditor.h"

#include "controls.h"
#include "registry.h"
#include "theme/icons.h"
#include "theme/theme.h"

#include <KLocalizedString>

#include <NetworkManagerQt/Connection>
#include <NetworkManagerQt/ConnectionSettings>
#include <NetworkManagerQt/Manager>
#include <NetworkManagerQt/Security8021xSetting>
#include <NetworkManagerQt/Settings>
#include <NetworkManagerQt/Utils>
#include <NetworkManagerQt/WirelessDevice>
#include <NetworkManagerQt/WirelessSecuritySetting>
#include <NetworkManagerQt/WirelessSetting>

#include <QDBusPendingCallWatcher>
#include <QTimer>
#include <QUuid>

namespace
{
NetworkManager::WirelessDevice::Ptr wifiDevice()
{
    for (const NetworkManager::Device::Ptr &d : NetworkManager::networkInterfaces()) {
        if (d->type() == NetworkManager::Device::Wifi) {
            return d.objectCast<NetworkManager::WirelessDevice>();
        }
    }
    return {};
}

QString signalIcon(int strength)
{
    if (strength >= 75) {
        return QStringLiteral("network-wireless-signal-excellent");
    }
    if (strength >= 50) {
        return QStringLiteral("network-wireless-signal-good");
    }
    if (strength >= 25) {
        return QStringLiteral("network-wireless-signal-ok");
    }
    return QStringLiteral("network-wireless-signal-weak");
}

// Saved Wi-Fi connection for an SSID, if any.
NetworkManager::Connection::Ptr savedFor(const QString &ssid)
{
    for (const NetworkManager::Connection::Ptr &c : NetworkManager::listConnections()) {
        const auto s = c->settings();
        if (s->connectionType() != NetworkManager::ConnectionSettings::Wireless) {
            continue;
        }
        const auto w = s->setting(NetworkManager::Setting::Wireless).staticCast<NetworkManager::WirelessSetting>();
        if (w && QString::fromUtf8(w->ssid()) == ssid) {
            return c;
        }
    }
    return {};
}
QList<NetworkManager::Connection::Ptr> savedWifiConnections()
{
    QList<NetworkManager::Connection::Ptr> out;
    for (const NetworkManager::Connection::Ptr &c : NetworkManager::listConnections()) {
        if (c->settings()->connectionType() == NetworkManager::ConnectionSettings::Wireless) {
            out << c;
        }
    }
    std::sort(out.begin(), out.end(), [](const auto &a, const auto &b) {
        return a->name().localeAwareCompare(b->name()) < 0;
    });
    return out;
}
} // namespace

// Every saved Wi-Fi network, in range or not; each opens its settings.
class KnownNetworksPage : public SettingsPage
{
public:
    explicit KnownNetworksPage(QWidget *parent)
        : SettingsPage(parent)
    {
        setTitle(i18n("Known Networks"));
        m_list = addCard(QString(), i18n("Networks this computer has joined. Open one to change its password, security or IP settings, or to forget it."));
        addStretch();
        m_rebuild.setSingleShot(true);
        m_rebuild.setInterval(300);
        connect(&m_rebuild, &QTimer::timeout, this, &KnownNetworksPage::activated);
        connect(NetworkManager::settingsNotifier(), &NetworkManager::SettingsNotifier::connectionAdded, &m_rebuild, qOverload<>(&QTimer::start));
        connect(NetworkManager::settingsNotifier(), &NetworkManager::SettingsNotifier::connectionRemoved, &m_rebuild, qOverload<>(&QTimer::start));
    }

    void activated() override
    {
        m_list->clear();
        for (const NetworkManager::Connection::Ptr &c : savedWifiConnections()) {
            const auto s = c->settings();
            const QString uuid = s->uuid();
            m_list->addNavRow(QStringLiteral("network-wireless"), QColor(0, 122, 255), c->name(), [this, uuid]() {
                openSubPage(uuid);
            }, s->autoconnect() ? QString() : i18n("Doesn't join automatically"));
        }
        if (m_list->isEmpty()) {
            m_list->addRow(i18n("No known networks"))->setEnabled(false);
        }
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        return Net::createDetailsPage(id, this);
    }

private:
    Card *m_list;
    QTimer m_rebuild;
};

// Wi-Fi: on/off, the current network, known and other networks. Joining asks for passwords
// through Plasma's network agent; a network's own page edits its saved settings.
class WifiPage : public SettingsPage
{
public:
    explicit WifiPage(QWidget *parent)
        : SettingsPage(parent)
    {
        Card *top = addCard();
        m_toggle = top->addSwitch(i18n("Wi-Fi"));
        if (Row *r = top->rows().constLast()) {
            r->setLeading(new IconTile(QStringLiteral("network-wireless"), QColor(0, 122, 255), 28));
        }
        connect(m_toggle, &Switch::toggled, this, [](bool on) {
            NetworkManager::setWirelessEnabled(on);
        });
        m_current = top->addRow(QString());
        m_current->setNavigation(true);
        connect(m_current, &Row::clicked, this, [this]() {
            if (!m_currentUuid.isEmpty()) {
                openSubPage(m_currentUuid);
            }
        });

        m_knownHeading = addHeading(i18n("Known Networks"));
        m_known = addCard();
        m_otherHeading = addHeading(i18n("Other Networks"));
        m_other = addCard();
        Card *more = addCard();
        more->addNavRow(QStringLiteral("network-wireless"), QColor(142, 142, 147), i18n("Known Networks"), [this]() {
            openSubPage(QStringLiteral("known"));
        });
        m_message = addFootnote(QString());
        addStretch();

        m_rebuild.setSingleShot(true);
        m_rebuild.setInterval(300);
        connect(&m_rebuild, &QTimer::timeout, this, &WifiPage::rebuild);
        auto *n = NetworkManager::notifier();
        connect(n, &NetworkManager::Notifier::wirelessEnabledChanged, &m_rebuild, qOverload<>(&QTimer::start));
        connect(n, &NetworkManager::Notifier::activeConnectionsChanged, &m_rebuild, qOverload<>(&QTimer::start));
        connect(NetworkManager::settingsNotifier(), &NetworkManager::SettingsNotifier::connectionAdded, &m_rebuild, qOverload<>(&QTimer::start));
        connect(NetworkManager::settingsNotifier(), &NetworkManager::SettingsNotifier::connectionRemoved, &m_rebuild, qOverload<>(&QTimer::start));
        connect(NetworkManager::settingsNotifier(), &NetworkManager::SettingsNotifier::connectionAdded, this, [this]() {
            // An enterprise profile made by join(): open it once NetworkManager lists it.
            if (!m_openWhenAdded.isEmpty() && NetworkManager::findConnectionByUuid(m_openWhenAdded)) {
                openSubPage(std::exchange(m_openWhenAdded, QString()));
            }
        });
        if (auto dev = wifiDevice()) {
            connect(dev.data(), &NetworkManager::WirelessDevice::networkAppeared, &m_rebuild, qOverload<>(&QTimer::start));
            connect(dev.data(), &NetworkManager::WirelessDevice::networkDisappeared, &m_rebuild, qOverload<>(&QTimer::start));
            connect(dev.data(), &NetworkManager::Device::stateChanged, &m_rebuild, qOverload<>(&QTimer::start));
        }
    }

    void activated() override
    {
        if (auto dev = wifiDevice()) {
            dev->requestScan();
        }
        rebuild();
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        if (id == QLatin1String("known")) {
            return new KnownNetworksPage(this);
        }
        return Net::createDetailsPage(id, this);
    }

private:
    void rebuild()
    {
        const auto dev = wifiDevice();
        const bool enabled = NetworkManager::isWirelessEnabled();
        m_toggle->setCheckedSilently(enabled);
        m_toggle->setEnabled(dev && NetworkManager::isWirelessHardwareEnabled());
        m_known->clear();
        m_other->clear();
        m_currentUuid.clear();

        const bool show = dev && enabled;
        m_known->setVisible(show);
        m_other->setVisible(show);
        m_knownHeading->setVisible(show);
        m_otherHeading->setVisible(show);
        if (!dev) {
            m_current->setText(i18n("No Wi-Fi hardware found"));
            m_current->setSubtitle(QString());
            m_current->setNavigation(false);
            return;
        }
        if (!enabled) {
            m_current->setText(i18n("Wi-Fi is off"));
            m_current->setSubtitle(QString());
            m_current->setNavigation(false);
            return;
        }

        const auto active = dev->activeConnection();
        const QString activeSsid = dev->activeAccessPoint() ? dev->activeAccessPoint()->ssid() : QString();
        if (active) {
            m_currentUuid = active->uuid();
            m_current->setText(active->id());
            m_current->setSubtitle(Net::stateText(active->state()));
            m_current->setLeading(signalTile(dev->activeAccessPoint() ? dev->activeAccessPoint()->signalStrength() : 0));
            m_current->setNavigation(true);
            m_current->show();
        } else {
            m_current->setText(i18n("Not connected"));
            m_current->setSubtitle(QString());
            m_current->setLeading(nullptr);
            m_current->setNavigation(false);
        }

        auto networks = dev->networks();
        std::sort(networks.begin(), networks.end(), [](const auto &a, const auto &b) {
            return a->signalStrength() > b->signalStrength();
        });
        for (const NetworkManager::WirelessNetwork::Ptr &net : std::as_const(networks)) {
            if (net->ssid().isEmpty() || net->ssid() == activeSsid) {
                continue;
            }
            const auto saved = savedFor(net->ssid());
            Card *card = saved ? m_known : m_other;
            const auto ap = net->referenceAccessPoint();
            const bool secured = ap && (ap->capabilities() & NetworkManager::AccessPoint::Privacy || ap->wpaFlags() || ap->rsnFlags());
            Row *row = card->addRow(net->ssid());
            row->setLeading(signalTile(net->signalStrength()));
            auto *connectButton = Controls::button(i18n("Connect"));
            QList<QWidget *> trailing;
            if (secured) {
                auto *lock = new QLabel;
                lock->setPixmap(Icons::tinted(Icons::glyph(QStringLiteral("object-locked")), Theme::self()->secondaryText(), 14, devicePixelRatioF()));
                trailing << lock;
            }
            trailing << connectButton;
            if (saved) {
                auto *info = new ChevronButton;
                info->setToolTip(i18n("Network settings"));
                const QString uuid = saved->uuid();
                connect(info, &ChevronButton::clicked, this, [this, uuid]() {
                    openSubPage(uuid);
                });
                trailing << info;
            }
            row->setTrailing(Controls::hbox(trailing));
            const QString ssid = net->ssid();
            connect(connectButton, &QPushButton::clicked, this, [this, ssid, row]() {
                row->setSubtitle(i18n("Connecting…"));
                join(ssid);
            });
        }
        if (m_known->isEmpty()) {
            m_known->hide();
            m_knownHeading->hide();
        }
        if (m_other->isEmpty()) {
            m_other->addRow(i18n("Searching for networks…"))->setEnabled(false);
        }
    }

    IconTile *signalTile(int strength)
    {
        return new IconTile(signalIcon(strength), QColor(), 20);
    }

    void join(const QString &ssid)
    {
        const auto dev = wifiDevice();
        const auto net = dev ? dev->findNetwork(ssid) : NetworkManager::WirelessNetwork::Ptr();
        if (!net) {
            return;
        }
        const auto ap = net->referenceAccessPoint();
        if (const auto saved = savedFor(ssid)) {
            NetworkManager::activateConnection(saved->path(), dev->uni(), ap ? ap->uni() : QString());
            return;
        }
        // New network: a connection with the right security type and no secret. NetworkManager
        // then asks the session's secret agent (Plasma's) for the password.
        NetworkManager::ConnectionSettings::Ptr settings(new NetworkManager::ConnectionSettings(NetworkManager::ConnectionSettings::Wireless));
        settings->setId(ssid);
        settings->setUuid(QUuid::createUuid().toString(QUuid::WithoutBraces));
        auto wireless = settings->setting(NetworkManager::Setting::Wireless).staticCast<NetworkManager::WirelessSetting>();
        wireless->setSsid(ssid.toUtf8());
        wireless->setInitialized(true);
        const auto type = ap ? NetworkManager::findBestWirelessSecurity(dev->wirelessCapabilities(), true, false, ap->capabilities(), ap->wpaFlags(), ap->rsnFlags())
                             : NetworkManager::NoneSecurity;
        auto security = settings->setting(NetworkManager::Setting::WirelessSecurity).staticCast<NetworkManager::WirelessSecuritySetting>();
        switch (type) {
        case NetworkManager::NoneSecurity:
            break;
        case NetworkManager::OWE:
            security->setKeyMgmt(NetworkManager::WirelessSecuritySetting::OWE);
            security->setInitialized(true);
            break;
        case NetworkManager::SAE:
            security->setKeyMgmt(NetworkManager::WirelessSecuritySetting::SAE);
            security->setInitialized(true);
            break;
        case NetworkManager::WpaPsk:
        case NetworkManager::Wpa2Psk:
            security->setKeyMgmt(NetworkManager::WirelessSecuritySetting::WpaPsk);
            security->setInitialized(true);
            break;
        case NetworkManager::StaticWep:
            security->setKeyMgmt(NetworkManager::WirelessSecuritySetting::Wep);
            security->setInitialized(true);
            break;
        case NetworkManager::WpaEap:
        case NetworkManager::Wpa2Eap:
            joinEnterprise(settings);
            return;
        default:
            m_message->setText(i18n("“%1” uses a security type this page can't set up. Connect to it from the network icon in the top bar.", ssid));
            return;
        }
        NetworkManager::addAndActivateConnection(settings->toMap(), dev->uni(), ap ? ap->uni() : QString());
    }

    // Enterprise (802.1X) networks need a user name and often a certificate before the first
    // connection: save a profile without connecting and open its settings to fill those in.
    void joinEnterprise(const NetworkManager::ConnectionSettings::Ptr &settings)
    {
        settings->setAutoconnect(false); // turned on by the first Join
        auto security = settings->setting(NetworkManager::Setting::WirelessSecurity).staticCast<NetworkManager::WirelessSecuritySetting>();
        security->setKeyMgmt(NetworkManager::WirelessSecuritySetting::WpaEap);
        security->setInitialized(true);
        auto x = settings->setting(NetworkManager::Setting::Security8021x).staticCast<NetworkManager::Security8021xSetting>();
        x->setEapMethods({NetworkManager::Security8021xSetting::EapMethodPeap});
        x->setPhase2AuthMethod(NetworkManager::Security8021xSetting::AuthMethodMschapv2);
        x->setSystemCaCertificates(true);
        x->setPasswordFlags(NetworkManager::Setting::AgentOwned); // stored by Plasma's agent in KWallet
        x->setInitialized(true);
        const QString uuid = settings->uuid();
        const QString ssid = settings->id();
        auto *watcher = new QDBusPendingCallWatcher(NetworkManager::addConnection(settings->toMap()), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, uuid, ssid]() {
            watcher->deleteLater();
            const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
            if (reply.isError()) {
                m_message->setText(i18n("Couldn't add “%1”: %2", ssid, reply.error().message()));
                return;
            }
            Net::markNewConnection(uuid);
            m_message->setText(i18n("“%1” uses enterprise security. Enter your user name and password, then choose Join.", ssid));
            if (NetworkManager::findConnectionByUuid(uuid)) {
                openSubPage(uuid);
            } else {
                m_openWhenAdded = uuid;
            }
        });
    }

    Switch *m_toggle;
    Row *m_current;
    QString m_openWhenAdded;
    QString m_currentUuid;
    QLabel *m_knownHeading;
    Card *m_known;
    QLabel *m_otherHeading;
    Card *m_other;
    QLabel *m_message;
    QTimer m_rebuild;
};

LIQUID_SETTINGS_PAGE(WifiPage, [] {
    PageInfo i;
    i.id = QStringLiteral("wifi");
    i.name = i18n("Wi-Fi");
    i.icon = QStringLiteral("network-wireless");
    i.tint = QColor(0, 122, 255);
    i.category = Category::Connectivity;
    i.order = 0;
    i.keywords = {i18n("Wireless"), QStringLiteral("WLAN"), i18n("Hotspot"), i18n("Password"), QStringLiteral("SSID")};
    i.available = [] {
        return bool(wifiDevice());
    };
    return i;
})
