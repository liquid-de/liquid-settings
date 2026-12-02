#include "mainwindow.h"
#include "page.h"

#include <QStandardPaths>
#include <QTest>

class NavigationTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void history()
    {
        MainWindow w;
        QVERIFY(w.navigate(QStringLiteral("appearance")));
        QCOMPARE(w.currentPath(), QStringLiteral("appearance"));
        QVERIFY(!w.canGoBack());
        QVERIFY(w.navigate(QStringLiteral("general/about")));
        QCOMPARE(w.currentPath(), QStringLiteral("general/about"));
        QVERIFY(w.navigate(QStringLiteral("dock")));
        QVERIFY(w.canGoBack());
        QVERIFY(!w.canGoForward());

        w.goBack();
        QCOMPARE(w.currentPath(), QStringLiteral("general/about"));
        w.goBack();
        QCOMPARE(w.currentPath(), QStringLiteral("appearance"));
        QVERIFY(w.canGoForward());
        w.goForward();
        QCOMPARE(w.currentPath(), QStringLiteral("general/about"));

        // A new page drops the forward history, like a browser.
        QVERIFY(w.navigate(QStringLiteral("wallpaper")));
        QVERIFY(!w.canGoForward());
    }

    void subPagesAreCached()
    {
        MainWindow w;
        QVERIFY(w.navigate(QStringLiteral("general/about")));
        SettingsPage *about = w.currentPage();
        QVERIFY(about);
        QVERIFY(w.navigate(QStringLiteral("general")));
        QVERIFY(w.navigate(QStringLiteral("general/about")));
        QCOMPARE(w.currentPage(), about);
    }

    void unknownPaths()
    {
        MainWindow w;
        QVERIFY(w.navigate(QStringLiteral("appearance")));
        QVERIFY(!w.navigate(QStringLiteral("no-such-page")));
        QCOMPARE(w.currentPath(), QStringLiteral("appearance"));
        // A stale deep link to a sub-page opens its parent instead.
        QVERIFY(w.navigate(QStringLiteral("general/no-such-sub")));
        QCOMPARE(w.currentPath(), QStringLiteral("general"));
        // Page ids are case-insensitive.
        QVERIFY(w.navigate(QStringLiteral("Appearance")));
        QCOMPARE(w.currentPath(), QStringLiteral("appearance"));
    }
};

QTEST_MAIN(NavigationTest)
#include "navigationtest.moc"
