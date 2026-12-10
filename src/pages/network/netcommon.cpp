#include "netcommon.h"
#include "connectioneditor.h"

#include "controls.h"
#include "page.h"

#include <KLocalizedString>

#include <NetworkManagerQt/Connection>
#include <NetworkManagerQt/ConnectionSettings>
#include <NetworkManagerQt/IpConfig>
#include <NetworkManagerQt/Manager>
#include <NetworkManagerQt/Settings>
#include <NetworkManagerQt/WiredDevice>
#include <NetworkManagerQt/WirelessDevice>
#include <NetworkManagerQt/WirelessSetting>


namespace Net
{
QString stateText(NetworkManager::ActiveConnection::State state)
{
    switch (state) {
    case NetworkManager::ActiveConnection::Activated:
        return i18n("Connected");
    case NetworkManager::ActiveConnection::Activating:
        return i18n("Connecting…");
    case NetworkManager::ActiveConnection::Deactivating:
        return i18n("Disconnecting…");
    default:
        return i18n("Not connected");
    }
}

void addDetails(Card *card, const NetworkManager::ActiveConnection::Ptr &active)
{
    if (!active) {
        return;
    }
    const NetworkManager::IpConfig v4 = active->ipV4Config();
    const NetworkManager::IpConfig v6 = active->ipV6Config();
    QStringList v4addr, v6addr;
    for (const auto &a : v4.addresses()) {
        v4addr << a.ip().toString();
    }
    for (const auto &a : v6.addresses()) {
        if (!a.ip().isLinkLocal()) {
            v6addr << a.ip().toString();
        }
    }
    if (!v4addr.isEmpty()) {
        card->addInfo(i18n("IP address"), v4addr.join(QStringLiteral(", ")));
    }
    if (!v4.gateway().isEmpty()) {
        card->addInfo(i18n("Router"), v4.gateway());
    }
    if (!v6addr.isEmpty()) {
        card->addInfo(i18n("IPv6 address"), v6addr.join(QStringLiteral("\n")));
    }
    QStringList dns;
    for (const QHostAddress &h : v4.nameservers() + v6.nameservers()) {
        dns << h.toString();
    }
    if (!dns.isEmpty()) {
        card->addInfo(i18n("DNS servers"), dns.join(QStringLiteral(", ")));
    }
    for (const QString &uni : active->devices()) {
        const NetworkManager::Device::Ptr d = NetworkManager::findNetworkInterface(uni);
        if (!d) {
            continue;
        }
        card->addInfo(i18n("Interface"), d->interfaceName());
        if (auto w = d.objectCast<NetworkManager::WirelessDevice>()) {
            card->addInfo(i18n("Hardware address"), w->hardwareAddress());
            if (const auto ap = w->activeAccessPoint()) {
                card->addInfo(i18n("Signal"), QStringLiteral("%1 %").arg(ap->signalStrength()));
                card->addInfo(i18n("Channel"), ap->frequency() > 4900 ? i18n("%1 MHz (5 GHz)", ap->frequency()) : i18n("%1 MHz (2.4 GHz)", ap->frequency()));
                card->addInfo(i18n("Speed"), i18n("%1 Mbit/s", w->bitRate() / 1000));
            }
        } else if (auto e = d.objectCast<NetworkManager::WiredDevice>()) {
            card->addInfo(i18n("Hardware address"), e->hardwareAddress());
            if (e->bitRate() > 0) {
                card->addInfo(i18n("Speed"), i18n("%1 Mbit/s", e->bitRate() / 1000));
            }
        }
    }
}

class DetailsPage : public SettingsPage
{
public:
    DetailsPage(const QString &uuid, QWidget *parent)
        : SettingsPage(parent)
        , m_uuid(uuid)
    {
        m_details = addCard();
        m_options = addCard();
        m_editor = new ConnectionEditor(uuid, this);
        auto *forget = Controls::button(i18n("Forget This Network…"));
        auto *row = Controls::hbox({forget});
        static_cast<QBoxLayout *>(row->layout())->insertStretch(0);
        addWidget(row);
        connect(forget, &QPushButton::clicked, this, [this]() {
            if (auto c = NetworkManager::findConnectionByUuid(m_uuid)) {
                c->remove();
            }
            Q_EMIT navigateRequested(path().section(QLatin1Char('/'), 0, 0));
        });
        addStretch();
        connect(NetworkManager::notifier(), &NetworkManager::Notifier::activeConnectionsChanged, this, &DetailsPage::activated);
    }

