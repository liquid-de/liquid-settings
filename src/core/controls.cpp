#include "controls.h"
#include "theme/icons.h"
#include "theme/theme.h"

#include <QApplication>
#include <QChildEvent>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyleOptionComboBox>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <cmath>

namespace
{
void repaintOnThemeChange(QWidget *w)
{
    QObject::connect(Theme::self(), &Theme::changed, w, qOverload<>(&QWidget::update));
}

QFont smaller(QFont f, qreal by = 1.0)
{
    if (f.pointSizeF() > 0) {
        f.setPointSizeF(std::max(6.0, f.pointSizeF() - by));
    }
    return f;
}

// Up/down chevrons of a pop-up button, centred in r.
void drawUpDownChevrons(QPainter *p, const QRectF &r, const QColor &c)
{
    QPen pen(c, 1.3);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p->setPen(pen);
    const qreal cx = r.center().x();
    const qreal cy = r.center().y();
    p->drawPolyline(QPolygonF({QPointF(cx - 2.8, cy - 1.6), QPointF(cx, cy - 4.2), QPointF(cx + 2.8, cy - 1.6)}));
    p->drawPolyline(QPolygonF({QPointF(cx - 2.8, cy + 1.6), QPointF(cx, cy + 4.2), QPointF(cx + 2.8, cy + 1.6)}));
}

void drawChevronRight(QPainter *p, const QPointF &c, const QColor &color)
{
    QPen pen(color, 1.6);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p->setPen(pen);
    p->drawPolyline(QPolygonF({QPointF(c.x() - 2, c.y() - 4.5), QPointF(c.x() + 2.5, c.y()), QPointF(c.x() - 2, c.y() + 4.5)}));
}

QConicalGradient rainbow(const QPointF &center)
{
    QConicalGradient g(center, 90);
    const QList<QColor> colors{QColor(255, 59, 48), QColor(255, 149, 0), QColor(255, 204, 0), QColor(52, 199, 89),
                               QColor(0, 122, 255), QColor(175, 82, 222), QColor(255, 45, 85), QColor(255, 59, 48)};
    for (int i = 0; i < colors.size(); ++i) {
        g.setColorAt(qreal(i) / (colors.size() - 1), colors[i]);
    }
    return g;
}
} // namespace

// ---------------------------------------------------------------- IconTile

IconTile::IconTile(const QString &icon, const QColor &tint, int size, QWidget *parent)
    : QWidget(parent)
    , m_icon(icon)
    , m_tint(tint)
{
    setFixedSize(size, size);
    setAttribute(Qt::WA_TransparentForMouseEvents);
}

void IconTile::setIcon(const QString &icon, const QColor &tint)
{
    m_icon = icon;
    m_tint = tint;
    update();
}

void IconTile::paint(QPainter *p, const QRectF &rect, const QString &icon, const QColor &tint)
{
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    if (!tint.isValid()) {
        paintIcon(p, rect, QIcon::fromTheme(icon));
        p->restore();
        return;
    }
    const qreal r = rect.width() * 0.24;
    QLinearGradient g(rect.topLeft(), rect.bottomLeft());
    g.setColorAt(0, tint.lighter(118));
    g.setColorAt(1, tint);
    p->setPen(Qt::NoPen);
    p->setBrush(g);
    p->drawRoundedRect(rect, r, r);
    p->setPen(QPen(QColor(0, 0, 0, 30), 0.5));
    p->setBrush(Qt::NoBrush);
    p->drawRoundedRect(rect.adjusted(0.25, 0.25, -0.25, -0.25), r, r);
    // Bundled glyphs fill most of the tile, like macOS's; theme icons bring their own padding.
    const qreal scale = Icons::hasTileGlyph(icon) ? 0.86 : 0.64;
    const int s = std::max(8, int(std::round(rect.width() * scale)));
    const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : qApp->devicePixelRatio();
    QIcon ic = Icons::tileGlyph(icon);
    if (ic.isNull()) {
        ic = Icons::glyph(QStringLiteral("configure"));
    }
    const QPixmap pm = Icons::tinted(ic, Qt::white, s, dpr);
    p->drawPixmap(QPointF(rect.center().x() - s / 2.0, rect.center().y() - s / 2.0), pm);
    p->restore();
}

