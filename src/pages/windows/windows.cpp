#include "binding.h"
#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KConfigGroup>
#include <KCModule>
#include <KCModuleLoader>
#include <KLocalizedString>
#include <KPluginMetaData>
#include <KSharedConfig>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusPendingCall>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>

namespace
{
const QString kwinrc = QStringLiteral("kwinrc");
const QString vdmPath = QStringLiteral("/VirtualDesktopManager");
const QString vdmIface = QStringLiteral("org.kde.KWin.VirtualDesktopManager");

struct Desktop {
    uint position;
    QString id;
    QString name;
};

QList<Desktop> desktops()
{
    QList<Desktop> out;
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), vdmPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    msg << vdmIface << QStringLiteral("desktops");
    const QDBusMessage reply = QDBusConnection::sessionBus().call(msg, QDBus::Block, 1500);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return out;
    }
    const QDBusArgument arg = reply.arguments().constFirst().value<QDBusVariant>().variant().value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        Desktop d;
        arg.beginStructure();
        arg >> d.position >> d.id >> d.name;
        arg.endStructure();
        out << d;
    }
    arg.endArray();
    std::sort(out.begin(), out.end(), [](const Desktop &a, const Desktop &b) {
        return a.position < b.position;
    });
    return out;
}

void vdmCall(const QString &method, const QVariantList &args)
{
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), vdmPath, vdmIface, method);
    msg.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(msg);
}

// ------------------------------------------------------------------ Desktop effects

struct Effect {
    QString id;
    QString name;
    QString description;
    QString category;
    QString exclusive;
    bool enabledByDefault;
    QString configModule; // KCM in kwin/effects/configs, if the effect has settings
};

// Effects whose settings live on one of our own pages.
QString settingsPath(const QString &id)
{
    static const QHash<QString, QString> paths = {
        {QStringLiteral("zoom"), QStringLiteral("accessibility")},       {QStringLiteral("magnifier"), QStringLiteral("accessibility")},
        {QStringLiteral("invert"), QStringLiteral("accessibility")},     {QStringLiteral("colorblindnesscorrection"), QStringLiteral("accessibility")},
        {QStringLiteral("shakecursor"), QStringLiteral("accessibility")}, {QStringLiteral("liquidglass"), QStringLiteral("glass")},
    };
    return paths.value(id);
}

// Plumbing effects that other parts of Plasma rely on; not worth a switch.
const QStringList hiddenEffects = {QStringLiteral("kscreen"), QStringLiteral("outputlocator"), QStringLiteral("screentransform"), QStringLiteral("tileseditor"),
                                   QStringLiteral("colorpicker"), QStringLiteral("highlightwindow"), QStringLiteral("screenedge"), QStringLiteral("startupfeedback"),
                                   QStringLiteral("blendchanges"), QStringLiteral("login"), QStringLiteral("logout"), QStringLiteral("sessionquit"),
                                   QStringLiteral("frozenapp"), QStringLiteral("dialogparent")};

QList<Effect> effects()
{
    QList<Effect> out;
    QSet<QString> seen;
    auto add = [&](const QString &id, const QJsonObject &raw, const KPluginMetaData &md) {
        if (id.isEmpty() || seen.contains(id) || hiddenEffects.contains(id) || raw.value(QStringLiteral("X-KWin-Internal")).toBool()) {
            return;
        }
        seen.insert(id);
        out << Effect{id, md.name().isEmpty() ? id : md.name(), md.description(), md.category(), raw.value(QStringLiteral("X-KWin-Exclusive-Category")).toString(),
                      md.isEnabledByDefault(), raw.value(QStringLiteral("X-KDE-ConfigModule")).toString()};
    };
    for (const QString &dir : QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("kwin/builtin-effects"), QStandardPaths::LocateDirectory)) {
        for (const QFileInfo &fi : QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
            const KPluginMetaData md = KPluginMetaData::fromJsonFile(fi.absoluteFilePath());
            add(fi.completeBaseName(), md.rawData(), md);
        }
    }
    for (const QString &dir : QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("kwin/effects"), QStandardPaths::LocateDirectory)) {
        for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString json = fi.absoluteFilePath() + QStringLiteral("/metadata.json");
            if (QFile::exists(json)) {
                const KPluginMetaData md = KPluginMetaData::fromJsonFile(json);
                add(md.pluginId().isEmpty() ? fi.fileName() : md.pluginId(), md.rawData(), md);
            }
        }
    }
    for (const KPluginMetaData &md : KPluginMetaData::findPlugins(QStringLiteral("kwin/effects/plugins"))) {
        add(md.pluginId(), md.rawData(), md);
    }
    std::sort(out.begin(), out.end(), [](const Effect &a, const Effect &b) {
        return a.category != b.category ? a.category < b.category : a.name.localeAwareCompare(b.name) < 0;
    });
    return out;
}

