#include "liquidshell.h"

#include "controls.h"
#include "registry.h"
#include "system.h"
#include "theme/theme.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QColorDialog>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>

#include <cmath>

namespace
{
using LiquidShell::effectKey;

// One effect parameter: key, default, slider range and how the slider maps to the value.
struct Param {
    const char *key;
    double def;
    int min;
    int max;
    double scale; // stored = slider / scale
    QString name;
    QString help;
    std::function<QString(int)> format;
};

QString px(int v)
{
    return i18nc("pixels", "%1 px", v);
}

QList<Param> shapeParams()
{
    return {
        {"CornerRadius", 46, 0, 80, 1, i18n("Corner radius"), i18n("0 makes a pill"), px},
        {"Squircle", 3.0, 20, 120, 10, i18n("Corner smoothness"), i18n("2 is circular, higher is boxier"),
         [](int v) {
             return QString::number(v / 10.0, 'f', 1);
         }},
        {"BezelWidth", 32, 0, 60, 1, i18n("Rim width"), i18n("Width of the refracting edge"), px},
    };
}

QList<Param> materialParams()
{
    auto pct = [](int v) {
        return QStringLiteral("%1 %").arg(v);
    };
    return {
        {"Refraction", 21, 0, 40, 1, i18n("Refraction"), i18n("How far the rim bends the backdrop"), px},
        {"Aberration", 0.14, 0, 50, 100, i18n("Colour fringing"), i18n("Chromatic aberration in the rim"), pct},
        {"BlurRadius", 1.6, 0, 100, 10, i18n("Frosting"), i18n("Blur of the backdrop"),
         [](int v) {
             return i18nc("pixels", "%1 px", QString::number(v / 10.0, 'f', 1));
         }},
        {"Saturation", 1.08, 50, 200, 100, i18n("Saturation"), {}, pct},
        {"Highlight", 0.3, 0, 100, 100, i18n("Specular highlight"), i18n("Brightness of the lit edge"), pct},
    };
}

QList<Param> motionParams()
{
    auto ms = [](int v) {
        return i18nc("milliseconds", "%1 ms", v);
    };
    return {
        {"PopupSpringDuration", 380, 150, 1000, 1, i18n("Popup spring"), i18n("Top bar popups growing out of the bar and settling"), ms},
        {"PopupAnimationDuration", 200, 50, 800, 1, i18n("Popup animation"), i18n("Top bar popups fading and dropping in, with the spring off"), ms},
        {"NotificationAnimationDuration", 420, 100, 1200, 1, i18n("Notification animation"), {}, ms},
    };
}

// Superellipse rounded rectangle: |x|^n + |y|^n = 1 in each corner.
QPainterPath squircle(const QRectF &r, qreal radius, qreal n)
{
    radius = std::min(radius <= 0 ? r.height() / 2 : radius, std::min(r.width(), r.height()) / 2);
    QPainterPath path;
    const int steps = 16;
    auto corner = [&](QPointF c, qreal start) {
        for (int i = 0; i <= steps; ++i) {
            const qreal t = start + (M_PI / 2) * i / steps;
            const qreal ct = std::cos(t), st = std::sin(t);
            const qreal x = std::copysign(std::pow(std::abs(ct), 2.0 / n), ct) * radius;
            const qreal y = std::copysign(std::pow(std::abs(st), 2.0 / n), st) * radius;
            const QPointF p(c.x() + x, c.y() + y);
            if (path.elementCount() == 0) {
                path.moveTo(p);
            } else {
                path.lineTo(p);
            }
        }
    };
    corner(QPointF(r.right() - radius, r.bottom() - radius), 0);
    corner(QPointF(r.left() + radius, r.bottom() - radius), M_PI / 2);
    corner(QPointF(r.left() + radius, r.top() + radius), M_PI);
    corner(QPointF(r.right() - radius, r.top() + radius), 3 * M_PI / 2);
    path.closeSubpath();
    return path;
}
} // namespace