void IconTile::paintIcon(QPainter *p, const QRectF &rect, const QIcon &icon)
{
    const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : qApp->devicePixelRatio();
    const QPixmap pm = icon.pixmap(rect.size().toSize(), dpr);
    p->drawPixmap(rect.topLeft(), pm);
}

void IconTile::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    paint(&p, QRectF(rect()), m_icon, m_tint);
}

// ---------------------------------------------------------------- Switch

Switch::Switch(QWidget *parent)
    : QAbstractButton(parent)
    , m_anim(new QVariantAnimation(this))
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    m_anim->setDuration(160);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_pos = v.toReal();
        update();
    });
    repaintOnThemeChange(this);
}

void Switch::setCheckedSilently(bool on)
{
    const QSignalBlocker block(this);
    setChecked(on);
}

namespace
{
// Track size in logical px, and the margin around it that holds the keyboard focus ring.
constexpr qreal kTrackW = 36;
constexpr qreal kTrackH = 20;
constexpr qreal kKnobInset = 2;
constexpr qreal kRingMargin = 3;
}

QSize Switch::sizeHint() const
{
    return QSize(int(kTrackW + 2 * kRingMargin), int(kTrackH + 2 * kRingMargin));
}

void Switch::checkStateSet()
{
    m_anim->stop();
    m_pos = isChecked() ? 1 : 0;
    update();
}

void Switch::nextCheckState()
{
    setChecked(!isChecked()); // triggers checkStateSet()
    m_anim->stop();
    m_anim->setStartValue(isChecked() ? 0.0 : 1.0);
    m_anim->setEndValue(isChecked() ? 1.0 : 0.0);
    m_anim->start();
}

void Switch::focusInEvent(QFocusEvent *e)
{
    QAbstractButton::focusInEvent(e);
    m_keyboardFocus = e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason
        || e->reason() == Qt::ShortcutFocusReason;
    update();
}

void Switch::focusOutEvent(QFocusEvent *e)
{
    QAbstractButton::focusOutEvent(e);
    m_keyboardFocus = false;
    update();
}

void Switch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();

    // Snap the geometry to device pixels so the pill and knob stay crisp at fractional scales.
    const qreal dpr = devicePixelRatioF();
    const auto snap = [dpr](qreal v) {
        return std::round(v * dpr) / dpr;
    };
    const qreal h = snap(std::min(kTrackH, qreal(height())));
    const qreal w = std::max(h, snap(std::min(kTrackW, qreal(width()))));
    const QRectF track(snap((width() - w) / 2.0), snap((height() - h) / 2.0), w, h);
    const qreal r = h / 2; // full pill
    const qreal inset = std::max(1.0 / dpr, snap(kKnobInset));
    const qreal d = h - 2 * inset;
    // Same inset on all sides at both ends: left gap = inset, right gap = w - inset - d - travel = inset.
    const qreal travel = w - 2 * inset - d;
    const QRectF knob(track.left() + inset + travel * m_pos, track.top() + inset, d, d);

    if (!isEnabled()) {
        p.setOpacity(0.45);
    }

    const QColor on = t->accent();
    const QColor off = t->switchOff();
    QColor fill;
    fill.setRgbF(off.redF() + (on.redF() - off.redF()) * m_pos, off.greenF() + (on.greenF() - off.greenF()) * m_pos,
                 off.blueF() + (on.blueF() - off.blueF()) * m_pos, off.alphaF() + (on.alphaF() - off.alphaF()) * m_pos);
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(track, r, r);

    // Faint concentric edge so the white knob reads on a light off-track, without breaking the even inset.
    const qreal edge = 0.5;
    p.setBrush(QColor(0, 0, 0, t->isDark() ? 50 : 38));
    p.drawEllipse(knob.adjusted(-edge, -edge, edge, edge));
    p.setBrush(QColor(255, 255, 255));
    p.drawEllipse(knob);

    if (hasFocus() && m_keyboardFocus) {
        p.setOpacity(1);
        QColor ring = t->accent();
        ring.setAlphaF(0.6);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ring, 2));
        p.drawRoundedRect(track.adjusted(-2, -2, 2, 2), r + 2, r + 2);
    }
}

// ---------------------------------------------------------------- PopupButton

PopupButton::PopupButton(QWidget *parent)
    : QComboBox(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizeAdjustPolicy(QComboBox::AdjustToContents);
    repaintOnThemeChange(this);
}

