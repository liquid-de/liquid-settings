#include "netcommon.h"

#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KLocalizedString>

#include <NetworkManagerQt/Connection>
#include <NetworkManagerQt/ConnectionSettings>
#include <NetworkManagerQt/Manager>
#include <NetworkManagerQt/Settings>
#include <NetworkManagerQt/VpnSetting>

#include <QTimer>

// Network: wired interfaces and VPNs (Wi-Fi has its own page). Each connection opens the same
// details page Wi-Fi uses. New VPNs are imported/edited with Plasma's connection editor.
class NetworkPage : public SettingsPage
{
public:
    explicit NetworkPage(QWidget *parent)
        : SettingsPage(parent)
    {
        m_status = addCard();
        m_wiredHeading = addHeading(i18n("Ethernet"));
        m_wired = addCard();
        addHeading(i18n("VPN"));
        m_vpn = addCard();
        auto *editor = Controls::button(i18n("Advanced…"));
        auto *row = Controls::hbox({editor});
        static_cast<QBoxLayout *>(row->layout())->insertStretch(0);
        addWidget(row);
        connect(editor, &QPushButton::clicked, this, []() {
            Sys::runDetached(QStringLiteral("kde-nm-connection-editor"));
        });
        editor->setVisible(Sys::hasProgram(QStringLiteral("kde-nm-connection-editor")));
        addStretch();

        m_rebuild.setSingleShot(true);
        m_rebuild.setInterval(300);
        connect(&m_rebuild, &QTimer::timeout, this, &NetworkPage::rebuild);
        auto queue = [this]() {
            m_rebuild.start();
        };
        connect(NetworkManager::notifier(), &NetworkManager::Notifier::activeConnectionsChanged, this, queue);
        connect(NetworkManager::notifier(), &NetworkManager::Notifier::connectivityChanged, this, queue);
        connect(NetworkManager::settingsNotifier(), &NetworkManager::SettingsNotifier::connectionAdded, this, queue);
        connect(NetworkManager::settingsNotifier(), &NetworkManager::SettingsNotifier::connectionRemoved, this, queue);
    }

    void activated() override
    {
        rebuild();
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        return Net::createDetailsPage(id, this);
    }

private:
    NetworkManager::ActiveConnection::Ptr activeFor(const QString &uuid) const
    {
        for (const auto &a : NetworkManager::activeConnections()) {
            if (a->uuid() == uuid) {
                return a;
            }
        }
        return {};
    }

    void rebuild()
    {
        m_status->clear();
        m_wired->clear();
        m_vpn->clear();

        const auto primary = NetworkManager::primaryConnection();
        const auto connectivity = NetworkManager::connectivity();
        QColor dot = QColor(52, 199, 89);
        QString text = i18n("Connected to the internet");
        if (connectivity == NetworkManager::Portal) {
            dot = QColor(255, 159, 10);
            text = i18n("Sign-in required (captive portal)");
        } else if (connectivity == NetworkManager::Limited) {
            dot = QColor(255, 159, 10);
            text = i18n("Limited connectivity");
        } else if (connectivity != NetworkManager::Full) {
            dot = QColor(255, 69, 58);
            text = i18n("Not connected");
        }
        m_status->addRow(primary ? primary->id() : i18n("Internet"), Controls::status(text, dot));

        for (const NetworkManager::Device::Ptr &d : NetworkManager::networkInterfaces()) {
            if (d->type() != NetworkManager::Device::Ethernet) {
                continue;
            }
            const auto active = d->activeConnection();
            const QString subtitle = active ? Net::stateText(active->state())
                                            : (d->state() == NetworkManager::Device::Unavailable ? i18n("Cable unplugged") : i18n("Not connected"));
            const QString uuid = active ? active->uuid() : QString();
            Row *row = m_wired->addNavRow(QStringLiteral("network-wired"), QColor(0, 122, 255), active ? active->id() : d->interfaceName(),
                                          [this, uuid]() {
                                              if (!uuid.isEmpty()) {
                                                  openSubPage(uuid);
                                              }
                                          },
                                          subtitle);
            row->setNavigation(bool(active));
        }
        m_wired->setVisible(!m_wired->isEmpty());
        m_wiredHeading->setVisible(!m_wired->isEmpty());

        for (const NetworkManager::Connection::Ptr &c : NetworkManager::listConnections()) {
            const auto s = c->settings();
            if (s->connectionType() != NetworkManager::ConnectionSettings::Vpn && s->connectionType() != NetworkManager::ConnectionSettings::WireGuard) {
                continue;
            }
            const auto active = activeFor(s->uuid());
            Row *row = m_vpn->addRow(s->id(), nullptr, active ? Net::stateText(active->state()) : i18n("Not connected"));
            row->setLeading(new IconTile(QStringLiteral("network-vpn"), QColor(0, 122, 255), 24));
            auto *sw = new Switch;
            sw->setCheckedSilently(bool(active));
            row->setTrailing(sw);
            const QString uuid = s->uuid();
            const QString path = c->path();
            connect(sw, &Switch::toggled, this, [this, uuid, path](bool on) {
                if (on) {
                    NetworkManager::activateConnection(path, QString(), QString());
                } else if (const auto a = activeFor(uuid)) {
                    NetworkManager::deactivateConnection(a->path());
                }
            });
        }
        if (m_vpn->isEmpty()) {
            m_vpn->addRow(i18n("No VPN configurations"))->setEnabled(false);
        }
    }

    Card *m_status;
    QLabel *m_wiredHeading;
    Card *m_wired;
    Card *m_vpn;
    QTimer m_rebuild;
};

LIQUID_SETTINGS_PAGE(NetworkPage, [] {
    PageInfo i;
    i.id = QStringLiteral("network");
    i.name = i18n("Network");
    i.icon = QStringLiteral("network-wired");
    i.tint = QColor(0, 122, 255);
    i.category = Category::Connectivity;
    i.order = 20;
    i.keywords = {i18n("Ethernet"), QStringLiteral("VPN"), QStringLiteral("WireGuard"), i18n("IP address"), QStringLiteral("DNS"), i18n("Router")};
    return i;
})
