#include "binding.h"
#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KLocalizedString>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QStandardPaths>

// Accessibility: KWin's zoom, magnifier and colour effects, and the keyboard and pointer aids
// KWin reads from kaccessrc. Keys and defaults are those of the kcmaccessibility*.kcfg schemas;
// effects are switched as the Accessibility KCM does (write [Plugins], then load or unload).
namespace
{
const QString kwinrc = QStringLiteral("kwinrc");
const QString kaccessrc = QStringLiteral("kaccessrc");
const QString plugins = QStringLiteral("Plugins");

Cfg plugin(const QString &effect, bool def)
{
    return Cfg{kwinrc, plugins, effect + QStringLiteral("Enabled"), def};
}

// Writes `<effect>Enabled` and loads or unloads the effect right away.
void bindEffect(Switch *s, const QString &effect, bool def)
{
    const Cfg cfg = plugin(effect, def);
    s->setCheckedSilently(cfg.read().toBool());
    QObject::connect(s, &Switch::toggled, s, [cfg, effect](bool on) {
        cfg.write(on);
        Sys::setEffectLoaded(effect, on);
    });
}

QString milliseconds(int ms)
{
    return ms >= 1000 && ms % 1000 == 0 ? i18np("1 second", "%1 seconds", ms / 1000) : i18n("%1 ms", ms);
}

void fillDelays(PopupButton *p, const Cfg &cfg)
{
    for (int ms : {100, 200, 300, 500, 750, 1000, 1500, 2000}) {
        p->addItem(milliseconds(ms), ms);
    }
    const int current = cfg.read().toInt();
    if (p->findData(current) < 0) {
        p->addItem(milliseconds(current), current);
    }
}
} // namespace

