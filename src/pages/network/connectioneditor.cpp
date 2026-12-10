#include "connectioneditor.h"

#include "controls.h"
#include "page.h"

#include <KLocalizedString>

#include <NetworkManagerQt/Ipv4Setting>
#include <NetworkManagerQt/Ipv6Setting>
#include <NetworkManagerQt/Manager>
#include <NetworkManagerQt/Security8021xSetting>
#include <NetworkManagerQt/Settings>
#include <NetworkManagerQt/WirelessSecuritySetting>
#include <NetworkManagerQt/WirelessSetting>

#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSet>

#include <bit>
#include <memory>

using namespace NetworkManager;

namespace Net
{
namespace
{
const QString kWirelessSecurity = QStringLiteral("802-11-wireless-security");
const QString k8021x = QStringLiteral("802-1x");

QSet<QString> &newConnections()
{
    static QSet<QString> uuids;
    return uuids;
}

ActiveConnection::Ptr activeFor(const QString &uuid)
{
    for (const auto &a : activeConnections()) {
        if (a->uuid() == uuid) {
            return a;
        }
    }
    return {};
}

QString wifiDeviceUni()
{
    for (const Device::Ptr &d : networkInterfaces()) {
        if (d->type() == Device::Wifi) {
            return d->uni();
        }
    }
    return {};
}

// NetworkManager stores certificate paths as "file://<path>\0"; anything else is a blob.
QString pathFromBlob(const QByteArray &blob)
{
    if (!blob.startsWith("file://")) {
        return {};
    }
    QByteArray path = blob.mid(7);
    while (path.endsWith('\0')) {
        path.chop(1);
    }
    return QString::fromUtf8(path);
}

QByteArray blobFromPath(const QString &path)
{
    if (path.isEmpty()) {
        return {};
    }
    return QByteArray("file://") + path.toUtf8() + QByteArray(1, '\0');
}

// "255.255.255.0", "24" or "/24" → prefix length, or -1.
int prefixFrom(const QString &text)
{
    QString t = text.trimmed();
    if (t.startsWith(QLatin1Char('/'))) {
        t.remove(0, 1);
    }
    bool ok = false;
    const int n = t.toInt(&ok);
    if (ok) {
        return n >= 0 && n <= 32 ? n : -1;
    }
    QHostAddress mask(t);
    if (mask.protocol() != QAbstractSocket::IPv4Protocol) {
        return -1;
    }
    const quint32 bits = mask.toIPv4Address();
    const int len = std::popcount(bits);
    // Contiguous ones only.
    return (len == 0 ? bits == 0 : bits == (0xFFFFFFFFu << (32 - len))) ? len : -1;
}

QList<QHostAddress> addressesFrom(const QString &text, bool *ok)
{
    QList<QHostAddress> out;
    *ok = true;
    for (const QString &part : text.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts)) {
        QHostAddress a(part);
        if (a.isNull()) {
            *ok = false;
        } else {
            out << a;
        }
    }
    return out;
}

bool isIpv4(const QString &text)
{
    return QHostAddress(text.trimmed()).protocol() == QAbstractSocket::IPv4Protocol;
}

// Phase 2 ("inner") methods: plain values are Security8021xSetting::AuthMethod,
// values >= 100 are 100 + AuthEapMethod (TTLS with an EAP inner method).
constexpr int kAuthEap = 100;
} // namespace

void markNewConnection(const QString &uuid)
{
    newConnections().insert(uuid);
}

void updateConnection(const Connection::Ptr &connection, std::function<void(const ConnectionSettings::Ptr &)> mutate, QObject *context,
                      std::function<void(const QString &)> done)
{
    if (!connection) {
        if (done) {
            done(i18n("This connection no longer exists"));
        }
        return;
    }
    const ConnectionSettings::Ptr settings = connection->settings();
    QStringList withSecrets;
    for (const QString &name : {kWirelessSecurity, k8021x}) {
        if (const Setting::Ptr s = settings->setting(name); s && !s->isNull()) {
            withSecrets << name;
        }
    }
    auto write = [connection, settings, mutate, context, done]() {
        mutate(settings);
        auto *watcher = new QDBusPendingCallWatcher(connection->update(settings->toMap()), context);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context, [watcher, done]() {
            watcher->deleteLater();
            const QDBusPendingReply<> reply = *watcher;
            if (done) {
                done(reply.isError() ? reply.error().message() : QString());
            }
        });
    };
    if (withSecrets.isEmpty()) {
        write();
        return;
    }
    // Ask for each setting's stored secrets (NetworkManager answers for system-owned ones and
    // asks the session's agent, i.e. Plasma's KWallet-backed one, for agent-owned ones).
    auto remaining = std::make_shared<int>(withSecrets.size());
    for (const QString &name : std::as_const(withSecrets)) {
        auto *watcher = new QDBusPendingCallWatcher(connection->secrets(name), context);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context, [watcher, name, settings, remaining, write]() {
            watcher->deleteLater();
            const QDBusPendingReply<NMVariantMapMap> reply = *watcher;
            if (!reply.isError()) {
                if (const Setting::Ptr s = settings->setting(name)) {
                    s->secretsFromMap(reply.value().value(name));
                }
            }
            if (--*remaining == 0) {
                write();
            }
        });
    }
}

