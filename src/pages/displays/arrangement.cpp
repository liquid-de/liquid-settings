#include "arrangement.h"

#include "theme/theme.h"

#include <KLocalizedString>
#include <KScreen/Output>

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
QString outputTitle(const KScreen::OutputPtr &o)
{
    if (o->type() == KScreen::Output::Panel) {
        return i18n("Built-in Display");
    }
    const QString model = o->model().trimmed();
    return model.isEmpty() ? o->name() : model;
}

// Moves `v` onto the closest of `targets` within `threshold`.
int align(int v, std::initializer_list<int> targets, int threshold)
{
    int best = v;
    int bestDist = threshold + 1;
    for (int t : targets) {
        if (std::abs(v - t) < bestDist) {
            best = t;
            bestDist = std::abs(v - t);
        }
    }
    return best;
}
} // namespace

namespace Arrange
{
QPoint snap(const QRect &moving, const QPoint &wanted, const QList<QRect> &others, int threshold, const QPoint &current)
{
    const int w = moving.width();
    const int h = moving.height();
    QList<QPoint> candidates;
    for (const QRect &o : others) {
        // Beside it (left or right), overlapping it vertically by at least a pixel.
        for (int x : {o.x() + o.width(), o.x() - w}) {
            int y = std::clamp(wanted.y(), o.y() - h + 1, o.y() + o.height() - 1);
            y = align(y, {o.y(), o.y() + o.height() - h, o.y() + (o.height() - h) / 2}, threshold);
            candidates.append(QPoint(x, y));
        }
        // Above or below it.
        for (int y : {o.y() + o.height(), o.y() - h}) {
            int x = std::clamp(wanted.x(), o.x() - w + 1, o.x() + o.width() - 1);
            x = align(x, {o.x(), o.x() + o.width() - w, o.x() + (o.width() - w) / 2}, threshold);
            candidates.append(QPoint(x, y));
        }
    }
    QPoint best = current;
    qint64 bestDist = std::numeric_limits<qint64>::max();
    for (const QPoint &c : std::as_const(candidates)) {
        const QRect r(c, moving.size());
        const bool overlaps = std::any_of(others.cbegin(), others.cend(), [&r](const QRect &o) {
            return o.intersects(r);
        });
        if (overlaps) {
            continue;
        }
        const qint64 dx = c.x() - wanted.x();
        const qint64 dy = c.y() - wanted.y();
        if (dx * dx + dy * dy < bestDist) {
            bestDist = dx * dx + dy * dy;
            best = c;
        }
    }
    return best;
}

QHash<int, QPoint> normalized(const QHash<int, QRect> &rects)
{
    int minX = std::numeric_limits<int>::max();
    int minY = std::numeric_limits<int>::max();
    for (const QRect &r : rects) {
        minX = std::min(minX, r.x());
        minY = std::min(minY, r.y());
    }
    QHash<int, QPoint> out;
    for (auto it = rects.cbegin(); it != rects.cend(); ++it) {
        out.insert(it.key(), it.value().topLeft() - QPoint(minX, minY));
    }
    return out;
}
}

Arrangement::Arrangement(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(170);
    setMouseTracking(true);
}

void Arrangement::setConfig(const KScreen::ConfigPtr &config, int selected)
{
    m_config = config;
    m_selected = selected;
    m_dragging = -1;
    update();
}

QHash<int, QRect> Arrangement::rects() const
{
    QHash<int, QRect> out;
    if (!m_config) {
        return out;
    }
    for (const KScreen::OutputPtr &o : m_config->outputs()) {
        if (o->isConnected() && o->isEnabled() && o->geometry().isValid()) {
            QRect g = o->geometry();
            if (o->id() == m_dragging) {
                g.moveTopLeft(m_dragPos);
            }
            out.insert(o->id(), g);
        }
    }
    return out;
}

Arrangement::Layout Arrangement::layout() const
{
    if (m_dragging >= 0) {
        return m_dragLayout;
    }
    Layout l;
    for (const QRect &r : rects()) {
        l.bounds = l.bounds.united(r);
    }
    if (l.bounds.isEmpty()) {
        return l;
    }
    const QRectF area = QRectF(rect()).adjusted(24, 16, -24, -16);
    l.scale = std::min(area.width() / l.bounds.width(), area.height() / l.bounds.height());
    l.origin = QPointF(area.center().x() - l.bounds.width() * l.scale / 2, area.center().y() - l.bounds.height() * l.scale / 2);
    return l;
}