Cfg effectCfg(const Effect &e)
{
    return Cfg{kwinrc, QStringLiteral("Plugins"), e.id + QStringLiteral("Enabled"), e.enabledByDefault};
}

// KWin's effect settings plugins carry no embedded metadata; KWin loads them the same way.
KPluginMetaData effectConfigModule(const Effect &e)
{
    return KPluginMetaData(QStringLiteral("kwin/effects/configs/") + e.configModule, KPluginMetaData::AllowEmptyMetaData);
}

// One effect's settings: KWin's own settings module for it, shown inside a card. Changes are
// saved as they're made (the module asks KWin to reconfigure the effect when it saves).
class EffectSettingsPage : public SettingsPage
{
public:
    EffectSettingsPage(const Effect &e, QWidget *parent)
        : SettingsPage(parent)
    {
        setTitle(e.name);
        m_module = KCModuleLoader::loadModule(effectConfigModule(e), this, QVariantList{e.id});
        Card *card = addCard({}, e.description);
        card->addWidget(m_module->widget(), false);
        m_module->load();
        connect(m_module, &KCModule::needsSaveChanged, this, [this]() {
            if (m_module->needsSave()) {
                m_module->save();
            }
        });
        Card *reset = addCard();
        auto *defaults = Controls::button(i18n("Reset"));
        reset->addRow(i18n("Reset to defaults"), defaults);
        connect(defaults, &QPushButton::clicked, this, [this]() {
            m_module->defaults();
            m_module->save();
        });
        addStretch();
    }

private:
    KCModule *m_module;
};

class EffectsPage : public SettingsPage
{
public:
    explicit EffectsPage(QWidget *parent)
        : SettingsPage(parent)
    {
        setTitle(i18n("Desktop Effects"));
        m_effects = effects();
        QString category;
        Card *card = nullptr;
        for (const Effect &e : std::as_const(m_effects)) {
            if (!card || e.category != category) {
                category = e.category;
                card = addCard(category.isEmpty() ? i18n("Other") : category);
            }
            auto *sw = new Switch;
            const QString own = settingsPath(e.id);
            if (!own.isEmpty() || hasConfig(e)) {
                // iOS-style: the switch turns it on, the › next to it opens its settings.
                auto *more = new ChevronButton;
                more->setToolTip(i18n("%1 Settings", e.name));
                card->addRow(e.name, Controls::hbox({sw, more}), e.description);
                connect(more, &QAbstractButton::clicked, this, [this, own, id = e.id]() {
                    if (own.isEmpty()) {
                        openSubPage(id);
                    } else {
                        Q_EMIT navigateRequested(own);
                    }
                });
            } else {
                card->addRow(e.name, sw, e.description);
            }
            sw->setCheckedSilently(effectCfg(e).read().toBool());
            m_switches.insert(e.id, sw);
            connect(sw, &Switch::toggled, this, [this, e](bool on) {
                setEnabled(e, on);
            });
        }
        addFootnote(i18n("Some effects of the same kind replace each other: turning on one window open/close animation turns the others off."));
        addStretch();
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        for (const Effect &e : std::as_const(m_effects)) {
            if (e.id == id && hasConfig(e)) {
                return new EffectSettingsPage(e, this);
            }
        }
        return nullptr;
    }

private:
    static bool hasConfig(const Effect &e)
    {
        return !e.configModule.isEmpty() && effectConfigModule(e).isValid();
    }

    void setEnabled(const Effect &e, bool on)
    {
        if (on && !e.exclusive.isEmpty()) {
            for (const Effect &other : std::as_const(m_effects)) {
                if (other.id != e.id && other.exclusive == e.exclusive && effectCfg(other).read().toBool()) {
                    effectCfg(other).write(false);
                    Sys::setEffectLoaded(other.id, false);
                    m_switches.value(other.id)->setCheckedSilently(false);
                }
            }
        }
        effectCfg(e).write(on);
        Sys::setEffectLoaded(e.id, on);
    }

