#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KLocalizedString>

namespace
{
const QString kwin = QStringLiteral("org.kde.KWin");
const QString deviceIface = QStringLiteral("org.kde.KWin.InputDevice");

QString devicePath(const QString &sysName)
{
    return QStringLiteral("/org/kde/KWin/InputDevice/") + sysName;
}

QVariant prop(const QString &dev, const QString &name)
{
    return Sys::property(kwin, devicePath(dev), deviceIface, name);
}

void setProp(const QString &dev, const QString &name, const QVariant &value)
{
    Sys::setProperty(kwin, devicePath(dev), deviceIface, name, value);
}

QStringList devices(bool touchpads)
{
    QStringList out;
    const QStringList all = Sys::property(kwin, QStringLiteral("/org/kde/KWin/InputDevice"), QStringLiteral("org.kde.KWin.InputDeviceManager"),
                                          QStringLiteral("devicesSysNames"))
                                .toStringList();
    for (const QString &d : all) {
        if (!prop(d, QStringLiteral("pointer")).toBool() || prop(d, QStringLiteral("alphaNumericKeyboard")).toBool()
            || prop(d, QStringLiteral("tabletTool")).toBool()) {
            continue;
        }
        if (prop(d, QStringLiteral("touchpad")).toBool() == touchpads) {
            out << d;
        }
    }
    return out;
}
} // namespace

// Mouse or Trackpad: settings go straight to KWin's input devices over D-Bus; KWin saves them
// per device in kcminputrc, the same place Plasma's own settings use.
class PointerPage : public SettingsPage
{
public:
    PointerPage(bool touchpad, QWidget *parent)
        : SettingsPage(parent)
        , m_touchpad(touchpad)
    {
        m_picker = addCard();
        m_device = m_picker->addPopup(m_touchpad ? i18n("Trackpad") : i18n("Mouse"));
        connect(m_device, &PopupButton::activated, this, [this]() {
            rebuild();
        });
        m_card = addCard(i18n("Point & Click"));
        m_scroll = addCard(i18n("Scroll"));
        m_empty = addFootnote(QString());
        addStretch();
    }

    void activated() override
    {
        const QString current = m_device->currentData().toString();
        m_device->clear();
        for (const QString &d : devices(m_touchpad)) {
            m_device->addItem(prop(d, QStringLiteral("name")).toString(), d);
        }
        if (current.isEmpty() || m_device->findData(current) < 0) {
            m_device->setCurrentIndex(0);
        } else {
            m_device->setCurrentData(current);
        }
        m_picker->setVisible(m_device->count() > 1);
        rebuild();
    }

private:
    QString device() const
    {
        return m_device->currentData().toString();
    }

    bool supports(const QString &what) const
    {
        return prop(device(), what).toBool();
    }

    Switch *addToggle(Card *card, const QString &text, const QString &subtitle, const QString &property, const QString &supportProperty)
    {
        if (!supportProperty.isEmpty() && !supports(supportProperty)) {
            return nullptr;
        }
        auto *sw = card->addSwitch(text, subtitle);
        sw->setCheckedSilently(prop(device(), property).toBool());
        const QString dev = device();
        connect(sw, &Switch::toggled, this, [dev, property](bool on) {
            setProp(dev, property, on);
        });
        return sw;
    }

