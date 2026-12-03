#include "pages/energy/energy.h"
#include "pages/general/datetime.h"

#include <QTest>

// Text helpers of the Energy and Date & Time pages.
class HelpersTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void durations()
    {
        QCOMPARE(Energy::durationText(30), QStringLiteral("30 seconds"));
        QCOMPARE(Energy::durationText(60), QStringLiteral("1 minute"));
        QCOMPARE(Energy::durationText(900), QStringLiteral("15 minutes"));
        QCOMPARE(Energy::durationText(3600), QStringLiteral("1 hour"));
        QCOMPARE(Energy::durationText(5400), QStringLiteral("1 hour 30 minutes"));
        QCOMPARE(Energy::durationText(10800), QStringLiteral("3 hours"));
    }

    void offsets()
    {
        QCOMPARE(DateTimeText::utcOffset(0), QStringLiteral("UTC"));
        QCOMPARE(DateTimeText::utcOffset(7200), QStringLiteral("UTC+2"));
        QCOMPARE(DateTimeText::utcOffset(19800), QStringLiteral("UTC+5:30"));
        QCOMPARE(DateTimeText::utcOffset(-10800), QStringLiteral("UTC−3"));
        QCOMPARE(DateTimeText::utcOffset(-12600), QStringLiteral("UTC−3:30"));
    }

    void zones()
    {
        QCOMPARE(DateTimeText::zoneLabel(QStringLiteral("Europe/Helsinki"), 7200), QStringLiteral("Helsinki, Europe (UTC+2)"));
        QCOMPARE(DateTimeText::zoneLabel(QStringLiteral("America/Argentina/Rio_Gallegos"), -10800),
                 QStringLiteral("Rio Gallegos, America/Argentina (UTC−3)"));
        QCOMPARE(DateTimeText::zoneLabel(QStringLiteral("UTC"), 0), QStringLiteral("UTC"));
    }
};

QTEST_GUILESS_MAIN(HelpersTest)
#include "helperstest.moc"