void PopupButton::setCurrentData(const QVariant &value, bool addMissing)
{
    const QSignalBlocker block(this);
    int i = findData(value);
    if (i < 0) {
        // Loose match: config values come back as strings.
        for (int k = 0; k < count(); ++k) {
            if (itemData(k).toString() == value.toString()) {
                i = k;
                break;
            }
        }
    }
    if (i < 0 && addMissing && value.isValid() && !value.toString().isEmpty()) {
        addItem(value.toString(), value);
        i = count() - 1;
    }
    setCurrentIndex(i);
}

QSize PopupButton::sizeHint() const
{
    const QFontMetrics fm(font());
    int w = 0;
    bool icons = false;
    for (int i = 0; i < count(); ++i) {
        w = std::max(w, fm.horizontalAdvance(itemText(i)));
        icons |= !itemIcon(i).isNull();
    }
    w = std::min(w, 280);
    return QSize(w + 34 + (icons ? 22 : 0), std::max(24, fm.height() + 8));
}

void PopupButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (underMouse() && isEnabled()) {
        p.setPen(Qt::NoPen);
        p.setBrush(t->hover());
        p.drawRoundedRect(r, 6, 6);
    }
    const QRectF chev(r.right() - 20, r.center().y() - 9, 17, 18);
    p.setPen(Qt::NoPen);
    p.setBrush(t->controlBg());
    p.drawRoundedRect(chev, 5, 5);
    drawUpDownChevrons(&p, chev, isEnabled() ? t->text() : t->tertiaryText());

    qreal x = r.left() + 6;
    const QIcon ic = itemIcon(currentIndex());
    if (!ic.isNull()) {
        const QRectF ir(x, r.center().y() - 8, 16, 16);
        IconTile::paintIcon(&p, ir, ic);
        x += 22;
    }
    p.setPen(isEnabled() ? t->text() : t->tertiaryText());
    const QRectF tr(x, r.top(), chev.left() - 6 - x, r.height());
    p.drawText(tr, Qt::AlignVCenter | Qt::AlignRight, fontMetrics().elidedText(currentText(), Qt::ElideRight, int(tr.width())));
    if (hasFocus()) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(t->accent(), 2));
        p.drawRoundedRect(r.adjusted(1, 1, -1, -1), 6, 6);
    }
}

// ---------------------------------------------------------------- SegmentedControl

SegmentedControl::SegmentedControl(const QStringList &items, QWidget *parent)
    : QWidget(parent)
{
    setCursor(Qt::PointingHandCursor);
    setItems(items);
    repaintOnThemeChange(this);
}

void SegmentedControl::setItems(const QStringList &items)
{
    m_items = items;
    updateGeometry();
    update();
}

void SegmentedControl::setCurrentIndex(int index)
{
    m_current = index;
    update();
}

QSize SegmentedControl::sizeHint() const
{
    const QFontMetrics fm(font());
    int w = 0;
    for (const QString &s : m_items) {
        w = std::max(w, fm.horizontalAdvance(s));
    }
    return QSize((w + 22) * std::max<qsizetype>(1, m_items.size()) + 4, std::max(24, fm.height() + 8));
}

QRectF SegmentedControl::segmentRect(int i) const
{
    const qreal w = (width() - 4.0) / std::max<qsizetype>(1, m_items.size());
    return QRectF(2 + i * w, 2, w, height() - 4);
}

void SegmentedControl::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();
    p.setPen(Qt::NoPen);
    p.setBrush(t->controlBg());
    p.drawRoundedRect(QRectF(rect()), 7, 7);
    for (int i = 0; i < m_items.size(); ++i) {
        const QRectF r = segmentRect(i);
        if (i == m_current) {
            p.setBrush(QColor(0, 0, 0, 30));
            p.drawRoundedRect(r.translated(0, 0.6), 5.5, 5.5);
            p.setBrush(t->isDark() ? QColor(100, 100, 104) : QColor(255, 255, 255));
            p.drawRoundedRect(r, 5.5, 5.5);
        } else if (i > 0 && i - 1 != m_current) {
            p.setPen(t->separator());
            p.drawLine(QPointF(r.left(), r.top() + 5), QPointF(r.left(), r.bottom() - 5));
            p.setPen(Qt::NoPen);
        }
        p.setPen(isEnabled() ? t->text() : t->tertiaryText());
        p.drawText(r, Qt::AlignCenter, m_items[i]);
        p.setPen(Qt::NoPen);
    }
}