    void rebuild()
    {
        m_card->clear();
        m_scroll->clear();
        const bool any = !device().isEmpty();
        m_card->setVisible(any);
        m_scroll->setVisible(any);
        m_empty->setText(any ? QString() : (m_touchpad ? i18n("No trackpad connected.") : i18n("No mouse connected.")));
        if (!any) {
            return;
        }
        const QString dev = device();

        if (supports(QStringLiteral("supportsPointerAcceleration"))) {
            auto *speed = m_card->addSlider(i18n("Tracking speed"), -100, 100);
            speed->setLabels(i18n("Slow"), i18n("Fast"));
            speed->setFormatter([](int) {
                return QString();
            });
            speed->setValue(int(prop(dev, QStringLiteral("pointerAcceleration")).toDouble() * 100));
            connect(speed, &Slider::changed, this, [dev](int v) {
                setProp(dev, QStringLiteral("pointerAcceleration"), v / 100.0);
            });
        }
        if (supports(QStringLiteral("supportsPointerAccelerationProfileFlat"))) {
            auto *accel = m_card->addSwitch(i18n("Pointer acceleration"), i18n("Moving faster takes the pointer further"));
            accel->setCheckedSilently(!prop(dev, QStringLiteral("pointerAccelerationProfileFlat")).toBool());
            connect(accel, &Switch::toggled, this, [dev](bool on) {
                setProp(dev, QStringLiteral("pointerAccelerationProfileFlat"), !on);
                setProp(dev, QStringLiteral("pointerAccelerationProfileAdaptive"), on);
            });
        }
        if (m_touchpad) {
            addToggle(m_card, i18n("Tap to click"), i18n("Tap with one finger"), QStringLiteral("tapToClick"), QStringLiteral("tapFingerCount"));
            addToggle(m_card, i18n("Tap and drag"), QString(), QStringLiteral("tapAndDrag"), QString());
            addToggle(m_card, i18n("Ignore while typing"), QString(), QStringLiteral("disableWhileTyping"), QStringLiteral("supportsDisableWhileTyping"));
            if (supports(QStringLiteral("supportsClickMethodClickfinger")) && supports(QStringLiteral("supportsClickMethodAreas"))) {
                auto *secondary = m_card->addPopup(i18n("Secondary click"));
                secondary->addItem(i18n("Click with two fingers"), true);
                secondary->addItem(i18n("Click in the bottom-right corner"), false);
                secondary->setCurrentData(prop(dev, QStringLiteral("clickMethodClickfinger")).toBool());
                connect(secondary, &PopupButton::activated, this, [dev, secondary]() {
                    const bool finger = secondary->currentData().toBool();
                    setProp(dev, QStringLiteral("clickMethodClickfinger"), finger);
                    setProp(dev, QStringLiteral("clickMethodAreas"), !finger);
                });
            }
        } else {
            addToggle(m_card, i18n("Left-handed"), i18n("Swap the left and right buttons"), QStringLiteral("leftHanded"), QStringLiteral("supportsLeftHanded"));
            addToggle(m_card, i18n("Middle-click by pressing both buttons"), QString(), QStringLiteral("middleEmulation"),
                      QStringLiteral("supportsMiddleEmulation"));
        }

        addToggle(m_scroll, i18n("Natural scrolling"), i18n("Content follows your fingers"), QStringLiteral("naturalScroll"),
                  QStringLiteral("supportsNaturalScroll"));
        auto *factor = m_scroll->addSlider(i18n("Scrolling speed"), 1, 40);
        factor->setLabels(i18n("Slow"), i18n("Fast"));
        factor->setFormatter([](int v) {
            return QStringLiteral("%1×").arg(v / 4.0);
        });
        factor->setValue(int(prop(dev, QStringLiteral("scrollFactor")).toDouble() * 4));
        connect(factor, &Slider::changed, this, [dev](int v) {
            setProp(dev, QStringLiteral("scrollFactor"), v / 4.0);
        });
        if (m_touchpad && supports(QStringLiteral("supportsScrollEdge")) && supports(QStringLiteral("supportsScrollTwoFinger"))) {
            auto *method = m_scroll->addPopup(i18n("Scroll with"));
            method->addItem(i18n("Two fingers"), true);
            method->addItem(i18n("The touchpad edge"), false);
            method->setCurrentData(prop(dev, QStringLiteral("scrollTwoFinger")).toBool());
            connect(method, &PopupButton::activated, this, [dev, method]() {
                const bool two = method->currentData().toBool();
                setProp(dev, QStringLiteral("scrollTwoFinger"), two);
                setProp(dev, QStringLiteral("scrollEdge"), !two);
            });
        }
    }

    bool m_touchpad;
    Card *m_picker;
    PopupButton *m_device;
    Card *m_card;
    Card *m_scroll;
    QLabel *m_empty;
};

class MousePage : public PointerPage
{
public:
    explicit MousePage(QWidget *parent)
        : PointerPage(false, parent)
    {
    }
};

class TrackpadPage : public PointerPage
{
public:
    explicit TrackpadPage(QWidget *parent)
        : PointerPage(true, parent)
    {
    }
};

LIQUID_SETTINGS_PAGE(MousePage, [] {
    PageInfo i;
    i.id = QStringLiteral("mouse");
    i.name = i18n("Mouse");
    i.icon = QStringLiteral("input-mouse");
    i.tint = QColor(142, 142, 147);
    i.category = Category::Input;
    i.order = 10;
    i.keywords = {i18n("Pointer"), i18n("Tracking speed"), i18n("Acceleration"), i18n("Natural scrolling"), i18n("Left-handed")};
    i.available = [] {
        static const bool any = !devices(false).isEmpty();
        return any;
    };
    return i;
})

LIQUID_SETTINGS_PAGE(TrackpadPage, [] {
    PageInfo i;
    i.id = QStringLiteral("trackpad");
    i.name = i18n("Trackpad");
    i.icon = QStringLiteral("input-touchpad");
    i.tint = QColor(142, 142, 147);
    i.category = Category::Input;
    i.order = 20;
    i.keywords = {i18n("Touchpad"), i18n("Tap to click"), i18n("Natural scrolling"), i18n("Gestures")};
    i.available = [] {
        static const bool any = !devices(true).isEmpty();
        return any;
    };
    return i;
})
