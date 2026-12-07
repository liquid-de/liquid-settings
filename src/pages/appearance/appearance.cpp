#include "binding.h"
#include "fontconfigfile.h"
#include "controls.h"
#include "registry.h"
#include "system.h"
#include "theme/theme.h"

#include <KConfigGroup>
#include <KIconTheme>
#include <KLocalizedString>
#include <KPluginMetaData>
#include <KSharedConfig>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QStyleFactory>

#include <cmath>
#include <memory>

namespace
{
KConfigGroup kdeglobals(const QString &group)
{
    KSharedConfig::Ptr c = KSharedConfig::openConfig(QStringLiteral("kdeglobals"), KConfig::NoGlobals);
    c->reparseConfiguration();
    return c->group(group);
}

struct Package {
    QString id;
    QString name;
};

// Packages under share/<subdir>/*/ with a metadata.json (or metadata.desktop) name.
QList<Package> packages(const QString &subdir)
{
    QList<Package> out;
    QSet<QString> seen;
    for (const QString &base : QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, subdir, QStandardPaths::LocateDirectory)) {
        const QDir d(base);
        for (const QString &id : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            if (seen.contains(id)) {
                continue;
            }
            QString name = id;
            const QString json = d.filePath(id + QStringLiteral("/metadata.json"));
            if (QFile::exists(json)) {
                const KPluginMetaData md = KPluginMetaData::fromJsonFile(json);
                if (!md.name().isEmpty()) {
                    name = md.name();
                }
            } else if (!QFile::exists(d.filePath(id + QStringLiteral("/metadata.desktop")))) {
                continue;
            }
            seen.insert(id);
            out.append({id, name});
        }
    }
    std::sort(out.begin(), out.end(), [](const Package &a, const Package &b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return out;
}

QStringList cursorThemes()
{
    QStringList out;
    for (const QString &base : QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("icons"), QStandardPaths::LocateDirectory)) {
        const QDir d(base);
        for (const QString &t : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (QFile::exists(d.filePath(t + QStringLiteral("/cursors"))) && !out.contains(t)) {
                out << t;
            }
        }
    }
    const QString home = QDir::homePath() + QStringLiteral("/.icons");
    for (const QString &t : QDir(home).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (QFile::exists(home + QLatin1Char('/') + t + QStringLiteral("/cursors")) && !out.contains(t)) {
            out << t;
        }
    }
    out.sort(Qt::CaseInsensitive);
    return out;
}

// Miniature window, like the macOS appearance previews.
void paintPreview(QPainter *p, const QRectF &r, bool dark)
{
    QLinearGradient sky(r.topLeft(), r.bottomRight());
    sky.setColorAt(0, dark ? QColor(30, 40, 90) : QColor(120, 170, 240));
    sky.setColorAt(1, dark ? QColor(70, 30, 90) : QColor(200, 150, 230));
    p->fillRect(r, sky);
    const QRectF win(r.left() + r.width() * 0.14, r.top() + r.height() * 0.2, r.width() * 0.8, r.height() * 0.72);
    p->setPen(Qt::NoPen);
    p->setBrush(dark ? QColor(40, 40, 44) : QColor(248, 248, 250));
    p->drawRoundedRect(win, 4, 4);
    p->setBrush(dark ? QColor(60, 60, 66) : QColor(225, 225, 230));
    p->drawRoundedRect(QRectF(win.left() + 3, win.top() + 3, win.width() * 0.3, win.height() - 6), 3, 3);
    p->setBrush(Theme::self()->accent());
    p->drawRoundedRect(QRectF(win.left() + win.width() * 0.38, win.top() + 12, win.width() * 0.5, 5), 2, 2);
    const QList<QColor> lights{QColor(255, 95, 87), QColor(255, 189, 46), QColor(40, 200, 64)};
    for (int i = 0; i < 3; ++i) {
        p->setBrush(lights[i]);
        p->drawEllipse(QPointF(win.left() + 7 + i * 6, win.top() + 7), 2, 2);
    }
}

const QList<ColorDots::Item> &accents()
{
    static const QList<ColorDots::Item> items{
        {QColor(), i18n("Wallpaper")},
        {QColor(0, 122, 255), i18n("Blue")},
        {QColor(149, 61, 150), i18n("Purple")},
        {QColor(247, 79, 158), i18n("Pink")},
        {QColor(224, 56, 62), i18n("Red")},
        {QColor(247, 130, 27), i18n("Orange")},
        {QColor(255, 199, 38), i18n("Yellow")},
        {QColor(98, 186, 70), i18n("Green")},
        {QColor(152, 152, 152), i18n("Graphite")},
    };
    return items;
}
} // namespace

