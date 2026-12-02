#include "general.h"

#include "controls.h"
#include "page.h"
#include "system.h"

#include <KApplicationTrader>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KService>
#include <KSharedConfig>

namespace
{
struct Kind {
    QString name;
    QString icon;
    QStringList mimeTypes; // first one decides what's shown as current
    QString category;      // instead of a MIME type (terminals)
};

QList<Kind> kinds()
{
    return {
        {i18n("Web Browser"), QStringLiteral("globe"),
         {QStringLiteral("x-scheme-handler/https"), QStringLiteral("x-scheme-handler/http"), QStringLiteral("text/html")}, {}},
        {i18n("Email"), QStringLiteral("mail-message"), {QStringLiteral("x-scheme-handler/mailto")}, {}},
        {i18n("File Manager"), QStringLiteral("system-file-manager-symbolic"), {QStringLiteral("inode/directory")}, {}},
        {i18n("Terminal"), QStringLiteral("utilities-terminal-symbolic"), {}, QStringLiteral("TerminalEmulator")},
        {i18n("Text Editor"), QStringLiteral("accessories-text-editor-symbolic"), {QStringLiteral("text/plain")}, {}},
        {i18n("Images"), QStringLiteral("viewimage"),
         {QStringLiteral("image/png"), QStringLiteral("image/jpeg"), QStringLiteral("image/webp"), QStringLiteral("image/gif")}, {}},
        {i18n("Videos"), QStringLiteral("camera-video"),
         {QStringLiteral("video/mp4"), QStringLiteral("video/x-matroska"), QStringLiteral("video/webm")}, {}},
        {i18n("Music"), QStringLiteral("music-note-16th"),
         {QStringLiteral("audio/mpeg"), QStringLiteral("audio/flac"), QStringLiteral("audio/ogg")}, {}},
        {i18n("PDF Documents"), QStringLiteral("document-open"), {QStringLiteral("application/pdf")}, {}},
        {i18n("Archives"), QStringLiteral("package"),
         {QStringLiteral("application/zip"), QStringLiteral("application/x-tar"), QStringLiteral("application/x-7z-compressed")}, {}},
    };
}

QString currentTerminal()
{
    const KConfigGroup g(KSharedConfig::openConfig(QStringLiteral("kdeglobals")), QStringLiteral("General"));
    return g.readEntry("TerminalService", QStringLiteral("org.kde.konsole.desktop"));
}
} // namespace

// Default Apps: which application opens what (mimeapps.list), plus the terminal Plasma uses.
class DefaultAppsPage : public SettingsPage
{
public:
    explicit DefaultAppsPage(QWidget *parent)
        : SettingsPage(parent)
    {
        Card *card = addCard(QString(), i18n("Applies to your account. Files can still be opened with any app from their context menu."));
        for (const Kind &k : kinds()) {
            KService::List apps;
            QString current;
            if (!k.category.isEmpty()) {
                apps = KApplicationTrader::query([cat = k.category](const KService::Ptr &s) {
                    return s->categories().contains(cat);
                });
                current = currentTerminal();
            } else {
                apps = KApplicationTrader::queryByMimeType(k.mimeTypes.constFirst());
                if (const KService::Ptr p = KApplicationTrader::preferredService(k.mimeTypes.constFirst())) {
                    current = p->storageId();
                }
            }
            auto *popup = card->addPopup(k.name);
            if (Row *row = card->rows().constLast()) {
                row->setLeading(new IconTile(k.icon, QColor(142, 142, 147), 22));
            }
            for (const KService::Ptr &s : std::as_const(apps)) {
                if (s->noDisplay() && s->storageId() != current) {
                    continue;
                }
                popup->addItem(QIcon::fromTheme(s->icon()), s->name(), s->storageId());
            }
            if (popup->count() == 0) {
                popup->addItem(i18n("None installed"), QString());
                popup->setEnabled(false);
            }
            popup->setCurrentData(current);
            const Kind kind = k;
            connect(popup, &QComboBox::activated, this, [popup, kind](int index) {
                const KService::Ptr service = KService::serviceByStorageId(popup->itemData(index).toString());
                if (!service) {
                    return;
                }
                if (!kind.category.isEmpty()) {
                    KConfigGroup g(KSharedConfig::openConfig(QStringLiteral("kdeglobals")), QStringLiteral("General"));
                    g.writeEntry("TerminalApplication", service->exec().section(QLatin1Char(' '), 0, 0), KConfig::Notify);
                    g.writeEntry("TerminalService", service->storageId(), KConfig::Notify);
                    g.sync();
                    Sys::notifyGlobalSettings(Sys::SettingsChanged);
                    return;
                }
                for (const QString &mime : kind.mimeTypes) {
                    KApplicationTrader::setPreferredService(mime, service);
                }
                if (kind.mimeTypes.constFirst().startsWith(QLatin1String("x-scheme-handler/http"))) {
                    // Plasma also reads the browser from kdeglobals.
                    KConfigGroup g(KSharedConfig::openConfig(QStringLiteral("kdeglobals")), QStringLiteral("General"));
                    g.writeEntry("BrowserApplication", service->storageId(), KConfig::Notify);
                    g.sync();
                }
            });
        }
        addStretch();
    }
};

SettingsPage *createDefaultAppsPage(QWidget *parent)
{
    return new DefaultAppsPage(parent);
}
