#include "pages/energy/energy.h"
#include "pages/general/datetime.h"
#include "pages/general/storage.h"
#include "pages/input/shortcuts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

// Helpers of the Energy, Date & Time, Storage and Keyboard Shortcuts pages.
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

    void sizes()
    {
        QCOMPARE(Storage::parseSize(QStringLiteral("0.00 B")), 0);
        QCOMPARE(Storage::parseSize(QStringLiteral("512.00 KiB")), 512 * 1024);
        QCOMPARE(Storage::parseSize(QStringLiteral("1.50 MiB")), 1572864);
        QCOMPARE(Storage::parseSize(QStringLiteral("2,00 GiB")), 2LL * 1024 * 1024 * 1024);
        QCOMPARE(Storage::parseSize(QStringLiteral("nonsense")), 0);
        QCOMPARE(Storage::paccacheSavings(QStringLiteral("==> finished dry run: 1157 candidates (disk space saved: 12.94 GiB)\n")),
                 qint64(std::llround(12.94 * 1024 * 1024 * 1024)));
        QCOMPARE(Storage::paccacheSavings(QStringLiteral("==> no candidate packages found for pruning\n")), 0);
    }

    void volumes()
    {
        QVERIFY(Storage::isListedVolume(QStringLiteral("/dev/nvme0n1p2"), QStringLiteral("/")));
        QVERIFY(Storage::isListedVolume(QStringLiteral("/dev/sda1"), QStringLiteral("/mnt/videos")));
        QVERIFY(Storage::isListedVolume(QStringLiteral("/dev/sda1"), QStringLiteral("/bootleg")));
        QVERIFY(!Storage::isListedVolume(QStringLiteral("/dev/nvme0n1p1"), QStringLiteral("/boot")));
        QVERIFY(!Storage::isListedVolume(QStringLiteral("/dev/nvme0n1p1"), QStringLiteral("/boot/efi")));
        QVERIFY(!Storage::isListedVolume(QStringLiteral("/dev/nvme0n1p1"), QStringLiteral("/efi")));
        QVERIFY(!Storage::isListedVolume(QStringLiteral("/dev/loop3"), QStringLiteral("/var/lib/snapd/snap/core/1")));
        QVERIFY(!Storage::isListedVolume(QStringLiteral("tmpfs"), QStringLiteral("/tmp")));
        QVERIFY(!Storage::isListedVolume(QStringLiteral("Google Drive:"), QStringLiteral("/home/me/CloudDrive")));
    }

    void oldFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto write = [&dir](const QString &name, int bytes, int daysAgo) {
            QDir().mkpath(QFileInfo(dir.filePath(name)).absolutePath());
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray(bytes, 'x'));
            f.flush(); // or closing it would write the data, and the time, afterwards
            const QDateTime when = QDateTime::currentDateTime().addDays(-daysAgo);
            QVERIFY(f.setFileTime(when, QFileDevice::FileModificationTime));
            QVERIFY(f.setFileTime(when, QFileDevice::FileAccessTime));
        };
        write(QStringLiteral("fresh"), 100, 1);
        write(QStringLiteral("app/old"), 1000, 60);
        write(QStringLiteral("app/deep/.hidden-old"), 10, 90);
        QVERIFY(QFile::link(dir.filePath(QStringLiteral("app/old")), dir.filePath(QStringLiteral("link"))));

        const QDateTime cutoff = QDateTime::currentDateTime().addDays(-30);
        const Storage::DirSize before = Storage::measure(dir.path(), cutoff);
        QCOMPARE(before.total, 1110);
        QCOMPARE(before.old, 1010);
        QCOMPARE(Storage::measure(dir.path(), {}).old, 0);

        QCOMPARE(Storage::removeOld(dir.path(), cutoff), 1010);
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("fresh"))));
        QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("app/old"))));
        QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("app/deep/.hidden-old"))));
        QCOMPARE(Storage::measure(dir.path(), cutoff).total, 100);
    }
    void shortcuts()
    {
        using Shortcuts::Action;
        const QKeySequence metaD(Qt::META | Qt::Key_D);
        const QKeySequence ctrlF12(Qt::CTRL | Qt::Key_F12);
        const QKeySequence metaE(Qt::META | Qt::Key_E);

        QCOMPARE(Shortcuts::withPrimary({}, metaD), QList<QKeySequence>{metaD});
        QCOMPARE(Shortcuts::withPrimary({metaD, ctrlF12}, metaE), (QList<QKeySequence>{metaE, ctrlF12}));
        QCOMPARE(Shortcuts::withPrimary({metaD, ctrlF12}, QKeySequence()), QList<QKeySequence>{ctrlF12});
        QCOMPARE(Shortcuts::withPrimary({metaD, ctrlF12}, ctrlF12), QList<QKeySequence>{ctrlF12}); // no duplicate
        QCOMPARE(Shortcuts::withPrimary({metaD}, QKeySequence()), QList<QKeySequence>{});

        const Action desktop{QStringLiteral("kwin"), QStringLiteral("KWin"), QStringLiteral("Show Desktop"), QStringLiteral("Peek at Desktop"),
                             {metaD}, {metaD}};
        const Action changed{QStringLiteral("kwin"), QStringLiteral("KWin"), QStringLiteral("Overview"), QStringLiteral("Toggle Overview"),
                             {metaE}, {QKeySequence(Qt::META | Qt::Key_W)}};
        const Action shot{QStringLiteral("org_kde_spectacle_desktop"), QStringLiteral("Spectacle"), QStringLiteral("RectangularRegionScreenShot"),
                          QStringLiteral("Capture Rectangular Region"), {}, {}};
        QVERIFY(Shortcuts::isDefault(desktop));
        QVERIFY(!Shortcuts::isDefault(changed));
        QVERIFY(Shortcuts::isDefault(shot));
        QCOMPARE(Shortcuts::actionId(desktop),
                 (QStringList{QStringLiteral("kwin"), QStringLiteral("Show Desktop"), QStringLiteral("KWin"), QStringLiteral("Peek at Desktop")}));
        QCOMPARE(Shortcuts::keysText({}), QString());
        QCOMPARE(Shortcuts::keysText({ctrlF12, QKeySequence()}), ctrlF12.toString(QKeySequence::NativeText));

        const QList<Action> all{desktop, changed, shot};
        const auto ids = [](const QList<Action> &list) {
            QStringList out;
            for (const Action &a : list)
                out << a.id;
            return out;
        };
        QCOMPARE(ids(Shortcuts::filter(all, QStringLiteral("desktop"))), QStringList{QStringLiteral("Show Desktop")});
        QCOMPARE(ids(Shortcuts::filter(all, QStringLiteral("SPECTACLE region"))), QStringList{QStringLiteral("RectangularRegionScreenShot")});
        QCOMPARE(ids(Shortcuts::filter(all, QStringLiteral("screenshot"))), QStringList{QStringLiteral("RectangularRegionScreenShot")});
        QCOMPARE(ids(Shortcuts::filter(all, QStringLiteral("meta+e"))), QStringList{QStringLiteral("Overview")});
        QCOMPARE(Shortcuts::filter(all, QStringLiteral("  ")).size(), 3);
        QVERIFY(Shortcuts::filter(all, QStringLiteral("zzq")).isEmpty());

        QVERIFY(Shortcuts::componentLess(QStringLiteral("kwin"), QStringLiteral("KWin"), QStringLiteral("plasmashell"), QStringLiteral("Plasma Shell")));
        QVERIFY(Shortcuts::componentLess(QStringLiteral("plasmashell"), QStringLiteral("Plasma Shell"), QStringLiteral("a"), QStringLiteral("Audio")));
        QVERIFY(Shortcuts::componentLess(QStringLiteral("x"), QStringLiteral("audio"), QStringLiteral("y"), QStringLiteral("Beacon")));
        QVERIFY(!Shortcuts::componentLess(QStringLiteral("y"), QStringLiteral("Beacon"), QStringLiteral("x"), QStringLiteral("audio")));
    }
};

QTEST_GUILESS_MAIN(HelpersTest)
#include "helperstest.moc"