void SegmentedControl::mousePressEvent(QMouseEvent *e)
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (segmentRect(i).contains(e->position()) && i != m_current) {
            m_current = i;
            update();
            Q_EMIT activated(i);
            return;
        }
    }
}

// ---------------------------------------------------------------- Slider

Slider::Slider(int min, int max, QWidget *parent)
    : QWidget(parent)
{
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(8);
    m_slider = new QSlider(Qt::Horizontal, this);
    m_slider->setObjectName(QStringLiteral("LiquidSlider"));
    m_slider->setRange(min, max);
    m_slider->setMinimumWidth(200);
    m_slider->setFocusPolicy(Qt::TabFocus);
    m_value = new QLabel(this);
    m_value->setObjectName(QStringLiteral("LiquidRowSubtitle"));
    m_value->setMinimumWidth(40);
    m_value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_value->hide();
    l->addWidget(m_slider, 1);
    l->addWidget(m_value);
    connect(m_slider, &QSlider::valueChanged, this, [this](int v) {
        updateLabel();
        if (!m_silent) {
            Q_EMIT changed(v);
        }
    });
    connect(m_slider, &QSlider::sliderReleased, this, [this]() {
        Q_EMIT released(m_slider->value());
    });
    auto style = [this]() {
        const Theme *t = Theme::self();
        auto rgba = [](const QColor &c) {
            return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
        };
        m_slider->setStyleSheet(QStringLiteral("QSlider#LiquidSlider::groove:horizontal { height: 4px; border-radius: 2px; background: %1; }"
                                               "QSlider#LiquidSlider::sub-page:horizontal { height: 4px; border-radius: 2px; background: %2; }"
                                               "QSlider#LiquidSlider::handle:horizontal { width: 18px; height: 18px; margin: -7px 0; border-radius: 9px;"
                                               " background: #ffffff; border: 1px solid %3; }"
                                               "QSlider#LiquidSlider::sub-page:horizontal:disabled { background: %1; }")
                                    .arg(rgba(t->switchOff()), rgba(t->accent()), rgba(QColor(0, 0, 0, t->isDark() ? 90 : 50))));
    };
    connect(Theme::self(), &Theme::changed, this, style);
    style();
}

void Slider::setValue(int value)
{
    m_silent = true;
    m_slider->setValue(value);
    m_silent = false;
    updateLabel();
}

int Slider::value() const
{
    return m_slider->value();
}

void Slider::setFormatter(std::function<QString(int)> f)
{
    m_format = std::move(f);
    m_value->setVisible(bool(m_format));
    updateLabel();
}

void Slider::setTicks(int interval)
{
    m_slider->setTickInterval(interval);
    m_slider->setSingleStep(interval);
    m_slider->setPageStep(interval);
}

void Slider::setLabels(const QString &low, const QString &high)
{
    auto *l = static_cast<QHBoxLayout *>(layout());
    if (!m_low) {
        m_low = Controls::secondaryLabel(low, this);
        m_high = Controls::secondaryLabel(high, this);
        l->insertWidget(0, m_low);
        l->insertWidget(2, m_high);
    }
    m_low->setText(low);
    m_high->setText(high);
}

void Slider::updateLabel()
{
    if (m_format) {
        m_value->setText(m_format(m_slider->value()));
    }
}

// ---------------------------------------------------------------- ColorDots

ColorDots::ColorDots(const QList<Item> &items, QWidget *parent)
    : QWidget(parent)
    , m_items(items)
{
    setCursor(Qt::PointingHandCursor);
    repaintOnThemeChange(this);
}

void ColorDots::setCurrentIndex(int index)
{
    m_current = index;
    update();
}

QSize ColorDots::sizeHint() const
{
    // The selected dot's label hangs below it; the same space above keeps the dots centred in the row.
    return QSize(int(m_items.size()) * 34, 26 + 2 * (4 + QFontMetrics(smaller(font())).height()));
}

QRectF ColorDots::dotRect(int i) const
{
    const qreal step = 34;
    const qreal x0 = width() - m_items.size() * step;
    return QRectF(x0 + i * step + 6, (height() - 22) / 2.0, 22, 22);
}

