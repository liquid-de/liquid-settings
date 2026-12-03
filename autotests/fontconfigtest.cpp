#include "../src/pages/appearance/fontconfigfile.h"

#include <QDomDocument>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

class FontConfigTest : public QObject
{
    Q_OBJECT

    static QString fixture()
    {
        QFile f(QStringLiteral(FIXTURE));
        if (!f.open(QIODevice::ReadOnly)) {
            return {};
        }
        return QString::fromUtf8(f.readAll());
    }

    // The document without the KXftConfig blocks for `name`, so everything else can be compared.
    static QString withoutEdit(const QString &xml, const QString &name)
    {
        QDomDocument doc;
        doc.setContent(xml);
        const QDomElement root = doc.documentElement();
        for (QDomElement m = root.firstChildElement(QStringLiteral("match")); !m.isNull();) {
            const QDomElement next = m.nextSiblingElement(QStringLiteral("match"));
            if (m.attribute(QStringLiteral("target")) == QLatin1String("pattern")
                && m.firstChildElement(QStringLiteral("edit")).attribute(QStringLiteral("name")) == name) {
                doc.documentElement().removeChild(m);
            }
            m = next;
        }
        return doc.toString(1);
    }

private Q_SLOTS:
    void readsExisting()
    {
        const QString xml = fixture();
        QVERIFY(!xml.isEmpty());
        QCOMPARE(FontConfigFile::property(xml, QStringLiteral("hintstyle")).toString(), QStringLiteral("hintslight"));
        QCOMPARE(FontConfigFile::property(xml, QStringLiteral("antialias")), QVariant(true));
        QVERIFY(!FontConfigFile::property(xml, QStringLiteral("rgba")).isValid());
        // "slant" lives in a target="font" rule with several edits; it isn't ours.
        QVERIFY(!FontConfigFile::property(xml, QStringLiteral("slant")).isValid());
    }

    void sameValueKeepsEverything()
    {
        const QString xml = fixture();
        QDomDocument before;
        before.setContent(xml);
        const QString out = FontConfigFile::setProperty(xml, QStringLiteral("hintstyle"), QStringLiteral("hintslight"));
        QCOMPARE(out, before.toString(1));
        // KDE writes the file with the same serializer, so it comes back byte for byte.
        QCOMPARE(out, xml);
    }

    void changeTouchesOnlyItsBlock()
    {
        const QString xml = fixture();
        const QString out = FontConfigFile::setProperty(xml, QStringLiteral("hintstyle"), QStringLiteral("hintfull"));
        QCOMPARE(FontConfigFile::property(out, QStringLiteral("hintstyle")).toString(), QStringLiteral("hintfull"));
        QCOMPARE(withoutEdit(out, QStringLiteral("hintstyle")), withoutEdit(xml, QStringLiteral("hintstyle")));
        QCOMPARE(out.count(QStringLiteral("name=\"hintstyle\"")), 1);
    }

    void addsMissing()
    {
        const QString xml = fixture();
        const QString out = FontConfigFile::setProperty(xml, QStringLiteral("rgba"), QStringLiteral("rgb"));
        QCOMPARE(FontConfigFile::property(out, QStringLiteral("rgba")).toString(), QStringLiteral("rgb"));
        QCOMPARE(withoutEdit(out, QStringLiteral("rgba")), withoutEdit(xml, QStringLiteral("rgba")));
        QVERIFY(out.contains(QStringLiteral("<dir>~/.local/share/fonts</dir>")));
        QVERIFY(out.contains(QStringLiteral("Artificial oblique")));
    }

    void boolValue()
    {
        const QString out = FontConfigFile::setProperty(fixture(), QStringLiteral("antialias"), false);
        QCOMPARE(FontConfigFile::property(out, QStringLiteral("antialias")), QVariant(false));
        QVERIFY(out.contains(QStringLiteral("<bool>false</bool>")));
    }

    void emptyAndMissingFile()
    {
        const QString fresh = FontConfigFile::setProperty(QString(), QStringLiteral("hintstyle"), QStringLiteral("hintnone"));
        QDomDocument doc;
        QVERIFY(doc.setContent(fresh));
        QCOMPARE(doc.documentElement().tagName(), QStringLiteral("fontconfig"));
        QVERIFY(fresh.contains(QStringLiteral("fonts.dtd")));
        QCOMPARE(FontConfigFile::property(fresh, QStringLiteral("hintstyle")).toString(), QStringLiteral("hintnone"));

        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("sub/fontconfig/fonts.conf"));
        QVERIFY(FontConfigFile::update(file, QStringLiteral("antialias"), true));
        QVERIFY(FontConfigFile::update(file, QStringLiteral("rgba"), QStringLiteral("bgr")));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString written = QString::fromUtf8(f.readAll());
        QCOMPARE(FontConfigFile::property(written, QStringLiteral("antialias")), QVariant(true));
        QCOMPARE(FontConfigFile::property(written, QStringLiteral("rgba")).toString(), QStringLiteral("bgr"));
    }
};

QTEST_GUILESS_MAIN(FontConfigTest)
#include "fontconfigtest.moc"
