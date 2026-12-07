#include "liquidshell.h"

#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QDir>
#include <QFile>
#include <QPushButton>
#include <QStandardPaths>
#include <QTimer>

namespace
{
// Hot corner actions. KWin keeps built-in ones in [ElectricBorders] and effect ones as
// BorderActivate lists (ElectricBorder enum values) in the effect's group.
struct CornerAction {
    QString id;
    QString name;
};

QList<CornerAction> cornerActions()
{
    return {
        {QStringLiteral("None"), QStringLiteral("—")},
        {QStringLiteral("overview"), i18n("Overview")},
        {QStringLiteral("windowview"), i18n("Show All Windows")},
        {QStringLiteral("ShowDesktop"), i18n("Show Desktop")},
        {QStringLiteral("LockScreen"), i18n("Lock Screen")},
        {QStringLiteral("KRunner"), i18n("Search (KRunner)")},
        {QStringLiteral("ApplicationLauncher"), i18n("Application Launcher")},
    };
}

struct Corner {
    QString key;  // [ElectricBorders] key
    int border;   // KWin ElectricBorder value
    QString name;
};

QList<Corner> corners()
{
    return {
        {QStringLiteral("TopLeft"), 7, i18n("Top left")},
        {QStringLiteral("TopRight"), 1, i18n("Top right")},
        {QStringLiteral("BottomLeft"), 5, i18n("Bottom left")},
        {QStringLiteral("BottomRight"), 3, i18n("Bottom right")},
    };
}

KSharedConfig::Ptr kwinrc()
{
    KSharedConfig::Ptr c = KSharedConfig::openConfig(QStringLiteral("kwinrc"), KConfig::NoGlobals);
    c->reparseConfiguration();
    return c;
}

QString effectGroup(const QString &id)
{
    return QStringLiteral("Effect-") + id;
}

const char *effectKey(const QString &id)
{
    return id == QLatin1String("windowview") ? "BorderActivateAll" : "BorderActivate";
}

QString cornerAction(const Corner &c)
{
    KSharedConfig::Ptr rc = kwinrc();
    for (const QString &effect : {QStringLiteral("overview"), QStringLiteral("windowview")}) {
        const QList<int> borders = rc->group(effectGroup(effect)).readEntry(effectKey(effect), QList<int>());
        if (borders.contains(c.border)) {
            return effect;
        }
    }
    // KWin's default: top-left opens the Overview.
    const QString builtin = rc->group(QStringLiteral("ElectricBorders")).readEntry(c.key, QStringLiteral("None"));
    if (builtin == QLatin1String("None") && c.border == 7 && !rc->group(effectGroup(QStringLiteral("overview"))).hasKey("BorderActivate")) {
        return QStringLiteral("overview");
    }
    return builtin;
}

void setCornerAction(const Corner &c, const QString &action)
{
    KSharedConfig::Ptr rc = kwinrc();
    for (const QString &effect : {QStringLiteral("overview"), QStringLiteral("windowview")}) {
        KConfigGroup g = rc->group(effectGroup(effect));
        QList<int> borders = g.readEntry(effectKey(effect), QList<int>());
        if (effect == QLatin1String("overview") && !g.hasKey("BorderActivate")) {
            borders = {7}; // make the implicit default explicit before editing it
        }
        borders.removeAll(c.border);
        if (action == effect) {
            borders.append(c.border);
        }
        if (borders.isEmpty()) {
            borders = {9}; // ElectricNone: an empty list would bring back the default
        } else {
            borders.removeAll(9);
        }
        g.writeEntry(effectKey(effect), borders, KConfig::Notify);
    }
    const bool builtin = action != QLatin1String("overview") && action != QLatin1String("windowview");
    rc->group(QStringLiteral("ElectricBorders")).writeEntry(c.key, builtin ? action : QStringLiteral("None"), KConfig::Notify);
    rc->sync();
    // Screen edges for the built-in actions; the effects only re-read their BorderActivate
    // lists when they are reconfigured themselves (as KWin's own Screen Edges settings do).
    Sys::kwinReconfigure();
    Sys::reconfigureEffect(QStringLiteral("overview"));
    Sys::reconfigureEffect(QStringLiteral("windowview"));
}

QString autostartPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/autostart/") + LiquidShell::dockDesktopFile;
}

QString ms(int v)
{
    return i18nc("milliseconds", "%1 ms", v);
}
} // namespace

