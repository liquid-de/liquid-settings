#include "controls.h"
#include "page.h"
#include "registry.h"
#include "system.h"

#include <KLocalizedString>

#include <Prison/Barcode>

#include <QApplication>
#include <QClipboard>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QVBoxLayout>

// TideDrop: a clipboard shared with your other devices and files sent to them, end-to-end
// encrypted through your own server. Everything here goes through the tidedropd daemon on
// D-Bus (org.kde.tidedrop /TideDrop); the daemon keeps the key in KWallet and its settings in
// tidedroprc. Hidden when tidedropd isn't installed.
namespace
{
const QString Service = QStringLiteral("org.kde.tidedrop");
const QString Path = QStringLiteral("/TideDrop");
const QColor Tint(48, 176, 199);

QDBusMessage daemonCall(const QString &method, const QVariantList &args = {})
{
    auto msg = QDBusMessage::createMethodCall(Service, Path, Service, method);
    msg.setArguments(args);
    return msg;
}

void setOption(const QString &key, const QVariant &value)
{
    QDBusConnection::sessionBus().asyncCall(daemonCall(QStringLiteral("SetOption"), {key, QVariant::fromValue(QDBusVariant(value))}));
}

// text as a QR code with a white margin all around, so phones read it on a dark page.
QPixmap qrPixmap(const QString &text, qreal dpr)
{
    auto qr = Prison::Barcode::create(Prison::QRCode);
    if (!qr || text.isEmpty())
        return {};
    qr->setData(text);
    const QImage img = qr->toImage(QSizeF(240, 240) * dpr);
    QImage framed(img.size() + QSize(32, 32) * dpr, QImage::Format_RGB32);
    framed.fill(Qt::white);
    QPainter(&framed).drawImage(QPointF(16 * dpr, 16 * dpr), img);
    QPixmap pm = QPixmap::fromImage(framed);
    pm.setDevicePixelRatio(dpr);
    return pm;
}

QString ago(qint64 ms)
{
    const qint64 s = std::max<qint64>(0, (QDateTime::currentMSecsSinceEpoch() - ms) / 1000);
    if (s < 60)
        return i18n("just now");
    if (s < 3600)
        return i18np("%1 minute ago", "%1 minutes ago", s / 60);
    if (s < 86400)
        return i18np("%1 hour ago", "%1 hours ago", s / 3600);
    return QLocale().toString(QDateTime::fromMSecsSinceEpoch(ms).date(), QLocale::ShortFormat);
}
}

// Forwards the daemon's Changed(what) signal (QDBusConnection::connect needs a slot).
class TideDropSignals : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
public Q_SLOTS:
    void changed(const QString &what)
    {
        Q_EMIT daemonChanged(what);
    }
Q_SIGNALS:
    void daemonChanged(const QString &what);
};

// Add Device: the pairing link as a QR code (for the iPhone's Camera) and as text.
class TideDropAddPage : public SettingsPage
{
public:
    explicit TideDropAddPage(QWidget *parent)
        : SettingsPage(parent)
    {
        setTitle(i18n("Add Device"));
        addHero(QStringLiteral("list-add"), Tint, i18n("Add Device"),
                i18n("On an iPhone, scan this code with the Camera and add the page to your Home Screen. On a computer, paste the link into "
                     "TideDrop's setup."));
        m_qr = new QLabel;
        m_qr->setAlignment(Qt::AlignCenter);
        addWidget(m_qr);
        Card *card = addCard({}, i18n("Anyone with this link can read what your devices share. Only open it on your own devices; to undo, "
                                      "remove the device it was used on."));
        m_copy = Controls::button(i18n("Copy Link"));
        card->addRow(i18n("Pairing link"), m_copy);
        connect(m_copy, &QPushButton::clicked, this, [this] {
            // Marked like a password, so clipboard history and TideDrop itself leave it alone.
            auto *mime = new QMimeData;
            mime->setText(m_link);
            mime->setData(QStringLiteral("x-kde-passwordManagerHint"), "secret");
            QApplication::clipboard()->setMimeData(mime);
            m_copy->setText(i18n("Copied"));
        });
        addStretch();
    }

