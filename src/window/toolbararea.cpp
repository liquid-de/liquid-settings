#include "toolbararea.h"
#include "glasslayer.h"
#include "theme/icons.h"
#include "theme/theme.h"

#include <QAction>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWindow>

// ---------------------------------------------------------------- PillButton

PillButton::PillButton(QWidget *parent)
    : QAbstractButton(parent)
{
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::ArrowCursor);
    connect(this, &QAbstractButton::clicked, this, [this]() {
        if (m_menu) {
            m_menu->popup(mapToGlobal(QPoint(0, height() + 6)));
            return;
        }
        if (m_action) {
            m_action->trigger();
        }
    });
    connect(Theme::self(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void PillButton::setAction(QAction *action)
{
    m_action = action;
    connect(action, &QAction::changed, this, &PillButton::syncFromAction);
    connect(action, &QAction::toggled, this, &PillButton::syncFromAction);
    syncFromAction();
}

void PillButton::syncFromAction()
{
    if (!m_action) {
        return;
    }
    setEnabled(m_action->isEnabled());
    setToolTip(m_action->toolTip().isEmpty() ? m_action->text().remove(QLatin1Char('&')) : m_action->toolTip());
    setCheckable(m_action->isCheckable());
    setChecked(m_action->isChecked());
    if (m_iconName.isEmpty() && !m_action->icon().isNull()) {
        m_iconName = m_action->icon().name();
    }
    update();
}

void PillButton::setPopupMenu(QMenu *menu)
{
    m_menu = menu;
}

void PillButton::setIconName(const QString &name)
{
    m_iconName = name;
    update();
}

QSize PillButton::sizeHint() const
{
    return QSize(m_arrow ? 46 : (m_segmented ? 38 : 34), 34);
}

void PillButton::enterEvent(QEnterEvent *)
{
    m_hover = true;
    update();
}

void PillButton::leaveEvent(QEvent *)
{
    m_hover = false;
    update();
}

void PillButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();
    const QRectF r = QRectF(rect()).adjusted(3, 3, -3, -3);

    if (isChecked() && m_segmented) {
        p.setPen(Qt::NoPen);
        p.setBrush(t->isDark() ? QColor(255, 255, 255, 46) : QColor(0, 0, 0, 22));
        p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
    } else if ((m_hover || isDown()) && isEnabled()) {
        p.setPen(Qt::NoPen);
        p.setBrush(isDown() ? t->hover().darker(130) : t->hover());
        p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
    }

    QColor c = t->text();
    if (!isEnabled()) {
        c = t->tertiaryText();
    }
    const int iconSize = 18;
    QIcon icon = m_action && m_iconName.isEmpty() ? m_action->icon() : Icons::glyph(m_iconName);
    const QPixmap pm = Icons::tinted(icon, c, iconSize, devicePixelRatioF());
    const int iconX = m_arrow ? 8 : (width() - iconSize) / 2;
    p.drawPixmap(iconX, (height() - iconSize) / 2, pm);

    if (m_arrow) {
        QPen pen(c, 1.4);
        pen.setCapStyle(Qt::RoundCap);
        p.setPen(pen);
        const qreal cx = width() - 13;
        const qreal cy = height() / 2.0 + 1;
        p.drawLine(QPointF(cx - 3, cy - 2), QPointF(cx, cy + 1));
        p.drawLine(QPointF(cx, cy + 1), QPointF(cx + 3, cy - 2));
    }
}

// ---------------------------------------------------------------- ToolbarArea

ToolbarArea::ToolbarArea(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("LiquidToolbar"));
    setAttribute(Qt::WA_TranslucentBackground);

    m_glass = new GlassLayer(this);
    m_glass->setWindowRadius(Theme::windowRadius);
    connect(m_glass, &GlassLayer::glassFailed, this, [this]() {
        m_useGlass = false;
        updateBackgroundMode();
    });

    m_row = new QWidget(this);
    m_row->setAttribute(Qt::WA_TranslucentBackground);
    m_rowLayout = new QHBoxLayout(m_row);
    m_rowLayout->setContentsMargins(10, 11, 12, 11);
    m_rowLayout->setSpacing(10);

    m_leading = new QWidget(m_row);
    m_leading->setFixedWidth(0);
    m_leading->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_rowLayout->addWidget(m_leading);

    m_pillSlot = new QHBoxLayout();
    m_pillSlot->setSpacing(10);
    m_rowLayout->addLayout(m_pillSlot);

    m_title = new QLabel(m_row);
    m_title->setObjectName(QStringLiteral("LiquidTitle"));
    m_title->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_rowLayout->addWidget(m_title);
    m_rowLayout->addStretch(1);

    m_trailing = new QHBoxLayout();
    m_trailing->setSpacing(10);
    m_rowLayout->addLayout(m_trailing);

    connect(Theme::self(), &Theme::changed, this, &ToolbarArea::updateBackgroundMode);
    updateBackgroundMode();
}

