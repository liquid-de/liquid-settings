#include "smoothscroll.h"

#include <QApplication>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QTest>

// SmoothScroller: wheel notches glide to the distance Qt would scroll; touchpad
// scrolling (with scroll phases) is left to Qt.
class SmoothScrollTest : public QObject
{
    Q_OBJECT
private:
    static void wheel(QScrollArea &area, QPoint angle, QPoint pixel = {}, Qt::ScrollPhase phase = Qt::NoScrollPhase)
    {
        const QPointF pos(10, 10);
        QWheelEvent e(pos, area.viewport()->mapToGlobal(pos), pixel, angle, Qt::NoButton, Qt::NoModifier, phase, false);
        QApplication::sendEvent(area.viewport(), &e);
    }

private Q_SLOTS:
    void notchesGlide()
    {
        QScrollArea area;
        auto *content = new QLabel;
        content->setFixedSize(200, 5000);
        area.setWidget(content);
        area.resize(200, 300);
        SmoothScroller::install(&area);
        area.show();
        QVERIFY(QTest::qWaitForWindowExposed(&area));

        QScrollBar *bar = area.verticalScrollBar();
        const int notch = QApplication::styleHints()->wheelScrollLines() * bar->singleStep();
        wheel(area, {0, -120});
        QCOMPARE(bar->value(), 0); // animating, not jumped
        wheel(area, {0, -120}); // a second notch extends the target
        QTRY_COMPARE(bar->value(), 2 * notch);

        // Dragging the scrollbar mid-glide wins.
        wheel(area, {0, -120});
        bar->setValue(10);
        QTest::qWait(300);
        QCOMPARE(bar->value(), 10);

        // Clamped at the top.
        wheel(area, {0, 1200});
        QTRY_COMPARE(bar->value(), 0);
    }

    // On Wayland wheel notches carry a pixel delta too; only the phase marks a touchpad.
    void waylandWheelGlides()
    {
        QScrollArea area;
        auto *content = new QLabel;
        content->setFixedSize(200, 5000);
        area.setWidget(content);
        area.resize(200, 300);
        SmoothScroller::install(&area);
        area.show();
        QVERIFY(QTest::qWaitForWindowExposed(&area));

        QScrollBar *bar = area.verticalScrollBar();
        const int notch = QApplication::styleHints()->wheelScrollLines() * bar->singleStep();
        wheel(area, {0, -120}, {0, -15});
        QCOMPARE(bar->value(), 0);
        QTRY_COMPARE(bar->value(), notch);
    }

    void touchpadPassesThrough()
    {
        QScrollArea area;
        auto *content = new QLabel;
        content->setFixedSize(200, 5000);
        area.setWidget(content);
        area.resize(200, 300);
        SmoothScroller::install(&area);
        area.show();
        QVERIFY(QTest::qWaitForWindowExposed(&area));

        wheel(area, {0, -40}, {0, -40}, Qt::ScrollUpdate);
        QVERIFY(area.verticalScrollBar()->value() > 0); // scrolled immediately by Qt
    }
};

QTEST_MAIN(SmoothScrollTest)
#include "smoothscrolltest.moc"