void ColorDots::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();
    for (int i = 0; i < m_items.size(); ++i) {
        const QRectF r = dotRect(i);
        p.setPen(QPen(QColor(0, 0, 0, 40), 0.6));
        if (m_items[i].color.isValid()) {
            p.setBrush(m_items[i].color);
        } else {
            p.setBrush(rainbow(r.center()));
        }
        p.drawEllipse(r);
        if (i == m_current) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(t->accent(), 2));
            p.drawEllipse(r.adjusted(-3, -3, 3, 3));
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::white);
            p.drawEllipse(QRectF(r.center().x() - 3.5, r.center().y() - 3.5, 7, 7));
            p.setFont(smaller(font()));
            p.setPen(t->secondaryText());
            const QRectF label(r.center().x() - 50, r.bottom() + 4, 100, QFontMetrics(p.font()).height());
            p.drawText(label, Qt::AlignHCenter | Qt::AlignTop, m_items[i].name);
        }
    }
}

void ColorDots::mousePressEvent(QMouseEvent *e)
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (dotRect(i).adjusted(-4, -4, 4, 4).contains(e->position())) {
            m_current = i;
            update();
            Q_EMIT activated(i);
            return;
        }
    }
}

// ---------------------------------------------------------------- ThumbnailPicker

ThumbnailPicker::ThumbnailPicker(QSize thumb, bool wrap, QWidget *parent)
    : QWidget(parent)
    , m_thumb(thumb)
    , m_wrap(wrap)
{
    setCursor(Qt::PointingHandCursor);
    QSizePolicy sp(wrap ? QSizePolicy::Expanding : QSizePolicy::Fixed, QSizePolicy::Fixed);
    sp.setHeightForWidth(wrap);
    setSizePolicy(sp);
    repaintOnThemeChange(this);
}

void ThumbnailPicker::setItems(const QList<Item> &items)
{
    m_items = items;
    if (m_current >= m_items.size()) {
        m_current = -1;
    }
    updateGeometry();
    update();
}

void ThumbnailPicker::setPixmap(int index, const QPixmap &pm)
{
    if (index >= 0 && index < m_items.size()) {
        m_items[index].pixmap = pm;
        update();
    }
}

void ThumbnailPicker::setCurrentIndex(int index)
{
    m_current = index;
    update();
}

int ThumbnailPicker::indexOfData(const QVariant &data) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].data == data || (m_items[i].data.toString() == data.toString() && !data.toString().isEmpty())) {
            return i;
        }
    }
    return -1;
}

static constexpr int cellPad = 8;

int ThumbnailPicker::columns(int width) const
{
    if (!m_wrap) {
        return std::max<qsizetype>(1, m_items.size());
    }
    return std::max(1, width / (m_thumb.width() + 2 * cellPad));
}

QRect ThumbnailPicker::cellRect(int i, int width) const
{
    const int cols = columns(width);
    const int cw = m_thumb.width() + 2 * cellPad;
    const int ch = m_thumb.height() + QFontMetrics(smaller(font())).height() + 2 * cellPad + 4;
    const int x0 = m_wrap ? 0 : width - cols * cw; // non-wrapping pickers sit on the right
    return QRect(x0 + (i % cols) * cw, (i / cols) * ch, cw, ch);
}

int ThumbnailPicker::heightForWidth(int w) const
{
    if (m_items.isEmpty()) {
        return 0;
    }
    const int rows = (int(m_items.size()) + columns(w) - 1) / columns(w);
    return rows * cellRect(0, w).height();
}

QSize ThumbnailPicker::sizeHint() const
{
    if (m_wrap) {
        const int w = 4 * (m_thumb.width() + 2 * cellPad);
        return QSize(w, heightForWidth(w));
    }
    const QRect c = cellRect(0, 0);
    return QSize(c.width() * int(m_items.size()), c.height());
}

QSize ThumbnailPicker::minimumSizeHint() const
{
    return m_wrap ? QSize(m_thumb.width() + 2 * cellPad, 0) : sizeHint();
}