ConnectionEditor::ConnectionEditor(const QString &uuid, SettingsPage *page)
    : QObject(page)
    , m_uuid(uuid)
    , m_page(page)
{
    if (const auto c = findConnectionByUuid(uuid)) {
        m_wireless = c->settings()->connectionType() == ConnectionSettings::Wireless;
        connect(c.data(), &Connection::updated, this, [this]() {
            reload();
        });
    }
    build();
    reload(true);
}

QLineEdit *ConnectionEditor::addField(Card *card, const QString &label, Row **row, bool secret)
{
    auto *field = Controls::field();
    field->setMinimumWidth(240);
    QWidget *trailing = field;
    if (secret) {
        field->setEchoMode(QLineEdit::Password);
        trailing = Controls::hbox({field, revealButton(field)});
    }
    Row *r = card->addRow(label, trailing);
    if (row) {
        *row = r;
    }
    connect(field, &QLineEdit::textEdited, this, [this]() {
        setDirty(true);
    });
    return field;
}

QPushButton *ConnectionEditor::revealButton(QLineEdit *field)
{
    auto *show = Controls::button(i18n("Show"));
    show->setCheckable(true);
    connect(show, &QPushButton::toggled, this, [this, show, field](bool on) {
        show->setText(on ? i18n("Hide") : i18n("Show"));
        field->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        if (on) {
            revealSecrets();
        }
    });
    return show;
}