class AccessibilityPage : public SettingsPage
{
public:
    explicit AccessibilityPage(QWidget *parent)
        : SettingsPage(parent)
    {
        addHero(QStringLiteral("preferences-desktop-accessibility"), QColor(0, 122, 255), i18n("Accessibility"),
                i18n("Make the screen, keyboard and pointer easier to use."));

        // --- Zoom
        Card *zoom = addCard(i18n("Zoom"), i18n("Zoom in and out with Meta+= and Meta+−, and back to normal with Meta+0."));
        m_zoom = zoom->addSwitch(i18n("Zoom the whole screen"), i18n("With the keyboard shortcuts or Meta+Ctrl and the scroll wheel"));
        m_zoom->setCheckedSilently(plugin(QStringLiteral("zoom"), true).read().toBool());
        auto *step = zoom->addPopup(i18n("Zoom step"));
        for (double f : {1.1, 1.2, 1.5, 2.0}) {
            step->addItem(QStringLiteral("%1×").arg(QLocale().toString(f, 'g', 2)), f);
        }
        Binding::bind(step, Cfg{kwinrc, QStringLiteral("Effect-zoom"), QStringLiteral("ZoomFactor"), 1.2}, Reloads::effect(QStringLiteral("zoom")));
        auto *tracking = zoom->addPopup(i18n("When the pointer moves"));
        tracking->addItem(i18n("Move the image with it"), 0u);
        tracking->addItem(i18n("Keep the pointer centred"), 1u);
        tracking->addItem(i18n("Move at the screen edges"), 2u);
        tracking->addItem(i18n("Don't move the image"), 3u);
        Binding::bind(tracking, Cfg{kwinrc, QStringLiteral("Effect-zoom"), QStringLiteral("MouseTracking"), 0u}, Reloads::effect(QStringLiteral("zoom")));
        Binding::bind(zoom->addSwitch(i18n("Follow the text cursor")),
                      Cfg{kwinrc, QStringLiteral("Effect-zoom"), QStringLiteral("EnableTextCaretTracking"), false}, Reloads::effect(QStringLiteral("zoom")));

        // The magnifier and full-screen zoom share the shortcuts, so only one can be on.
        m_magnifier = zoom->addSwitch(i18n("Use a magnifying glass instead"), i18n("Zooms only the area around the pointer"));
        m_magnifier->setCheckedSilently(plugin(QStringLiteral("magnifier"), false).read().toBool());
        auto *size = zoom->addPopup(i18n("Magnifying glass size"));
        for (int px : {150, 200, 300, 400, 600}) {
            size->addItem(QStringLiteral("%1 × %1").arg(px), px);
        }
        size->setCurrentData(Cfg{kwinrc, QStringLiteral("Effect-magnifier"), QStringLiteral("Width"), 200}.read().toInt(), true);
        connect(size, &QComboBox::activated, this, [size](int i) {
            const int px = size->itemData(i).toInt();
            Cfg{kwinrc, QStringLiteral("Effect-magnifier"), QStringLiteral("Width"), 200}.write(px);
            Cfg{kwinrc, QStringLiteral("Effect-magnifier"), QStringLiteral("Height"), 200}.write(px);
            Sys::reconfigureEffect(QStringLiteral("magnifier"));
        });
        m_steps = {step, tracking};
        m_size = size;
        connect(m_zoom, &Switch::toggled, this, [this](bool on) {
            setZoomMode(on, on ? false : m_magnifier->isChecked());
        });
        connect(m_magnifier, &Switch::toggled, this, [this](bool on) {
            setZoomMode(on ? false : m_zoom->isChecked(), on);
        });

        // --- Display
        Card *display = addCard(i18n("Display"));
        bindEffect(display->addSwitch(i18n("Invert colours with Meta+Ctrl+I"), i18n("Press the shortcut to invert the screen, and again to go back")), QStringLiteral("invert"), false);
        m_filters = display->addSwitch(i18n("Colour filters"), i18n("Helps tell colours apart with colour blindness"));
        bindEffect(m_filters, QStringLiteral("colorblindnesscorrection"), false);
        const QString cbGroup = QStringLiteral("Effect-colorblindnesscorrection");
        const Reload cbReload = Reloads::effect(QStringLiteral("colorblindnesscorrection"));
        m_filterMode = display->addPopup(i18n("Filter"));
        m_filterMode->addItem(i18n("Red/green (protanopia)"), 0u);
        m_filterMode->addItem(i18n("Green/red (deuteranopia)"), 1u);
        m_filterMode->addItem(i18n("Blue/yellow (tritanopia)"), 2u);
        m_filterMode->addItem(i18n("Greyscale"), 3u);
        Binding::bind(m_filterMode, Cfg{kwinrc, cbGroup, QStringLiteral("Mode"), 0u}, cbReload);
        m_intensity = display->addSlider(i18n("Intensity"), 0, 100);
        m_intensity->setFormatter([](int v) {
            return QStringLiteral("%1 %").arg(v);
        });
        Binding::bind(m_intensity, Cfg{kwinrc, cbGroup, QStringLiteral("Intensity"), 1.0}, Reloads::debounced(cbReload), 100.0);
        connect(m_filters, &Switch::toggled, this, &AccessibilityPage::updateEnabled);

        m_shake = display->addSwitch(i18n("Shake the pointer to find it"), i18n("It grows for a moment"));
        bindEffect(m_shake, QStringLiteral("shakecursor"), true);
        m_shakeSize = display->addPopup(i18n("Pointer grows to"));
        for (double f : {2.0, 3.0, 4.0, 5.0}) {
            m_shakeSize->addItem(QStringLiteral("%1×").arg(QLocale().toString(f)), f);
        }
        Binding::bind(m_shakeSize, Cfg{kwinrc, QStringLiteral("Effect-shakecursor"), QStringLiteral("Magnification"), 3.0},
                      Reloads::effect(QStringLiteral("shakecursor")));
        connect(m_shake, &Switch::toggled, this, &AccessibilityPage::updateEnabled);
        display->addNavRow(QStringLiteral("preferences-desktop-theme-global"), QColor(0, 122, 255), i18n("Reduce transparency, text size and contrast"),
                           [this]() {
                               Q_EMIT navigateRequested(QStringLiteral("appearance"));
                           });

        // --- Keyboard (KWin reads kaccessrc [Keyboard] and follows changes on its own)
        const QString kb = QStringLiteral("Keyboard");
        Card *keyboard = addCard(i18n("Keyboard"));
        m_sticky = keyboard->addSwitch(i18n("Sticky keys"), i18n("Press Shift, Ctrl, Alt or Meta one at a time instead of holding them"));
        Binding::bind(m_sticky, Cfg{kaccessrc, kb, QStringLiteral("StickyKeys"), false});
        m_stickyLatch = keyboard->addSwitch(i18n("Press a modifier twice to lock it"));
        Binding::bind(m_stickyLatch, Cfg{kaccessrc, kb, QStringLiteral("StickyKeysLatch"), true});
        m_stickyOff = keyboard->addSwitch(i18n("Turn off when two keys are pressed together"));
        Binding::bind(m_stickyOff, Cfg{kaccessrc, kb, QStringLiteral("StickyKeysAutoOff"), false});
        connect(m_sticky, &Switch::toggled, this, &AccessibilityPage::updateEnabled);

        m_slow = keyboard->addSwitch(i18n("Slow keys"), i18n("A key only counts after it's held down for a moment"));
        Binding::bind(m_slow, Cfg{kaccessrc, kb, QStringLiteral("SlowKeys"), false});
        m_slowDelay = keyboard->addPopup(i18n("Hold for"));
        const Cfg slowDelay{kaccessrc, kb, QStringLiteral("SlowKeysDelay"), 500};
        fillDelays(m_slowDelay, slowDelay);
        Binding::bind(m_slowDelay, slowDelay);
        connect(m_slow, &Switch::toggled, this, &AccessibilityPage::updateEnabled);

        m_bounce = keyboard->addSwitch(i18n("Bounce keys"), i18n("Ignore a key pressed again too quickly"));
        Binding::bind(m_bounce, Cfg{kaccessrc, kb, QStringLiteral("BounceKeys"), false});
        m_bounceDelay = keyboard->addPopup(i18n("Ignore repeats within"));
        const Cfg bounceDelay{kaccessrc, kb, QStringLiteral("BounceKeysDelay"), 500};
        fillDelays(m_bounceDelay, bounceDelay);
        Binding::bind(m_bounceDelay, bounceDelay);
        connect(m_bounce, &Switch::toggled, this, &AccessibilityPage::updateEnabled);

        Binding::bind(keyboard->addSwitch(i18n("Beep when Caps Lock or Num Lock changes")), Cfg{kaccessrc, kb, QStringLiteral("ToggleKeysBeep"), false});

        // --- Pointer & alerts
        Card *pointer = addCard(i18n("Pointer & Alerts"));
        Binding::bind(pointer->addSwitch(i18n("Mouse keys"), i18n("Move the pointer with the number pad")),
                      Cfg{kaccessrc, QStringLiteral("Mouse"), QStringLiteral("MouseKeys"), false});
        m_flash = pointer->addSwitch(i18n("Flash the screen for alerts"), i18n("Instead of, or as well as, the alert sound"));
        Binding::bind(m_flash, Cfg{kaccessrc, QStringLiteral("Bell"), QStringLiteral("VisibleBell"), false});
        m_flashInvert = pointer->addPopup(i18n("Flash by"));
        m_flashInvert->addItem(i18n("Tinting the screen"), false);
        m_flashInvert->addItem(i18n("Inverting the screen"), true);
        Binding::bind(m_flashInvert, Cfg{kaccessrc, QStringLiteral("Bell"), QStringLiteral("VisibleBellInvert"), false});
        connect(m_flash, &Switch::toggled, this, &AccessibilityPage::updateEnabled);

        // --- Screen reader (Orca), through kded's screen reader module like the KCM.
        if (!QStandardPaths::findExecutable(QStringLiteral("orca")).isEmpty()) {
            Card *reader = addCard(i18n("Screen Reader"), i18n("Toggle with Meta+Alt+S."));
            auto *on = reader->addSwitch(i18n("Read the screen aloud"), i18n("Uses Orca"));
            Binding::bind(on, Cfg{kaccessrc, QStringLiteral("ScreenReader"), QStringLiteral("Enabled"), false});
            connect(on, &Switch::toggled, this, [](bool enabled) {
                auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.kded6"), QStringLiteral("/modules/screenreader"),
                                                          QStringLiteral("org.kde.screenreader"), QStringLiteral("setEnabled"));
                msg << enabled;
                QDBusConnection::sessionBus().asyncCall(msg);
            });
        } else {
            addFootnote(i18n("To use a screen reader, install the orca package."));
        }
        addStretch();
        updateEnabled();
    }

    void activated() override
    {
        m_zoom->setCheckedSilently(plugin(QStringLiteral("zoom"), true).read().toBool());
        m_magnifier->setCheckedSilently(plugin(QStringLiteral("magnifier"), false).read().toBool());
        updateEnabled();
    }