// Appearance: light/dark (global themes, with Plasma's automatic day/night switching),
// accent colour, icons, cursors, Plasma and widget styles, fonts and animation speed.
class AppearancePage : public SettingsPage
{
public:
    explicit AppearancePage(QWidget *parent)
        : SettingsPage(parent)
    {
        // --- Light / Dark / Auto
        Card *mode = addCard();
        m_mode = new ThumbnailPicker(QSize(68, 46));
        m_mode->setItems({
            {{}, i18n("Auto"), [](QPainter *p, const QRectF &r) {
                 p->save();
                 QPainterPath left;
                 left.addPolygon(QPolygonF({r.topLeft(), r.topRight(), r.bottomLeft()}));
                 p->setClipPath(left);
                 paintPreview(p, r, false);
                 QPainterPath right;
                 right.addPolygon(QPolygonF({r.topRight(), r.bottomRight(), r.bottomLeft()}));
                 p->setClipPath(right);
                 paintPreview(p, r, true);
                 p->restore();
             }, QStringLiteral("auto")},
            {{}, i18n("Light"), [](QPainter *p, const QRectF &r) {
                 paintPreview(p, r, false);
             }, QStringLiteral("light")},
            {{}, i18n("Dark"), [](QPainter *p, const QRectF &r) {
                 paintPreview(p, r, true);
             }, QStringLiteral("dark")},
        });
        mode->addRow(i18n("Appearance"), m_mode);
        connect(m_mode, &ThumbnailPicker::activated, this, &AppearancePage::applyMode);

        const QList<Package> lnf = packages(QStringLiteral("plasma/look-and-feel"));
        m_light = mode->addPopup(i18n("Light theme"), i18n("Global theme used in Light mode"));
        m_dark = mode->addPopup(i18n("Dark theme"), i18n("Global theme used in Dark mode"));
        for (const Package &p : lnf) {
            m_light->addItem(p.name, p.id);
            m_dark->addItem(p.name, p.id);
        }
        // Until chosen, the current global theme stands in for its own mode, so picking that
        // mode never swaps it for Breeze.
        const QString currentLnf = kdeglobals(QStringLiteral("KDE")).readEntry("LookAndFeelPackage", QString());
        const bool currentIsDark = Theme::self()->isDark();
        const QString lightDefault = !currentIsDark && !currentLnf.isEmpty() ? currentLnf : QStringLiteral("org.kde.breeze.desktop");
        const QString darkDefault = currentIsDark && !currentLnf.isEmpty() ? currentLnf : QStringLiteral("org.kde.breezedark.desktop");
        const Cfg lightCfg{QStringLiteral("kdeglobals"), QStringLiteral("KDE"), QStringLiteral("DefaultLightLookAndFeel"), lightDefault};
        const Cfg darkCfg{QStringLiteral("kdeglobals"), QStringLiteral("KDE"), QStringLiteral("DefaultDarkLookAndFeel"), darkDefault};
        Binding::bind(m_light, lightCfg, [this]() {
            if (currentMode() == QLatin1String("light")) {
                applyMode(1);
            }
        });
        Binding::bind(m_dark, darkCfg, [this]() {
            if (currentMode() == QLatin1String("dark")) {
                applyMode(2);
            }
        });

        // --- Theme
        Card *theme = addCard(i18n("Theme"));
        m_accent = new ColorDots(accents());
        theme->addRow(i18n("Color"), m_accent);
        connect(m_accent, &ColorDots::activated, this, &AppearancePage::applyAccent);

        auto *colors = theme->addPopup(i18n("Color scheme"));
        for (const Package &p : colorSchemes()) {
            colors->addItem(p.name, p.id);
        }
        colors->setCurrentData(kdeglobals(QStringLiteral("General")).readEntry("ColorScheme", QStringLiteral("BreezeLight")));
        connect(colors, &QComboBox::activated, this, [colors](int i) {
            Sys::runDetached(QStringLiteral("plasma-apply-colorscheme"), {colors->itemData(i).toString()});
        });

        auto *plasmaStyle = theme->addPopup(i18n("Plasma style"), i18n("Panels, the top bar and widgets"));
        for (const Package &p : packages(QStringLiteral("plasma/desktoptheme"))) {
            plasmaStyle->addItem(p.name, p.id);
        }
        {
            KSharedConfig::Ptr rc = KSharedConfig::openConfig(QStringLiteral("plasmarc"), KConfig::NoGlobals);
            plasmaStyle->setCurrentData(rc->group(QStringLiteral("Theme")).readEntry("name", QStringLiteral("default")));
        }
        connect(plasmaStyle, &QComboBox::activated, this, [plasmaStyle](int i) {
            Sys::runDetached(QStringLiteral("plasma-apply-desktoptheme"), {plasmaStyle->itemData(i).toString()});
        });

        auto *widgetStyle = theme->addPopup(i18n("Application style"), i18n("How buttons, menus and other controls look in apps"));
        for (const QString &s : QStyleFactory::keys()) {
            widgetStyle->addItem(s, s);
        }
        Binding::bind(widgetStyle, Cfg{QStringLiteral("kdeglobals"), QStringLiteral("KDE"), QStringLiteral("widgetStyle"), QStringLiteral("Breeze")},
                      Reloads::globalSettings(Sys::StyleChanged));

        // --- Icons & cursors
        Card *icons = addCard(i18n("Icons & Pointer"));
        auto *iconTheme = icons->addPopup(i18n("Icon theme"));
        QStringList iconThemes = KIconTheme::list();
        iconThemes.sort(Qt::CaseInsensitive);
        for (const QString &t : std::as_const(iconThemes)) {
            KIconTheme it(t);
            if (it.isHidden() || !it.isValid()) {
                continue;
            }
            iconTheme->addItem(it.name(), t);
        }
        iconTheme->setCurrentData(KIconTheme::current());
        connect(iconTheme, &QComboBox::activated, this, [iconTheme](int i) {
            Sys::runDetached(QStringLiteral("/usr/lib/plasma-changeicons"), {iconTheme->itemData(i).toString()});
        });

        auto *cursor = icons->addPopup(i18n("Pointer theme"));
        for (const QString &c : cursorThemes()) {
            cursor->addItem(c, c);
        }
        {
            KSharedConfig::Ptr rc = KSharedConfig::openConfig(QStringLiteral("kcminputrc"), KConfig::NoGlobals);
            cursor->setCurrentData(rc->group(QStringLiteral("Mouse")).readEntry("cursorTheme", QStringLiteral("breeze_cursors")));
        }
        connect(cursor, &QComboBox::activated, this, [cursor](int i) {
            Sys::runDetached(QStringLiteral("plasma-apply-cursortheme"), {cursor->itemData(i).toString()});
        });
        auto *cursorSize = new SegmentedControl({i18n("Small"), i18n("Medium"), i18n("Large"), i18n("Huge")});
        icons->addRow(i18n("Pointer size"), cursorSize);
        {
            const QList<int> sizes{24, 32, 48, 64};
            KSharedConfig::Ptr rc = KSharedConfig::openConfig(QStringLiteral("kcminputrc"), KConfig::NoGlobals);
            const int current = rc->group(QStringLiteral("Mouse")).readEntry("cursorSize", 24);
            cursorSize->setCurrentIndex(sizes.indexOf(current));
            connect(cursorSize, &SegmentedControl::activated, this, [cursor, sizes](int i) {
                Sys::runDetached(QStringLiteral("plasma-apply-cursortheme"), {QStringLiteral("--size"), QString::number(sizes[i]), cursor->currentData().toString()});
            });
        }

        // --- Fonts: the main font and size (which the other proportional fonts follow), then
        // every font type Plasma has, as in System Settings → Fonts.
        Card *fonts = addCard(i18n("Fonts"), i18n("Changing the interface font also changes the toolbar, menu, small and window title fonts. "
                                                   "Set them one by one below."));
        QStringList families;
        QStringList fixedFamilies;
        for (const QString &f : QFontDatabase::families()) {
            if (!QFontDatabase::isPrivateFamily(f)) {
                families << f;
                if (QFontDatabase::isFixedPitch(f)) {
                    fixedFamilies << f;
                }
            }
        }
        auto *family = fonts->addPopup(i18n("Interface font"));
        for (const QString &f : std::as_const(families)) {
            family->addItem(f, f);
        }
        QFont current;
        current.fromString(kdeglobals(QStringLiteral("General")).readEntry("font", QStringLiteral("Noto Sans,10")));
        family->setCurrentData(current.family(), true);
        auto *size = fonts->addSlider(i18n("Text size"), 7, 16);
        size->setFormatter([](int v) {
            return i18nc("font size in points", "%1 pt", v);
        });
        size->setValue(int(std::round(current.pointSizeF())));

        struct FontType {
            QString group;
            QString key;
            QString name;
            QString fallback;
            bool fixed;
            int sizeOffset; // relative to the interface font when it changes
        };
        const QList<FontType> types{
            {QStringLiteral("General"), QStringLiteral("font"), i18n("General"), QStringLiteral("Noto Sans,10"), false, 0},
            {QStringLiteral("General"), QStringLiteral("fixed"), i18n("Fixed width"), QStringLiteral("Hack,10"), true, 0},
            {QStringLiteral("General"), QStringLiteral("smallestReadableFont"), i18n("Small"), QStringLiteral("Noto Sans,8"), false, -2},
            {QStringLiteral("General"), QStringLiteral("toolBarFont"), i18n("Toolbar"), QStringLiteral("Noto Sans,10"), false, 0},
            {QStringLiteral("General"), QStringLiteral("menuFont"), i18n("Menu"), QStringLiteral("Noto Sans,10"), false, 0},
            {QStringLiteral("WM"), QStringLiteral("activeFont"), i18n("Window title"), QStringLiteral("Noto Sans,10"), false, 0},
        };
        Card *typeCard = addCard(i18n("Font Types"));
        auto loaders = std::make_shared<QList<std::function<void()>>>();
        for (const FontType &t : types) {
            auto *fam = new PopupButton;
            for (const QString &f : t.fixed ? fixedFamilies : families) {
                fam->addItem(f, f);
            }
            fam->setMaximumWidth(220);
            auto *pt = new PopupButton;
            for (int v : {6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 18, 20, 22, 24}) {
                pt->addItem(i18nc("font size in points", "%1 pt", v), v);
            }
            typeCard->addRow(t.name, Controls::hbox({fam, pt}));
            auto load = [t, fam, pt]() {
                QFont f;
                f.fromString(kdeglobals(t.group).readEntry(t.key, t.fallback));
                fam->setCurrentData(f.family(), true);
                pt->setCurrentData(int(std::round(f.pointSizeF())), true);
            };
            load();
            loaders->append(load);
            auto apply = [t, fam, pt]() {
                KConfigGroup g = kdeglobals(t.group);
                QFont f;
                f.fromString(g.readEntry(t.key, t.fallback));
                f.setFamily(fam->currentData().toString());
                f.setPointSize(pt->currentData().toInt());
                g.writeEntry(t.key, f.toString(), KConfig::Notify);
                g.sync();
                Sys::notifyGlobalSettings(Sys::FontChanged);
                if (t.group == QLatin1String("WM")) {
                    Sys::kwinReconfigure(); // title bars
                }
            };
            connect(fam, &QComboBox::activated, this, apply);
            connect(pt, &QComboBox::activated, this, apply);
        }

        auto applyFont = [family, size, types, loaders]() {
            const QString fam = family->currentData().toString();
            for (const FontType &t : types) {
                if (t.fixed) {
                    continue;
                }
                KConfigGroup g = kdeglobals(t.group);
                QFont f;
                f.fromString(g.readEntry(t.key, t.fallback));
                f.setFamily(fam);
                f.setPointSize(qMax(6, size->value() + t.sizeOffset));
                g.writeEntry(t.key, f.toString(), KConfig::Notify);
                g.sync();
            }
            Sys::notifyGlobalSettings(Sys::FontChanged);
            Sys::kwinReconfigure();
            for (const auto &load : std::as_const(*loaders)) {
                load();
            }
        };
        connect(family, &QComboBox::activated, this, applyFont);
        connect(size, &Slider::released, this, applyFont);

        // --- Font rendering: kdeglobals Xft* keys for Qt/KDE and the fontconfig file for
        // everything else, like KDE's Fonts settings.
        Card *rendering = addCard(i18n("Font Rendering"), i18n("Apps pick up the change when they start again."));
        const auto refreshFonts = []() {
            QDBusConnection::sessionBus().send(
                QDBusMessage::createSignal(QStringLiteral("/KDEPlatformTheme"), QStringLiteral("org.kde.KDEPlatformTheme"), QStringLiteral("refreshFonts")));
            Sys::notifyGlobalSettings(Sys::FontChanged);
        };
        auto *antialias = rendering->addSwitch(i18n("Smooth text edges (anti-aliasing)"));
        const Cfg aaCfg{QStringLiteral("kdeglobals"), QStringLiteral("General"), QStringLiteral("XftAntialias"), true};
        antialias->setCheckedSilently(aaCfg.read().toBool());
        auto *hinting = rendering->addPopup(i18n("Hinting"), i18n("Fits letters to the pixel grid: sharper, but less true to the font"));
        hinting->addItem(i18n("None"), QStringLiteral("hintnone"));
        hinting->addItem(i18n("Slight"), QStringLiteral("hintslight"));
        hinting->addItem(i18n("Medium"), QStringLiteral("hintmedium"));
        hinting->addItem(i18n("Full"), QStringLiteral("hintfull"));
        const Cfg hintCfg{QStringLiteral("kdeglobals"), QStringLiteral("General"), QStringLiteral("XftHintStyle"), QStringLiteral("hintslight")};
        hinting->setCurrentData(hintCfg.read());
        auto *subpixel = rendering->addPopup(i18n("Sub-pixel rendering"), i18n("Match your screen's pixel layout; most are RGB"));
        subpixel->addItem(i18n("None"), QStringLiteral("none"));
        subpixel->addItem(QStringLiteral("RGB"), QStringLiteral("rgb"));
        subpixel->addItem(QStringLiteral("BGR"), QStringLiteral("bgr"));
        subpixel->addItem(i18n("Vertical RGB"), QStringLiteral("vrgb"));
        subpixel->addItem(i18n("Vertical BGR"), QStringLiteral("vbgr"));
        const Cfg rgbaCfg{QStringLiteral("kdeglobals"), QStringLiteral("General"), QStringLiteral("XftSubPixel"), QStringLiteral("none")};
        subpixel->setCurrentData(rgbaCfg.read());
        subpixel->setEnabled(antialias->isChecked());
        connect(antialias, &Switch::toggled, this, [aaCfg, subpixel, refreshFonts](bool on) {
            aaCfg.write(on);
            FontConfigFile::update(FontConfigFile::path(), QStringLiteral("antialias"), on);
            subpixel->setEnabled(on);
            refreshFonts();
        });
        connect(hinting, &QComboBox::activated, this, [hinting, hintCfg, refreshFonts](int i) {
            const QString style = hinting->itemData(i).toString();
            hintCfg.write(style);
            FontConfigFile::update(FontConfigFile::path(), QStringLiteral("hinting"), style != QLatin1String("hintnone"));
            FontConfigFile::update(FontConfigFile::path(), QStringLiteral("hintstyle"), style);
            refreshFonts();
        });
        connect(subpixel, &QComboBox::activated, this, [subpixel, rgbaCfg, refreshFonts](int i) {
            const QString rgba = subpixel->itemData(i).toString();
            rgbaCfg.write(rgba);
            FontConfigFile::update(FontConfigFile::path(), QStringLiteral("rgba"), rgba);
            refreshFonts();
        });

        // --- Motion & this app
        Card *motion = addCard(i18n("Motion & Transparency"));
        auto *speed = motion->addSlider(i18n("Animation speed"), 0, 8);
        speed->setLabels(i18n("Slow"), i18n("Instant"));
        // AnimationDurationFactor: 0 = instant ... 4 = slow, on a power-of-two scale.
        const double factor = kdeglobals(QStringLiteral("KDE")).readEntry("AnimationDurationFactor", 1.0);
        speed->setValue(factor <= 0 ? 8 : std::clamp(int(std::round(4 - std::log2(factor) * 2)), 0, 7));
        connect(speed, &Slider::released, this, [](int v) {
            const double f = v >= 8 ? 0.0 : std::pow(2.0, (4 - v) / 2.0);
            KConfigGroup g = kdeglobals(QStringLiteral("KDE"));
            g.writeEntry("AnimationDurationFactor", f, KConfig::Notify);
            g.sync();
            Sys::notifyGlobalSettings(Sys::SettingsChanged);
        });
        auto *reduce = motion->addSwitch(i18n("Reduce transparency"), i18n("No glass or blur in Liquid apps (Settings, Scouter)"));
        reduce->setCheckedSilently(Theme::self()->reduceTransparency());
        connect(reduce, &Switch::toggled, this, [](bool on) {
            Theme::self()->setReduceTransparency(on);
            // Scouter shares the setting.
            KSharedConfig::Ptr scouter = KSharedConfig::openConfig(QStringLiteral("scouterrc"), KConfig::NoGlobals);
            scouter->group(QStringLiteral("Appearance")).writeEntry("ReduceTransparency", on, KConfig::Notify);
            scouter->sync();
        });
        auto *translucent = motion->addSwitch(i18n("Translucent sidebars"), i18n("Show the blurred desktop behind sidebars"));
        translucent->setCheckedSilently(Theme::self()->translucentSidebar());
        connect(translucent, &Switch::toggled, this, [](bool on) {
            Theme::self()->setTranslucentSidebar(on);
        });
        addFootnote(i18n("Light and Dark apply a whole global theme (colors, Plasma style, icons, …). Auto switches between them at sunrise and sunset."));
        addStretch();
    }