// Desktop & Dock: liquid-dock behaviour (implemented by the liquidglass effect), filling
// the space above the dock on maximize, and hot corners.
class DockPage : public SettingsPage
{
public:
    explicit DockPage(QWidget *parent)
        : SettingsPage(parent)
    {
        using LiquidShell::effectKey;
        const Reload reload = Reloads::effect(LiquidShell::effectId);
        const Reload slow = Reloads::debounced(reload, 200);

        Card *dock = addCard(i18n("Dock"));
        m_running = new Row(QString());
        m_running->setLeading(new IconTile(QStringLiteral("view-list-icons"), QColor(28, 28, 30), 28));
        auto *restart = Controls::button(i18n("Restart Dock"));
        m_running->setTrailing(restart);
        dock->addWidget(m_running, false);
        connect(restart, &QPushButton::clicked, this, [this]() {
            Sys::run(QStringLiteral("pkill"), {QStringLiteral("-x"), LiquidShell::dockBinary}, this, [this](int, const QString &, const QString &) {
                QTimer::singleShot(400, this, [this]() {
                    Sys::runDetached(LiquidShell::dockBinary);
                    QTimer::singleShot(800, this, &DockPage::refreshStatus);
                });
            });
        });

        m_autostart = dock->addSwitch(i18n("Start the dock when you log in"));
        connect(m_autostart, &Switch::toggled, this, [](bool on) {
            if (!on) {
                QFile::remove(autostartPath());
                return;
            }
            const QString source = QStandardPaths::locate(QStandardPaths::ApplicationsLocation, LiquidShell::dockDesktopFile);
            QDir().mkpath(QFileInfo(autostartPath()).path());
            QFile::copy(source, autostartPath());
        });
        // Icon size; the dock's height follows it (icon plus padding). Shrunk further if the
        // icons wouldn't fit the screen's width. Keep the range and default in step with
        // liquid-dock (dockbackend.cpp).
        auto *size = dock->addSlider(i18n("Size"), 32, 128, i18n("Icon size; the dock's height follows it"));
        size->setFormatter([](int v) {
            return i18nc("pixels", "%1 px", v);
        });
        Binding::bind(size, LiquidShell::dockKey("IconSize", 64));
        Binding::bind(dock->addSwitch(i18n("Automatically hide the dock"), i18n("Slides away while a window overlaps it")),
                      effectKey("DodgeWindows", true), reload);
        Binding::bind(dock->addSwitch(i18n("Show the dock at the bottom edge"), i18n("Pointing at the bottom of the screen brings a hidden dock back")),
                      effectKey("RevealOnEdge", true), reload);
        auto *hide = dock->addSlider(i18n("Hide animation"), 80, 800);
        hide->setFormatter(ms);
        Binding::bind(hide, effectKey("HideDuration", 280), slow);
        auto *delay = dock->addSlider(i18n("Hide again after"), 0, 2000, i18n("Once the pointer has left a revealed dock"));
        delay->setFormatter(ms);
        Binding::bind(delay, effectKey("RevealHideDelay", 400), slow);
        auto *ignore = Controls::field();
        ignore->setPlaceholderText(i18n("Window titles, comma separated"));
        dock->addRow(i18n("Never hide for"), ignore);
        Binding::bind(ignore, Cfg{QStringLiteral("kwinrc"), QStringLiteral("Effect-liquidglass"), QStringLiteral("DodgeIgnore"), QString()}, reload);

        Card *windows = addCard(i18n("Windows"), i18n("Hold Ctrl while maximizing for a normal maximize that covers the dock."));
        Binding::bind(windows->addSwitch(i18n("Maximized windows fill the space above the dock"), i18n("Keeping their rounded corners and shadow")),
                      effectKey("FillOnMaximize", true), reload);
        auto *gap = windows->addSlider(i18n("Gap around filled windows"), 0, 32);
        gap->setFormatter([](int v) {
            return i18nc("pixels", "%1 px", v);
        });
        Binding::bind(gap, effectKey("FillGap", 0.0), slow);
        auto *fill = windows->addSlider(i18n("Fill animation"), 50, 600);
        fill->setFormatter(ms);
        Binding::bind(fill, effectKey("FillAnimationDuration", 150), slow);

        Card *hot = addCard(i18n("Hot Corners"), i18n("Move the pointer into a screen corner to start an action."));
        for (const Corner &c : corners()) {
            auto *popup = hot->addPopup(c.name);
            for (const CornerAction &a : cornerActions()) {
                popup->addItem(a.name, a.id);
            }
            popup->setCurrentData(cornerAction(c), true);
            connect(popup, &QComboBox::activated, this, [popup, c](int i) {
                setCornerAction(c, popup->itemData(i).toString());
            });
            m_corners.append(popup);
        }
        addStretch();
    }

    void activated() override
    {
        refreshStatus();
        m_autostart->setCheckedSilently(QFile::exists(autostartPath()));
        for (int i = 0; i < m_corners.size(); ++i) {
            m_corners[i]->setCurrentData(cornerAction(corners()[i]), true);
        }
    }

private:
    void refreshStatus()
    {
        const bool installed = Sys::hasProgram(LiquidShell::dockBinary);
        int code = 1;
        Sys::output(QStringLiteral("pgrep"), {QStringLiteral("-x"), LiquidShell::dockBinary}, 1000, &code);
        const bool glass = Sys::loadedEffects().contains(LiquidShell::effectId);
        if (!installed) {
            m_running->setText(i18n("Liquid Dock isn't installed"));
            m_running->setSubtitle(i18n("Install liquid-shell to get the dock and the glass effect."));
        } else {
            m_running->setText(code == 0 ? i18n("Liquid Dock is running") : i18n("Liquid Dock isn't running"));
            m_running->setSubtitle(glass ? i18n("Glass effect loaded") : i18n("The liquidglass KWin effect isn't loaded: the dock has no glass"));
        }
    }

    Row *m_running;
    Switch *m_autostart;
    QList<PopupButton *> m_corners;
};

LIQUID_SETTINGS_PAGE(DockPage, [] {
    PageInfo i;
    i.id = QStringLiteral("dock");
    i.name = i18n("Desktop & Dock");
    i.icon = QStringLiteral("view-list-icons");
    i.tint = QColor(28, 28, 30);
    i.category = Category::Desktop;
    i.order = 10;
    i.keywords = {i18n("Dock"), QStringLiteral("liquid-dock"), i18n("Hide"), i18n("Hot corners"), i18n("Screen edges"), i18n("Maximize"), i18n("Fill"),
                  i18n("Autostart dock"), i18n("Size"), i18n("Height"), i18n("Icon size")};
    return i;
})