    void activated() override
    {
        Sys::call(daemonCall(QStringLiteral("PairingLink")), this, [this](const QDBusMessage &reply) {
            m_link = reply.arguments().value(0).toString();
            m_copy->setEnabled(!m_link.isEmpty());
            m_copy->setText(i18n("Copy Link"));
            const QPixmap pm = qrPixmap(m_link, devicePixelRatioF());
            if (pm.isNull())
                m_qr->setText(i18n("TideDrop isn't set up on this computer."));
            else
                m_qr->setPixmap(pm);
        });
    }

private:
    QLabel *m_qr;
    QPushButton *m_copy;
    QString m_link;
};

class TideDropPage : public SettingsPage
{
public:
    explicit TideDropPage(QWidget *parent)
        : SettingsPage(parent)
        , m_signals(new TideDropSignals(this))
    {
        addHero(QStringLiteral("tidedrop-symbolic"), Tint, i18n("TideDrop"),
                i18n("Copy on one device, paste on another. Files go wherever you send them. Everything is end-to-end encrypted, and your "
                     "server deletes each item once your devices have it."));

        // ---- not set up
        // Pair with a phone that's already set up: it scans this code, then both show a PIN.
        m_phoneHeading = addHeading(i18n("Pair with Your Phone"));
        m_phone = addCard();
        m_phoneHelp = Controls::secondaryLabel(i18n("On your phone, open TideDrop, tap Add a Computer and scan this code."));
        m_phoneHelp->setWordWrap(true);
        m_phoneHelp->setAlignment(Qt::AlignCenter);
        m_phone->addWidget(m_phoneHelp, false);
        m_phoneQr = new QLabel;
        m_phoneQr->setAlignment(Qt::AlignCenter);
        m_phone->addWidget(m_phoneQr, false);
        m_phonePinHelp = new QLabel(i18n("Your phone now shows a PIN. Pair only if it's this one:"));
        m_phonePinHelp->setWordWrap(true);
        m_phonePinHelp->setAlignment(Qt::AlignCenter);
        m_phone->addWidget(m_phonePinHelp, false);
        m_phonePin = new QLabel;
        m_phonePin->setAlignment(Qt::AlignCenter);
        QFont big = m_phonePin->font();
        big.setPointSizeF(big.pointSizeF() * 2.6);
        big.setBold(true);
        big.setLetterSpacing(QFont::PercentageSpacing, 115);
        m_phonePin->setFont(big);
        m_phone->addWidget(m_phonePin, false);
        auto *different = Controls::button(i18n("It's Different"));
        auto *pair = Controls::button(i18n("Pair"), nullptr, true);
        m_phonePinButtons = new QWidget;
        auto *pinButtons = new QHBoxLayout(m_phonePinButtons);
        pinButtons->setContentsMargins(0, 0, 0, 0);
        pinButtons->addStretch();
        pinButtons->addWidget(different);
        pinButtons->addWidget(pair);
        pinButtons->addStretch();
        m_phone->addWidget(m_phonePinButtons, false);
        m_phoneStatus = Controls::secondaryLabel(QString());
        m_phoneStatus->setAlignment(Qt::AlignCenter);
        m_phoneStatus->setWordWrap(true);
        m_phone->addWidget(m_phoneStatus, false);
        m_phoneServer = Controls::field();
        m_phoneServer->setPlaceholderText(QStringLiteral("tidedrop.example.com"));
        m_phoneServer->setMinimumWidth(220);
        auto *showCode = Controls::button(i18n("Show Code"));
        m_phone->addRow(i18n("Server"), Controls::hbox({m_phoneServer, showCode}));
        connect(showCode, &QPushButton::clicked, this, [this] {
            startPhoneJoin(m_phoneServer->text().trimmed());
        });
        connect(m_phoneServer, &QLineEdit::returnPressed, showCode, &QPushButton::click);
        connect(pair, &QPushButton::clicked, this, [this] {
            // The code is used up either way; if joining fails, the page shows a new one.
            m_phoneJoinStarted = false;
            run(daemonCall(QStringLiteral("AcceptPhoneJoin")));
        });
        connect(different, &QPushButton::clicked, this, [this] {
            // Someone else may have answered the code first: throw their key away.
            startPhoneJoin(QString());
            m_message->setText(i18n("Nothing was set up. Scan the new code with your phone."));
            m_message->show();
        });

        m_joinHeading = addHeading(i18n("Join with a Link"));
        m_join = addCard({}, i18n("On a device that's already set up, choose Add Device in TideDrop and copy its link."));
        m_link = Controls::field();
        m_link->setPlaceholderText(QStringLiteral("https://…/#pair=…"));
        m_link->setMinimumWidth(260);
        m_join->addRow(i18n("Link"), m_link);
        auto *joinButton = Controls::button(i18n("Join"), nullptr, true);
        m_join->addRow(QString(), joinButton);
        connect(joinButton, &QPushButton::clicked, this, [this] {
            run(daemonCall(QStringLiteral("Join"), {m_link->text().trimmed()}));
        });

        m_createHeading = addHeading(i18n("First Device"));
        m_create = addCard({}, i18n("Setting up your first device creates your group on the server. The registration token is in the server's "
                                    "app.env."));
        m_server = Controls::field();
        m_server->setPlaceholderText(QStringLiteral("tidedrop.example.com"));
        m_server->setMinimumWidth(260);
        m_create->addRow(i18n("Server"), m_server);
        m_token = Controls::field();
        m_token->setEchoMode(QLineEdit::Password);
        m_create->addRow(i18n("Registration token"), m_token);
        auto *createButton = Controls::button(i18n("Set Up"));
        m_create->addRow(QString(), createButton);
        connect(createButton, &QPushButton::clicked, this, [this] {
            run(daemonCall(QStringLiteral("Create"), {m_server->text().trimmed(), m_token->text()}));
        });

        // ---- set up
        m_main = addCard();
        m_sync = m_main->addSwitch(i18n("Share clipboard"));
        m_main->rows().constLast()->setLeading(new IconTile(QStringLiteral("tidedrop-symbolic"), Tint, 28));
        m_state = m_main->addRow(QString());
        connect(m_sync, &Switch::toggled, this, [](bool on) {
            QDBusConnection::sessionBus().asyncCall(daemonCall(QStringLiteral("SetPaused"), {!on}));
        });

        m_autoHeading = addHeading(i18n("Share Automatically"));
        m_auto = addCard({}, i18n("Files are only sent when you choose to: drop them on TideDrop in the top bar, or use Send to TideDrop in "
                                  "Scouter or Dolphin. Passwords copied from 1Password, KeePassXC and other password managers are never "
                                  "shared."));
        m_text = m_auto->addSwitch(i18n("Copied text"));
        connect(m_text, &Switch::toggled, this, [](bool on) {
            setOption(QStringLiteral("SyncText"), on);
        });
        m_images = m_auto->addSwitch(i18n("Copied images"));
        connect(m_images, &Switch::toggled, this, [](bool on) {
            setOption(QStringLiteral("SyncImages"), on);
        });
        m_maxImage = m_auto->addPopup(i18n("Largest image"));
        for (int mb : {5, 10, 25, 50, 100})
            m_maxImage->addItem(i18n("%1 MB", mb), mb);
        connect(m_maxImage, &QComboBox::activated, this, [this](int i) {
            setOption(QStringLiteral("MaxImageMB"), m_maxImage->itemData(i));
        });

        m_devicesHeading = addHeading(i18n("Devices"));
        m_devices = addCard();

        m_thisHeading = addHeading(i18n("This Device"));
        m_this = addCard();
        m_name = Controls::field();
        m_name->setMinimumWidth(220);
        m_this->addRow(i18n("Name"), m_name);
        connect(m_name, &QLineEdit::editingFinished, this, [this] {
            const QString name = m_name->text().trimmed();
            if (!name.isEmpty() && name != m_status.value(QStringLiteral("deviceName")).toString())
                setOption(QStringLiteral("DeviceName"), name);
        });
        m_folder = Controls::button(QString());
        m_this->addRow(i18n("Save received files in"), m_folder);
        connect(m_folder, &QPushButton::clicked, this, [this] {
            const QString dir = QFileDialog::getExistingDirectory(this, i18n("Save Received Files In"), m_status.value(QStringLiteral("downloadDir")).toString());
            if (!dir.isEmpty())
                setOption(QStringLiteral("DownloadDir"), dir);
        });
        m_recent = m_this->addPopup(i18n("Recent items to keep"), i18n("Only in memory, never on disk"));
        for (int n : {0, 5, 10, 20, 50})
            m_recent->addItem(n == 0 ? i18n("None") : QString::number(n), n);
        connect(m_recent, &QComboBox::activated, this, [this](int i) {
            setOption(QStringLiteral("RecentCount"), m_recent->itemData(i));
        });
        m_tray = m_this->addSwitch(i18n("Tray icon"), i18n("When the Liquid Shell top bar isn't running"));
        connect(m_tray, &Switch::toggled, this, [](bool on) {
            setOption(QStringLiteral("ShowTrayIcon"), on);
        });

        m_serverHeading = addHeading(i18n("Server"));
        m_serverCard = addCard({}, i18n("The server only ever sees encrypted data. Leaving makes this device forget the key; your other devices "
                                        "keep working."));
        m_serverInfo = m_serverCard->addInfo(i18n("Address"), QString());
        auto *leave = Controls::button(i18n("Leave…"));
        m_serverCard->addRow(i18n("Stop using TideDrop on this device"), leave);
        connect(leave, &QPushButton::clicked, this, [this] {
            if (QMessageBox::question(this, i18n("Leave TideDrop"),
                                      i18n("This device stops sharing a clipboard with your other devices and forgets the key. To come back, "
                                           "add it again from another device."))
                == QMessageBox::Yes)
                run(daemonCall(QStringLiteral("Leave")));
        });

        m_message = addFootnote(QString());
        m_message->hide();
        addStretch();

        auto bus = QDBusConnection::sessionBus();
        bus.connect(Service, Path, Service, QStringLiteral("Changed"), m_signals, SLOT(changed(QString)));
        connect(m_signals, &TideDropSignals::daemonChanged, this, [this](const QString &what) {
            if (what == QLatin1String("status") || what == QLatin1String("devices"))
                refresh();
            else if (what == QLatin1String("phonejoin"))
                refreshPhoneJoin();
        });
        auto *watcher = new QDBusServiceWatcher(Service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this] {
            refresh();
        });
        // Start the daemon if it isn't running (D-Bus activation), except in autotests.
        if (!QStandardPaths::isTestModeEnabled() && !bus.interface()->isServiceRegistered(Service))
            bus.interface()->startService(Service);
        showMode();
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        return id == QLatin1String("add") ? new TideDropAddPage(this) : nullptr;
    }

    void activated() override
    {
        refresh();
    }

    ~TideDropPage() override
    {
        if (m_phoneJoinStarted)
            QDBusConnection::sessionBus().asyncCall(daemonCall(QStringLiteral("CancelPhoneJoin")));
    }

