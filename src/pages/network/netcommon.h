#pragma once

#include <NetworkManagerQt/ActiveConnection>
#include <NetworkManagerQt/Device>

class Card;
class SettingsPage;
class QWidget;

namespace Net
{
// Rows describing an active connection: addresses, router, DNS, hardware address…
void addDetails(Card *card, const NetworkManager::ActiveConnection::Ptr &active);
// Sub-page with the details of the connection with this UUID, its options (Auto-join…),
// the settings editor (security, IP, DNS) and Forget.
SettingsPage *createDetailsPage(const QString &uuid, QWidget *parent);
QString stateText(NetworkManager::ActiveConnection::State state);
}
