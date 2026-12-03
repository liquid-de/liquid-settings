#include "mainwindow.h"
#include "page.h"
#include "registry.h"

#include <KAboutData>
#include <KConfigGroup>
#include <KDBusService>
#include <KIconTheme>
#include <KLocalizedString>
#include <KSharedConfig>
#include <KWindowSystem>

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QPointer>
#include <QWindow>

#include <cstdio>

namespace
{
struct Cli {
    QCommandLineOption list{QStringLiteral("list"), i18n("List the available pages and exit.")};
    QCommandLineOption search{QStringLiteral("search"), i18n("Start with this search."), QStringLiteral("text")};
    QCommandLineOption action{QStringLiteral("action"), i18n("Run an action on the page, e.g. update on general/software-update."), QStringLiteral("name")};

    void addTo(QCommandLineParser &p) const
    {
        p.addOptions({list, search, action});
        p.addPositionalArgument(QStringLiteral("page"), i18n("Page to open, e.g. appearance or general/about"), QStringLiteral("[page]"));
    }
};

void apply(MainWindow *w, const QCommandLineParser &p, const Cli &cli)
{
    const QString page = p.positionalArguments().value(0);
    if (!page.isEmpty() && !w->navigate(page)) {
        std::fprintf(stderr, "liquid-settings: no page \"%s\" (see --list)\n", qPrintable(page));
    } else if (p.isSet(cli.action)) {
        SettingsPage *current = w->currentPage();
        if (!current || !current->runAction(p.value(cli.action))) {
            std::fprintf(stderr, "liquid-settings: no action \"%s\" on \"%s\"\n", qPrintable(p.value(cli.action)), qPrintable(w->currentPath()));
        }
    }
    if (p.isSet(cli.search)) {
        w->setSearchText(p.value(cli.search));
    }
}
} // namespace

int main(int argc, char **argv)
{
    KIconTheme::initTheme();
    QApplication app(argc, argv);
    KLocalizedString::setApplicationDomain("liquid-settings");

    KAboutData about(QStringLiteral("liquid-settings"),
                     i18n("System Settings"),
                     QStringLiteral(LIQUID_SETTINGS_VERSION),
                     i18n("macOS-style system settings for KDE Plasma"),
                     KAboutLicense::GPL_V3,
                     i18n("© 2026"));
    about.setDesktopFileName(QStringLiteral("org.kde.liquidsettings"));
    const QIcon appIcon = QIcon::fromTheme(QStringLiteral("preferences-system"));
    about.setProgramLogo(appIcon);
    KAboutData::setApplicationData(about);
    QApplication::setWindowIcon(appIcon);

    const Cli cli;
    QCommandLineParser parser;
    about.setupCommandLine(&parser);
    cli.addTo(parser);
    parser.process(app);
    about.processCommandLine(&parser);

    PageRegistry::loadPlugins();

    if (parser.isSet(cli.list)) {
        for (const PageInfo &p : PageRegistry::pages()) {
            std::printf("%-20s %s%s\n", qPrintable(p.id), qPrintable(p.name), p.pluginFile.isEmpty() ? "" : "  (plugin)");
            for (const SubPageInfo &s : p.subPages) {
                std::printf("  %-18s %s\n", qPrintable(p.id + QLatin1Char('/') + s.id), qPrintable(s.name));
            }
        }
        return 0;
    }

    // A second `liquid-settings page` switches this window to that page and exits.
    KDBusService service(KDBusService::Unique);

    auto *window = new MainWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    QPointer<MainWindow> guard(window);
    QObject::connect(&service, &KDBusService::activateRequested, &app, [&cli, guard](const QStringList &arguments, const QString &) {
        if (!guard) {
            return;
        }
        QCommandLineParser p;
        cli.addTo(p);
        p.parse(arguments);
        apply(guard, p, cli);
        guard->show();
        guard->raise();
        if (guard->windowHandle()) {
            KWindowSystem::activateWindow(guard->windowHandle());
        }
    });

    const KConfigGroup ui(KSharedConfig::openConfig(), QStringLiteral("UI"));
    const QString last = ui.readEntry("LastPage", QString());
    if (parser.positionalArguments().isEmpty()) {
        if (last.isEmpty() || !window->navigate(last)) {
            window->navigate(QStringLiteral("general")) || window->navigate(PageRegistry::pages().value(0).id);
        }
    }
    apply(window, parser, cli);
    window->show();
    return app.exec();
}