protected:
    void hideEvent(QHideEvent *e) override
    {
        // The code is only good while it's on screen. (The daemon also drops it when this app quits.)
        if (m_phoneJoinStarted) {
            m_phoneJoinStarted = false;
            QDBusConnection::sessionBus().asyncCall(daemonCall(QStringLiteral("CancelPhoneJoin")));
        }
        SettingsPage::hideEvent(e);
    }
    void showEvent(QShowEvent *e) override
    {
        SettingsPage::showEvent(e);
        showMode();
    }

private:
    // Shows a new code; an empty server means the one the daemon used last (or its default).
    void startPhoneJoin(const QString &server)
    {
        m_message->hide();
        m_phoneJoinStarted = true;
        Sys::call(daemonCall(QStringLiteral("StartPhoneJoin"), {server}), this, [this](const QDBusMessage &reply) {
            const QJsonObject r = QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).object();
            const QString error = reply.type() == QDBusMessage::ErrorMessage ? i18n("TideDrop on this computer is too old to pair with a phone.")
                                                                             : r.value(QStringLiteral("error")).toString();
            if (!error.isEmpty()) {
                m_phoneStatus->setText(error);
                m_phoneQr->hide();
                m_phoneHelp->hide();
            }
            refreshPhoneJoin();
        });
    }

    void refreshPhoneJoin()
    {
        Sys::call(daemonCall(QStringLiteral("PhoneJoinStatus")), this, [this](const QDBusMessage &reply) {
            if (reply.type() == QDBusMessage::ErrorMessage)
                return;
            const QJsonObject j = QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).object();
            const QString state = j.value(QStringLiteral("state")).toString();
            const bool waiting = state == QLatin1String("waiting");
            const bool needPin = state == QLatin1String("needpin");
            const QString link = j.value(QStringLiteral("link")).toString();
            if (waiting && link != m_phoneLink) {
                m_phoneLink = link;
                m_phoneQr->setPixmap(qrPixmap(link, devicePixelRatioF()));
            }
            m_phoneQr->setVisible(waiting);
            m_phoneHelp->setVisible(waiting);
            for (QWidget *w : std::initializer_list<QWidget *>{m_phonePinHelp, m_phonePin, m_phonePinButtons})
                w->setVisible(needPin);
            const QString pin = j.value(QStringLiteral("pin")).toString();
            m_phonePin->setText(pin.size() == 6 ? pin.left(3) + QLatin1Char(' ') + pin.mid(3) : pin);
            m_phoneStatus->setText(waiting ? i18n("Waiting for your phone…")
                                           : state == QLatin1String("failed") ? j.value(QStringLiteral("error")).toString()
                                                                              : QString());
            if (!m_phoneServer->hasFocus())
                m_phoneServer->setText(j.value(QStringLiteral("server")).toString());
            if (state == QLatin1String("idle") && m_phoneJoinStarted && isVisible() && !configured())
                startPhoneJoin(QString()); // the code went away (the daemon restarted, say): show a new one
        });
    }

    bool configured() const
    {
        return m_status.value(QStringLiteral("configured")).toBool();
    }

    void refresh()
    {
        Sys::call(daemonCall(QStringLiteral("Status")), this, [this](const QDBusMessage &reply) {
            if (reply.type() == QDBusMessage::ErrorMessage) {
                m_status = {};
                m_running = false;
            } else {
                m_status = QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).object();
                m_running = true;
            }
            showMode();
            if (configured())
                fetchDevices();
        });
    }

    void fetchDevices()
    {
        Sys::call(daemonCall(QStringLiteral("Devices")), this, [this](const QDBusMessage &reply) {
            if (reply.type() == QDBusMessage::ErrorMessage)
                return;
            m_deviceList = QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).array();
            rebuildDevices();
        });
    }

    void showMode()
    {
        const bool setUp = m_running && configured();
        const bool needsSetup = m_running && !configured() && m_status.value(QStringLiteral("state")).toString() != QLatin1String("loading");
        for (QWidget *w : std::initializer_list<QWidget *>{m_phoneHeading, m_phone, m_joinHeading, m_join, m_createHeading, m_create})
            w->setVisible(needsSetup);
        // Straight away, so opening this page and scanning is all it takes.
        if (needsSetup && isVisible() && !m_phoneJoinStarted)
            startPhoneJoin(QString());
        for (QWidget *w : std::initializer_list<QWidget *>{m_autoHeading, m_auto, m_devicesHeading, m_devices, m_thisHeading, m_this,
                                                           m_serverHeading, m_serverCard})
            w->setVisible(setUp);
        m_main->setVisible(setUp || !m_running || !needsSetup);
        m_sync->setEnabled(setUp);

        if (!m_running) {
            m_state->setText(i18n("TideDrop isn't running. It starts at login."));
            return;
        }
        const QString error = m_status.value(QStringLiteral("error")).toString();
        m_state->setText(m_status.value(QStringLiteral("statusText")).toString());
        m_state->setSubtitle(m_status.value(QStringLiteral("state")).toString() == QLatin1String("error") ? QString() : error);
        if (!setUp)
            return;
        m_sync->setCheckedSilently(!m_status.value(QStringLiteral("paused")).toBool());
        m_text->setCheckedSilently(m_status.value(QStringLiteral("syncText")).toBool(true));
        m_images->setCheckedSilently(m_status.value(QStringLiteral("syncImages")).toBool(true));
        m_maxImage->setCurrentData(m_status.value(QStringLiteral("maxImageMB")).toInt(25), true);
        m_recent->setCurrentData(m_status.value(QStringLiteral("recentCount")).toInt(20), true);
        m_tray->setCheckedSilently(m_status.value(QStringLiteral("showTrayIcon")).toBool(true));
        if (!m_name->hasFocus())
            m_name->setText(m_status.value(QStringLiteral("deviceName")).toString());
        m_folder->setText(QDir(m_status.value(QStringLiteral("downloadDir")).toString()).dirName());
        m_folder->setToolTip(m_status.value(QStringLiteral("downloadDir")).toString());
        m_serverInfo->setText(m_status.value(QStringLiteral("server")).toString());
    }

    void rebuildDevices()
    {
        m_devices->clear();
        for (const auto &v : std::as_const(m_deviceList)) {
            const QJsonObject d = v.toObject();
            const QString id = d.value(QStringLiteral("id")).toString();
            const QString name = d.value(QStringLiteral("name")).toString();
            const bool self = d.value(QStringLiteral("self")).toBool();
            const QString subtitle = self ? i18n("This device")
                : d.value(QStringLiteral("online")).toBool() ? i18n("Online")
                                                             : i18n("Last seen %1", ago(qint64(d.value(QStringLiteral("lastSeen")).toDouble())));
            Row *row = m_devices->addRow(name, nullptr, subtitle);
            const bool phone = name.contains(QRegularExpression(QStringLiteral("iphone|ipad|phone|android"), QRegularExpression::CaseInsensitiveOption));
            row->setLeading(new IconTile(phone ? QStringLiteral("smartphone") : QStringLiteral("computer"), QColor(142, 142, 147), 24));
            if (self)
                continue;
            auto *remove = Controls::button(i18n("Remove…"));
            row->setTrailing(remove);
            connect(remove, &QPushButton::clicked, this, [this, id, name, row] {
                if (QMessageBox::question(this, i18n("Remove Device"),
                                          i18n("Remove “%1”? Your other devices switch to a new key, so it can't read anything shared from now on.",
                                               name))
                    != QMessageBox::Yes)
                    return;
                row->setSubtitle(i18n("Removing…"));
                run(daemonCall(QStringLiteral("RemoveDevice"), {id}));
            });
        }
        m_devices->addNavRow(QStringLiteral("list-add"), Tint, i18n("Add Device…"), [this] {
            openSubPage(QStringLiteral("add"));
        });
    }

    // A daemon call that answers with an error message (empty on success).
    void run(QDBusMessage msg)
    {
        m_message->hide();
        setEnabled(false);
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 60'000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            setEnabled(true);
            const QDBusMessage reply = w->reply();
            const QString error = reply.type() == QDBusMessage::ErrorMessage ? reply.errorMessage() : reply.arguments().value(0).toString();
            if (!error.isEmpty()) {
                m_message->setText(error);
                m_message->show();
            } else {
                m_link->clear();
                m_token->clear();
            }
            refresh();
        });
    }

    TideDropSignals *m_signals;
    QJsonObject m_status;
    QJsonArray m_deviceList;
    bool m_running = false;

    QLabel *m_phoneHeading, *m_phoneHelp, *m_phoneQr, *m_phonePinHelp, *m_phonePin, *m_phoneStatus;
    QWidget *m_phonePinButtons;
    QLineEdit *m_phoneServer;
    QString m_phoneLink;
    bool m_phoneJoinStarted = false;
    Card *m_phone;
    QLabel *m_joinHeading, *m_createHeading, *m_autoHeading, *m_devicesHeading, *m_thisHeading, *m_serverHeading;
    Card *m_join, *m_create, *m_main, *m_auto, *m_devices, *m_this, *m_serverCard;
    QLineEdit *m_link, *m_server, *m_token, *m_name;
    Switch *m_sync, *m_text, *m_images, *m_tray;
    PopupButton *m_maxImage, *m_recent;
    QPushButton *m_folder;
    Row *m_state;
    QLabel *m_serverInfo;
    QLabel *m_message;
};

LIQUID_SETTINGS_PAGE(TideDropPage, [] {
    PageInfo i;
    i.id = QStringLiteral("tidedrop");
    i.name = i18n("TideDrop");
    i.icon = QStringLiteral("tidedrop-symbolic");
    i.tint = Tint;
    i.category = Category::Connectivity;
    i.order = 40;
    i.keywords = {i18n("Clipboard"), i18n("Share"), i18n("Send Files"), i18n("AirDrop"), i18n("iPhone"), i18n("Sync")};
    i.subPages = {{QStringLiteral("add"), i18n("Add Device"), QStringLiteral("list-add"), Tint, {i18n("Pair"), i18n("QR Code"), i18n("iPhone")}}};
    i.available = [] {
        return !QStandardPaths::findExecutable(QStringLiteral("tidedropd")).isEmpty();
    };
    return i;
})

#include "tidedrop.moc"
