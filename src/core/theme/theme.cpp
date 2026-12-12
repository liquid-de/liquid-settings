#include "theme.h"

#include <QApplication>
#include <QEvent>
#include <QPalette>
#include <QStyleHints>

#include <KConfigGroup>
#include <KConfigWatcher>
#include <KSharedConfig>

static KSharedConfig::Ptr globals()
{
    static const KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("kdeglobals"), KConfig::NoGlobals);
    return config;
}

Theme *Theme::self()
{
    static Theme *instance = new Theme(qApp);
    return instance;
}

Theme::Theme(QObject *parent)
    : QObject(parent)
{
    const KConfigGroup g(KSharedConfig::openConfig(), QStringLiteral("Appearance"));
    m_mode = static_cast<Mode>(g.readEntry("ThemeMode", 0));
    m_reduceTransparency = g.readEntry("ReduceTransparency", false);
    m_translucentSidebar = g.readEntry("TranslucentSidebar", true);
    qApp->installEventFilter(this);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &Theme::recompute);
    // Widget styles such as Kvantum force their own palette Highlight, so the accent is read
    // from kdeglobals, where Plasma stores it, and followed live.
    static const KConfigWatcher::Ptr watcher = KConfigWatcher::create(globals());
    connect(watcher.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
        if (group.name() == QLatin1String("General") || group.name().startsWith(QLatin1String("Colors:"))) {
            recompute();
        }
    });
    recompute();
}

void Theme::setMode(Mode mode)
{
    if (m_mode == mode) {
        return;
    }
    m_mode = mode;
    KConfigGroup g(KSharedConfig::openConfig(), QStringLiteral("Appearance"));
    g.writeEntry("ThemeMode", int(mode));
    g.sync();
    recompute();
}

void Theme::setReduceTransparency(bool on)
{
    if (m_reduceTransparency == on) {
        return;
    }
    m_reduceTransparency = on;
    KConfigGroup g(KSharedConfig::openConfig(), QStringLiteral("Appearance"));
    g.writeEntry("ReduceTransparency", on);
    g.sync();
    Q_EMIT changed();
}

void Theme::setTranslucentSidebar(bool on)
{
    if (m_translucentSidebar == on) {
        return;
    }
    m_translucentSidebar = on;
    KConfigGroup g(KSharedConfig::openConfig(), QStringLiteral("Appearance"));
    g.writeEntry("TranslucentSidebar", on);
    g.sync();
    Q_EMIT changed();
}

bool Theme::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == qApp && event->type() == QEvent::ApplicationPaletteChange) {
        recompute();
    }
    return QObject::eventFilter(watched, event);
}

void Theme::recompute()
{
    bool dark;
    switch (m_mode) {
    case Mode::Light:
        dark = false;
        break;
    case Mode::Dark:
        dark = true;
        break;
    case Mode::System:
    default: {
        const QColor bg = QApplication::palette().color(QPalette::Window);
        dark = bg.lightnessF() < 0.5;
        break;
    }
    }
    m_dark = dark;
    globals()->reparseConfiguration();
    const KConfigGroup general = globals()->group(QStringLiteral("General"));
    QColor accent;
    if (!general.readEntry("accentColorFromWallpaper", false)) {
        accent = general.readEntry("AccentColor", QColor());
    }
    if (!accent.isValid()) {
        // Plasma tints the scheme's focus decoration with the accent (wallpaper accents included).
        accent = globals()->group(QStringLiteral("Colors:View")).readEntry("DecorationFocus", QColor());
    }
    m_accent = accent;
    Q_EMIT changed();
}

QColor Theme::windowBg() const
{
    return m_dark ? QColor(30, 30, 30) : QColor(255, 255, 255);
}

QColor Theme::sidebarBg() const
{
    if (!translucentSidebar()) {
        return m_dark ? QColor(42, 42, 45) : QColor(242, 242, 244);
    }
    return m_dark ? QColor(38, 38, 42, 150) : QColor(232, 232, 236, 160);
}

QColor Theme::sidebarBorder() const
{
    return m_dark ? QColor(0, 0, 0, 160) : QColor(0, 0, 0, 34);
}

QColor Theme::text() const
{
    return m_dark ? QColor(255, 255, 255, 224) : QColor(0, 0, 0, 218);
}

QColor Theme::secondaryText() const
{
    return m_dark ? QColor(255, 255, 255, 140) : QColor(0, 0, 0, 128);
}

QColor Theme::tertiaryText() const
{
    return m_dark ? QColor(255, 255, 255, 90) : QColor(0, 0, 0, 80);
}

QColor Theme::accent() const
{
    if (m_accent.isValid()) {
        return m_accent;
    }
    const QColor h = QApplication::palette().color(QPalette::Active, QPalette::Highlight);
    return h.isValid() ? h : (m_dark ? QColor(10, 132, 255) : QColor(0, 122, 255));
}

QColor Theme::selection() const
{
    return accent();
}

QColor Theme::selectionInactive() const
{
    return m_dark ? QColor(255, 255, 255, 40) : QColor(0, 0, 0, 30);
}

QColor Theme::hover() const
{
    return m_dark ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 12);
}

QColor Theme::separator() const
{
    return m_dark ? QColor(255, 255, 255, 26) : QColor(0, 0, 0, 22);
}

QColor Theme::pillBg() const
{
    return m_dark ? QColor(58, 58, 60, 235) : QColor(255, 255, 255, 235);
}

QColor Theme::pillBorder() const
{
    return m_dark ? QColor(255, 255, 255, 30) : QColor(0, 0, 0, 26);
}

QColor Theme::glassTint() const
{
    return m_dark ? QColor(40, 40, 44, 70) : QColor(255, 255, 255, 60);
}

