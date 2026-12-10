#include "general.h"

#include "controls.h"
#include "registry.h"

#include <KLocalizedString>

// General: like macOS, a list of system sub-pages.
class GeneralPage : public SettingsPage
{
public:
    explicit GeneralPage(QWidget *parent)
        : SettingsPage(parent)
    {
        addHero(QStringLiteral("settings-configure"), QColor(142, 142, 147), i18n("General"),
                i18n("Manage your computer's overall setup and preferences, such as software updates, login items and more."));
        const PageInfo *info = PageRegistry::page(QStringLiteral("general"));
        Card *card = addCard();
        // Rows come from the page's sub-page list, so adding one there adds its row.
        for (const SubPageInfo &s : info->subPages) {
            if (s.id == QLatin1String("about")) {
                card->addNavRow(s.icon, s.tint, s.name, [this, id = s.id]() {
                    openSubPage(id);
                });
            }
        }
        Card *system = addCard();
        for (const SubPageInfo &s : info->subPages) {
            if (s.id != QLatin1String("about")) {
                system->addNavRow(s.icon, s.tint, s.name, [this, id = s.id]() {
                    openSubPage(id);
                });
            }
        }
        addStretch();
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        if (id == QLatin1String("about")) {
            return createAboutPage(this);
        }
        if (id == QLatin1String("storage")) {
            return createStoragePage(this);
        }
        if (id == QLatin1String("software-update")) {
            return createSoftwareUpdatePage(this);
        }
        if (id == QLatin1String("date-time")) {
            return createDateTimePage(this);
        }
        if (id == QLatin1String("language-region")) {
            return createLanguageRegionPage(this);
        }
        if (id == QLatin1String("login-items")) {
            return createLoginItemsPage(this);
        }
        if (id == QLatin1String("default-apps")) {
            return createDefaultAppsPage(this);
        }
        if (id == QLatin1String("boot-splash")) {
            return createBootSplashPage(this);
        }
        return nullptr;
    }
};

LIQUID_SETTINGS_PAGE(GeneralPage, [] {
    PageInfo i;
    i.id = QStringLiteral("general");
    i.name = i18n("General");
    i.icon = QStringLiteral("settings-configure");
    i.tint = QColor(142, 142, 147);
    i.category = Category::System;
    i.order = 0;
    i.keywords = {i18n("System"), i18n("Computer")};
    i.subPages = {
        {QStringLiteral("about"), i18n("About"), QStringLiteral("help-about-symbolic"), QColor(142, 142, 147),
         {i18n("Hostname"), i18n("Computer name"), i18n("Processor"), i18n("CPU"), i18n("Memory"), i18n("Graphics"), i18n("Kernel"), i18n("Version"), i18n("Serial")}},
        {QStringLiteral("storage"), i18n("Storage"), QStringLiteral("drive-harddisk"), QColor(142, 142, 147),
         {i18n("Disk"), i18n("Disk space"), i18n("Free space"), i18n("Trash"), i18n("Empty Trash"), i18n("Cache"), i18n("Clean up"),
          i18n("Orphan packages"), QStringLiteral("paccache")}},
        {QStringLiteral("software-update"), i18n("Software Update"), QStringLiteral("update-none"), QColor(142, 142, 147),
         {i18n("Updates"), i18n("Upgrade"), QStringLiteral("pacman"), QStringLiteral("arch-update"), QStringLiteral("cachy-update")}},
        {QStringLiteral("date-time"), i18n("Date & Time"), QStringLiteral("preferences-system-time"), QColor(142, 142, 147),
         {i18n("Time zone"), i18n("Clock"), i18n("Network time"), QStringLiteral("NTP"), i18n("Date"), i18n("Time")}},
        {QStringLiteral("language-region"), i18n("Language & Region"), QStringLiteral("preferences-desktop-locale"), QColor(142, 142, 147),
         {i18n("Language"), i18n("Region"), i18n("Locale"), i18n("Translations"), i18n("Formats"), i18n("24-hour time"), i18n("12-hour time"),
          i18n("Clock format"), i18n("Date format"), i18n("Number format"), i18n("Currency"), i18n("Measurement units"), i18n("Paper size")}},
        {QStringLiteral("login-items"), i18n("Login Items & Services"), QStringLiteral("system-run-symbolic"), QColor(142, 142, 147),
         {i18n("Autostart"), i18n("Startup"), i18n("Services"), QStringLiteral("systemd"), i18n("Background"), i18n("Session"), i18n("Restore session"),
          i18n("Log in"), i18n("Reopen apps"), i18n("Empty session"), QStringLiteral("ksmserver")}},
        {QStringLiteral("default-apps"), i18n("Default Apps"), QStringLiteral("applications-all-symbolic"), QColor(142, 142, 147),
         {i18n("Browser"), i18n("Email"), i18n("Terminal"), i18n("File manager"), i18n("Open with")}},
        {QStringLiteral("boot-splash"), i18n("Boot Splash"), QStringLiteral("system-reboot-symbolic"), QColor(142, 142, 147),
         {QStringLiteral("Plymouth"), i18n("Startup screen"), i18n("Boot")}},
    };
    return i;
})