void ThumbnailPicker::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const Theme *t = Theme::self();
    const QFont small = smaller(font());
    for (int i = 0; i < m_items.size(); ++i) {
        const QRect cell = cellRect(i, width());
        const QRectF thumb(cell.left() + cellPad, cell.top() + cellPad, m_thumb.width(), m_thumb.height());
        QPainterPath clip;
        clip.addRoundedRect(thumb, 6, 6);
        p.save();
        p.setClipPath(clip);
        const Item &it = m_items[i];
        if (it.paint) {
            it.paint(&p, thumb);
        } else if (!it.pixmap.isNull()) {
            // Cover-fill.
            const QSizeF ps = it.pixmap.deviceIndependentSize();
            const qreal s = std::max(thumb.width() / ps.width(), thumb.height() / ps.height());
            const QSizeF ds = ps * s;
            p.drawPixmap(QRectF(thumb.center().x() - ds.width() / 2, thumb.center().y() - ds.height() / 2, ds.width(), ds.height()),
                         it.pixmap, QRectF(QPointF(0, 0), it.pixmap.size()));
        } else {
            p.fillRect(thumb, t->controlBg());
        }
        p.restore();
        p.setBrush(Qt::NoBrush);
        if (i == m_current) {
            p.setPen(QPen(t->accent(), 3));
            p.drawRoundedRect(thumb.adjusted(-2.5, -2.5, 2.5, 2.5), 8, 8);
        } else {
            p.setPen(QPen(t->cardBorder(), 1));
            p.drawRoundedRect(thumb.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        }
        if (!it.label.isEmpty()) {
            QFont f = small;
            f.setBold(i == m_current);
            p.setFont(f);
            p.setPen(i == m_current ? t->text() : t->secondaryText());
            const QRectF lr(cell.left(), thumb.bottom() + 4, cell.width(), QFontMetrics(f).height());
            p.drawText(lr, Qt::AlignHCenter | Qt::AlignTop, QFontMetrics(f).elidedText(it.label, Qt::ElideRight, cell.width() - 4));
        }
    }
}

void ThumbnailPicker::mousePressEvent(QMouseEvent *e)
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (cellRect(i, width()).contains(e->position().toPoint())) {
            m_current = i;
            update();
            Q_EMIT activated(i);
            return;
        }
    }
}

// ---------------------------------------------------------------- Row

Row::Row(const QString &text, QWidget *trailing, const QString &subtitle, QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_Hover);
    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(12, 7, 12, 7);
    m_layout->setSpacing(10);
    auto *texts = new QVBoxLayout();
    texts->setSpacing(1);
    texts->setContentsMargins(0, 0, 0, 0);
    m_text = new QLabel(text, this);
    m_text->setObjectName(QStringLiteral("LiquidRowText"));
    m_text->setWordWrap(true);
    m_subtitle = new QLabel(subtitle, this);
    m_subtitle->setObjectName(QStringLiteral("LiquidRowSubtitle"));
    m_subtitle->setFont(smaller(font()));
    m_subtitle->setWordWrap(true);
    m_subtitle->setVisible(!subtitle.isEmpty());
    texts->addWidget(m_text);
    texts->addWidget(m_subtitle);
    m_layout->addLayout(texts, 1);
    setTrailing(trailing);
    setMinimumHeight(40);
}

QString Row::text() const
{
    return m_text->text();
}

void Row::setText(const QString &text)
{
    m_text->setText(text);
}

void Row::setSubtitle(const QString &subtitle)
{
    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.isEmpty());
}

void Row::setLeading(QWidget *w)
{
    if (m_leading) {
        m_leading->deleteLater();
    }
    m_leading = w;
    if (w) {
        w->setParent(this);
        m_layout->insertWidget(0, w, 0, Qt::AlignVCenter);
    }
}

void Row::setTrailing(QWidget *w)
{
    if (m_trailing) {
        m_trailing->deleteLater();
    }
    m_trailing = w;
    if (w) {
        w->setParent(this);
        m_layout->addWidget(w, 0, Qt::AlignVCenter | Qt::AlignRight);
    }
    m_layout->setContentsMargins(12, 7, m_nav ? 30 : 12, 7);
}

void Row::setNavigation(bool on)
{
    m_nav = on;
    setCursor(on ? Qt::PointingHandCursor : Qt::ArrowCursor);
    m_layout->setContentsMargins(12, 7, on ? 30 : 12, 7);
    update();
}

void Row::flash()
{
    auto *anim = new QVariantAnimation(this);
    anim->setDuration(1400);
    anim->setKeyValueAt(0, 0.0);
    anim->setKeyValueAt(0.15, 1.0);
    anim->setKeyValueAt(0.6, 1.0);
    anim->setKeyValueAt(1, 0.0);
    connect(anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_flash = v.toReal();
        updateHighlight();
    });
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

