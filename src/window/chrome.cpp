#include "chrome.h"
#include "controls.h"
#include "glasslayer.h"
#include "theme/theme.h"

#include <QLineEdit>

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWindow>

static qreal windowRadiusFor(const QWidget *w)
{
    const QWidget *win = w->window();
    return (win->isMaximized() || win->isFullScreen()) ? 0 : Theme::windowRadius;
}

static QPainterPath windowPath(const QWidget *w)
{
    const QWidget *win = w->window();
    const QPoint off = w->mapTo(win, QPoint(0, 0));
    QPainterPath path;
    const qreal r = windowRadiusFor(w);
    path.addRoundedRect(QRectF(-off.x(), -off.y(), win->width(), win->height()), r, r);
    return path;
}

// ---------------------------------------------------------------- RootFrame

RootFrame::RootFrame(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    connect(Theme::self(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void RootFrame::setHole(const QRect &rect, qreal radius)
{
    m_hole = rect;
    m_holeRadius = radius;
    update();
}

void RootFrame::resizeEvent(QResizeEvent *)
{
    Q_EMIT resized();
}

void RootFrame::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath path = windowPath(this);
    if (!m_hole.isNull() && Theme::self()->translucentSidebar()) {
        QPainterPath hole;
        hole.addRoundedRect(QRectF(m_hole), m_holeRadius, m_holeRadius);
        path = path.subtracted(hole);
    }
    p.fillPath(path, Theme::self()->windowBg());
}

// ---------------------------------------------------------------- SidebarPanel

SidebarPanel::SidebarPanel(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    connect(Theme::self(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void SidebarPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();
    QPainterPath side;
    side.addRect(QRectF(rect()));
    const QPainterPath shape = windowPath(this).intersected(side);
    p.fillPath(shape, t->sidebarBg());
    // Hairline between the sidebar and the content.
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(t->sidebarBorder());
    p.drawLine(width() - 1, 0, width() - 1, height());
}

void SidebarPanel::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && e->position().y() < 48) {
        if (QWindow *w = window()->windowHandle()) {
            w->startSystemMove();
        }
    }
}

void SidebarPanel::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->position().y() < 48) {
        window()->isMaximized() ? window()->showNormal() : window()->showMaximized();
    }
}

// ---------------------------------------------------------------- SidebarHandle

SidebarHandle::SidebarHandle(QWidget *parent)
    : QWidget(parent)
{
    setCursor(Qt::SizeHorCursor);
    setAttribute(Qt::WA_TranslucentBackground);
}

void SidebarHandle::mousePressEvent(QMouseEvent *e)
{
    e->accept();
}

void SidebarHandle::mouseMoveEvent(QMouseEvent *e)
{
    if (e->buttons() & Qt::LeftButton) {
        Q_EMIT dragged(int(e->globalPosition().x()));
    }
}

void SidebarHandle::mouseReleaseEvent(QMouseEvent *)
{
    Q_EMIT released();
}

// ---------------------------------------------------------------- SearchArea

SearchArea::SearchArea(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);

    m_glass = new GlassLayer(this);
    m_glass->setWindowRadius(Theme::windowRadius);
    // What the strip covers: the sidebar panel's own fill.
    m_glass->setBackdropColor([]() {
        return Theme::self()->sidebarBg();
    });
    // Frosted, so the rows scrolling under it don't fight with the field's text.
    m_glass->setFrost(6.0, 0.16);
    connect(m_glass, &GlassLayer::glassFailed, this, [this]() {
        m_useGlass = false;
        updateBackgroundMode();
    });

    m_search = Controls::searchField(this);
    m_search->setObjectName(QStringLiteral("LiquidGlassSearch"));
    m_search->installEventFilter(this);

    auto placeholder = [this]() {
        QPalette pal = m_search->palette();
        pal.setColor(QPalette::PlaceholderText, Theme::self()->secondaryText());
        m_search->setPalette(pal);
    };
    connect(Theme::self(), &Theme::changed, this, placeholder);
    placeholder();

    connect(Theme::self(), &Theme::changed, this, &SearchArea::updateBackgroundMode);
    updateBackgroundMode();
}

void SearchArea::setSource(QWidget *source)
{
    m_glass->setSource(source);
}

void SearchArea::refreshBackdrop()
{
    m_glass->scheduleCapture();
}

QRect SearchArea::searchRect() const
{
    // The area stops before the panel's 1 px hairline; the pill keeps the rows' margins.
    return QRect(searchMargin, searchTop, width() + 1 - 2 * searchMargin, searchHeight);
}

void SearchArea::resizeEvent(QResizeEvent *)
{
    m_glass->setGeometry(rect());
    m_search->setGeometry(searchRect());
    updateShapes();
}

void SearchArea::updateShapes()
{
    const qreal lift = m_search->hasFocus() ? 0.06 : 0.0;
    m_glass->setShapes({{QRectF(searchRect()), -1, lift}});
    update();
}

void SearchArea::updateBackgroundMode()
{
    const bool glass = m_useGlass && !m_glass->failed() && !Theme::self()->reduceTransparency();
    m_glass->setVisible(glass);
    update();
}

void SearchArea::paintEvent(QPaintEvent *)
{
    if (m_glass->isVisible()) {
        return;
    }
    // No glass: the strip is plain sidebar, the field an opaque pill.
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();
    p.setClipPath(windowPath(this));
    p.fillRect(rect(), t->sidebarBg());
    const QRectF r = QRectF(searchRect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(QPen(t->pillBorder(), 1));
    p.setBrush(t->pillBg());
    p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
}

bool SearchArea::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_search && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)) {
        updateShapes();
    }
    return QWidget::eventFilter(watched, event);
}

void SearchArea::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        if (QWindow *w = window()->windowHandle()) {
            w->startSystemMove();
        }
    }
}

void SearchArea::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        window()->isMaximized() ? window()->showNormal() : window()->showMaximized();
    }
}
