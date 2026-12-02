#include "binding.h"
#include "controls.h"
#include "system.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QLineEdit>
#include <QTimer>

#include <cmath>
#include <memory>

namespace
{
KConfigGroup groupFor(const Cfg &cfg, KSharedConfig::Ptr *keep)
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(cfg.file, KConfig::NoGlobals);
    config->reparseConfiguration(); // other programs (KWin, the effect, Plasma) write these too
    *keep = config;
    const QStringList parts = cfg.group.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    KConfigGroup g = config->group(parts.value(0));
    for (int i = 1; i < parts.size(); ++i) {
        g = g.group(parts[i]);
    }
    return g;
}
} // namespace

QVariant Cfg::read() const
{
    KSharedConfig::Ptr keep;
    const KConfigGroup g = groupFor(*this, &keep);
    if (!g.hasKey(key)) {
        return def;
    }
    return g.readEntry(key.toUtf8().constData(), def);
}

void Cfg::write(const QVariant &value) const
{
    KSharedConfig::Ptr keep;
    KConfigGroup g = groupFor(*this, &keep);
    g.writeEntry(key.toUtf8().constData(), value, KConfig::Notify);
    g.sync();
}

void Cfg::reset() const
{
    KSharedConfig::Ptr keep;
    KConfigGroup g = groupFor(*this, &keep);
    g.deleteEntry(key.toUtf8().constData(), KConfig::Notify);
    g.sync();
}

bool Cfg::isSet() const
{
    KSharedConfig::Ptr keep;
    return groupFor(*this, &keep).hasKey(key);
}

namespace Reloads
{
Reload none()
{
    return {};
}

Reload kwin()
{
    return [] {
        Sys::kwinReconfigure();
    };
}

Reload effect(const QString &name)
{
    return [name] {
        Sys::reconfigureEffect(name);
    };
}

Reload globalSettings(int changeType)
{
    return [changeType] {
        Sys::notifyGlobalSettings(changeType);
    };
}

Reload debounced(Reload r, int ms)
{
    if (!r) {
        return r;
    }
    auto timer = std::shared_ptr<QTimer>(new QTimer, [](QTimer *t) {
        t->deleteLater();
    });
    timer->setSingleShot(true);
    timer->setInterval(ms);
    QObject::connect(timer.get(), &QTimer::timeout, timer.get(), r);
    return [timer] {
        timer->start();
    };
}
} // namespace Reloads

namespace Binding
{
static void after(const Reload &reload)
{
    if (reload) {
        reload();
    }
}

void bind(Switch *s, const Cfg &cfg, Reload reload, bool inverted)
{
    s->setCheckedSilently(cfg.read().toBool() != inverted);
    QObject::connect(s, &Switch::toggled, s, [cfg, reload, inverted](bool on) {
        cfg.write(on != inverted);
        after(reload);
    });
}

void bind(Slider *s, const Cfg &cfg, Reload reload, double scale)
{
    s->setValue(int(std::lround(cfg.read().toDouble() * scale)));
    // Integer keys stay integers even when scaled (ms shown as seconds).
    const bool integral = cfg.def.typeId() != QMetaType::Double;
    QObject::connect(s, &Slider::changed, s, [cfg, reload, scale, integral](int v) {
        cfg.write(integral ? QVariant(int(std::lround(v / scale))) : QVariant(v / scale));
        after(reload);
    });
}

void bind(PopupButton *p, const Cfg &cfg, Reload reload)
{
    p->setCurrentData(cfg.read(), true);
    QObject::connect(p, &QComboBox::activated, p, [p, cfg, reload](int index) {
        cfg.write(p->itemData(index));
        after(reload);
    });
}

void bind(SegmentedControl *s, const Cfg &cfg, const QVariantList &values, Reload reload)
{
    const QVariant v = cfg.read();
    int index = -1;
    for (int i = 0; i < values.size(); ++i) {
        if (values[i] == v || values[i].toString() == v.toString()) {
            index = i;
        }
    }
    s->setCurrentIndex(index);
    QObject::connect(s, &SegmentedControl::activated, s, [values, cfg, reload](int i) {
        cfg.write(values.value(i));
        after(reload);
    });
}

void bind(ThumbnailPicker *t, const Cfg &cfg, Reload reload)
{
    t->setCurrentIndex(t->indexOfData(cfg.read()));
    QObject::connect(t, &ThumbnailPicker::activated, t, [t, cfg, reload](int i) {
        cfg.write(t->items().value(i).data);
        after(reload);
    });
}

void bind(QLineEdit *e, const Cfg &cfg, Reload reload)
{
    e->setText(cfg.read().toString());
    QObject::connect(e, &QLineEdit::editingFinished, e, [e, cfg, reload]() {
        if (cfg.read().toString() != e->text()) {
            cfg.write(e->text());
            after(reload);
        }
    });
}
} // namespace Binding
