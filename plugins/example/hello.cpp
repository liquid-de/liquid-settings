// Minimal Liquid Settings pane as a plugin: a SettingsPage subclass + JSON metadata.
// The JSON's "LiquidSettings" object is what the sidebar and search use, so the plugin
// library is only loaded when the pane is opened.

#include <binding.h>
#include <controls.h>
#include <page.h>

#include <KLocalizedString>
#include <KPluginFactory>

class HelloPage : public SettingsPage
{
    Q_OBJECT
public:
    HelloPage(QObject *parent, const KPluginMetaData &, const QVariantList &)
        : SettingsPage(qobject_cast<QWidget *>(parent))
    {
        // Icon names come from Liquid Settings' bundled glyph library (src/core/theme/glyphs,
        // named like freedesktop icons), drawn white on the tint. A name that isn't bundled
        // falls back to the Breeze/theme icon, which looks smaller and less consistent.
        addHero(QStringLiteral("face-smile"),QColor(255, 149, 0), i18n("Hello"), i18n("This pane comes from a plugin."));

        Card *card = addCard(i18n("Settings"));
        // Bound to ~/.config/liquid-settings-hellorc; applies as soon as it changes.
        auto *greet = card->addSwitch(i18n("Greet me on start"));
        Binding::bind(greet, Cfg{QStringLiteral("liquid-settings-hellorc"), QStringLiteral("General"), QStringLiteral("Greet"), true});
        auto *name = Controls::field();
        name->setPlaceholderText(i18n("Your name"));
        card->addRow(i18n("Name"), name);
        Binding::bind(name, Cfg{QStringLiteral("liquid-settings-hellorc"), QStringLiteral("General"), QStringLiteral("Name"), QString()});
        card->addNavRow(QStringLiteral("help-about"), QColor(142, 142, 147), i18n("Details"), [this]() {
            openSubPage(QStringLiteral("details"));
        });
        addStretch();
    }

    SettingsPage *createSubPage(const QString &id) override
    {
        if (id != QLatin1String("details")) {
            return nullptr;
        }
        auto *page = new SettingsPage(this);
        page->addCard()->addInfo(i18n("Loaded from"), QStringLiteral("liquidsettings_hello.so"));
        page->addStretch();
        return page;
    }
};

K_PLUGIN_CLASS_WITH_JSON(HelloPage, "hello.json")

#include "hello.moc"
