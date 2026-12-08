#include "page.h"
#include "registry.h"
#include "theme/icons.h"

#include <QStandardPaths>
#include <QTest>

class RegistryTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void inTreePagesRegister()
    {
        const QList<PageInfo> pages = PageRegistry::allPages();
        QVERIFY(pages.size() >= 15);
        QSet<QString> ids;
        for (const PageInfo &p : pages) {
            QVERIFY2(!p.id.isEmpty(), "empty id");
            QVERIFY2(!ids.contains(p.id), qPrintable(QStringLiteral("duplicate id ") + p.id));
            ids.insert(p.id);
            QVERIFY2(!p.name.isEmpty(), qPrintable(p.id));
            QVERIFY2(!p.icon.isEmpty(), qPrintable(p.id));
            // Every built-in tile uses a bundled glyph, so the sidebar looks the same whatever
            // icon theme is installed.
            QVERIFY2(Icons::hasTileGlyph(p.icon), qPrintable(p.id + QStringLiteral(": no bundled glyph ") + p.icon));
            QVERIFY2(p.create, qPrintable(p.id));
            QSet<QString> sub;
            for (const SubPageInfo &s : p.subPages) {
                QVERIFY2(!s.id.isEmpty() && !s.name.isEmpty(), qPrintable(p.id));
                QVERIFY2(Icons::hasTileGlyph(s.icon), qPrintable(p.id + QLatin1Char('/') + s.id + QStringLiteral(": no bundled glyph ") + s.icon));
                QVERIFY2(!sub.contains(s.id), qPrintable(p.id + QLatin1Char('/') + s.id));
                sub.insert(s.id);
            }
        }
        for (const char *id : {"users", "wifi", "bluetooth", "network", "notifications", "sound", "general", "appearance", "dock", "glass", "displays",
                               "wallpaper", "windows", "keyboard", "mouse", "trackpad"}) {
            QVERIFY2(ids.contains(QLatin1String(id)), id);
        }
    }

    void sidebarOrder()
    {
        const QList<PageInfo> pages = PageRegistry::pages();
        for (int i = 1; i < pages.size(); ++i) {
            const PageInfo &a = pages[i - 1];
            const PageInfo &b = pages[i];
            QVERIFY(a.category < b.category || (a.category == b.category && a.order <= b.order));
        }
    }

    void examplePlugin()
    {
        qputenv("LIQUID_SETTINGS_PLUGIN_PATH", EXAMPLE_PLUGIN_DIR);
        PageRegistry::resetPlugins();
        PageRegistry::loadPlugins();
        const PageInfo *hello = PageRegistry::page(QStringLiteral("hello"));
        QVERIFY(hello);
        QCOMPARE(hello->name, QStringLiteral("Hello"));
        QCOMPARE(hello->icon, QStringLiteral("face-smile"));
        QVERIFY(Icons::hasTileGlyph(hello->icon));
        QVERIFY(Icons::hasTileGlyph(hello->subPages.constFirst().icon));
        QCOMPARE(hello->tint, QColor(0xff, 0x95, 0x00));
        QCOMPARE(hello->category, Category::Other);
        QVERIFY(hello->keywords.contains(QStringLiteral("Greeting")));
        QCOMPARE(hello->subPages.size(), 1);
        QCOMPARE(hello->subPages.constFirst().id, QStringLiteral("details"));
        QVERIFY(!hello->pluginFile.isEmpty());

        QWidget parent;
        SettingsPage *page = hello->create(&parent);
        QVERIFY(page);
        QVERIFY(page->createSubPage(QStringLiteral("details")));
        QVERIFY(!page->createSubPage(QStringLiteral("nope")));

        PageRegistry::resetPlugins();
        QVERIFY(!PageRegistry::page(QStringLiteral("hello")));
    }
};

QTEST_MAIN(RegistryTest)
#include "registrytest.moc"
