#include "windowbuttons.h"
#include "theme/theme.h"

#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>
#include <QStandardPaths>

#include <KConfigGroup>
#include <KSharedConfig>

WindowButtons::WindowButtons(QMainWindow *window, QWidget *parent)
    : QWidget(parent)
    , m_window(window)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_TranslucentBackground);
    window->installEventFilter(this);
    connect(Theme::self(), &Theme::changed, this, &WindowButtons::reloadTheme);
    reloadTheme();
}

QString WindowButtons::themeDir() const
{
    const KConfig kwinrc(QStringLiteral("kwinrc"));
    const KConfigGroup deco(&kwinrc, QStringLiteral("org.kde.kdecoration2"));
    QString theme = deco.readEntry("theme", QString());
    theme.remove(QStringLiteral("__aurorae__svg__"));

    auto locate = [](const QString &name) -> QString {
        if (name.isEmpty()) {
            return {};
        }
        return QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                      QStringLiteral("aurorae/themes/") + name,
                                      QStandardPaths::LocateDirectory);
    };

    const bool dark = Theme::self()->isDark();
    QStringList candidates;
    if (!theme.isEmpty()) {
        QString base = theme;
        // Normalise "X-light"/"X-dark" to a base and pick the variant for the mode.
        for (const QString &suffix : {QStringLiteral("-light"), QStringLiteral("-Light"), QStringLiteral("-dark"), QStringLiteral("-Dark")}) {
            if (base.endsWith(suffix)) {
                base.chop(suffix.size());
                break;
            }
        }
        if (dark) {
            candidates << base + QStringLiteral("-dark") << base + QStringLiteral("-Dark") << theme << base;
        } else {
            candidates << base + QStringLiteral("-light") << base + QStringLiteral("-Light") << theme << base;
        }
    }
    for (const QString &c : std::as_const(candidates)) {
        const QString dir = locate(c);
        if (!dir.isEmpty() && QFileInfo::exists(dir + QStringLiteral("/close.svg"))) {
            return dir;
        }
    }
    return {};
}

void WindowButtons::reloadTheme()
{
    qDeleteAll(m_renderers);
    m_renderers.clear();

    const QString dir = themeDir();
    if (!dir.isEmpty()) {
        for (const QString &name : {QStringLiteral("close"), QStringLiteral("minimize"), QStringLiteral("maximize"), QStringLiteral("restore")}) {
            const QString path = dir + QLatin1Char('/') + name + QStringLiteral(".svg");
            if (QFileInfo::exists(path)) {
                auto *r = new QSvgRenderer(path, this);
                if (r->isValid()) {
                    m_renderers.insert(name, r);
                } else {
                    delete r;
                }
            }
        }
    }

    // Button order from kwinrc ButtonsOnLeft (X close, I minimize, A maximize).
    const KConfig kwinrc(QStringLiteral("kwinrc"));
    const KConfigGroup deco(&kwinrc, QStringLiteral("org.kde.kdecoration2"));

    // Same metrics KWin's Aurorae uses: the theme's ButtonWidth/ButtonSpacing scaled by
    // the user's "Button size" decoration setting.
    int width = 16;
    int spacing = 8;
    if (!dir.isEmpty()) {
        const QString name = QFileInfo(dir).fileName();
        const KConfig themeRc(dir + QLatin1Char('/') + name + QStringLiteral("rc"), KConfig::SimpleConfig);
        const KConfigGroup layout(&themeRc, QStringLiteral("Layout"));
        width = layout.readEntry("ButtonWidth", width);
        spacing = layout.readEntry("ButtonSpacing", spacing);
    }
    static const QHash<QString, qreal> factors = {
        {QStringLiteral("Tiny"), 0.8}, {QStringLiteral("Small"), 0.9}, {QStringLiteral("Normal"), 1.0},
        {QStringLiteral("Large"), 1.2}, {QStringLiteral("VeryLarge"), 1.4}, {QStringLiteral("Huge"), 1.6},
        {QStringLiteral("VeryHuge"), 1.8}, {QStringLiteral("Oversized"), 2.0}};
    const qreal factor = factors.value(deco.readEntry("ButtonSize", QStringLiteral("Normal")), 1.0);
    m_buttonSize = qRound(width * factor);
    m_spacing = qRound(spacing * factor);
    QString order = deco.readEntry("ButtonsOnLeft", QStringLiteral("XIA"));
    m_buttons.clear();
    for (const QChar c : order) {
        if (c == QLatin1Char('X')) m_buttons.append({Kind::Close, {}});
        else if (c == QLatin1Char('I')) m_buttons.append({Kind::Minimize, {}});
        else if (c == QLatin1Char('A')) m_buttons.append({Kind::Maximize, {}});
    }
    if (m_buttons.isEmpty()) {
        m_buttons = {{Kind::Close, {}}, {Kind::Minimize, {}}, {Kind::Maximize, {}}};
    }
    layoutButtons();
    updateGeometry();
    update();
}