private:
    void setZoomMode(bool zoom, bool magnifier)
    {
        m_zoom->setCheckedSilently(zoom);
        m_magnifier->setCheckedSilently(magnifier);
        plugin(QStringLiteral("zoom"), true).write(zoom);
        plugin(QStringLiteral("magnifier"), false).write(magnifier);
        // As the KCM: unload both, then load the one that's on, so the shortcuts go to it.
        Sys::setEffectLoaded(QStringLiteral("zoom"), false);
        Sys::setEffectLoaded(QStringLiteral("magnifier"), false);
        if (zoom) {
            Sys::setEffectLoaded(QStringLiteral("zoom"), true);
        } else if (magnifier) {
            Sys::setEffectLoaded(QStringLiteral("magnifier"), true);
        }
        updateEnabled();
    }

    void updateEnabled()
    {
        for (QWidget *w : m_steps) {
            w->setEnabled(m_zoom->isChecked());
        }
        m_size->setEnabled(m_magnifier->isChecked());
        m_filterMode->setEnabled(m_filters->isChecked());
        m_intensity->setEnabled(m_filters->isChecked());
        m_shakeSize->setEnabled(m_shake->isChecked());
        m_stickyLatch->setEnabled(m_sticky->isChecked());
        m_stickyOff->setEnabled(m_sticky->isChecked());
        m_slowDelay->setEnabled(m_slow->isChecked());
        m_bounceDelay->setEnabled(m_bounce->isChecked());
        m_flashInvert->setEnabled(m_flash->isChecked());
    }

    Switch *m_zoom;
    Switch *m_magnifier;
    QList<QWidget *> m_steps;
    PopupButton *m_size;
    Switch *m_filters;
    PopupButton *m_filterMode;
    Slider *m_intensity;
    Switch *m_shake;
    PopupButton *m_shakeSize;
    Switch *m_sticky;
    Switch *m_stickyLatch;
    Switch *m_stickyOff;
    Switch *m_slow;
    PopupButton *m_slowDelay;
    Switch *m_bounce;
    PopupButton *m_bounceDelay;
    Switch *m_flash;
    PopupButton *m_flashInvert;
};

LIQUID_SETTINGS_PAGE(AccessibilityPage, [] {
    PageInfo i;
    i.id = QStringLiteral("accessibility");
    i.name = i18n("Accessibility");
    i.icon = QStringLiteral("preferences-desktop-accessibility");
    i.tint = QColor(0, 122, 255);
    i.category = Category::System;
    i.order = 30;
    i.keywords = {i18n("Zoom"),          i18n("Magnifier"),     i18n("Magnifying glass"), i18n("Invert colours"), i18n("Invert colors"),
                  i18n("Colour filter"), i18n("Color filter"),  i18n("Colour blindness"), i18n("Color blindness"), i18n("Greyscale"),
                  i18n("Grayscale"),     i18n("Shake cursor"),  i18n("Sticky keys"),      i18n("Slow keys"),      i18n("Bounce keys"),
                  i18n("Mouse keys"),    i18n("Visible bell"),  i18n("Flash screen"),     i18n("Screen reader"),  i18n("Orca"),
                  i18n("Vision"),        i18n("Hearing"),       i18n("Motor")};
    return i;
})
