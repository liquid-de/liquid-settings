#include "binding.h"
#include "controls.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QFile>
#include <QFileInfo>
#include <QSlider>
#include <QStandardPaths>
#include <QTest>

namespace
{
const QString rcName = QStringLiteral("liquidsettings-bindingtestrc");

QString rcPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QLatin1Char('/') + rcName;
}

QByteArray rcContents()
{
    QFile f(rcPath());
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

KConfigGroup group()
{
    KSharedConfig::Ptr c = KSharedConfig::openConfig(rcName, KConfig::NoGlobals);
    c->reparseConfiguration();
    return c->group(QStringLiteral("Test"));
}
} // namespace

class BindingTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void init()
    {
        QStandardPaths::setTestModeEnabled(true);
        QFile::remove(rcPath());
        QFile f(rcPath());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[Test]\nOn=false\nSize=12\nTimeout=7000\nMode=b\n");
    }

    void cleanup()
    {
        QFile::remove(rcPath());
    }

    void switchRoundTrip()
    {
        const QByteArray before = rcContents();
        Switch s;
        int reloads = 0;
        Binding::bind(&s, Cfg{rcName, QStringLiteral("Test"), QStringLiteral("On"), true}, [&reloads]() {
            ++reloads;
        });
        QCOMPARE(s.isChecked(), false);
        QCOMPARE(rcContents(), before); // binding never writes on load
        QCOMPARE(reloads, 0);
        s.click();
        QCOMPARE(group().readEntry("On", false), true);
        QCOMPARE(reloads, 1);
        s.click();
        QCOMPARE(group().readEntry("On", true), false);
        QCOMPARE(reloads, 2);
    }

    void invertedSwitch()
    {
        Switch s;
        Binding::bind(&s, Cfg{rcName, QStringLiteral("Test"), QStringLiteral("On"), true}, {}, true);
        QCOMPARE(s.isChecked(), true);
        s.click();
        QCOMPARE(group().readEntry("On", false), true);
    }

    void sliderRoundTrip()
    {
        Slider s(0, 100);
        int reloads = 0;
        Binding::bind(&s, Cfg{rcName, QStringLiteral("Test"), QStringLiteral("Size"), 10}, [&reloads]() {
            ++reloads;
        });
        QCOMPARE(s.value(), 12);
        QCOMPARE(reloads, 0);
        s.slider()->setValue(42);
        QCOMPARE(group().readEntry("Size", 0), 42);
        QCOMPARE(reloads, 1);
    }

    void scaledIntegerSlider()
    {
        // Milliseconds in the file, seconds on the slider; the file must keep integers.
        Slider s(1, 30);
        Binding::bind(&s, Cfg{rcName, QStringLiteral("Test"), QStringLiteral("Timeout"), 5000}, {}, 0.001);
        QCOMPARE(s.value(), 7);
        s.slider()->setValue(9);
        QCOMPARE(group().readEntry("Timeout", QString()), QStringLiteral("9000"));
    }

    void popupRoundTrip()
    {
        PopupButton p;
        p.addItem(QStringLiteral("A"), QStringLiteral("a"));
        p.addItem(QStringLiteral("B"), QStringLiteral("b"));
        p.addItem(QStringLiteral("C"), QStringLiteral("c"));
        int reloads = 0;
        Binding::bind(&p, Cfg{rcName, QStringLiteral("Test"), QStringLiteral("Mode"), QStringLiteral("a")}, [&reloads]() {
            ++reloads;
        });
        QCOMPARE(p.currentData().toString(), QStringLiteral("b"));
        QCOMPARE(reloads, 0);
        p.setCurrentIndex(2);
        Q_EMIT p.activated(2);
        QCOMPARE(group().readEntry("Mode", QString()), QStringLiteral("c"));
        QCOMPARE(reloads, 1);
    }

    void defaultsWhenMissing()
    {
        Switch s;
        Binding::bind(&s, Cfg{rcName, QStringLiteral("Other/Nested"), QStringLiteral("Missing"), true});
        QCOMPARE(s.isChecked(), true);
        const Cfg cfg{rcName, QStringLiteral("Other/Nested"), QStringLiteral("Missing"), true};
        QVERIFY(!cfg.isSet());
        s.click();
        QVERIFY(cfg.isSet());
        QCOMPARE(cfg.read().toBool(), false);
        cfg.reset();
        QVERIFY(!cfg.isSet());
    }
};

QTEST_MAIN(BindingTest)
#include "bindingtest.moc"
