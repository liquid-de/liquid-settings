#include "binding.h"
#include "controls.h"
#include "registry.h"
#include "shortcuts.h"

#include <KLocalizedString>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QFile>
#include <QXmlStreamReader>

namespace
{
const QString kxkb = QStringLiteral("kxkbrc");

void reloadLayouts()
{
    QDBusConnection::sessionBus().send(QDBusMessage::createSignal(QStringLiteral("/Layouts"), QStringLiteral("org.kde.keyboard"), QStringLiteral("reloadConfig")));
}

struct Layout {
    QString name;
    QString description;
};

// All XKB layouts (top-level, no variants) from the evdev rules.
QList<Layout> xkbLayouts()
{
    QList<Layout> out;
    QFile f(QStringLiteral("/usr/share/X11/xkb/rules/evdev.xml"));
    if (!f.open(QIODevice::ReadOnly)) {
        return out;
    }
    QXmlStreamReader xml(&f);
    bool inLayout = false;
    bool inVariant = false;
    Layout current;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            if (xml.name() == QLatin1String("layout")) {
                inLayout = true;
                current = {};
            } else if (xml.name() == QLatin1String("variant")) {
                inVariant = true;
            } else if (inLayout && !inVariant && xml.name() == QLatin1String("name") && current.name.isEmpty()) {
                current.name = xml.readElementText();
            } else if (inLayout && !inVariant && xml.name() == QLatin1String("description") && current.description.isEmpty()) {
                current.description = xml.readElementText();
            }
        } else if (xml.isEndElement()) {
            if (xml.name() == QLatin1String("variant")) {
                inVariant = false;
            } else if (xml.name() == QLatin1String("layout")) {
                inLayout = false;
                if (!current.name.isEmpty()) {
                    out << current;
                }
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const Layout &a, const Layout &b) {
        return a.description.localeAwareCompare(b.description) < 0;
    });
    return out;
}

// XKB options are one comma-separated list; each popup owns one prefix ("grp:", "caps:").
QString optionWithPrefix(const QStringList &options, const QStringList &prefixes)
{
    for (const QString &o : options) {
        for (const QString &p : prefixes) {
            if (o.startsWith(p)) {
                return o;
            }
        }
    }
    return {};
}
} // namespace