void ConnectionEditor::build()
{
    auto dirty = [this]() {
        if (!m_loading) {
            setDirty(true);
        }
        updateVisibility();
    };

    if (m_wireless) {
        m_securityHeading = m_page->addHeading(i18n("Security"));
        m_security = m_page->addCard();
        m_keyMgmt = m_security->addPopup(i18n("Security"));
        m_keyMgmt->addItem(i18n("None"), QStringLiteral("none"));
        m_keyMgmt->addItem(i18n("WPA/WPA2 Personal"), QStringLiteral("wpa-psk"));
        m_keyMgmt->addItem(i18n("WPA3 Personal"), QStringLiteral("sae"));
        m_keyMgmt->addItem(i18n("WPA/WPA2/WPA3 Enterprise"), QStringLiteral("wpa-eap"));
        connect(m_keyMgmt, &QComboBox::activated, this, dirty);

        m_eap = m_security->addPopup(i18n("Authentication"));
        m_eapRow = m_security->rows().constLast();
        m_eap->addItem(QStringLiteral("PEAP"), int(Security8021xSetting::EapMethodPeap));
        m_eap->addItem(QStringLiteral("TTLS"), int(Security8021xSetting::EapMethodTtls));
        m_eap->addItem(QStringLiteral("TLS"), int(Security8021xSetting::EapMethodTls));
        m_eap->addItem(QStringLiteral("PWD"), int(Security8021xSetting::EapMethodPwd));
        connect(m_eap, &QComboBox::activated, this, [this, dirty]() {
            // Inner methods depend on the outer one.
            const QVariant keep = m_phase2->currentData();
            m_loading = true;
            updateVisibility();
            m_phase2->setCurrentData(keep);
            m_loading = false;
            dirty();
        });
        m_phase2 = m_security->addPopup(i18n("Inner authentication"));
        m_phase2Row = m_security->rows().constLast();
        connect(m_phase2, &QComboBox::activated, this, dirty);

        m_identity = addField(m_security, i18n("User name"), &m_identityRow);
        m_password = addField(m_security, i18n("Password"), &m_passwordRow, true);
        m_anonymous = addField(m_security, i18n("Anonymous identity"), &m_anonymousRow);
        m_anonymous->setPlaceholderText(i18n("Optional"));

        auto *caChoose = Controls::button(i18n("Choose…"));
        m_ca = Controls::field();
        m_ca->setPlaceholderText(i18n("None"));
        m_caRow = m_security->addRow(i18n("CA certificate"), Controls::hbox({m_ca, caChoose}));
        connect(m_ca, &QLineEdit::textEdited, this, dirty);
        connect(caChoose, &QPushButton::clicked, this, [this]() {
            chooseFile(m_ca, i18n("Choose CA Certificate"), i18n("Certificates (*.pem *.crt *.cer *.der);;All files (*)"));
        });
        m_systemCa = m_security->addSwitch(i18n("Use system CA certificates"), i18n("Trust the certificate authorities installed on this computer"));
        m_systemCaRow = m_security->rows().constLast();
        connect(m_systemCa, &Switch::toggled, this, dirty);
        m_domain = addField(m_security, i18n("Domain"), &m_domainRow);
        m_domain->setPlaceholderText(i18n("Server domain to verify, e.g. example.org"));

        auto *certChoose = Controls::button(i18n("Choose…"));
        m_clientCert = Controls::field();
        m_clientCertRow = m_security->addRow(i18n("User certificate"), Controls::hbox({m_clientCert, certChoose}));
        connect(m_clientCert, &QLineEdit::textEdited, this, dirty);
        connect(certChoose, &QPushButton::clicked, this, [this]() {
            chooseFile(m_clientCert, i18n("Choose User Certificate"), i18n("Certificates (*.pem *.crt *.cer *.der *.p12 *.pfx);;All files (*)"));
        });
        auto *keyChoose = Controls::button(i18n("Choose…"));
        m_privateKey = Controls::field();
        m_privateKeyRow = m_security->addRow(i18n("Private key"), Controls::hbox({m_privateKey, keyChoose}));
        connect(m_privateKey, &QLineEdit::textEdited, this, dirty);
        connect(keyChoose, &QPushButton::clicked, this, [this]() {
            chooseFile(m_privateKey, i18n("Choose Private Key"), i18n("Keys (*.pem *.key *.p12 *.pfx);;All files (*)"));
        });
        m_keyPassword = addField(m_security, i18n("Private key password"), &m_keyPasswordRow, true);

        m_storage = m_security->addPopup(i18n("Remember password"));
        m_storageRow = m_security->rows().constLast();
        m_storage->addItem(i18n("For this user only (encrypted)"), int(Setting::AgentOwned));
        m_storage->addItem(i18n("For all users"), int(Setting::None));
        m_storage->addItem(i18n("Ask every time"), int(Setting::NotSaved));
        connect(m_storage, &QComboBox::activated, this, dirty);
    }

    m_page->addHeading(i18n("IP Address"));
    Card *ip = m_page->addCard();
    m_v4Method = ip->addPopup(i18n("Configure IPv4"));
    m_v4Method->addItem(i18n("Automatically (DHCP)"), int(Ipv4Setting::Automatic));
    m_v4Method->addItem(i18n("Manually"), int(Ipv4Setting::Manual));
    connect(m_v4Method, &QComboBox::activated, this, dirty);
    m_v4Address = addField(ip, i18n("IP address"), &m_v4AddressRow);
    m_v4Address->setPlaceholderText(QStringLiteral("192.168.1.20"));
    m_v4Mask = addField(ip, i18n("Subnet mask"), &m_v4MaskRow);
    m_v4Mask->setPlaceholderText(QStringLiteral("255.255.255.0"));
    m_v4Router = addField(ip, i18n("Router"), &m_v4RouterRow);
    m_v4Router->setPlaceholderText(QStringLiteral("192.168.1.1"));
    m_v6Method = ip->addPopup(i18n("Configure IPv6"));
    m_v6Method->addItem(i18n("Automatically"), int(Ipv6Setting::Automatic));
    m_v6Method->addItem(i18n("Link-local only"), int(Ipv6Setting::LinkLocal));
    m_v6Method->addItem(i18n("Off"), int(Ipv6Setting::ConfigDisabled));
    connect(m_v6Method, &QComboBox::activated, this, dirty);

    m_page->addHeading(i18n("DNS"));
    Card *dns = m_page->addCard();
    m_autoDns = dns->addSwitch(i18n("Use DNS servers from the network"), i18n("Turn off to use only the servers below"));
    connect(m_autoDns, &Switch::toggled, this, dirty);
    m_dns = addField(dns, i18n("DNS servers"), nullptr);
    m_dns->setPlaceholderText(i18n("e.g. 1.1.1.1, 2606:4700:4700::1111"));
    m_search = addField(dns, i18n("Search domains"), nullptr);
    m_search->setPlaceholderText(i18n("Optional, comma separated"));

    m_message = m_page->addFootnote(QString());
    m_message->hide();
    m_revert = Controls::button(i18n("Revert"));
    m_save = Controls::button(i18n("Save"), nullptr, true);
    m_join = Controls::button(i18n("Join"));
    auto *buttons = Controls::hbox({m_revert, m_save, m_join});
    static_cast<QBoxLayout *>(buttons->layout())->insertStretch(0);
    m_page->addWidget(buttons);
    connect(m_revert, &QPushButton::clicked, this, [this]() {
        reload(true);
    });
    connect(m_save, &QPushButton::clicked, this, [this]() {
        save(false);
    });
    connect(m_join, &QPushButton::clicked, this, [this]() {
        save(true);
    });
}