QColor Theme::sidebarSelection() const
{
    return m_dark ? QColor(255, 255, 255, 30) : QColor(0, 0, 0, 22);
}

QColor Theme::cardBg() const
{
    return m_dark ? QColor(255, 255, 255, 12) : QColor(0, 0, 0, 9);
}

QColor Theme::cardBorder() const
{
    return m_dark ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 14);
}

QColor Theme::rowSeparator() const
{
    return m_dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 20);
}

QColor Theme::controlBg() const
{
    return m_dark ? QColor(255, 255, 255, 26) : QColor(0, 0, 0, 14);
}

QColor Theme::controlBorder() const
{
    return m_dark ? QColor(255, 255, 255, 30) : QColor(0, 0, 0, 30);
}

QColor Theme::switchOff() const
{
    return m_dark ? QColor(255, 255, 255, 40) : QColor(0, 0, 0, 36);
}

QColor Theme::iconTileShadow() const
{
    return m_dark ? QColor(0, 0, 0, 90) : QColor(0, 0, 0, 40);
}

static QString rgba(const QColor &c)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

QString Theme::styleSheet() const
{
    // Only our own widgets are targeted (by objectName), so the user's widget style
    // (Kvantum etc.) still draws dialogs and menus.
    QString s = QStringLiteral(R"(
#LiquidContent, #LiquidPage, #LiquidPageBody { background: transparent; }
#LiquidTitle { color: %TEXT%; font-weight: 700; font-size: 14pt; background: transparent; padding-left: 4px; }
#LiquidHeading { color: %TEXT%; font-weight: 600; background: transparent; }
#LiquidRowText { color: %TEXT%; background: transparent; }
#LiquidRowSubtitle, #LiquidFootnote { color: %SEC%; background: transparent; }
#LiquidSidebar { background: transparent; border: none; color: %TEXT%; outline: 0; }
QLineEdit#LiquidSearch, QLineEdit#LiquidField, QSpinBox#LiquidField, QPlainTextEdit#LiquidField {
    background: %CONTROL%; border: 1px solid %CONTROLBORDER%; border-radius: 7px;
    padding: 4px 8px; color: %TEXT%; selection-background-color: %ACCENT%; }
QLineEdit#LiquidSearch:focus, QLineEdit#LiquidField:focus { border: 2px solid %ACCENT%; padding: 3px 7px; }
QLineEdit#LiquidGlassSearch { background: transparent; border: 2px solid transparent; border-radius: 15px;
    padding: 0 6px 0 3px; color: %TEXT%; selection-background-color: %ACCENT%; }
QLineEdit#LiquidGlassSearch:focus { border: 2px solid %FOCUSRING%; }
QPushButton#LiquidButton { background: %CONTROL%; border: 1px solid %CONTROLBORDER%; border-radius: 6px;
    padding: 3px 12px; color: %TEXT%; min-height: 18px; }
QPushButton#LiquidButton:hover { background: %HOVERCONTROL%; }
QPushButton#LiquidButton:disabled { color: %TER%; }
QPushButton#LiquidDefaultButton { background: %ACCENT%; border: none; border-radius: 6px;
    padding: 4px 12px; color: #ffffff; min-height: 18px; }
QScrollArea#LiquidPage QScrollBar, #LiquidSidebar QScrollBar, #LiquidList QScrollBar { background: transparent; border: none; margin: 0; }
QScrollArea#LiquidPage QScrollBar:vertical, #LiquidSidebar QScrollBar:vertical, #LiquidList QScrollBar:vertical { width: 10px; }
QScrollArea#LiquidPage QScrollBar::handle, #LiquidSidebar QScrollBar::handle, #LiquidList QScrollBar::handle {
    background: %THUMB%; border-radius: 3px; margin: 2px; min-height: 28px; }
QScrollArea#LiquidPage QScrollBar::handle:hover, #LiquidSidebar QScrollBar::handle:hover, #LiquidList QScrollBar::handle:hover { background: %THUMBHOVER%; }
QScrollArea#LiquidPage QScrollBar::add-line, QScrollArea#LiquidPage QScrollBar::sub-line, #LiquidSidebar QScrollBar::add-line,
#LiquidSidebar QScrollBar::sub-line, #LiquidList QScrollBar::add-line, #LiquidList QScrollBar::sub-line { width: 0; height: 0; border: none; background: none; }
QScrollArea#LiquidPage QScrollBar::add-page, QScrollArea#LiquidPage QScrollBar::sub-page, #LiquidSidebar QScrollBar::add-page,
#LiquidSidebar QScrollBar::sub-page, #LiquidList QScrollBar::add-page, #LiquidList QScrollBar::sub-page { background: none; }
)");
    s.replace(QLatin1String("%THUMBHOVER%"), rgba(m_dark ? QColor(255, 255, 255, 150) : QColor(0, 0, 0, 130)));
    s.replace(QLatin1String("%THUMB%"), rgba(m_dark ? QColor(255, 255, 255, 90) : QColor(0, 0, 0, 80)));
    s.replace(QLatin1String("%TEXT%"), rgba(text()));
    s.replace(QLatin1String("%SEC%"), rgba(secondaryText()));
    s.replace(QLatin1String("%TER%"), rgba(tertiaryText()));
    QColor ring = accent();
    ring.setAlphaF(0.65);
    s.replace(QLatin1String("%FOCUSRING%"), rgba(ring));
    s.replace(QLatin1String("%ACCENT%"), rgba(accent()));
    s.replace(QLatin1String("%CONTROLBORDER%"), rgba(controlBorder()));
    s.replace(QLatin1String("%HOVERCONTROL%"), rgba(m_dark ? QColor(255, 255, 255, 40) : QColor(0, 0, 0, 24)));
    s.replace(QLatin1String("%CONTROL%"), rgba(controlBg()));
    return s;
}