    QList<Effect> m_effects;
    QHash<QString, Switch *> m_switches;
};

// ------------------------------------------------------------------ Window rules

class RulesPage : public SettingsPage
{
public:
    explicit RulesPage(QWidget *parent)
        : SettingsPage(parent)
    {
        setTitle(i18n("Window Rules"));
        m_card = addCard();
        addFootnote(i18n("Window rules force size, position, desktop and more for matching windows. Rules are created and edited in KDE's rule editor."));
        auto *add = Controls::button(i18n("Open Rule Editor…"));
        auto *row = Controls::hbox({add});
        static_cast<QBoxLayout *>(row->layout())->insertStretch(0);
        addWidget(row);
        connect(add, &QPushButton::clicked, this, []() {
            Sys::runDetached(QStringLiteral("kcmshell6"), {QStringLiteral("kcm_kwinrules")});
        });
        addStretch();
    }

    void activated() override
    {
        m_card->clear();
        KSharedConfig::Ptr cfg = KSharedConfig::openConfig(QStringLiteral("kwinrulesrc"), KConfig::NoGlobals);
        cfg->reparseConfiguration();
        const QStringList ids = cfg->group(QStringLiteral("General")).readEntry("rules", QStringList());
        for (const QString &id : ids) {
            const KConfigGroup g = cfg->group(id);
            QString match = g.readEntry("wmclass", QString());
            Row *row = m_card->addRow(g.readEntry("Description", id), nullptr, match.isEmpty() ? QString() : i18n("Windows of “%1”", match));
            auto *remove = Controls::button(i18n("Delete"));
            row->setTrailing(remove);
            connect(remove, &QPushButton::clicked, this, [this, id]() {
                removeRule(id);
            });
        }
        if (m_card->isEmpty()) {
            m_card->addRow(i18n("No window rules"))->setEnabled(false);
        }
    }

private:
    void removeRule(const QString &id)
    {
        KSharedConfig::Ptr cfg = KSharedConfig::openConfig(QStringLiteral("kwinrulesrc"), KConfig::NoGlobals);
        KConfigGroup general = cfg->group(QStringLiteral("General"));
        QStringList ids = general.readEntry("rules", QStringList());
        ids.removeAll(id);
        general.writeEntry("rules", ids);
        general.writeEntry("count", ids.size());
        cfg->deleteGroup(id);
        cfg->sync();
        Sys::kwinReconfigure();
        activated();
    }

    Card *m_card;
};

// ------------------------------------------------------------------ Decorations

// Window decoration themes: Breeze plus installed Aurorae themes. data = "library|theme".
QList<QPair<QString, QString>> decorations()
{
    QList<QPair<QString, QString>> out;
    out.append({QStringLiteral("Breeze"), QStringLiteral("org.kde.breeze|Breeze")});
    QSet<QString> seen;
    for (const QString &dir : QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("aurorae/themes"), QStandardPaths::LocateDirectory)) {
        for (const QString &name : QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (!seen.contains(name)) {
                seen.insert(name);
                out.append({name, QStringLiteral("org.kde.kwin.aurorae|__aurorae__svg__") + name});
            }
        }
    }
    std::sort(out.begin() + 1, out.end(), [](const auto &a, const auto &b) {
        return a.first.localeAwareCompare(b.first) < 0;
    });
    return out;
}
} // namespace