void ConnectionEditor::chooseFile(QLineEdit *target, const QString &title, const QString &filter)
{
    const QString start = target->text().isEmpty() ? QDir::homePath() : QFileInfo(target->text()).absolutePath();
    const QString file = QFileDialog::getOpenFileName(m_page, title, start, filter);
    if (!file.isEmpty()) {
        target->setText(file);
        setDirty(true);
    }
}

void ConnectionEditor::reload(bool force)
{
    if (m_dirty && !force) {
        setDirty(true); // refreshes Join
        return;
    }
    const auto connection = findConnectionByUuid(m_uuid);
    if (!connection) {
        return;
    }
    m_loading = true;
    const ConnectionSettings::Ptr settings = connection->settings();

    if (m_wireless) {
        const auto sec = settings->setting(Setting::WirelessSecurity).staticCast<WirelessSecuritySetting>();
        const auto x = settings->setting(Setting::Security8021x).staticCast<Security8021xSetting>();
        QString key = QStringLiteral("none");
        m_otherKeyMgmt.clear();
        if (sec && !sec->isNull()) {
            switch (sec->keyMgmt()) {
            case WirelessSecuritySetting::WpaPsk:
                key = QStringLiteral("wpa-psk");
                break;
            case WirelessSecuritySetting::SAE:
                key = QStringLiteral("sae");
                break;
            case WirelessSecuritySetting::WpaEap:
                key = QStringLiteral("wpa-eap");
                break;
            case WirelessSecuritySetting::Wep:
                m_otherKeyMgmt = i18n("WEP");
                break;
            case WirelessSecuritySetting::OWE:
                m_otherKeyMgmt = i18n("Enhanced Open (OWE)");
                break;
            case WirelessSecuritySetting::WpaEapSuiteB192:
                m_otherKeyMgmt = i18n("WPA3 Enterprise 192-bit");
                break;
            default:
                m_otherKeyMgmt = i18n("Other");
                break;
            }
        }
        const int other = m_keyMgmt->findData(QStringLiteral("other"));
        if (other >= 0) {
            m_keyMgmt->removeItem(other);
        }
        if (!m_otherKeyMgmt.isEmpty()) {
            m_keyMgmt->addItem(i18n("%1 (can't be edited here)", m_otherKeyMgmt), QStringLiteral("other"));
            key = QStringLiteral("other");
        }
        m_keyMgmt->setCurrentData(key);

        const bool eap = key == QLatin1String("wpa-eap") && x && !x->isNull();
        const int method = eap && !x->eapMethods().isEmpty() ? int(x->eapMethods().constFirst()) : int(Security8021xSetting::EapMethodPeap);
        m_eap->setCurrentData(method, false);
        if (m_eap->currentData().toInt() != method) {
            m_eap->setCurrentData(int(Security8021xSetting::EapMethodPeap));
        }
        updateVisibility(); // fills the inner method list for this outer method
        if (eap) {
            const int phase2 = x->phase2AuthEapMethod() != Security8021xSetting::AuthEapMethodUnknown ? kAuthEap + int(x->phase2AuthEapMethod())
                                                                                                     : int(x->phase2AuthMethod());
            m_phase2->setCurrentData(phase2);
        }
        m_identity->setText(eap ? x->identity() : QString());
        m_anonymous->setText(eap ? x->anonymousIdentity() : QString());
        m_domain->setText(eap ? x->domainSuffixMatch() : QString());
        m_systemCa->setCheckedSilently(eap ? x->systemCaCertificates() : true);
        const QByteArray ca = eap ? x->caCertificate() : QByteArray();
        m_ca->setText(pathFromBlob(ca));
        m_ca->setPlaceholderText(!ca.isEmpty() && pathFromBlob(ca).isEmpty() ? i18n("Embedded certificate") : i18n("None"));
        m_clientCert->setText(eap ? pathFromBlob(x->clientCertificate()) : QString());
        m_privateKey->setText(eap ? pathFromBlob(x->privateKey()) : QString());
        for (QLineEdit *e : {m_ca, m_clientCert, m_privateKey}) {
            e->setProperty("loaded", e->text());
        }

        Setting::SecretFlags flags = Setting::AgentOwned;
        if (eap) {
            flags = x->passwordFlags();
        } else if (sec && !sec->isNull()) {
            flags = sec->pskFlags();
        }
        if (flags.testFlag(Setting::NotSaved)) {
            m_storage->setCurrentData(int(Setting::NotSaved));
        } else if (flags.testFlag(Setting::AgentOwned)) {
            m_storage->setCurrentData(int(Setting::AgentOwned));
        } else {
            m_storage->setCurrentData(int(Setting::None));
        }
        // Secrets are only fetched on "Show"; empty means "keep the saved one".
        for (QLineEdit *e : {m_password, m_keyPassword}) {
            e->clear();
            e->setPlaceholderText(i18n("Unchanged"));
        }
    }

    const auto v4 = settings->setting(Setting::Ipv4).staticCast<Ipv4Setting>();
    const auto v6 = settings->setting(Setting::Ipv6).staticCast<Ipv6Setting>();
    auto ensureItem = [](PopupButton *p, int value, const QString &text) {
        if (p->findData(value) < 0) {
            p->addItem(text, value);
        }
        p->setCurrentData(value);
    };
    const QList<IpAddress> addresses = v4 ? v4->addresses() : QList<IpAddress>();
    const int v4Method = v4 ? int(v4->method()) : int(Ipv4Setting::Automatic);
    switch (v4Method) {
    case Ipv4Setting::LinkLocal:
        ensureItem(m_v4Method, v4Method, i18n("Link-local only"));
        break;
    case Ipv4Setting::Shared:
        ensureItem(m_v4Method, v4Method, i18n("Shared to other computers"));
        break;
    case Ipv4Setting::Disabled:
        ensureItem(m_v4Method, v4Method, i18n("Off"));
        break;
    default:
        m_v4Method->setCurrentData(v4Method);
    }
    m_v4Method->setProperty("loaded", v4Method);
    if (!addresses.isEmpty()) {
        const IpAddress &a = addresses.constFirst();
        m_v4Address->setText(a.ip().toString());
        m_v4Mask->setText(a.netmask().toString());
        m_v4Router->setText(!a.gateway().isNull() ? a.gateway().toString() : v4->gateway());
    } else {
        m_v4Address->clear();
        m_v4Mask->clear();
        m_v4Router->setText(v4 ? v4->gateway() : QString());
    }
    const int v6Method = v6 ? int(v6->method()) : int(Ipv6Setting::Automatic);
    switch (v6Method) {
    case Ipv6Setting::Dhcp:
        ensureItem(m_v6Method, v6Method, i18n("DHCPv6 only"));
        break;
    case Ipv6Setting::Manual:
        ensureItem(m_v6Method, v6Method, i18n("Manually (keep current addresses)"));
        break;
    case Ipv6Setting::Ignored:
        ensureItem(m_v6Method, v6Method, i18n("Leave unchanged"));
        break;
    default:
        m_v6Method->setCurrentData(v6Method);
    }

    m_autoDns->setCheckedSilently(!(v4 && v4->ignoreAutoDns()));
    QStringList dns;
    for (const QHostAddress &a : (v4 ? v4->dns() : QList<QHostAddress>()) + (v6 ? v6->dns() : QList<QHostAddress>())) {
        dns << a.toString();
    }
    m_dns->setText(dns.join(QStringLiteral(", ")));
    m_search->setText(v4 ? v4->dnsSearch().join(QStringLiteral(", ")) : QString());

    m_loading = false;
    updateVisibility();
    setDirty(false);
    m_message->hide();
}