QSize Row::sizeHint() const
{
    QSize s = QWidget::sizeHint();
    return s.expandedTo(QSize(0, 40));
}

bool Row::hasHighlight() const
{
    return (m_nav && m_hover) || m_flash > 0;
}

void Row::paintHighlight(QPainter *p, const QPainterPath &shape) const
{
    const Theme *t = Theme::self();
    if (m_nav && m_hover) {
        p->fillPath(shape, t->hover());
    }
    if (m_flash > 0) {
        QColor c = t->accent();
        c.setAlphaF(0.22 * m_flash);
        p->fillPath(shape, c);
    }
}

void Row::updateHighlight()
{
    if (auto *card = qobject_cast<Card *>(parentWidget())) {
        card->update(); // repaints this row too
    } else {
        update();
    }
}

void Row::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!qobject_cast<Card *>(parentWidget())) {
        QPainterPath shape;
        shape.addRect(rect());
        paintHighlight(&p, shape);
    }
    if (m_nav) {
        drawChevronRight(&p, QPointF(width() - 16, height() / 2.0), Theme::self()->tertiaryText());
    }
}

void Row::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_nav && e->button() == Qt::LeftButton && rect().contains(e->position().toPoint())) {
        Q_EMIT clicked();
    }
}

void Row::enterEvent(QEnterEvent *)
{
    m_hover = true;
    updateHighlight();
}

void Row::leaveEvent(QEvent *)
{
    m_hover = false;
    updateHighlight();
}

// ---------------------------------------------------------------- Card

Card::Card(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("LiquidCard"));
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 2, 0, 2);
    m_layout->setSpacing(0);
    repaintOnThemeChange(this);
}

Row *Card::addRow(const QString &text, QWidget *trailing, const QString &subtitle)
{
    auto *row = new Row(text, trailing, subtitle, this);
    m_layout->addWidget(row);
    return row;
}

Row *Card::addNavRow(const QString &icon, const QColor &tint, const QString &text, std::function<void()> onClick, const QString &subtitle)
{
    auto *row = addRow(text, nullptr, subtitle);
    if (!icon.isEmpty()) {
        row->setLeading(new IconTile(icon, tint, 22));
    }
    row->setNavigation(true);
    connect(row, &Row::clicked, this, std::move(onClick));
    return row;
}

QLabel *Card::addInfo(const QString &text, const QString &value)
{
    auto *label = Controls::secondaryLabel(value);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setFont(font());
    addRow(text, label);
    return label;
}

ChevronButton::ChevronButton(QWidget *parent)
    : QAbstractButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setToolTip(tr("Settings"));
    setAccessibleName(tr("Settings"));
    repaintOnThemeChange(this);
}

QSize ChevronButton::sizeHint() const
{
    return {24, 24};
}

void ChevronButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();
    if (m_hover || isDown() || hasFocus()) {
        p.setPen(Qt::NoPen);
        p.setBrush(t->hover());
        p.drawEllipse(QRectF(rect()).adjusted(1, 1, -1, -1));
    }
    drawChevronRight(&p, QRectF(rect()).center() + QPointF(0.5, 0), isEnabled() ? t->secondaryText() : t->tertiaryText());
}

void ChevronButton::enterEvent(QEnterEvent *)
{
    m_hover = true;
    update();
}

void ChevronButton::leaveEvent(QEvent *)
{
    m_hover = false;
    update();
}

Switch *Card::addSwitch(const QString &text, const QString &subtitle)
{
    auto *s = new Switch;
    addRow(text, s, subtitle);
    return s;
}

PopupButton *Card::addPopup(const QString &text, const QString &subtitle)
{
    auto *b = new PopupButton;
    addRow(text, b, subtitle);
    return b;
}

Slider *Card::addSlider(const QString &text, int min, int max, const QString &subtitle)
{
    auto *s = new Slider(min, max);
    s->setMinimumWidth(260);
    addRow(text, s, subtitle);
    return s;
}

void Card::addWidget(QWidget *w, bool separator)
{
    auto *wrap = new QWidget(this);
    auto *l = new QVBoxLayout(wrap);
    l->setContentsMargins(12, 8, 12, 8);
    l->addWidget(w);
    wrap->setProperty("liquidNoSeparator", !separator);
    m_layout->addWidget(wrap);
}