// Window Management: virtual desktops, focus, snapping and tiling, title bars and decoration,
// legacy X11 apps; effects and window rules on sub-pages.
class WindowsPage : public SettingsPage
{
public:
    explicit WindowsPage(QWidget *parent)
        : SettingsPage(parent)
    {
        const Reload kwin = Reloads::kwin();

        // Desktops
        m_desktops = addCard(i18n("Virtual Desktops"));
        Card *desk = addCard();
        auto *rows = desk->addPopup(i18n("Rows"));
        for (int i = 1; i <= 4; ++i) {
            rows->addItem(QString::number(i), i);
        }
        rows->setCurrentData(Sys::property(QStringLiteral("org.kde.KWin"), vdmPath, vdmIface, QStringLiteral("rows")).toUInt());
        connect(rows, &PopupButton::activated, this, [rows]() {
            Sys::setProperty(QStringLiteral("org.kde.KWin"), vdmPath, vdmIface, QStringLiteral("rows"), QVariant::fromValue(rows->currentData().toUInt()));
        });
        auto *wrap = desk->addSwitch(i18n("Wrap around when switching desktops"));
        wrap->setCheckedSilently(Sys::property(QStringLiteral("org.kde.KWin"), vdmPath, vdmIface, QStringLiteral("navigationWrappingAround")).toBool());
        connect(wrap, &Switch::toggled, this, [](bool on) {
            Sys::setProperty(QStringLiteral("org.kde.KWin"), vdmPath, vdmIface, QStringLiteral("navigationWrappingAround"), on);
        });
        auto *osd = desk->addSwitch(i18n("Show desktop name when switching"));
        Binding::bind(osd, Cfg{QStringLiteral("plasmashellrc"), QStringLiteral("PlasmaViews/DesktopSwitch"), QStringLiteral("ShowOsd"), false});

        // Windows
        Card *windows = addCard(i18n("Windows"));
        auto *dbl = windows->addPopup(i18n("Double-click a window's title bar to"));
        dbl->addItem(i18n("Maximize"), QStringLiteral("Maximize"));
        dbl->addItem(i18n("Maximize vertically"), QStringLiteral("Maximize (vertical only)"));
        dbl->addItem(i18n("Maximize horizontally"), QStringLiteral("Maximize (horizontal only)"));
        dbl->addItem(i18n("Minimize"), QStringLiteral("Minimize"));
        dbl->addItem(i18n("Shade"), QStringLiteral("Shade"));
        dbl->addItem(i18n("Close"), QStringLiteral("Close"));
        dbl->addItem(i18n("Do nothing"), QStringLiteral("Nothing"));
        Binding::bind(dbl, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("TitlebarDoubleClickCommand"), QStringLiteral("Maximize")}, kwin);
        auto *place = windows->addPopup(i18n("Place new windows"));
        place->addItem(i18n("Minimal overlapping"), QStringLiteral("Smart"));
        place->addItem(i18n("Centered"), QStringLiteral("Centered"));
        place->addItem(i18n("Under the mouse"), QStringLiteral("UnderMouse"));
        place->addItem(i18n("Maximized"), QStringLiteral("Maximizing"));
        place->addItem(i18n("Random"), QStringLiteral("Random"));
        place->addItem(i18n("Top-left corner"), QStringLiteral("ZeroCornered"));
        Binding::bind(place, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("Placement"), QStringLiteral("Centered")}, kwin);
        auto *borderless = windows->addSwitch(i18n("Hide title bars of maximized windows"));
        Binding::bind(borderless, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("BorderlessMaximizedWindows"), false}, kwin);

        // Focus
        Card *focus = addCard(i18n("Focus"));
        auto *policy = focus->addPopup(i18n("Focus follows"));
        policy->addItem(i18n("Click"), QStringLiteral("ClickToFocus"));
        policy->addItem(i18n("Mouse"), QStringLiteral("FocusFollowsMouse"));
        policy->addItem(i18n("Mouse, under pointer"), QStringLiteral("FocusUnderMouse"));
        policy->addItem(i18n("Mouse, strictly under pointer"), QStringLiteral("FocusStrictlyUnderMouse"));
        Binding::bind(policy, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("FocusPolicy"), QStringLiteral("ClickToFocus")}, kwin);
        auto *raise = focus->addSwitch(i18n("Raise focused window automatically"));
        Binding::bind(raise, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("AutoRaise"), false}, kwin);
        auto *stealing = focus->addPopup(i18n("Focus stealing prevention"), i18n("Stops new windows from taking focus while you type"));
        stealing->addItem(i18n("None"), 0);
        stealing->addItem(i18n("Low"), 1);
        stealing->addItem(i18n("Medium"), 2);
        stealing->addItem(i18n("High"), 3);
        stealing->addItem(i18n("Extreme"), 4);
        Binding::bind(stealing, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("FocusStealingPreventionLevel"), 1}, kwin);
        auto *screenFocus = focus->addSwitch(i18n("Separate focus per screen"));
        Binding::bind(screenFocus, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("SeparateScreenFocus"), false}, kwin);

        // Tiling
        Card *tiling = addCard(i18n("Snapping & Tiling"));
        auto *maximize = tiling->addSwitch(i18n("Drag windows to the top edge to maximize"));
        Binding::bind(maximize, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("ElectricBorderMaximize"), true}, kwin);
        auto *tile = tiling->addSwitch(i18n("Drag windows to the side edges to tile"));
        Binding::bind(tile, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("ElectricBorderTiling"), true}, kwin);
        auto *edgeSnap = tiling->addSlider(i18n("Snap to screen edges"), 0, 50);
        edgeSnap->setFormatter([](int v) {
            return v ? i18n("%1 px", v) : i18n("Off");
        });
        Binding::bind(edgeSnap, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("BorderSnapZone"), 10}, Reloads::debounced(kwin, 300));
        auto *winSnap = tiling->addSlider(i18n("Snap to other windows"), 0, 50);
        winSnap->setFormatter([](int v) {
            return v ? i18n("%1 px", v) : i18n("Off");
        });
        Binding::bind(winSnap, Cfg{kwinrc, QStringLiteral("Windows"), QStringLiteral("WindowSnapZone"), 10}, Reloads::debounced(kwin, 300));
        auto *gap = tiling->addSlider(i18n("Gap between tiled windows"), 0, 32);
        gap->setFormatter([](int v) {
            return i18n("%1 px", v);
        });
        Binding::bind(gap, Cfg{kwinrc, QStringLiteral("Tiling"), QStringLiteral("padding"), 4}, Reloads::debounced(kwin, 300));

        // Decoration
        Card *deco = addCard(i18n("Title Bars"));
        auto *theme = deco->addPopup(i18n("Window decoration"));
        for (const auto &d : decorations()) {
            theme->addItem(d.first, d.second);
        }
        const KConfigGroup decoGroup = KSharedConfig::openConfig(kwinrc, KConfig::NoGlobals)->group(QStringLiteral("org.kde.kdecoration2"));
        QString library = decoGroup.readEntry("library", QStringLiteral("org.kde.breeze"));
        // aurorae.v2 is the same theme format.
        if (library.startsWith(QLatin1String("org.kde.kwin.aurorae"))) {
            library = QStringLiteral("org.kde.kwin.aurorae");
        }
        theme->setCurrentData(QString(library + QLatin1Char('|') + decoGroup.readEntry("theme", QStringLiteral("Breeze"))), true);
        connect(theme, &PopupButton::activated, this, [theme]() {
            const QStringList parts = theme->currentData().toString().split(QLatin1Char('|'));
            KConfigGroup g = KSharedConfig::openConfig(kwinrc, KConfig::NoGlobals)->group(QStringLiteral("org.kde.kdecoration2"));
            QString lib = parts.value(0);
            // Keep the v2 Aurorae engine if that's what's in use.
            if (lib == QLatin1String("org.kde.kwin.aurorae") && g.readEntry("library", QString()) == QLatin1String("org.kde.kwin.aurorae.v2")) {
                lib = QStringLiteral("org.kde.kwin.aurorae.v2");
            }
            g.writeEntry("library", lib, KConfig::Notify);
            g.writeEntry("theme", parts.value(1), KConfig::Notify);
            g.sync();
            Sys::kwinReconfigure();
        });
        auto *buttons = deco->addPopup(i18n("Window buttons"));
        buttons->addItem(i18n("Left, like macOS"), QStringLiteral("XIA|"));
        buttons->addItem(i18n("Right"), QStringLiteral("|IAX"));
        buttons->addItem(i18n("Right, with menu on the left"), QStringLiteral("M|IAX"));
        buttons->setCurrentData(QString(decoGroup.readEntry("ButtonsOnLeft", QStringLiteral("MS")) + QLatin1Char('|') + decoGroup.readEntry("ButtonsOnRight", QStringLiteral("HIAX"))), true);
        connect(buttons, &PopupButton::activated, this, [buttons]() {
            const QStringList parts = buttons->currentData().toString().split(QLatin1Char('|'));
            KConfigGroup g = KSharedConfig::openConfig(kwinrc, KConfig::NoGlobals)->group(QStringLiteral("org.kde.kdecoration2"));
            g.writeEntry("ButtonsOnLeft", parts.value(0), KConfig::Notify);
            g.writeEntry("ButtonsOnRight", parts.value(1), KConfig::Notify);
            g.sync();
            Sys::kwinReconfigure();
        });
        auto *border = deco->addPopup(i18n("Border size"));
        border->addItem(i18n("No borders"), QStringLiteral("None"));
        border->addItem(i18n("No side borders"), QStringLiteral("NoSides"));
        border->addItem(i18n("Tiny"), QStringLiteral("Tiny"));
        border->addItem(i18n("Normal"), QStringLiteral("Normal"));
        border->addItem(i18n("Large"), QStringLiteral("Large"));
        Binding::bind(border, Cfg{kwinrc, QStringLiteral("org.kde.kdecoration2"), QStringLiteral("BorderSize"), QStringLiteral("Normal")}, kwin);

        // X11
        Card *x11 = addCard(i18n("Legacy X11 Apps"));
        auto *xscale = x11->addPopup(i18n("Scaling"), i18n("For apps that don't run natively on Wayland"));
        xscale->addItem(i18n("Apply scaling themselves (sharp)"), true);
        xscale->addItem(i18n("Scaled by the system (may be blurry)"), false);
        Binding::bind(xscale, Cfg{kwinrc, QStringLiteral("Xwayland"), QStringLiteral("XwaylandClientsScale"), true}, kwin);

        Card *more = addCard();
        more->addNavRow(QStringLiteral("games-config-theme"), QColor(175, 82, 222), i18n("Desktop Effects"), [this]() {
            openSubPage(QStringLiteral("effects"));
        });
        more->addNavRow(QStringLiteral("view-list-details"), QColor(142, 142, 147), i18n("Window Rules"), [this]() {
            openSubPage(QStringLiteral("rules"));
        });
        addStretch();

    }

    void activated() override
    {
        rebuildDesktops();
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        if (id == QLatin1String("effects")) {
            return new EffectsPage(this);
        }
        if (id == QLatin1String("rules")) {
            return new RulesPage(this);
        }
        return nullptr;
    }