void ConnectionEditor::updateVisibility()
{
    if (m_wireless) {
        const QString key = m_keyMgmt->currentData().toString();
        const bool personal = key == QLatin1String("wpa-psk") || key == QLatin1String("sae");
        const bool eap = key == QLatin1String("wpa-eap");
        const int method = m_eap->currentData().toInt();
        const bool tls = eap && method == Security8021xSetting::EapMethodTls;
        const bool tunneled = eap && (method == Security8021xSetting::EapMethodPeap || method == Security8021xSetting::EapMethodTtls);
        const bool certs = eap && method != Security8021xSetting::EapMethodPwd;

        // Inner methods for the chosen outer method.
        const QString listFor = QString::number(method);
        if (m_phase2->property("listFor").toString() != listFor) {
            const QVariant keep = m_phase2->currentData();
            m_phase2->clear();
            if (method == Security8021xSetting::EapMethodTtls) {
                m_phase2->addItem(QStringLiteral("PAP"), int(Security8021xSetting::AuthMethodPap));
                m_phase2->addItem(QStringLiteral("MSCHAPv2"), int(Security8021xSetting::AuthMethodMschapv2));
                m_phase2->addItem(QStringLiteral("MSCHAP"), int(Security8021xSetting::AuthMethodMschap));
                m_phase2->addItem(QStringLiteral("CHAP"), int(Security8021xSetting::AuthMethodChap));
                m_phase2->addItem(QStringLiteral("EAP-MSCHAPv2"), kAuthEap + int(Security8021xSetting::AuthEapMethodMschapv2));
            } else {
                m_phase2->addItem(QStringLiteral("MSCHAPv2"), int(Security8021xSetting::AuthMethodMschapv2));
                m_phase2->addItem(QStringLiteral("GTC"), int(Security8021xSetting::AuthMethodGtc));
                m_phase2->addItem(QStringLiteral("MD5"), int(Security8021xSetting::AuthMethodMd5));
            }
            m_phase2->setCurrentData(keep);
            if (m_phase2->currentIndex() < 0) {
                m_phase2->setCurrentIndex(method == Security8021xSetting::EapMethodTtls ? 1 : 0);
            }
            m_phase2->setProperty("listFor", listFor);
        }

        m_eapRow->setVisible(eap);
        m_phase2Row->setVisible(tunneled);
        m_identityRow->setVisible(eap);
        m_anonymousRow->setVisible(tunneled);
        m_passwordRow->setVisible(personal || (eap && !tls));
        m_caRow->setVisible(certs);
        m_systemCaRow->setVisible(certs);
        m_domainRow->setVisible(certs);
        m_clientCertRow->setVisible(tls);
        m_privateKeyRow->setVisible(tls);
        m_keyPasswordRow->setVisible(tls);
        m_storageRow->setVisible(personal || eap);
        m_password->setEnabled(m_storage->currentData().toInt() != Setting::NotSaved);
    }
    const bool manual = m_v4Method->currentData().toInt() == Ipv4Setting::Manual;
    m_v4AddressRow->setVisible(manual);
    m_v4MaskRow->setVisible(manual);
    m_v4RouterRow->setVisible(manual);
}

