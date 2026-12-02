#include "controls.h"
#include "registry.h"

#include <KLocalizedString>

#include <BluezQt/Adapter>
#include <BluezQt/Battery>
#include <BluezQt/Device>
#include <BluezQt/InitManagerJob>
#include <BluezQt/Manager>
#include <BluezQt/PendingCall>

#include <QDir>
#include <QStandardPaths>
#include <QTimer>

namespace
{
QString deviceIcon(const BluezQt::DevicePtr &d)
{
    switch (d->type()) {
    case BluezQt::Device::Phone:
        return QStringLiteral("smartphone");
    case BluezQt::Device::Computer:
        return QStringLiteral("computer");
    case BluezQt::Device::Headset:
    case BluezQt::Device::Headphones:
        return QStringLiteral("audio-headphones");
    case BluezQt::Device::AudioVideo:
        return QStringLiteral("audio-speakers");
    case BluezQt::Device::Keyboard:
        return QStringLiteral("input-keyboard");
    case BluezQt::Device::Mouse:
        return QStringLiteral("input-mouse");
    case BluezQt::Device::Joypad:
        return QStringLiteral("input-gaming");
    case BluezQt::Device::Tablet:
        return QStringLiteral("input-tablet");
    case BluezQt::Device::Printer:
        return QStringLiteral("printer");
    case BluezQt::Device::Camera:
        return QStringLiteral("camera-photo");
    default:
        return QStringLiteral("network-bluetooth");
    }
}
} // namespace

// Bluetooth: power, this computer's name, paired devices and nearby devices. Pairing codes are
// shown by Plasma's Bluetooth agent (bluedevil), like when pairing from the system tray.
class BluetoothPage : public SettingsPage
{
public:
    explicit BluetoothPage(QWidget *parent)
        : SettingsPage(parent)
        , m_manager(new BluezQt::Manager(this))
    {
        Card *top = addCard();
        m_toggle = top->addSwitch(i18n("Bluetooth"));
        top->rows().constLast()->setLeading(new IconTile(QStringLiteral("network-bluetooth"), QColor(0, 122, 255), 28));
        m_state = top->addRow(QString());
        connect(m_toggle, &Switch::toggled, this, [this](bool on) {
            if (m_manager->isBluetoothBlocked() && on) {
                m_manager->setBluetoothBlocked(false);
            }
            if (auto a = m_manager->usableAdapter() ? m_manager->usableAdapter() : firstAdapter()) {
                a->setPowered(on);
            }
        });

        m_pairedHeading = addHeading(i18n("My Devices"));
        m_paired = addCard();
        m_nearbyHeading = addHeading(i18n("Nearby Devices"));
        m_nearby = addCard();
        m_message = addFootnote(QString());
        addStretch();

        m_rebuild.setSingleShot(true);
        m_rebuild.setInterval(200);
        connect(&m_rebuild, &QTimer::timeout, this, &BluetoothPage::rebuild);
        auto queue = [this]() {
            m_rebuild.start();
        };
        connect(m_manager, &BluezQt::Manager::deviceAdded, this, queue);
        connect(m_manager, &BluezQt::Manager::deviceRemoved, this, queue);
        connect(m_manager, &BluezQt::Manager::deviceChanged, this, queue);
        connect(m_manager, &BluezQt::Manager::adapterChanged, this, queue);
        connect(m_manager, &BluezQt::Manager::usableAdapterChanged, this, queue);
        connect(m_manager, &BluezQt::Manager::bluetoothBlockedChanged, this, queue);

        auto *job = m_manager->init();
        connect(job, &BluezQt::InitManagerJob::result, this, [this]() {
            rebuild();
            startDiscovery();
        });
        job->start();
    }

    ~BluetoothPage() override
    {
        if (auto a = firstAdapter(); a && m_discovering) {
            a->stopDiscovery();
        }
    }

    void activated() override
    {
        startDiscovery();
    }

private:
    BluezQt::AdapterPtr firstAdapter() const
    {
        const auto all = m_manager->adapters();
        return all.isEmpty() ? BluezQt::AdapterPtr() : all.constFirst();
    }

    void startDiscovery()
    {
        auto a = firstAdapter();
        // Autotests create every page; they shouldn't make the real adapter scan.
        if (!a || !a->isPowered() || m_discovering || QStandardPaths::isTestModeEnabled()) {
            return;
        }
        a->startDiscovery();
        m_discovering = true;
        // Discovery drains power and slows other radios; macOS stops scanning when you leave too.
        QTimer::singleShot(60000, this, [this]() {
            if (auto a = firstAdapter(); a && m_discovering) {
                a->stopDiscovery();
            }
            m_discovering = false;
        });
    }