// Keyboard: key repeat, NumLock, layouts and the layout-switch / Caps Lock options.
class KeyboardPage : public SettingsPage
{
public:
    explicit KeyboardPage(QWidget *parent)
        : SettingsPage(parent)
    {
        const QString input = QStringLiteral("kcminputrc");
        Card *repeat = addCard();
        auto *mode = repeat->addPopup(i18n("When a key is held down"));
        mode->addItem(i18n("Repeat it"), QStringLiteral("repeat"));
        mode->addItem(i18n("Show accented characters"), QStringLiteral("accent"));
        mode->addItem(i18n("Do nothing"), QStringLiteral("nothing"));
        Binding::bind(mode, Cfg{input, QStringLiteral("Keyboard"), QStringLiteral("KeyRepeat"), QStringLiteral("repeat")}, reloadLayouts);
        auto *rate = repeat->addSlider(i18n("Key repeat rate"), 5, 80);
        rate->setLabels(i18n("Slow"), i18n("Fast"));
        rate->setFormatter([](int v) {
            return i18n("%1/s", v);
        });
        Binding::bind(rate, Cfg{input, QStringLiteral("Keyboard"), QStringLiteral("RepeatRate"), 25}, Reloads::debounced(reloadLayouts, 300));
        auto *delay = repeat->addSlider(i18n("Delay until repeat"), 100, 1000);
        delay->setLabels(i18n("Short"), i18n("Long"));
        delay->setFormatter([](int v) {
            return i18n("%1 ms", v);
        });
        Binding::bind(delay, Cfg{input, QStringLiteral("Keyboard"), QStringLiteral("RepeatDelay"), 600}, Reloads::debounced(reloadLayouts, 300));
        auto *numlock = repeat->addPopup(i18n("NumLock at login"));
        numlock->addItem(i18n("On"), 0);
        numlock->addItem(i18n("Off"), 1);
        numlock->addItem(i18n("Leave unchanged"), 2);
        Binding::bind(numlock, Cfg{input, QStringLiteral("Keyboard"), QStringLiteral("NumLock"), 2});
        auto *test = Controls::field();
        test->setPlaceholderText(i18n("Type here to test"));
        repeat->addWidget(test);

        Card *shortcuts = addCard();
        shortcuts->addNavRow(QStringLiteral("preferences-desktop-keyboard-shortcut"), QColor(142, 142, 147), i18n("Keyboard Shortcuts"), [this]() {
            openSubPage(QStringLiteral("shortcuts"));
        });

        addHeading(i18n("Input Sources"));
        m_layouts = addCard();
        Card *options = addCard();
        m_switch = options->addPopup(i18n("Switch input source with"));
        m_switch->addItem(i18n("Keyboard shortcut only (Meta+Alt+K)"), QString());
        m_switch->addItem(i18n("Meta+Space"), QStringLiteral("grp:win_space_toggle"));
        m_switch->addItem(i18n("Alt+Shift"), QStringLiteral("grp:alt_shift_toggle"));
        m_switch->addItem(i18n("Ctrl+Shift"), QStringLiteral("grp:ctrl_shift_toggle"));
        m_switch->addItem(i18n("Caps Lock"), QStringLiteral("grp:caps_toggle"));
        m_caps = options->addPopup(i18n("Caps Lock key"));
        m_caps->addItem(i18n("Caps Lock"), QString());
        m_caps->addItem(i18n("Escape"), QStringLiteral("caps:escape"));
        m_caps->addItem(i18n("Control"), QStringLiteral("ctrl:nocaps"));
        m_caps->addItem(i18n("Backspace"), QStringLiteral("caps:backspace"));
        m_caps->addItem(i18n("Disabled"), QStringLiteral("caps:none"));
        m_compose = options->addPopup(i18n("Compose key"));
        m_compose->addItem(i18n("None"), QString());
        m_compose->addItem(i18n("Right Alt"), QStringLiteral("compose:ralt"));
        m_compose->addItem(i18n("Right Ctrl"), QStringLiteral("compose:rctrl"));
        m_compose->addItem(i18n("Menu"), QStringLiteral("compose:menu"));
        m_compose->addItem(i18n("Right Meta"), QStringLiteral("compose:rwin"));
        for (PopupButton *p : {m_switch, m_caps, m_compose}) {
            connect(p, &PopupButton::activated, this, &KeyboardPage::writeOptions);
        }
        addStretch();

        loadOptions();
    }

    void activated() override
    {
        rebuildLayouts();
    }

private:
    QStringList options() const
    {
        return Cfg{kxkb, QStringLiteral("Layout"), QStringLiteral("Options"), QString()}.read().toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
    }

    void loadOptions()
    {
        const QStringList opts = options();
        m_switch->setCurrentData(optionWithPrefix(opts, {QStringLiteral("grp:")}));
        m_caps->setCurrentData(optionWithPrefix(opts, {QStringLiteral("caps:"), QStringLiteral("ctrl:nocaps")}));
        m_compose->setCurrentData(optionWithPrefix(opts, {QStringLiteral("compose:")}));
    }

    void writeOptions()
    {
        QStringList opts;
        for (const QString &o : options()) {
            if (!o.startsWith(QLatin1String("grp:")) && !o.startsWith(QLatin1String("caps:")) && o != QLatin1String("ctrl:nocaps")
                && !o.startsWith(QLatin1String("compose:"))) {
                opts << o;
            }
        }
        for (PopupButton *p : {m_switch, m_caps, m_compose}) {
            if (!p->currentData().toString().isEmpty()) {
                opts << p->currentData().toString();
            }
        }
        Cfg{kxkb, QStringLiteral("Layout"), QStringLiteral("ResetOldOptions"), false}.write(true);
        Cfg{kxkb, QStringLiteral("Layout"), QStringLiteral("Options"), QString()}.write(opts.join(QLatin1Char(',')));
        reloadLayouts();
    }

