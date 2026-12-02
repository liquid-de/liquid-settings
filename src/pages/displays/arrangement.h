#pragma once

#include <KScreen/Config>

#include <QHash>
#include <QRect>
#include <QWidget>

#include <functional>

namespace Arrange
{
// Where a display dragged to `wanted` (its top-left, in desktop coordinates) should go: touching
// one of the others edge to edge, never overlapping any, and lined up with an edge or centre of
// its neighbour when within `threshold`. Returns `current` when there is nowhere to put it.
QPoint snap(const QRect &moving, const QPoint &wanted, const QList<QRect> &others, int threshold, const QPoint &current);

// Shifts every rect so the arrangement starts at (0, 0), as KWin expects.
QHash<int, QPoint> normalized(const QHash<int, QRect> &rects);
}

// Mini map of the screens, like the macOS arrangement view. Click selects a display,
// dragging moves it; the new position is reported on release.
class Arrangement : public QWidget
{
public:
    explicit Arrangement(QWidget *parent = nullptr);
    void setConfig(const KScreen::ConfigPtr &config, int selected);

    std::function<void(int id)> selected;
    // New top-left positions for every enabled output, normalised to (0, 0).
    std::function<void(const QHash<int, QPoint> &positions)> moved;

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    struct Layout {
        QRect bounds;
        qreal scale = 0;
        QPointF origin;
    };
    Layout layout() const;
    QRectF toWidget(const QRect &r, const Layout &l) const;
    int outputAt(const QPointF &pos) const;
    QHash<int, QRect> rects() const;

    KScreen::ConfigPtr m_config;
    int m_selected = -1;
    // Drag state: the map's scale is frozen while dragging so it doesn't jump around.
    int m_dragging = -1;
    bool m_moved = false;
    Layout m_dragLayout;
    QPointF m_grab;      // press point minus the output's top-left, in widget pixels
    QPointF m_pressPos;
    QPoint m_dragPos;    // dragged output's snapped top-left, desktop coordinates
};
