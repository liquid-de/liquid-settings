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
