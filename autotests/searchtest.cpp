#include "registry.h"

#include <QStandardPaths>
#include <QTest>

class SearchTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void search_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("path");
        QTest::newRow("dark") << QStringLiteral("dark") << QStringLiteral("appearance");
        QTest::newRow("monospace") << QStringLiteral("monospace") << QStringLiteral("appearance");
        QTest::newRow("dock") << QStringLiteral("dock") << QStringLiteral("dock");
        QTest::newRow("plymouth") << QStringLiteral("plymouth") << QStringLiteral("general/boot-splash");
        QTest::newRow("case") << QStringLiteral("PLYMOUTH") << QStringLiteral("general/boot-splash");
        QTest::newRow("refraction") << QStringLiteral("refraction") << QStringLiteral("glass");
        QTest::newRow("vpn") << QStringLiteral("vpn") << QStringLiteral("network");
        QTest::newRow("effects") << QStringLiteral("wobbly") << QStringLiteral("windows/effects");
        QTest::newRow("night light") << QStringLiteral("night light") << QStringLiteral("displays/night-light");
        QTest::newRow("blue light") << QStringLiteral("blue light") << QStringLiteral("displays/night-light");
        QTest::newRow("time zone") << QStringLiteral("time zone") << QStringLiteral("general/date-time");
        QTest::newRow("sleep") << QStringLiteral("sleep") << QStringLiteral("energy");
        QTest::newRow("power button") << QStringLiteral("power button") << QStringLiteral("energy");
        QTest::newRow("lock") << QStringLiteral("lock") << QStringLiteral("lockscreen");
        QTest::newRow("24-hour") << QStringLiteral("24-hour") << QStringLiteral("general/language-region");
        QTest::newRow("language") << QStringLiteral("language") << QStringLiteral("general/language-region");
        QTest::newRow("colour filter") << QStringLiteral("colour filter") << QStringLiteral("accessibility");
        QTest::newRow("zoom") << QStringLiteral("zoom") << QStringLiteral("accessibility");
        QTest::newRow("sticky keys") << QStringLiteral("sticky keys") << QStringLiteral("accessibility");
        QTest::newRow("anti-aliasing") << QStringLiteral("anti-aliasing") << QStringLiteral("appearance");
        QTest::newRow("trash") << QStringLiteral("trash") << QStringLiteral("general/storage");
        QTest::newRow("hotkeys") << QStringLiteral("hotkeys") << QStringLiteral("keyboard/shortcuts");
        QTest::newRow("disk space") << QStringLiteral("disk space") << QStringLiteral("general/storage");
    }

    void search()
    {
        QFETCH(QString, text);
        QFETCH(QString, path);
        const auto matches = PageRegistry::search(text);
        QVERIFY2(!matches.isEmpty(), qPrintable(text));
        QStringList top;
        for (int i = 0; i < std::min<qsizetype>(3, matches.size()); ++i) {
            top << matches[i].path;
        }
        QVERIFY2(top.contains(path), qPrintable(text + QStringLiteral(" → ") + top.join(QStringLiteral(", "))));
    }

    void noMatch()
    {
        QVERIFY(PageRegistry::search(QStringLiteral("zzqxv-nothing")).isEmpty());
    }
};

QTEST_MAIN(SearchTest)
#include "searchtest.moc"
