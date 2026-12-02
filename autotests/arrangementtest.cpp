#include "pages/displays/arrangement.h"

#include <KScreen/Mode>
#include <KScreen/Output>

#include <QTest>

static KScreen::OutputPtr output(int id, const QSize &size, const QPoint &pos)
{
    KScreen::ModePtr mode(new KScreen::Mode);
    mode->setId(QStringLiteral("m%1").arg(id));
    mode->setSize(size);
    mode->setRefreshRate(60);
    KScreen::OutputPtr o(new KScreen::Output);
    o->setId(id);
    o->setName(QStringLiteral("OUT-%1").arg(id));
    o->setConnected(true);
    o->setEnabled(true);
    o->setModes({{mode->id(), mode}});
    o->setCurrentModeId(mode->id());
    o->setSize(size);
    o->setPos(pos);
    return o;
}

// Two 1920×1080 screens side by side, the dragged one is B.
class ArrangementTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void snapsToRightEdge()
    {
        const QRect a(0, 0, 1920, 1080);
        const QRect b(1920, 0, 1920, 1080);
        // Dropped a bit right of A, slightly lower: lands touching A, aligned to its top.
        QCOMPARE(Arrange::snap(b, QPoint(2000, 30), {a}, 60, b.topLeft()), QPoint(1920, 0));
        // Far below the alignment threshold: keeps the vertical offset.
        QCOMPARE(Arrange::snap(b, QPoint(1990, 400), {a}, 60, b.topLeft()), QPoint(1920, 400));
    }

    void movesAboveAndLeft()
    {
        const QRect a(0, 0, 1920, 1080);
        const QRect b(1920, 0, 1280, 1024);
        // Dragged on top of A's upper half: goes above it, centred when close.
        QCOMPARE(Arrange::snap(b, QPoint(300, -700), {a}, 60, b.topLeft()), QPoint(320, -1024));
        // Dragged to the left: right edge meets A's left edge.
        QCOMPARE(Arrange::snap(b, QPoint(-1500, 10), {a}, 60, b.topLeft()), QPoint(-1280, 0));
    }

    void neverOverlaps()
    {
        const QRect a(0, 0, 1920, 1080);
        const QRect c(1920, 0, 1920, 1080);
        const QRect b(0, 1080, 1920, 1080);
        // Wanted right on top of C: the only free spots touching A or C are used instead.
        const QPoint p = Arrange::snap(b, QPoint(1920, 0), {a, c}, 60, b.topLeft());
        const QRect r(p, b.size());
        QVERIFY(!r.intersects(a));
        QVERIFY(!r.intersects(c));
    }

    // A 3440×1440 main screen with a 1680×1050 one on its right; drag the small one to the left.
    void dragWithMouse()
    {
        KScreen::ConfigPtr config(new KScreen::Config);
        config->addOutput(output(1, QSize(3440, 1440), QPoint(0, 0)));
        config->addOutput(output(2, QSize(1680, 1050), QPoint(3440, 264)));
        QCOMPARE(config->output(2)->geometry(), QRect(3440, 264, 1680, 1050));

        Arrangement map;
        map.resize(600, 200);
        map.show();
        QVERIFY(QTest::qWaitForWindowExposed(&map));
        map.setConfig(config, 1);
        int selected = -1;
        QHash<int, QPoint> result;
        map.selected = [&](int id) {
            selected = id;
        };
        map.moved = [&](const QHash<int, QPoint> &p) {
            result = p;
        };
        // Centre of the small screen on the map (scale = 552 / 5120).
        const qreal s = 552.0 / 5120;
        const QPoint start(int(24 + (3440 + 840) * s), int(22 + (264 + 525) * s));
        QTest::mousePress(&map, Qt::LeftButton, {}, start);
        QCOMPARE(selected, 2);
        for (int x = start.x(); x >= 40; x -= 40) {
            QTest::mouseMove(&map, QPoint(x, start.y()));
        }
        QTest::mouseRelease(&map, Qt::LeftButton, {}, QPoint(40, start.y()));
        QCOMPARE(result.size(), 2);
        QCOMPARE(result.value(2).x(), 0);
        QCOMPARE(result.value(1), QPoint(1680, 0));
        QVERIFY(result.value(2).y() > 0 && result.value(2).y() < 1440);

        // A click without moving only selects.
        result.clear();
        QTest::mouseClick(&map, Qt::LeftButton, {}, QPoint(int(24 + 1720 * s), int(22 + 720 * s)));
        QCOMPARE(selected, 1);
        QVERIFY(result.isEmpty());
    }

    void normalizes()
    {
        const auto n = Arrange::normalized({{1, QRect(-1280, 0, 1280, 1024)}, {2, QRect(0, 0, 1920, 1080)}});
        QCOMPARE(n.value(1), QPoint(0, 0));
        QCOMPARE(n.value(2), QPoint(1280, 0));
    }
};

QTEST_MAIN(ArrangementTest)
#include "arrangementtest.moc"