QRectF Arrangement::toWidget(const QRect &r, const Layout &l) const
{
    const QRect g = r.translated(-l.bounds.topLeft());
    return QRectF(l.origin.x() + g.x() * l.scale + 2, l.origin.y() + g.y() * l.scale + 2, g.width() * l.scale - 4, g.height() * l.scale - 4);
}

int Arrangement::outputAt(const QPointF &pos) const
{
    const Layout l = layout();
    if (l.scale <= 0) {
        return -1;
    }
    const QHash<int, QRect> all = rects();
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        if (toWidget(it.value(), l).contains(pos)) {
            return it.key();
        }
    }
    return -1;
}

void Arrangement::paintEvent(QPaintEvent *)
{
    const Layout l = layout();
    if (!m_config || l.scale <= 0) {
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();
    const QHash<int, QRect> all = rects();
    QList<KScreen::OutputPtr> outs;
    for (const KScreen::OutputPtr &o : m_config->outputs()) {
        if (all.contains(o->id())) {
            outs.append(o);
        }
    }
    // The dragged display on top.
    std::stable_sort(outs.begin(), outs.end(), [this](const KScreen::OutputPtr &a, const KScreen::OutputPtr &b) {
        return a->id() != m_dragging && b->id() == m_dragging;
    });
    for (const KScreen::OutputPtr &o : std::as_const(outs)) {
        const QRectF r = toWidget(all.value(o->id()), l);
        QLinearGradient grad(r.topLeft(), r.bottomRight());
        grad.setColorAt(0, QColor(70, 120, 220));
        grad.setColorAt(1, QColor(150, 80, 200));
        p.setOpacity(o->id() == m_dragging ? 0.85 : 1.0);
        p.setPen(o->id() == m_selected ? QPen(t->accent(), 3) : QPen(t->cardBorder(), 1));
        p.setBrush(grad);
        p.drawRoundedRect(r, 6, 6);
        if (o->priority() == 1) {
            // The menu-bar strip marks the main display, as on macOS.
            p.fillRect(QRectF(r.left() + 6, r.top() + 6, r.width() - 12, 4), QColor(255, 255, 255, 180));
        }
        p.setPen(Qt::white);
        p.drawText(r.adjusted(4, 4, -4, -4), Qt::AlignCenter | Qt::TextWordWrap, outputTitle(o));
    }
}

void Arrangement::mousePressEvent(QMouseEvent *e)
{
    const int id = outputAt(e->position());
    if (e->button() != Qt::LeftButton || id < 0) {
        return;
    }
    if (id != m_selected) {
        m_selected = id;
        update();
        if (selected) {
            selected(id);
        }
    }
    if (rects().size() < 2) {
        return; // nothing to arrange against
    }
    m_dragLayout = layout();
    m_dragging = id;
    m_moved = false;
    m_dragPos = m_config->output(id)->geometry().topLeft();
    m_pressPos = e->position();
    m_grab = e->position() - toWidget(m_config->output(id)->geometry(), m_dragLayout).topLeft();
    setCursor(Qt::ClosedHandCursor);
}

void Arrangement::mouseMoveEvent(QMouseEvent *e)
{
    if (m_dragging < 0) {
        setCursor(outputAt(e->position()) >= 0 && rects().size() > 1 ? Qt::OpenHandCursor : Qt::ArrowCursor);
        return;
    }
    if (!m_moved && (e->position() - m_pressPos).manhattanLength() < 4) {
        return;
    }
    m_moved = true;
    const Layout &l = m_dragLayout;
    const QPointF topLeft = e->position() - m_grab - l.origin - QPointF(2, 2);
    const QPoint wanted = QPoint(int(std::lround(topLeft.x() / l.scale)), int(std::lround(topLeft.y() / l.scale))) + l.bounds.topLeft();
    const KScreen::OutputPtr o = m_config->output(m_dragging);
    QList<QRect> others;
    const QHash<int, QRect> all = rects();
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        if (it.key() != m_dragging) {
            others.append(it.value());
        }
    }
    m_dragPos = Arrange::snap(o->geometry(), wanted, others, int(12 / l.scale), m_dragPos);
    update();
}

void Arrangement::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_dragging < 0) {
        return;
    }
    const int id = m_dragging;
    const QHash<int, QRect> all = rects();
    m_dragging = -1;
    setCursor(outputAt(e->position()) >= 0 ? Qt::OpenHandCursor : Qt::ArrowCursor);
    if (m_moved && m_config->output(id) && all.value(id).topLeft() != m_config->output(id)->geometry().topLeft() && moved) {
        moved(Arrange::normalized(all));
    }
    update();
}

void Arrangement::leaveEvent(QEvent *)
{
    if (m_dragging < 0) {
        unsetCursor();
    }
}