QWidget *ToolbarArea::addPill(const QList<PillButton *> &buttons)
{
    auto *pill = new QWidget(m_row);
    pill->setObjectName(QStringLiteral("pill"));
    auto *l = new QHBoxLayout(pill);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    for (PillButton *b : buttons) {
        b->setParent(pill);
        l->addWidget(b);
    }
    pill->installEventFilter(this);
    m_pills.append(pill);
    m_pillSlot->addWidget(pill);
    return pill;
}

void ToolbarArea::setTitle(const QString &title)
{
    m_title->setText(title);
}

QString ToolbarArea::title() const
{
    return m_title->text();
}

void ToolbarArea::setLeadingSpace(int px)
{
    m_leading->setFixedWidth(px);
}

void ToolbarArea::setBackdropSource(QWidget *source)
{
    m_glass->setSource(source);
}

void ToolbarArea::refreshBackdrop()
{
    m_glass->scheduleCapture();
}

void ToolbarArea::resizeEvent(QResizeEvent *)
{
    m_glass->setGeometry(rect());
    m_row->setGeometry(0, 0, width(), Theme::toolbarHeight);
    updateShapes();
}

QList<QRect> ToolbarArea::pillRects() const
{
    QList<QRect> rects;
    for (QWidget *pill : m_pills) {
        if (pill->isVisibleTo(this)) {
            rects.append(QRect(pill->mapTo(this, QPoint(0, 0)), pill->size()));
        }
    }
    return rects;
}

void ToolbarArea::updateShapes()
{
    QList<GlassShape> shapes;
    for (const QRect &r : pillRects()) {
        shapes.append({QRectF(r), -1, 0});
    }
    m_glass->setShapes(shapes);
    update();
}

void ToolbarArea::updateBackgroundMode()
{
    const bool glass = m_useGlass && !m_glass->failed() && !Theme::self()->reduceTransparency();
    m_glass->setVisible(glass);
    update();
}

void ToolbarArea::paintEvent(QPaintEvent *)
{
    if (m_glass->isVisible()) {
        return;
    }
    // Reduced transparency: solid strip with a hairline and opaque pills.
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();
    QPainterPath clip;
    const QPoint inWin = mapTo(window(), QPoint(0, 0));
    const qreal radius = window()->isMaximized() ? 0 : Theme::windowRadius;
    clip.addRoundedRect(QRectF(-inWin.x(), -inWin.y(), window()->width(), window()->height()), radius, radius);
    p.setClipPath(clip);
    p.fillRect(rect(), t->windowBg());
    p.setPen(t->separator());
    p.drawLine(0, height() - 1, width(), height() - 1);
    for (const QRect &r : pillRects()) {
        p.setPen(QPen(t->pillBorder(), 1));
        p.setBrush(t->pillBg());
        p.drawRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5), r.height() / 2.0, r.height() / 2.0);
    }
}

bool ToolbarArea::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::Move:
    case QEvent::Resize:
    case QEvent::Show:
    case QEvent::Hide:
        updateShapes();
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

void ToolbarArea::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        if (QWindow *w = window()->windowHandle()) {
            w->startSystemMove();
        }
    }
}

void ToolbarArea::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        QWidget *w = window();
        w->isMaximized() ? w->showNormal() : w->showMaximized();
    }
}