void ConnectionEditor::setDirty(bool dirty)
{
    m_dirty = dirty;
    m_revert->setEnabled(dirty);
    m_save->setEnabled(dirty);
    m_join->setVisible(m_wireless && !activeFor(m_uuid));
}

QString ConnectionEditor::validate() const
{
    if (m_wireless) {
        const QString key = m_keyMgmt->currentData().toString();
        const QString pw = m_password->text();
        if (key == QLatin1String("wpa-psk") && !pw.isEmpty()) {
            static const QRegularExpression hex(QStringLiteral("^[0-9A-Fa-f]{64}$"));
            if ((pw.size() < 8 || pw.size() > 63) && !hex.match(pw).hasMatch()) {
                return i18n("A WPA password has 8 to 63 characters.");
            }
        }
        if (key == QLatin1String("wpa-eap") && m_identity->text().trimmed().isEmpty()) {
            return i18n("Enter your user name.");
        }
        if (key == QLatin1String("wpa-eap") && m_eap->currentData().toInt() == Security8021xSetting::EapMethodTls
            && (m_clientCert->text().isEmpty() || m_privateKey->text().isEmpty())) {
            return i18n("TLS needs a user certificate and a private key.");
        }
        for (QLineEdit *e : {m_ca, m_clientCert, m_privateKey}) {
            if (e->isVisibleTo(m_page) && e->text() != e->property("loaded").toString() && !e->text().isEmpty() && !QFileInfo::exists(e->text())) {
                return i18n("“%1” doesn't exist.", e->text());
            }
        }
    }
    if (m_v4Method->currentData().toInt() == Ipv4Setting::Manual) {
        if (!isIpv4(m_v4Address->text())) {
            return i18n("Enter a valid IPv4 address.");
        }
        if (prefixFrom(m_v4Mask->text()) < 0) {
            return i18n("Enter a subnet mask like 255.255.255.0 or /24.");
        }
        if (!m_v4Router->text().trimmed().isEmpty() && !isIpv4(m_v4Router->text())) {
            return i18n("Enter a valid router address.");
        }
    }
    bool ok = true;
    addressesFrom(m_dns->text(), &ok);
    if (!ok) {
        return i18n("One of the DNS servers isn't a valid address.");
    }
    if (!m_autoDns->isChecked() && m_dns->text().trimmed().isEmpty()) {
        return i18n("Add a DNS server, or use the network's.");
    }
    return {};
}

