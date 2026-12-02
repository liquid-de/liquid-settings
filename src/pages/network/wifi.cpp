#include "netcommon.h"

#include "controls.h"
#include "registry.h"
#include "theme/icons.h"
#include "theme/theme.h"

#include <KLocalizedString>

#include <NetworkManagerQt/Connection>
#include <NetworkManagerQt/ConnectionSettings>
#include <NetworkManagerQt/Manager>
#include <NetworkManagerQt/Settings>
#include <NetworkManagerQt/Utils>
#include <NetworkManagerQt/WirelessDevice>
#include <NetworkManagerQt/WirelessSecuritySetting>
#include <NetworkManagerQt/WirelessSetting>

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
} // namespace

// Wi-Fi: on/off, the current network, known and other networks. Passwords are asked for by
// Plasma's network agent, so they never pass through this app.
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
        default:
            m_message->setText(i18n("“%1” uses enterprise security. Connect to it from the network icon in the top bar, which can ask for a certificate and user name.", ssid));
            return;
        }
        NetworkManager::addAndActivateConnection(settings->toMap(), dev->uni(), ap ? ap->uni() : QString());
    }

    Switch *m_toggle;
    Row *m_current;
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