// A painted approximation of the dock glass over the current wallpaper. The real dock
// updates live too, since every change reconfigures the effect.
class GlassPreview : public QWidget
{
public:
    explicit GlassPreview(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setMinimumHeight(150);
        const QString wp = Sys::currentWallpaper();
        if (!wp.isEmpty()) {
            m_wallpaper.load(wp);
            if (!m_wallpaper.isNull()) {
                m_wallpaper = m_wallpaper.scaledToWidth(900, Qt::SmoothTransformation);
            }
        }
    }

    void reload()
    {
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QRectF r = rect();
        QPainterPath clip;
        clip.addRoundedRect(r, 8, 8);
        p.setClipPath(clip);
        if (!m_wallpaper.isNull()) {
            const qreal s = std::max(r.width() / m_wallpaper.width(), r.height() / m_wallpaper.height());
            const QSizeF ds = QSizeF(m_wallpaper.size()) * s;
            // Bottom of the wallpaper, where the dock sits.
            p.drawImage(QRectF(r.center().x() - ds.width() / 2, r.bottom() - ds.height(), ds.width(), ds.height()), m_wallpaper);
        } else {
            QLinearGradient g(r.topLeft(), r.bottomRight());
            g.setColorAt(0, QColor(40, 70, 160));
            g.setColorAt(1, QColor(160, 60, 120));
            p.fillRect(r, g);
        }

        const double radius = effectKey("CornerRadius", 46.0).read().toDouble() * 0.6;
        const double n = std::clamp(effectKey("Squircle", 3.0).read().toDouble(), 2.0, 12.0);
        const double bezel = effectKey("BezelWidth", 32.0).read().toDouble() * 0.6;
        const double highlight = effectKey("Highlight", 0.3).read().toDouble();
        const double blur = effectKey("BlurRadius", 1.6).read().toDouble();
        const QColor tint = effectKey("Tint", QColor(255, 255, 255, 16)).read().value<QColor>();
        const QRectF slab(r.width() * 0.12, r.height() - 86, r.width() * 0.76, 66);
        const QPainterPath shape = squircle(slab, radius, n);

        // Body: tint plus a little frost.
        QColor body = tint;
        body.setAlpha(std::clamp(tint.alpha() + int(blur * 14), 0, 255));
        p.fillPath(shape, body);
        // Rim: brighter band of `bezel` width.
        QPen rim(QColor(255, 255, 255, int(40 + 60 * highlight)), std::max(1.0, bezel / 6));
        p.strokePath(shape, rim);
        // Specular top edge.
        QLinearGradient spec(slab.topLeft(), slab.bottomLeft());
        spec.setColorAt(0, QColor(255, 255, 255, int(200 * highlight)));
        spec.setColorAt(0.25, QColor(255, 255, 255, 0));
        p.save();
        p.setClipPath(shape);
        p.setPen(QPen(QBrush(spec), 1.5));
        p.drawPath(shape);
        p.restore();
        // A few "icons".
        const int count = 7;
        const qreal size = 40;
        const qreal gapX = (slab.width() - count * size) / (count + 1);
        static const QList<QColor> colors{QColor(0, 122, 255), QColor(52, 199, 89), QColor(255, 149, 0), QColor(255, 59, 48),
                                          QColor(175, 82, 222), QColor(90, 200, 250), QColor(142, 142, 147)};
        for (int i = 0; i < count; ++i) {
            const QRectF icon(slab.left() + gapX + i * (size + gapX), slab.center().y() - size / 2, size, size);
            QLinearGradient g(icon.topLeft(), icon.bottomLeft());
            g.setColorAt(0, colors[i].lighter(125));
            g.setColorAt(1, colors[i]);
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawRoundedRect(icon, size * 0.24, size * 0.24);
        }
    }

private:
    QImage m_wallpaper;
};