    void rebuild()
    {
        m_paired->clear();
        m_nearby->clear();
        const auto adapter = firstAdapter();
        const bool powered = adapter && adapter->isPowered() && !m_manager->isBluetoothBlocked();
        m_toggle->setCheckedSilently(powered);
        m_toggle->setEnabled(bool(adapter));
        m_pairedHeading->setVisible(powered);
        m_paired->setVisible(powered);
        m_nearbyHeading->setVisible(powered);
        m_nearby->setVisible(powered);
        if (!adapter) {
            m_state->setText(m_manager->isOperational() ? i18n("No Bluetooth adapter found") : i18n("The Bluetooth service isn't running"));
            return;
        }
        m_state->setText(powered ? i18n("Now discoverable as “%1”.", adapter->name()) : i18n("Bluetooth is off"));
        if (!powered) {
            return;
        }
        if (!m_discovering) {
            startDiscovery();
        }

        auto devices = adapter->devices();
        std::sort(devices.begin(), devices.end(), [](const auto &a, const auto &b) {
            if (a->isConnected() != b->isConnected()) {
                return a->isConnected();
            }
            return a->friendlyName().localeAwareCompare(b->friendlyName()) < 0;
        });
        for (const BluezQt::DevicePtr &d : std::as_const(devices)) {
            if (d->isPaired()) {
                addPaired(d);
            } else if (!d->name().isEmpty() && d->rssi() > -100) {
                addNearby(d);
            }
        }
        if (m_paired->isEmpty()) {
            m_paired->addRow(i18n("No devices"))->setEnabled(false);
        }
        if (m_nearby->isEmpty()) {
            m_nearby->addRow(i18n("Searching…"))->setEnabled(false);
        }
    }

    void addPaired(const BluezQt::DevicePtr &d)
    {
        QString status = d->isConnected() ? i18n("Connected") : i18n("Not Connected");
        if (const auto battery = d->battery()) {
            status += QStringLiteral(" · ") + i18n("Battery %1 %", battery->percentage());
        }
        Row *row = m_paired->addRow(d->friendlyName(), nullptr, status);
        row->setLeading(new IconTile(deviceIcon(d), QColor(142, 142, 147), 24));
        auto *toggle = Controls::button(d->isConnected() ? i18n("Disconnect") : i18n("Connect"));
        auto *forget = Controls::button(i18n("Forget"));
        row->setTrailing(Controls::hbox({toggle, forget}));
        connect(toggle, &QPushButton::clicked, this, [this, d, row]() {
            row->setSubtitle(d->isConnected() ? i18n("Disconnecting…") : i18n("Connecting…"));
            watch(d->isConnected() ? d->disconnectFromDevice() : d->connectToDevice(), d->friendlyName());
        });
        connect(forget, &QPushButton::clicked, this, [this, d]() {
            if (auto a = firstAdapter()) {
                watch(a->removeDevice(d), d->friendlyName());
            }
        });
    }

    void addNearby(const BluezQt::DevicePtr &d)
    {
        Row *row = m_nearby->addRow(d->friendlyName());
        row->setLeading(new IconTile(deviceIcon(d), QColor(142, 142, 147), 24));
        auto *connectButton = Controls::button(i18n("Connect"));
        row->setTrailing(connectButton);
        connect(connectButton, &QPushButton::clicked, this, [this, d, row]() {
            row->setSubtitle(i18n("Pairing…"));
            auto *call = d->pair();
            connect(call, &BluezQt::PendingCall::finished, this, [this, d](BluezQt::PendingCall *c) {
                if (c->error()) {
                    m_message->setText(i18n("Couldn't pair with “%1”: %2", d->friendlyName(), c->errorText()));
                    m_rebuild.start();
                    return;
                }
                d->setTrusted(true);
                watch(d->connectToDevice(), d->friendlyName());
            });
        });
    }

    void watch(BluezQt::PendingCall *call, const QString &name)
    {
        m_message->clear();
        connect(call, &BluezQt::PendingCall::finished, this, [this, name](BluezQt::PendingCall *c) {
            if (c->error()) {
                m_message->setText(i18n("“%1”: %2", name, c->errorText()));
            }
            m_rebuild.start();
        });
    }

    BluezQt::Manager *m_manager;
    Switch *m_toggle;
    Row *m_state;
    QLabel *m_pairedHeading;
    Card *m_paired;
    QLabel *m_nearbyHeading;
    Card *m_nearby;
    QLabel *m_message;
    QTimer m_rebuild;
    bool m_discovering = false;
};

LIQUID_SETTINGS_PAGE(BluetoothPage, [] {
    PageInfo i;
    i.id = QStringLiteral("bluetooth");
    i.name = i18n("Bluetooth");
    i.icon = QStringLiteral("network-bluetooth");
    i.tint = QColor(0, 122, 255);
    i.category = Category::Connectivity;
    i.order = 10;
    i.keywords = {i18n("Headphones"), i18n("Pair"), i18n("Keyboard"), i18n("Mouse"), i18n("Controller")};
    i.available = [] {
        return !QDir(QStringLiteral("/sys/class/bluetooth")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty();
    };
    return i;
})