    QStringList layoutList() const
    {
        return Cfg{kxkb, QStringLiteral("Layout"), QStringLiteral("LayoutList"), QString()}.read().toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
    }

    QStringList variantList() const
    {
        // Variants are positional, so keep empty entries.
        return Cfg{kxkb, QStringLiteral("Layout"), QStringLiteral("VariantList"), QString()}.read().toString().split(QLatin1Char(','));
    }

    void writeLayouts(const QStringList &layouts, QStringList variants)
    {
        while (variants.size() < layouts.size()) {
            variants << QString();
        }
        variants = variants.mid(0, layouts.size());
        Cfg{kxkb, QStringLiteral("Layout"), QStringLiteral("Use"), false}.write(true);
        Cfg{kxkb, QStringLiteral("Layout"), QStringLiteral("LayoutList"), QString()}.write(layouts.join(QLatin1Char(',')));
        Cfg{kxkb, QStringLiteral("Layout"), QStringLiteral("VariantList"), QString()}.write(variants.join(QLatin1Char(',')));
        reloadLayouts();
        rebuildLayouts();
    }

    void rebuildLayouts()
    {
        if (m_all.isEmpty()) {
            m_all = xkbLayouts();
        }
        m_layouts->clear();
        const QStringList layouts = layoutList();
        const QStringList variants = variantList();
        for (int i = 0; i < layouts.size(); ++i) {
            QString description = layouts[i];
            for (const Layout &l : std::as_const(m_all)) {
                if (l.name == layouts[i]) {
                    description = l.description;
                }
            }
            const QString variant = variants.value(i);
            Row *row = m_layouts->addRow(description, nullptr, variant.isEmpty() ? layouts[i].toUpper() : QStringLiteral("%1 · %2").arg(layouts[i].toUpper(), variant));
            if (layouts.size() > 1) {
                auto *remove = Controls::button(i18n("Remove"));
                row->setTrailing(remove);
                connect(remove, &QPushButton::clicked, this, [this, i]() {
                    QStringList l = layoutList();
                    QStringList v = variantList();
                    l.removeAt(i);
                    if (i < v.size()) {
                        v.removeAt(i);
                    }
                    writeLayouts(l, v);
                });
            }
        }
        if (layouts.isEmpty()) {
            m_layouts->addRow(i18n("Same as the system (no layouts set)"))->setEnabled(false);
        }
        auto *add = new PopupButton;
        add->addItem(i18n("Add…"), QString());
        for (const Layout &l : std::as_const(m_all)) {
            if (!layouts.contains(l.name)) {
                add->addItem(l.description, l.name);
            }
        }
        add->setMaxVisibleItems(20);
        m_layouts->addRow(i18n("Add input source"), add);
        connect(add, &PopupButton::activated, this, [this, add]() {
            const QString name = add->currentData().toString();
            if (!name.isEmpty()) {
                QStringList l = layoutList();
                QStringList v = variantList();
                l << name;
                writeLayouts(l, v);
            }
        });
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        return id == QLatin1String("shortcuts") ? createShortcutsPage(this) : nullptr;
    }

    QList<Layout> m_all;
    Card *m_layouts;
    PopupButton *m_switch;
    PopupButton *m_caps;
    PopupButton *m_compose;
};

LIQUID_SETTINGS_PAGE(KeyboardPage, [] {
    PageInfo i;
    i.id = QStringLiteral("keyboard");
    i.name = i18n("Keyboard");
    i.icon = QStringLiteral("input-keyboard");
    i.tint = QColor(142, 142, 147);
    i.category = Category::Input;
    i.order = 0;
    i.keywords = {i18n("Layout"), i18n("Input sources"), i18n("Key repeat"), QStringLiteral("NumLock"), i18n("Caps Lock"), i18n("Compose"), QStringLiteral("XKB")};
    i.subPages = {{QStringLiteral("shortcuts"), i18n("Keyboard Shortcuts"), QStringLiteral("preferences-desktop-keyboard-shortcut"), QColor(142, 142, 147),
                   {i18n("Shortcuts"), i18n("Global shortcuts"), i18n("Hotkeys"), i18n("Key bindings"), QStringLiteral("kglobalaccel")}}};
    return i;
})
