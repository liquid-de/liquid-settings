#pragma once

#include <NetworkManagerQt/Connection>
#include <NetworkManagerQt/ConnectionSettings>

#include <QObject>

#include <functional>

class Card;
class PopupButton;
class QLabel;
class QLineEdit;
class QPushButton;
class Row;
class SettingsPage;
class Switch;

namespace Net
{
// Changes a saved connection: fetches its stored secrets first (through NetworkManager, which
// asks the secret agent for agent-owned ones), so writing the profile back never drops a
// password the change didn't touch. `done` gets an empty string or the error.
void updateConnection(const NetworkManager::Connection::Ptr &connection, std::function<void(const NetworkManager::ConnectionSettings::Ptr &)> mutate,
                      QObject *context, std::function<void(const QString &error)> done = {});

// UUIDs of profiles made by Wi-Fi's "Connect" for an enterprise network: they start with
// auto-join off and get it on the first successful Join.
void markNewConnection(const QString &uuid);

// Editable settings of a saved connection, added to a page as cards: Wi-Fi security
// (password, 802.1X identity, EAP method, certificates) and IP/DNS. Edits are collected
// and applied with Save (or Join, for a Wi-Fi network that isn't connected), not field by field.
class ConnectionEditor : public QObject
{
public:
    ConnectionEditor(const QString &uuid, SettingsPage *page);
    // Loads the stored settings into the form, unless the user is editing it.
    void reload(bool force = false);

private:
    void build();
    void updateVisibility();
    void setDirty(bool dirty);
    QString validate() const;
    void apply(const NetworkManager::ConnectionSettings::Ptr &settings) const;
    void save(bool join);
    void revealSecrets();
    void chooseFile(QLineEdit *target, const QString &title, const QString &filter);
    QLineEdit *addField(Card *card, const QString &label, Row **row, bool secret = false);
    QPushButton *revealButton(QLineEdit *field);

    QString m_uuid;
    SettingsPage *m_page;
    bool m_dirty = false;
    bool m_loading = false;
    bool m_wireless = false;

    // Security
    QLabel *m_securityHeading = nullptr;
    Card *m_security = nullptr;
    PopupButton *m_keyMgmt = nullptr;
    PopupButton *m_eap = nullptr;
    Row *m_eapRow = nullptr;
    PopupButton *m_phase2 = nullptr;
    Row *m_phase2Row = nullptr;
    QLineEdit *m_identity = nullptr;
    Row *m_identityRow = nullptr;
    QLineEdit *m_anonymous = nullptr;
    Row *m_anonymousRow = nullptr;
    QLineEdit *m_password = nullptr;
    Row *m_passwordRow = nullptr;
    QLineEdit *m_ca = nullptr;
    Row *m_caRow = nullptr;
    Switch *m_systemCa = nullptr;
    Row *m_systemCaRow = nullptr;
    QLineEdit *m_domain = nullptr;
    Row *m_domainRow = nullptr;
    QLineEdit *m_clientCert = nullptr;
    Row *m_clientCertRow = nullptr;
    QLineEdit *m_privateKey = nullptr;
    Row *m_privateKeyRow = nullptr;
    QLineEdit *m_keyPassword = nullptr;
    Row *m_keyPasswordRow = nullptr;
    PopupButton *m_storage = nullptr;
    Row *m_storageRow = nullptr;
    QString m_otherKeyMgmt; // WEP / OWE / Suite B: shown, not editable here

    // IP
    PopupButton *m_v4Method = nullptr;
    QLineEdit *m_v4Address = nullptr;
    Row *m_v4AddressRow = nullptr;
    QLineEdit *m_v4Mask = nullptr;
    Row *m_v4MaskRow = nullptr;
    QLineEdit *m_v4Router = nullptr;
    Row *m_v4RouterRow = nullptr;
    PopupButton *m_v6Method = nullptr;
    Switch *m_autoDns = nullptr;
    QLineEdit *m_dns = nullptr;
    QLineEdit *m_search = nullptr;

    QLabel *m_message = nullptr;
    QPushButton *m_revert = nullptr;
    QPushButton *m_save = nullptr;
    QPushButton *m_join = nullptr;
};
}