void ConnectionEditor::apply(const ConnectionSettings::Ptr &settings) const
{
    if (m_wireless) {
        const QString key = m_keyMgmt->currentData().toString();
        const auto wifi = settings->setting(Setting::Wireless).staticCast<WirelessSetting>();
        const auto sec = settings->setting(Setting::WirelessSecurity).staticCast<WirelessSecuritySetting>();
        const auto x = settings->setting(Setting::Security8021x).staticCast<Security8021xSetting>();
        const auto flags = Setting::SecretFlags(m_storage->currentData().toInt());
        const bool keepSecrets = !flags.testFlag(Setting::NotSaved);
        if (key == QLatin1String("none")) {
            sec->setInitialized(false);
            x->setInitialized(false);
            wifi->setSecurity(QString());
        } else if (key == QLatin1String("wpa-psk") || key == QLatin1String("sae")) {
            sec->setInitialized(true);
            sec->setKeyMgmt(key == QLatin1String("sae") ? WirelessSecuritySetting::SAE : WirelessSecuritySetting::WpaPsk);
            sec->setPskFlags(flags);
            if (!m_password->text().isEmpty()) {
                sec->setPsk(m_password->text());
            }
            if (!keepSecrets) {
                sec->setPsk(QString());
            }
            x->setInitialized(false);
            wifi->setSecurity(kWirelessSecurity);
        } else if (key == QLatin1String("wpa-eap")) {
            sec->setInitialized(true);
            sec->setKeyMgmt(WirelessSecuritySetting::WpaEap);
            sec->setPsk(QString()); // a personal password left over from before isn't used any more
            sec->setPskFlags(Setting::NotRequired);
            wifi->setSecurity(kWirelessSecurity);
            x->setInitialized(true);
            const auto method = Security8021xSetting::EapMethod(m_eap->currentData().toInt());
            x->setEapMethods({method});
            const int phase2 = m_phase2->currentData().toInt();
            const bool tunneled = method == Security8021xSetting::EapMethodPeap || method == Security8021xSetting::EapMethodTtls;
            if (tunneled && phase2 >= kAuthEap) {
                x->setPhase2AuthMethod(Security8021xSetting::AuthMethodUnknown);
                x->setPhase2AuthEapMethod(Security8021xSetting::AuthEapMethod(phase2 - kAuthEap));
            } else {
                x->setPhase2AuthMethod(tunneled ? Security8021xSetting::AuthMethod(phase2) : Security8021xSetting::AuthMethodUnknown);
                x->setPhase2AuthEapMethod(Security8021xSetting::AuthEapMethodUnknown);
            }
            x->setIdentity(m_identity->text().trimmed());
            x->setAnonymousIdentity(tunneled ? m_anonymous->text().trimmed() : QString());
            const bool certs = method != Security8021xSetting::EapMethodPwd;
            x->setDomainSuffixMatch(certs ? m_domain->text().trimmed() : QString());
            x->setSystemCaCertificates(certs && m_systemCa->isChecked());
            if (m_ca->text() != m_ca->property("loaded").toString()) {
                x->setCaCertificate(blobFromPath(m_ca->text()));
            }
            const bool tls = method == Security8021xSetting::EapMethodTls;
            if (tls) {
                if (m_clientCert->text() != m_clientCert->property("loaded").toString()) {
                    x->setClientCertificate(blobFromPath(m_clientCert->text()));
                }
                if (m_privateKey->text() != m_privateKey->property("loaded").toString()) {
                    x->setPrivateKey(blobFromPath(m_privateKey->text()));
                }
                x->setPrivateKeyPasswordFlags(flags);
                if (!m_keyPassword->text().isEmpty()) {
                    x->setPrivateKeyPassword(m_keyPassword->text());
                }
                if (!keepSecrets) {
                    x->setPrivateKeyPassword(QString());
                }
            } else {
                x->setPasswordFlags(flags);
                if (!m_password->text().isEmpty()) {
                    x->setPassword(m_password->text());
                }
                if (!keepSecrets) {
                    x->setPassword(QString());
                }
            }
        }
        // "other" (WEP, OWE, Suite B): left as it is.
    }

    const auto v4 = settings->setting(Setting::Ipv4).staticCast<Ipv4Setting>();
    const auto v6 = settings->setting(Setting::Ipv6).staticCast<Ipv6Setting>();
    const auto v4Method = Ipv4Setting::ConfigMethod(m_v4Method->currentData().toInt());
    v4->setInitialized(true);
    v4->setMethod(v4Method);
    // The profile also carries "address-data", which NetworkManager prefers over "addresses":
    // drop it so the addresses below are the ones that count.
    v4->setAddressData({});
    if (v4Method == Ipv4Setting::Manual) {
        IpAddress address;
        address.setIp(QHostAddress(m_v4Address->text().trimmed()));
        address.setPrefixLength(prefixFrom(m_v4Mask->text()));
        const QString router = m_v4Router->text().trimmed();
        if (!router.isEmpty()) {
            address.setGateway(QHostAddress(router));
        }
        v4->setAddresses({address});
        v4->setGateway(router);
    } else if (m_v4Method->property("loaded").toInt() == Ipv4Setting::Manual) {
        // Leaving manual: drop the static address instead of keeping it next to DHCP's.
        v4->setAddresses({});
        v4->setGateway(QString());
    }
    v6->setInitialized(true);
    v6->setMethod(Ipv6Setting::ConfigMethod(m_v6Method->currentData().toInt()));

    bool ok = true;
    QList<QHostAddress> dns4, dns6;
    for (const QHostAddress &a : addressesFrom(m_dns->text(), &ok)) {
        (a.protocol() == QAbstractSocket::IPv4Protocol ? dns4 : dns6) << a;
    }
    v4->setDns(dns4);
    v6->setDns(dns6);
    v4->setIgnoreAutoDns(!m_autoDns->isChecked());
    v6->setIgnoreAutoDns(!m_autoDns->isChecked());
    v4->setDnsSearch(m_search->text().split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts));
}