QSize WindowButtons::sizeHint() const
{
    const int n = m_buttons.size();
    return {n * m_buttonSize + (n - 1) * m_spacing + 4, m_buttonSize + 8};
}

void WindowButtons::layoutButtons()
{
    int x = 2;
    const int y = (sizeHint().height() - m_buttonSize) / 2;
    for (Button &b : m_buttons) {
        b.rect = QRect(x, y, m_buttonSize, m_buttonSize);
        x += m_buttonSize + m_spacing;
    }
}

int WindowButtons::buttonAt(const QPoint &pos) const
{
    for (int i = 0; i < m_buttons.size(); ++i) {
        if (m_buttons[i].rect.adjusted(-3, -3, 3, 3).contains(pos)) {
            return i;
        }
    }
    return -1;
}

QString WindowButtons::svgName(Kind kind) const
{
    switch (kind) {
    case Kind::Close:
        return QStringLiteral("close");
    case Kind::Minimize:
        return QStringLiteral("minimize");
    case Kind::Maximize:
        return m_window->isMaximized() && m_renderers.contains(QStringLiteral("restore")) ? QStringLiteral("restore") : QStringLiteral("maximize");
    }
    return {};
}

void WindowButtons::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool active = m_window->isActiveWindow();

    for (int i = 0; i < m_buttons.size(); ++i) {
        const Button &b = m_buttons[i];
        QSvgRenderer *r = m_renderers.value(svgName(b.kind));
        QString element;
        if (m_pressed == i) {
            element = QStringLiteral("pressed-center");
        } else if (m_groupHover) {
            element = QStringLiteral("hover-center");
        } else if (active) {
            element = QStringLiteral("active-center");
        } else {
            element = QStringLiteral("inactive-center");
        }
        if (r && r->elementExists(element)) {
            r->render(&p, element, b.rect);
            continue;
        }
        if (r && r->elementExists(QStringLiteral("active-center"))) {
            r->render(&p, QStringLiteral("active-center"), b.rect);
            continue;
        }
        // Fallback: classic traffic lights.
        QColor c;
        switch (b.kind) {
        case Kind::Close: c = QColor(255, 95, 87); break;
        case Kind::Minimize: c = QColor(254, 188, 46); break;
        case Kind::Maximize: c = QColor(40, 200, 64); break;
        }
        if (!active && !m_groupHover) {
            c = Theme::self()->isDark() ? QColor(90, 90, 94) : QColor(206, 206, 210);
        }
        if (m_pressed == i) {
            c = c.darker(120);
        }
        p.setPen(QPen(c.darker(115), 0.5));
        p.setBrush(c);
        p.drawEllipse(QRectF(b.rect).adjusted(0.5, 0.5, -0.5, -0.5));
        if (m_groupHover) {
            p.setPen(QPen(QColor(0, 0, 0, 150), 1.2));
            const QPointF c0 = QRectF(b.rect).center();
            if (b.kind == Kind::Close) {
                p.drawLine(c0 + QPointF(-3, -3), c0 + QPointF(3, 3));
                p.drawLine(c0 + QPointF(-3, 3), c0 + QPointF(3, -3));
            } else if (b.kind == Kind::Minimize) {
                p.drawLine(c0 + QPointF(-3.5, 0), c0 + QPointF(3.5, 0));
            } else {
                p.drawLine(c0 + QPointF(-3.5, 0), c0 + QPointF(3.5, 0));
                p.drawLine(c0 + QPointF(0, -3.5), c0 + QPointF(0, 3.5));
            }
        }
    }
}

void WindowButtons::mouseMoveEvent(QMouseEvent *e)
{
    const bool hover = buttonAt(e->position().toPoint()) >= 0 || QRect(QPoint(), sizeHint()).contains(e->position().toPoint());
    if (hover != m_groupHover) {
        m_groupHover = hover;
        update();
    }
}

void WindowButtons::enterEvent(QEnterEvent *)
{
    m_groupHover = true;
    update();
}

void WindowButtons::leaveEvent(QEvent *)
{
    m_groupHover = false;
    update();
}

void WindowButtons::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        m_pressed = buttonAt(e->position().toPoint());
        update();
    }
    e->accept();
}

void WindowButtons::mouseReleaseEvent(QMouseEvent *e)
{
    const int idx = buttonAt(e->position().toPoint());
    const int pressed = m_pressed;
    m_pressed = -1;
    update();
    if (e->button() == Qt::LeftButton && idx >= 0 && idx == pressed) {
        trigger(m_buttons[idx].kind);
    }
    e->accept();
}

void WindowButtons::trigger(Kind kind)
{
    switch (kind) {
    case Kind::Close:
        m_window->close();
        break;
    case Kind::Minimize:
        m_window->showMinimized();
        break;
    case Kind::Maximize:
        if (m_window->isMaximized()) {
            m_window->showNormal();
        } else {
            m_window->showMaximized();
        }
        break;
    }
}

bool WindowButtons::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_window && (event->type() == QEvent::ActivationChange || event->type() == QEvent::WindowStateChange)) {
        update();
    }
    return QWidget::eventFilter(watched, event);
}