// Liquid Glass: every parameter of the liquidglass KWin effect (liquid-shell).
class GlassPage : public SettingsPage
{
public:
    explicit GlassPage(QWidget *parent)
        : SettingsPage(parent)
    {
        const Reload reconfigure = Reloads::effect(LiquidShell::effectId);
        m_reload = Reloads::debounced(reconfigure, 120);

        Card *top = addCard();
        m_preview = new GlassPreview;
        top->addWidget(m_preview, false);
        m_enabled = top->addSwitch(i18n("Liquid glass effect"), i18n("The KWin effect that draws the dock and top bar popups"));
        connect(m_enabled, &Switch::toggled, this, [](bool on) {
            KSharedConfig::Ptr rc = KSharedConfig::openConfig(QStringLiteral("kwinrc"), KConfig::NoGlobals);
            rc->group(QStringLiteral("Plugins")).writeEntry("liquidglassEnabled", on, KConfig::Notify);
            rc->sync();
            Sys::setEffectLoaded(LiquidShell::effectId, on);
        });

        addSection(i18n("Shape"), shapeParams());
        Card *material = addSection(i18n("Material"), materialParams());
        // Tint: colour + strength.
        const QColor tint = effectKey("Tint", QColor(255, 255, 255, 16)).read().value<QColor>();
        m_tintButton = Controls::button(QString());
        m_tintButton->setFixedWidth(48);
        setTintSwatch(tint);
        material->addRow(i18n("Tint"), m_tintButton);
        connect(m_tintButton, &QPushButton::clicked, this, [this]() {
            const QColor current = effectKey("Tint", QColor(255, 255, 255, 16)).read().value<QColor>();
            const QColor c = QColorDialog::getColor(current, this, i18n("Glass Tint"));
            if (c.isValid()) {
                QColor withAlpha = c;
                withAlpha.setAlpha(current.alpha());
                writeTint(withAlpha);
            }
        });
        m_tintStrength = material->addSlider(i18n("Tint strength"), 0, 120);
        m_tintStrength->setValue(tint.alpha());
        connect(m_tintStrength, &Slider::changed, this, [this](int a) {
            QColor c = effectKey("Tint", QColor(255, 255, 255, 16)).read().value<QColor>();
            c.setAlpha(a);
            writeTint(c);
        });
        Card *motion = addSection(i18n("Motion"), motionParams());
        m_spring = motion->addSwitch(i18n("Spring popups"),
                                     i18n("Top bar popups grow out of the bar with a little bounce. Off: they fade and drop in."));
        Binding::bind(m_spring, effectKey("PopupSpring", true), m_reload);

        auto *reset = Controls::button(i18n("Restore Defaults"));
        connect(reset, &QPushButton::clicked, this, &GlassPage::resetAll);
        auto *row = Controls::hbox({reset});
        static_cast<QBoxLayout *>(row->layout())->insertStretch(0);
        addWidget(row);

        Card *adv = addCard(i18n("Advanced"), i18n("Which windows get glass. The dock and windows that ask for it in their title always do."));
        auto *dockClass = Controls::field();
        adv->addRow(i18n("Dock window class"), dockClass);
        Binding::bind(dockClass, Cfg{QStringLiteral("kwinrc"), QStringLiteral("Effect-liquidglass"), QStringLiteral("MatchDockClass"), QStringLiteral("liquid-dock")},
                      reconfigure);
        auto *cls = Controls::field();
        cls->setPlaceholderText(i18n("Window class contains…"));
        adv->addRow(i18n("Also windows of class"), cls);
        Binding::bind(cls, Cfg{QStringLiteral("kwinrc"), QStringLiteral("Effect-liquidglass"), QStringLiteral("MatchClass"), QString()}, reconfigure);
        auto *caption = Controls::field();
        caption->setPlaceholderText(i18n("Exact window title"));
        adv->addRow(i18n("Also windows titled"), caption);
        Binding::bind(caption, Cfg{QStringLiteral("kwinrc"), QStringLiteral("Effect-liquidglass"), QStringLiteral("MatchCaption"), QString()}, reconfigure);
        auto *insetTop = adv->addSlider(i18n("Space above the glass"), 0, 160, i18n("Room for magnified and bouncing icons"));
        insetTop->setFormatter(px);
        bindParam(insetTop, {"ShapeInsetTop", 80, 0, 160, 1, {}, {}, px});
        addStretch();
    }