void ConnectionEditor::save(bool join)
{
    const QString error = validate();
    if (!error.isEmpty()) {
        m_message->setText(error);
        m_message->show();
        return;
    }
    const auto connection = findConnectionByUuid(m_uuid);
    const auto active = activeFor(m_uuid);
    join = join && m_wireless && !active;
    if (join && !m_dirty) {
        // Nothing to write: just connect.
        activateConnection(connection->path(), wifiDeviceUni(), QString());
        m_message->setText(i18n("Joining…"));
        m_message->show();
        return;
    }
    const bool firstJoin = join && newConnections().contains(m_uuid);
    m_save->setEnabled(false);
    m_message->setText(i18n("Saving…"));
    m_message->show();
    updateConnection(
        connection,
        [this, firstJoin](const ConnectionSettings::Ptr &settings) {
            apply(settings);
            if (firstJoin) {
                settings->setAutoconnect(true);
            }
        },
        this,
        [this, connection, active, join, firstJoin](const QString &error) {
            if (!error.isEmpty()) {
                m_message->setText(i18n("Couldn't save: %1", error));
                setDirty(true);
                return;
            }
            if (firstJoin) {
                newConnections().remove(m_uuid);
            }
            reload(true);
            // NetworkManager applies most changes on the next activation.
            if (active) {
                activateConnection(connection->path(), active->devices().value(0), QString());
                m_message->setText(i18n("Saved. Reconnecting to apply the changes…"));
                m_message->show();
            } else if (join) {
                activateConnection(connection->path(), wifiDeviceUni(), QString());
                m_message->setText(i18n("Saved. Joining…"));
                m_message->show();
            }
        });
}

void ConnectionEditor::revealSecrets()
{
    const auto connection = findConnectionByUuid(m_uuid);
    if (!connection || !m_wireless) {
        return;
    }
    const QString key = m_keyMgmt->currentData().toString();
    const QString setting = key == QLatin1String("wpa-eap") ? k8021x : kWirelessSecurity;
    if (key == QLatin1String("none") || key == QLatin1String("other")) {
        return;
    }
    auto *watcher = new QDBusPendingCallWatcher(connection->secrets(setting), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, setting]() {
        watcher->deleteLater();
        const QDBusPendingReply<NMVariantMapMap> reply = *watcher;
        if (reply.isError()) {
            m_message->setText(i18n("Couldn't read the saved password: %1", reply.error().message()));
            m_message->show();
            return;
        }
        const QVariantMap secrets = reply.value().value(setting);
        auto fill = [](QLineEdit *e, const QString &value) {
            if (e->text().isEmpty() && !value.isEmpty()) {
                e->setText(value);
            }
        };
        if (setting == kWirelessSecurity) {
            fill(m_password, secrets.value(QStringLiteral("psk")).toString());
        } else {
            fill(m_password, secrets.value(QStringLiteral("password")).toString());
            fill(m_keyPassword, secrets.value(QStringLiteral("private-key-password")).toString());
        }
        for (QLineEdit *e : {m_password, m_keyPassword}) {
            if (e->text().isEmpty()) {
                e->setPlaceholderText(i18n("No saved password"));
            }
        }
    });
}
}
