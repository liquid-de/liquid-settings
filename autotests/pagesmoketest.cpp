#include "page.h"
#include "registry.h"
#include "system.h"

#include <QDirIterator>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTest>

namespace
{
// Every file under the test-mode config/data dirs with its size and mtime.
QMap<QString, QString> snapshot()
{
    QMap<QString, QString> out;
    for (const auto loc : {QStandardPaths::GenericConfigLocation, QStandardPaths::GenericDataLocation}) {
        const QString root = QStandardPaths::writableLocation(loc);
        QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo fi(it.next());
            out.insert(fi.absoluteFilePath(), QStringLiteral("%1 %2").arg(fi.size()).arg(fi.lastModified().toMSecsSinceEpoch()));
        }
    }
    return out;
}
} // namespace

// Creates every page and sub-page offscreen and checks none of them writes configuration
// just by being opened (pages may only write when the user changes something).
class PageSmokeTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void pages_data()
    {
        QTest::addColumn<QString>("id");
        for (const PageInfo &p : PageRegistry::pages()) {
            QTest::newRow(qPrintable(p.id)) << p.id;
        }
    }

    void pages()
    {
        QFETCH(QString, id);
        const PageInfo *info = PageRegistry::page(id);
        QVERIFY(info);
        const auto before = snapshot();
        {
            QWidget parent;
            parent.resize(900, 700);
            SettingsPage *page = info->create(&parent);
            QVERIFY(page);
            page->resize(parent.size());
            page->activated();
            for (const SubPageInfo &s : info->subPages) {
                SettingsPage *sub = page->createSubPage(s.id);
                QVERIFY2(sub, qPrintable(id + QLatin1Char('/') + s.id));
                sub->activated();
            }
            // Let async work (D-Bus replies, timers, thumbnails) run.
            QTest::qWait(400);
        }
        QTest::qWait(50);
        const auto after = snapshot();
        for (auto it = after.cbegin(); it != after.cend(); ++it) {
            QVERIFY2(before.value(it.key()) == it.value(), qPrintable(id + QStringLiteral(" wrote ") + it.key()));
        }
    }

    // A page closed while one of its commands still runs must not get the result: it would
    // arrive on a half-destroyed page (Storage's paccache dry run crashed this way).
    void closedWhileRunning()
    {
        bool called = false;
        auto *page = new QWidget;
        Sys::run(QStringLiteral("sleep"), {QStringLiteral("0.3")}, page, [&called](int, const QString &, const QString &) {
            called = true;
        });
        QTest::qWait(50);
        delete page;
        QTest::qWait(500);
        QVERIFY(!called);
    }
};

QTEST_MAIN(PageSmokeTest)
#include "pagesmoketest.moc"