void Card::clear()
{
    while (QLayoutItem *item = m_layout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    update();
}

bool Card::isEmpty() const
{
    return m_layout->count() == 0;
}

QList<Row *> Card::rows() const
{
    return findChildren<Row *>(Qt::FindDirectChildrenOnly);
}

void Card::childEvent(QChildEvent *e)
{
    QWidget::childEvent(e);
    if (e->type() == QEvent::ChildAdded || e->type() == QEvent::ChildRemoved) {
        update();
    }
}

void Card::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme *t = Theme::self();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(QPen(t->cardBorder(), 1));
    p.setBrush(t->cardBg());
    p.drawRoundedRect(r, Theme::cardRadius, Theme::cardRadius);
    QList<QWidget *> visible;
    for (int i = 0; i < m_layout->count(); ++i) {
        QWidget *w = m_layout->itemAt(i)->widget();
        if (w && w->isVisibleTo(this)) {
            visible.append(w);
        }
    }
    // Row hover / flash highlights, clipped to the inside of the card's rounded border. The first
    // and last rows reach the card's edge, so the highlight fills the corner instead of leaving
    // the card's padding showing as a flat strip.
    for (int i = 0; i < visible.size(); ++i) {
        auto *row = qobject_cast<Row *>(visible[i]);
        if (!row || !row->hasHighlight()) {
            continue;
        }
        QRectF hr = row->geometry();
        if (i == 0) {
            hr.setTop(0);
        }
        if (i == visible.size() - 1) {
            hr.setBottom(height());
        }
        // Filled as a path, not via setClipPath: clip paths aren't antialiased.
        QPainterPath inner;
        inner.addRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), Theme::cardRadius - 1, Theme::cardRadius - 1);
        QPainterPath band;
        band.addRect(hr);
        row->paintHighlight(&p, inner.intersected(band));
    }
    // Separators between visible items.
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(t->rowSeparator());
    for (int i = 0; i + 1 < visible.size(); ++i) {
        if (visible[i + 1]->property("liquidNoSeparator").toBool()) {
            continue;
        }
        const int y = visible[i]->geometry().bottom();
        p.drawLine(12, y, width() - 12, y);
    }
}

// ---------------------------------------------------------------- helpers

namespace Controls
{
QPushButton *button(const QString &text, QWidget *parent, bool isDefault)
{
    auto *b = new QPushButton(text, parent);
    b->setObjectName(isDefault ? QStringLiteral("LiquidDefaultButton") : QStringLiteral("LiquidButton"));
    b->setCursor(Qt::PointingHandCursor);
    b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return b;
}

QLineEdit *field(QWidget *parent)
{
    auto *e = new QLineEdit(parent);
    e->setObjectName(QStringLiteral("LiquidField"));
    e->setMinimumWidth(200);
    return e;
}

QLineEdit *searchField(QWidget *parent)
{
    auto *e = new QLineEdit(parent);
    e->setObjectName(QStringLiteral("LiquidSearch"));
    e->setPlaceholderText(QObject::tr("Search"));
    e->setClearButtonEnabled(true);
    auto *icon = e->addAction(QIcon::fromTheme(QStringLiteral("search")), QLineEdit::LeadingPosition);
    auto refresh = [icon]() {
        icon->setIcon(QIcon(Icons::tinted(Icons::glyph(QStringLiteral("search")), Theme::self()->secondaryText(), 16, qApp->devicePixelRatio())));
    };
    QObject::connect(Theme::self(), &Theme::changed, e, refresh);
    refresh();
    return e;
}

QLabel *secondaryLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("LiquidRowSubtitle"));
    return l;
}

QWidget *status(const QString &text, const QColor &dot, QWidget *parent)
{
    auto *w = new QWidget(parent);
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(6);
    auto *d = new QLabel(w);
    QPixmap pm(QSize(8, 8) * qApp->devicePixelRatio());
    pm.setDevicePixelRatio(qApp->devicePixelRatio());
    pm.fill(Qt::transparent);
    {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(dot);
        p.drawEllipse(QRectF(0, 0, 8, 8));
    }
    d->setPixmap(pm);
    l->addWidget(d);
    l->addWidget(secondaryLabel(text, w));
    return w;
}

QWidget *hbox(const QList<QWidget *> &widgets, QWidget *parent)
{
    auto *w = new QWidget(parent);
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(8);
    for (QWidget *c : widgets) {
        l->addWidget(c);
    }
    return w;
}
}
