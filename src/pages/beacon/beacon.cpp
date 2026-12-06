#include "binding.h"
#include "controls.h"
#include "page.h"
#include "registry.h"

#include <KGlobalAccel>
#include <KKeySequenceWidget>
#include <KLocalizedString>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QStandardPaths>

// Beacon: the Meta+Space search. Beacon itself has no settings window; it reads beaconrc and
// watches it with KConfigWatcher, so every switch here applies at once. The shortcut lives in
// kglobalaccel (component "beacon", action "toggle"). Hidden when beacon isn't installed.
namespace
{
const QString Rc = QStringLiteral("beaconrc");
const QString Component = QStringLiteral("beacon");
const QString Action = QStringLiteral("toggle");
const QColor Tint(88, 86, 214);
const QKeySequence DefaultShortcut(Qt::META | Qt::Key_Space);

// kglobalaccel's D-Bus form of a key sequence: (ai), one int per key combination.
struct DBusKeys {
    QList<int> keys;
};

QDBusArgument &operator<<(QDBusArgument &arg, const DBusKeys &k)
{
    arg.beginStructure();
    arg << k.keys;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, DBusKeys &k)
{
    arg.beginStructure();
    arg >> k.keys;
    arg.endStructure();
    return arg;
}
}

Q_DECLARE_METATYPE(DBusKeys)

namespace
{
QDBusMessage accelCall(const QString &method, const QVariantList &args)
{
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.kglobalaccel"), QStringLiteral("/kglobalaccel"),
                                              QStringLiteral("org.kde.KGlobalAccel"), method);
    msg.setArguments(args);
    return msg;
}

// Changes Beacon's shortcut the way System Settings' Shortcuts page does: as a foreign
// component over D-Bus, so the running Beacon is told and keeps owning the action (a QAction
// registered here would mark it inactive when this window closes).
void setShortcut(const QKeySequence &seq)
{
    qDBusRegisterMetaType<DBusKeys>();
    qDBusRegisterMetaType<QList<DBusKeys>>();
    // Same names Beacon registers with; makes sure the action exists before Beacon's first run.
    const QStringList actionId{Component, Action, QStringLiteral("Beacon"), i18n("Open Beacon")};
    auto bus = QDBusConnection::sessionBus();
    bus.call(accelCall(QStringLiteral("doRegister"), {actionId}));
    QList<DBusKeys> keys;
    if (!seq.isEmpty()) {
        DBusKeys k;
        for (int i = 0; i < seq.count(); ++i)
            k.keys << seq[i].toCombined();
        keys << k;
    }
    bus.call(accelCall(QStringLiteral("setForeignShortcutKeys"), {actionId, QVariant::fromValue(keys)}));
}

QKeySequence currentShortcut()
{
    const QList<QKeySequence> keys = KGlobalAccel::self()->globalShortcut(Component, Action);
    return keys.isEmpty() ? QKeySequence() : keys.first();
}

// Liquid Settings' Keyboard page can make Meta+Space switch keyboard layout too.
bool layoutSwitchOnMetaSpace()
{
    const QStringList opts = Cfg{QStringLiteral("kxkbrc"), QStringLiteral("Layout"), QStringLiteral("Options"), QString()}
                                 .read()
                                 .toString()
                                 .split(QLatin1Char(','), Qt::SkipEmptyParts);
    return opts.contains(QLatin1String("grp:win_space_toggle"));
}
}

class BeaconPage : public SettingsPage
{
public:
    explicit BeaconPage(QWidget *parent)
        : SettingsPage(parent)
    {
        addHero(QStringLiteral("search"), Tint, i18n("Beacon"),
                i18n("Press the shortcut anywhere to search apps, files, settings and more, then press Return to open the result."));

        Card *shortcut = addCard();
        m_keys = new KKeySequenceWidget;
        m_keys->setComponentName(Component);
        m_keys->setPatterns(KKeySequenceRecorder::ModifierAndKey);
        m_keys->setMultiKeyShortcutsAllowed(false);
        m_keys->setClearButtonShown(true);
        shortcut->addRow(i18n("Keyboard shortcut"), m_keys);
        auto *reset = Controls::button(i18n("Restore Default"));
        shortcut->addRow(QString(), reset);
        m_conflict = addFootnote(i18n("Meta+Space also switches the keyboard layout. Choose another shortcut here, or another way to switch "
                                      "layouts in Keyboard settings."));
        connect(m_keys, &KKeySequenceWidget::keySequenceChanged, this, [this](const QKeySequence &seq) {
            setShortcut(seq);
            updateConflict();
        });
        connect(reset, &QPushButton::clicked, this, [this] {
            m_keys->setKeySequence(DefaultShortcut); // emits keySequenceChanged
        });

        Card *animations = addCard(i18n("Animations"));
        Binding::bind(animations->addSwitch(i18n("Animate opening"), i18n("The search bar grows in from the middle of the screen")),
                      Cfg{Rc, QStringLiteral("Animations"), QStringLiteral("OpenAnimation"), true});
        Binding::bind(animations->addSwitch(i18n("Animate mode buttons"), i18n("The mode buttons pop out of the search bar")),
                      Cfg{Rc, QStringLiteral("Animations"), QStringLiteral("ButtonAnimation"), true});

        Card *modes = addCard(i18n("Mode Buttons"), i18n("Each mode searches only one kind of thing. Hidden modes are still searched from "
                                                         "the main search."));
        const bool discover = !QStandardPaths::findExecutable(QStringLiteral("plasma-discover")).isEmpty();
        Switch *apps = modes->addSwitch(i18n("App Store"), discover ? QString() : i18n("Needs Discover"));
        Binding::bind(apps, Cfg{Rc, QStringLiteral("Modes"), QStringLiteral("AppStore"), true});
        Binding::bind(modes->addSwitch(i18n("Files")), Cfg{Rc, QStringLiteral("Modes"), QStringLiteral("Files"), true});
        Binding::bind(modes->addSwitch(i18n("Clipboard")), Cfg{Rc, QStringLiteral("Modes"), QStringLiteral("Clipboard"), true});
        addStretch();
    }

    void activated() override
    {
        // Silent: setKeySequence only emits keySequenceChanged when it differs, and it equals
        // what kglobalaccel already has.
        const QSignalBlocker block(m_keys);
        m_keys->setKeySequence(currentShortcut());
        updateConflict();
    }

private:
    void updateConflict()
    {
        m_conflict->setVisible(m_keys->keySequence() == DefaultShortcut && layoutSwitchOnMetaSpace());
    }

    KKeySequenceWidget *m_keys;
    QLabel *m_conflict;
};

LIQUID_SETTINGS_PAGE(BeaconPage, [] {
    PageInfo i;
    i.id = QStringLiteral("beacon");
    i.name = i18n("Beacon");
    i.icon = QStringLiteral("search");
    i.tint = Tint;
    i.category = Category::Desktop;
    i.order = 18;
    i.keywords = {i18n("Search"), i18n("Spotlight"), i18n("Launcher"), i18n("Shortcut"), i18n("Meta+Space"), i18n("Clipboard")};
    i.available = [] {
        return !QStandardPaths::findExecutable(QStringLiteral("beacon")).isEmpty();
    };
    return i;
})