    // Single-setting changes apply right away (keeping stored secrets intact).
    void change(std::function<void(const NetworkManager::ConnectionSettings::Ptr &)> mutate)
    {
        updateConnection(NetworkManager::findConnectionByUuid(m_uuid), std::move(mutate), this);
    }

    void activated() override
    {
        m_details->clear();
        m_options->clear();
        const auto connection = NetworkManager::findConnectionByUuid(m_uuid);
        if (!connection) {
            m_details->addRow(i18n("This network was forgotten"));
            return;
        }
        setTitle(connection->name());
        NetworkManager::ActiveConnection::Ptr active;
        for (const auto &a : NetworkManager::activeConnections()) {
            if (a->uuid() == m_uuid) {
                active = a;
            }
        }
        m_details->addInfo(i18n("Status"), active ? stateText(active->state()) : stateText(NetworkManager::ActiveConnection::Deactivated));
        addDetails(m_details, active);

        const auto settings = connection->settings();
        auto *autojoin = m_options->addSwitch(i18n("Auto-join"), i18n("Connect automatically when this network is available"));
        autojoin->setCheckedSilently(settings->autoconnect());
        connect(autojoin, &Switch::toggled, this, [this](bool on) {
            change([on](const NetworkManager::ConnectionSettings::Ptr &s) {
                s->setAutoconnect(on);
            });
        });
        auto *metered = m_options->addSwitch(i18n("Limit data use"), i18n("Treat as a metered connection, so apps can postpone large downloads"));
        metered->setCheckedSilently(settings->metered() == NetworkManager::ConnectionSettings::MeteredYes);
        connect(metered, &Switch::toggled, this, [this](bool on) {
            change([on](const NetworkManager::ConnectionSettings::Ptr &s) {
                s->setMetered(on ? NetworkManager::ConnectionSettings::MeteredYes : NetworkManager::ConnectionSettings::MeteredNo);
            });
        });
        if (const auto wifi = settings->setting(NetworkManager::Setting::Wireless).staticCast<NetworkManager::WirelessSetting>();
            settings->connectionType() == NetworkManager::ConnectionSettings::Wireless && wifi) {
            // NetworkManager's cloned-mac-address: what the network sees as this computer's address.
            auto *mac = m_options->addPopup(i18n("Private Wi-Fi address"), i18n("Use a different hardware address on this network, so it can't track you"));
            mac->addItem(i18n("System default"), QString());
            mac->addItem(i18n("Off"), QStringLiteral("permanent"));
            mac->addItem(i18n("Fixed"), QStringLiteral("stable"));
            mac->addItem(i18n("Rotating"), QStringLiteral("random"));
            mac->setCurrentData(wifi->assignedMacAddress(), true);
            connect(mac, &QComboBox::activated, this, [this, mac]() {
                const QString value = mac->currentData().toString();
                change([value](const NetworkManager::ConnectionSettings::Ptr &s) {
                    s->setting(NetworkManager::Setting::Wireless).staticCast<NetworkManager::WirelessSetting>()->setAssignedMacAddress(value);
                });
            });
        }
        if (active) {
            auto *disconnect = Controls::button(i18n("Disconnect"));
            m_options->addRow(i18n("Connection"), disconnect);
            const QString path = active->path();
            connect(disconnect, &QPushButton::clicked, this, [path]() {
                NetworkManager::deactivateConnection(path);
            });
        }
        m_editor->reload();
    }

private:
    QString m_uuid;
    Card *m_details;
    Card *m_options;
    ConnectionEditor *m_editor;
};

SettingsPage *createDetailsPage(const QString &uuid, QWidget *parent)
{
    if (!NetworkManager::findConnectionByUuid(uuid)) {
        return nullptr;
    }
    return new DetailsPage(uuid, parent);
}
}