private:
    void rebuildDesktops()
    {
        m_desktops->clear();
        const QList<Desktop> list = desktops();
        for (const Desktop &d : list) {
            auto *name = Controls::field();
            name->setText(d.name);
            name->setMinimumWidth(180);
            auto *remove = Controls::button(i18n("Remove"));
            remove->setEnabled(list.size() > 1);
            Row *row = m_desktops->addRow(i18n("Desktop %1", d.position + 1), Controls::hbox({name, remove}));
            Q_UNUSED(row)
            const QString id = d.id;
            connect(name, &QLineEdit::editingFinished, this, [id, name]() {
                if (!name->text().trimmed().isEmpty()) {
                    vdmCall(QStringLiteral("setDesktopName"), {id, name->text().trimmed()});
                }
            });
            connect(remove, &QPushButton::clicked, this, [this, id]() {
                vdmCall(QStringLiteral("removeDesktop"), {id});
                QTimer::singleShot(250, this, &WindowsPage::rebuildDesktops);
            });
        }
        auto *add = Controls::button(i18n("Add Desktop"));
        m_desktops->addRow(i18np("1 desktop", "%1 desktops", list.size()), add);
        const uint count = list.size();
        connect(add, &QPushButton::clicked, this, [this, count]() {
            vdmCall(QStringLiteral("createDesktop"), {count, i18n("Desktop %1", count + 1)});
            QTimer::singleShot(250, this, &WindowsPage::rebuildDesktops);
        });
    }

    Card *m_desktops;
};

LIQUID_SETTINGS_PAGE(WindowsPage, [] {
    PageInfo i;
    i.id = QStringLiteral("windows");
    i.name = i18n("Window Management");
    i.icon = QStringLiteral("window");
    i.tint = QColor(88, 86, 214);
    i.category = Category::Windows;
    i.order = 0;
    i.keywords = {i18n("Virtual Desktops"), i18n("Spaces"), i18n("Focus"), i18n("Tiling"), i18n("Snap"), i18n("Title bar"), i18n("Decoration"),
                  i18n("Effects"), i18n("Window rules"), QStringLiteral("KWin"), QStringLiteral("Xwayland")};
    i.subPages = {
        {QStringLiteral("effects"), i18n("Desktop Effects"), QStringLiteral("games-config-theme"), QColor(175, 82, 222), {i18n("Animations"), i18n("Wobbly"), i18n("Blur"), i18n("Zoom")}},
        {QStringLiteral("rules"), i18n("Window Rules"), QStringLiteral("view-list-details"), QColor(142, 142, 147), {i18n("Rules"), i18n("Force")}},
    };
    return i;
})
