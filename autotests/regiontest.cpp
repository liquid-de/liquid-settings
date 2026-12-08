#include "../src/pages/general/region.h"
#include <QRegularExpression>
#include <QTemporaryFile>

#include <QProcess>
#include <QTest>

// Region helpers for Language & Region, and the argument checks of the root helper.
class RegionTest : public QObject
{
    Q_OBJECT

    const QStringList supported = Region::parseSupported(QStringLiteral(
        "aa_DJ.UTF-8 UTF-8\naa_DJ ISO-8859-1\naa_ER UTF-8\nbe_BY@latin UTF-8\nde_DE.UTF-8 UTF-8\nen_GB.UTF-8 UTF-8\nen_GB ISO-8859-1\n"
        "en_US.UTF-8 UTF-8\nfi_FI.UTF-8 UTF-8\n# comment UTF-8\n"));

private Q_SLOTS:
    void parse()
    {
        QCOMPARE(supported,
                 QStringList({QStringLiteral("aa_DJ.UTF-8"), QStringLiteral("aa_ER"), QStringLiteral("be_BY@latin"), QStringLiteral("de_DE.UTF-8"),
                              QStringLiteral("en_GB.UTF-8"), QStringLiteral("en_US.UTF-8"), QStringLiteral("fi_FI.UTF-8")}));
    }

    void names()
    {
        QCOMPARE(Region::generatedName(QStringLiteral("en_GB.UTF-8")), QStringLiteral("en_GB.utf8"));
        QCOMPARE(Region::generatedName(QStringLiteral("aa_ER")), QStringLiteral("aa_ER"));
        QCOMPARE(Region::code(QStringLiteral("fi_FI.UTF-8")), QStringLiteral("fi_FI"));
        QCOMPARE(Region::label(QStringLiteral("fi_FI.UTF-8")), QStringLiteral("Finland (Finnish)"));
        QVERIFY(Region::label(QStringLiteral("be_BY@latin")).endsWith(QStringLiteral("@latin")));
    }

    void clock()
    {
        QVERIFY(!Region::uses24h(QStringLiteral("en_US.UTF-8")));
        QVERIFY(Region::uses24h(QStringLiteral("en_GB.UTF-8")));
        QVERIFY(Region::uses24h(QStringLiteral("fi_FI.UTF-8")));
    }

    void timeLocale()
    {
        // English: en_US ↔ en_GB.
        QCOMPARE(Region::timeLocaleFor(QStringLiteral("en_US.UTF-8"), true, supported), QStringLiteral("en_GB.UTF-8"));
        QCOMPARE(Region::timeLocaleFor(QStringLiteral("en_GB.UTF-8"), false, supported), QStringLiteral("en_US.UTF-8"));
        // Already what's wanted: the region itself, i.e. "same as region".
        QCOMPARE(Region::timeLocaleFor(QStringLiteral("en_US.UTF-8"), false, supported), QStringLiteral("en_US.UTF-8"));
        QCOMPARE(Region::timeLocaleFor(QStringLiteral("fi_FI.UTF-8"), true, supported), QStringLiteral("fi_FI.UTF-8"));
        // Round trip.
        const QString on = Region::timeLocaleFor(QStringLiteral("en_US.UTF-8"), true, supported);
        QCOMPARE(Region::timeLocaleFor(on, false, supported), QStringLiteral("en_US.UTF-8"));
        // Finnish has no 12-hour locale.
        QVERIFY(Region::timeLocaleFor(QStringLiteral("fi_FI.UTF-8"), false, supported).isEmpty());
    }

    void languageEnv()
    {
        QCOMPARE(Region::languageEnv({QStringLiteral("en_US")}), QStringLiteral("en_US:C"));
        QCOMPARE(Region::languageEnv({QStringLiteral("en_US"), QStringLiteral("fi")}), QStringLiteral("en_US:C:fi"));
        QCOMPARE(Region::languageEnv({QStringLiteral("fi"), QStringLiteral("en_GB"), QStringLiteral("en")}), QStringLiteral("fi:en_GB:C:en"));
        QCOMPARE(Region::languageEnv({QStringLiteral("fi"), QStringLiteral("sv")}), QStringLiteral("fi:sv"));
        QCOMPARE(Region::parseLanguageEnv(QStringLiteral("en_US:C:fi")), (QStringList{QStringLiteral("en_US"), QStringLiteral("fi")}));
        QCOMPARE(Region::parseLanguageEnv(QStringLiteral("en_US")), QStringList{QStringLiteral("en_US")});
    }

    void helperRejects_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("unsupported") << QStringLiteral("xx_XX.UTF-8");
        QTest::newRow("non-utf8") << QStringLiteral("aa_DJ");
        QTest::newRow("slash") << QStringLiteral("../etc/passwd");
        QTest::newRow("regex") << QStringLiteral("en_.*");
        QTest::newRow("space") << QStringLiteral("en_GB.UTF-8 UTF-8");
        QTest::newRow("option") << QStringLiteral("-x");
        QTest::newRow("empty") << QString();
    }

    void helperRejects()
    {
        QFETCH(QString, name);
        const auto [code, out] = runHelper({QStringLiteral("--dry-run"), name});
        QCOMPARE(code, 2);
        QVERIFY(out.isEmpty());
    }

    void helperPlans()
    {
        const auto [code, out] = runHelper({QStringLiteral("--dry-run"), QStringLiteral("en_GB.UTF-8"), QStringLiteral("aa_ER")});
        QCOMPARE(code, 0);
        const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QCOMPARE(lines.size(), 2);
        QVERIFY(QRegularExpression(QStringLiteral("^(enabled|uncomment|append): en_GB\\.UTF-8$")).match(lines.at(0)).hasMatch());
        QVERIFY(QRegularExpression(QStringLiteral("^(enabled|uncomment|append): aa_ER$")).match(lines.at(1)).hasMatch());
    }

private:
    std::pair<int, QString> runHelper(const QStringList &args)
    {
        QTemporaryFile list;
        if (!list.open()) {
            return {-1, {}};
        }
        list.write("aa_DJ ISO-8859-1\naa_ER UTF-8\nen_GB.UTF-8 UTF-8\nen_US.UTF-8 UTF-8\n");
        list.flush();
        QProcess p;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("LIQUID_LOCALEGEN_SUPPORTED"), list.fileName());
        p.setProcessEnvironment(env);
        p.start(QStringLiteral("sh"), QStringList{QStringLiteral(HELPER)} + args);
        p.waitForFinished();
        return {p.exitCode(), QString::fromUtf8(p.readAllStandardOutput())};
    }
};

QTEST_GUILESS_MAIN(RegionTest)
#include "regiontest.moc"