    void activated() override
    {
        m_mode->setCurrentIndex(m_mode->indexOfData(currentMode()));
        const KConfigGroup g = kdeglobals(QStringLiteral("General"));
        if (g.readEntry("accentColorFromWallpaper", false)) {
            m_accent->setCurrentIndex(0);
        } else if (g.hasKey("AccentColor")) {
            const QColor c = g.readEntry("AccentColor", QColor());
            int best = -1;
            for (int i = 1; i < accents().size(); ++i) {
                if (accents()[i].color.rgb() == c.rgb()) {
                    best = i;
                }
            }
            m_accent->setCurrentIndex(best);
        } else {
            m_accent->setCurrentIndex(-1);
        }
    }

private:
    static QList<Package> colorSchemes()
    {
        QList<Package> out;
        QSet<QString> seen;
        for (const QString &base : QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("color-schemes"), QStandardPaths::LocateDirectory)) {
            const QDir d(base);
            for (const QString &f : d.entryList({QStringLiteral("*.colors")}, QDir::Files)) {
                const QString id = f.chopped(7);
                if (seen.contains(id)) {
                    continue;
                }
                seen.insert(id);
                KSharedConfig::Ptr c = KSharedConfig::openConfig(d.filePath(f), KConfig::SimpleConfig);
                out.append({id, c->group(QStringLiteral("General")).readEntry("Name", id)});
            }
        }
        std::sort(out.begin(), out.end(), [](const Package &a, const Package &b) {
            return a.name.localeAwareCompare(b.name) < 0;
        });
        return out;
    }

    QString currentMode() const
    {
        const KConfigGroup g = kdeglobals(QStringLiteral("KDE"));
        if (g.readEntry("AutomaticLookAndFeel", false)) {
            return QStringLiteral("auto");
        }
        const QString current = g.readEntry("LookAndFeelPackage", QString());
        if (!current.isEmpty() && current == m_dark->currentData().toString()) {
            return QStringLiteral("dark");
        }
        if (!current.isEmpty() && current == m_light->currentData().toString()) {
            return QStringLiteral("light");
        }
        return Theme::self()->isDark() ? QStringLiteral("dark") : QStringLiteral("light");
    }

    void applyMode(int index)
    {
        const QString mode = m_mode->items().value(index).data.toString();
        KConfigGroup g = kdeglobals(QStringLiteral("KDE"));
        if (mode == QLatin1String("auto")) {
            g.writeEntry("AutomaticLookAndFeel", true, KConfig::Notify);
            g.sync();
            return;
        }
        g.writeEntry("AutomaticLookAndFeel", false, KConfig::Notify);
        g.sync();
        const QString package = (mode == QLatin1String("dark") ? m_dark : m_light)->currentData().toString();
        if (!package.isEmpty()) {
            Sys::runDetached(QStringLiteral("plasma-apply-lookandfeel"), {QStringLiteral("--apply"), package});
        }
    }

    void applyAccent(int index)
    {
        KConfigGroup g = kdeglobals(QStringLiteral("General"));
        if (index == 0) {
            g.writeEntry("accentColorFromWallpaper", true, KConfig::Notify);
            g.sync();
            Sys::notifyGlobalSettings(Sys::PaletteChanged);
            return;
        }
        // plasma-apply-colorscheme --accent-color only tints the [Colors:*] groups; it never stores
        // the accent. Save it like the Colors KCM does, or Plasma brings back the old
        // AccentColor the next time it re-applies the scheme (login, global theme changes).
        const QColor color = accents()[index].color;
        g.writeEntry("accentColorFromWallpaper", false, KConfig::Notify);
        g.writeEntry("AccentColor", color, KConfig::Notify);
        g.writeEntry("LastUsedCustomAccentColor", color, KConfig::Notify);
        g.sync();
        Sys::runDetached(QStringLiteral("plasma-apply-colorscheme"), {QStringLiteral("--accent-color"), color.name()});
    }

    ThumbnailPicker *m_mode;
    PopupButton *m_light;
    PopupButton *m_dark;
    ColorDots *m_accent;
};

LIQUID_SETTINGS_PAGE(AppearancePage, [] {
    PageInfo i;
    i.id = QStringLiteral("appearance");
    i.name = i18n("Appearance");
    i.icon = QStringLiteral("contrast");
    i.tint = QColor(28, 28, 30);
    i.category = Category::Desktop;
    i.order = 0;
    i.keywords = {i18n("Dark mode"), i18n("Light mode"), i18n("Theme"), i18n("Accent color"), i18n("Color scheme"), i18n("Icons"),
                  i18n("Cursor"), i18n("Pointer"), i18n("Font"), i18n("Monospace"), i18n("Fixed width font"), i18n("Anti-aliasing"), i18n("Hinting"), i18n("Sub-pixel"), i18n("Font rendering"), i18n("Animation"), i18n("Transparency"), i18n("Global theme"), i18n("Style")};
    return i;
})
