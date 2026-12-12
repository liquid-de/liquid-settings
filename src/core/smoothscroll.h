#pragma once

#include <QAbstractScrollArea>
#include <QEasingCurve>
#include <QGuiApplication>
#include <QStyleHints>
#include <QEvent>
#include <QPointer>
#include <QScrollBar>
#include <QVariantAnimation>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

// Animated mouse-wheel scrolling for a QAbstractScrollArea. Each wheel notch moves the
// same distance Qt would, but eases there instead of jumping; notches that arrive
// mid-animation extend the target. Touchpad scrolling (anything with a scroll phase)
// is already smooth and passes through untouched, as do modified wheel events (zoom,
// page scroll). Any other change of the scrollbar (dragging it, keys, scrollTo())
// stops the animation.
class SmoothScroller : public QObject
{
public:
    // Smooth-scrolls `area` through an event filter on its viewport.
    static SmoothScroller *install(QAbstractScrollArea *area)
    {
        auto *s = new SmoothScroller(area);
        area->viewport()->installEventFilter(s);
        return s;
    }

    explicit SmoothScroller(QAbstractScrollArea *area)
        : QObject(area)
        , m_area(area)
    {
        m_anim.setDuration(220);
        m_anim.setEasingCurve(QEasingCurve::OutCubic);
        QObject::connect(&m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            if (!m_bar) {
                m_anim.stop();
                return;
            }
            m_setting = true;
            m_bar->setValue(qRound(v.toDouble()));
            m_setting = false;
        });
        for (QScrollBar *bar : {area->verticalScrollBar(), area->horizontalScrollBar()}) {
            QObject::connect(bar, &QScrollBar::valueChanged, this, [this, bar]() {
                if (!m_setting && bar == m_bar) {
                    m_anim.stop();
                }
            });
        }
    }

    // Handles a wheel event aimed at the area; returns false if Qt should handle it.
    bool wheel(QWheelEvent *e)
    {
        // Touchpads (and their kinetic momentum) send scroll phases; wheel notches don't.
        // The pixel delta can't tell them apart: on Wayland wheel notches carry one too.
        if (e->phase() != Qt::NoScrollPhase || e->modifiers() != Qt::NoModifier) {
            return false;
        }
        const QPoint delta = e->angleDelta();
        const bool horizontal = std::abs(delta.x()) > std::abs(delta.y());
        QScrollBar *bar = horizontal ? m_area->horizontalScrollBar() : m_area->verticalScrollBar();
        if (bar->maximum() <= bar->minimum()) {
            return false;
        }
        const int d = horizontal ? delta.x() : delta.y();
        if (d == 0) {
            return false;
        }
        const bool running = m_anim.state() == QAbstractAnimation::Running && bar == m_bar;
        double start = running ? m_target : bar->value();
        // Reversing direction mid-glide starts from where the view is now.
        const double step = -d / 120.0 * QGuiApplication::styleHints()->wheelScrollLines() * bar->singleStep();
        if (running && (step > 0) != (m_target > bar->value())) {
            start = bar->value();
        }
        m_bar = bar;
        m_target = std::clamp(start + step, double(bar->minimum()), double(bar->maximum()));
        m_anim.stop();
        m_anim.setStartValue(double(bar->value()));
        m_anim.setEndValue(m_target);
        m_anim.start();
        e->accept();
        return true;
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Wheel && watched == m_area->viewport()) {
            return wheel(static_cast<QWheelEvent *>(event));
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QAbstractScrollArea *m_area;
    QPointer<QScrollBar> m_bar;
    QVariantAnimation m_anim;
    double m_target = 0;
    bool m_setting = false;
};