    void activated() override
    {
        m_enabled->setCheckedSilently(Sys::loadedEffects().contains(LiquidShell::effectId)
                                      || KSharedConfig::openConfig(QStringLiteral("kwinrc"), KConfig::NoGlobals)
                                             ->group(QStringLiteral("Plugins"))
                                             .readEntry("liquidglassEnabled", true));
    }

private:
    Card *addSection(const QString &title, const QList<Param> &params)
    {
        Card *card = addCard(title);
        for (const Param &p : params) {
            Slider *s = card->addSlider(p.name, p.min, p.max, p.help);
            s->setFormatter(p.format);
            bindParam(s, p);
        }
        return card;
    }

    void bindParam(Slider *s, const Param &p)
    {
        const bool integral = p.scale == 1.0 && std::floor(p.def) == p.def && QByteArray(p.key) != "FillGap";
        const Cfg cfg = effectKey(p.key, integral ? QVariant(int(p.def)) : QVariant(p.def));
        Binding::bind(s, cfg, [this]() {
            m_preview->reload();
            m_reload();
        }, p.scale);
        m_sliders.append({s, p});
    }

    void setTintSwatch(const QColor &c)
    {
        QPixmap pm(28, 14);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        QColor opaque = c;
        opaque.setAlpha(255);
        p.setBrush(opaque);
        p.setPen(QPen(QColor(0, 0, 0, 60), 1));
        p.drawRoundedRect(QRectF(0.5, 0.5, 27, 13), 4, 4);
        p.end();
        m_tintButton->setIcon(QIcon(pm));
        m_tintButton->setIconSize(pm.size());
    }

    void writeTint(const QColor &c)
    {
        // KConfig stores colours with alpha as "r,g,b,a", which the effect reads back.
        effectKey("Tint", QColor(255, 255, 255, 16)).write(c);
        setTintSwatch(c);
        m_preview->reload();
        m_reload();
    }

    void resetAll()
    {
        QList<Param> all = shapeParams() + materialParams() + motionParams();
        all.append({"ShapeInsetTop", 80, 0, 160, 1, {}, {}, px});
        for (const Param &p : all) {
            effectKey(p.key, p.def).reset();
        }
        effectKey("Tint", QColor()).reset();
        effectKey("PopupSpring", true).reset();
        m_spring->setCheckedSilently(true);
        for (const auto &[slider, p] : std::as_const(m_sliders)) {
            slider->setValue(int(std::lround(p.def * p.scale)));
        }
        const QColor tint(255, 255, 255, 16);
        setTintSwatch(tint);
        m_tintStrength->setValue(tint.alpha());
        m_preview->reload();
        m_reload();
    }

    GlassPreview *m_preview;
    Switch *m_enabled;
    Switch *m_spring;
    QPushButton *m_tintButton;
    Slider *m_tintStrength;
    Reload m_reload;
    QList<std::pair<Slider *, Param>> m_sliders;
};

LIQUID_SETTINGS_PAGE(GlassPage, [] {
    PageInfo i;
    i.id = QStringLiteral("glass");
    i.name = i18n("Liquid Glass");
    i.icon = QStringLiteral("raindrop");
    i.tint = QColor(90, 200, 250);
    i.category = Category::Desktop;
    i.order = 20;
    i.keywords = {i18n("Glass"), i18n("Spring"), i18n("Popup animation"), i18n("Animation"), i18n("Refraction"), i18n("Blur"), i18n("Tint"), i18n("Corner radius"), i18n("Squircle"), i18n("Highlight"),
                  i18n("Effect"), QStringLiteral("liquidglass")};
    i.available = [] {
        // Only when liquid-shell's effect is installed or configured.
        return Sys::hasProgram(LiquidShell::dockBinary) || LiquidShell::effectKey("CornerRadius", 0).isSet();
    };
    return i;
})
