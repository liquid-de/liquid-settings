#include "binding.h"
#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KLocalizedString>

#include <PulseAudioQt/Context>
#include <PulseAudioQt/Server>
#include <PulseAudioQt/Sink>
#include <PulseAudioQt/Source>
#include <PulseAudioQt/StreamRestore>

#include <QDir>
#include <QStandardPaths>
#include <QTimer>

namespace
{
const QString eventRole = QStringLiteral("sink-input-by-media-role:event");

int toPercent(qint64 v)
{
    return int(qRound(100.0 * double(v) / double(PulseAudioQt::normalVolume())));
}

qint64 fromPercent(int p)
{
    return qint64(double(p) / 100.0 * double(PulseAudioQt::normalVolume()));
}

// Installed freedesktop sound themes: id → name.
QList<QPair<QString, QString>> soundThemes()
{
    QList<QPair<QString, QString>> out;
    QSet<QString> seen;
    for (const QString &base : QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("sounds"), QStandardPaths::LocateDirectory)) {
        for (const QString &id : QDir(base).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString index = base + QLatin1Char('/') + id + QStringLiteral("/index.theme");
            if (seen.contains(id) || !QFile::exists(index)) {
                continue;
            }
            seen.insert(id);
            QString name = Sys::keyValueFile(index).value(QStringLiteral("Name"));
            out.append({id, name.isEmpty() ? id : name});
        }
    }
    std::sort(out.begin(), out.end(), [](const auto &a, const auto &b) {
        return a.second.localeAwareCompare(b.second) < 0;
    });
    return out;
}

// A sample from the theme, so picking a theme or moving the alert slider gives feedback.
void playSample(const QString &theme)
{
    for (const QString &name : {QStringLiteral("bell"), QStringLiteral("dialog-information"), QStringLiteral("message-new-instant")}) {
        for (const QString &ext : {QStringLiteral(".oga"), QStringLiteral(".ogg"), QStringLiteral(".wav")}) {
            const QString file = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("sounds/%1/stereo/%2%3").arg(theme, name, ext));
            if (file.isEmpty()) {
                continue;
            }
            for (const QString &player : {QStringLiteral("pw-play"), QStringLiteral("paplay")}) {
                if (Sys::hasProgram(player)) {
                    QStringList args;
                    if (player == QLatin1String("pw-play")) {
                        args << QStringLiteral("--media-role=Event");
                    } else {
                        args << QStringLiteral("--property=media.role=event");
                    }
                    Sys::runDetached(player, args << file);
                    return;
                }
            }
            return;
        }
    }
}
} // namespace

// Sound: output and input device + volume, alert volume and sound theme.
class SoundPage : public SettingsPage
{
public:
    explicit SoundPage(QWidget *parent)
        : SettingsPage(parent)
        , m_ctx(PulseAudioQt::Context::instance())
    {
        Card *alerts = addCard(i18n("Sound Effects"));
        m_theme = alerts->addPopup(i18n("Alert sound theme"));
        for (const auto &t : soundThemes()) {
            m_theme->addItem(t.second, t.first);
        }
        Binding::bind(m_theme, Cfg{QStringLiteral("kdeglobals"), QStringLiteral("Sounds"), QStringLiteral("Theme"), QStringLiteral("ocean")});
        connect(m_theme, &PopupButton::activated, this, [this]() {
            playSample(m_theme->currentData().toString());
        });
        m_alert = alerts->addSlider(i18n("Alert volume"), 0, 100);
        m_alert->setFormatter([](int v) {
            return QStringLiteral("%1 %").arg(v);
        });
        connect(m_alert, &Slider::changed, this, [this](int v) {
            if (auto *r = eventStream()) {
                r->setVolume(fromPercent(v));
            }
        });
        connect(m_alert, &Slider::released, this, [this]() {
            playSample(m_theme->currentData().toString());
        });
        auto *feedback = alerts->addSwitch(i18n("Play feedback when volume is changed"));
        Binding::bind(feedback, Cfg{QStringLiteral("plasmaparc"), QStringLiteral("General"), QStringLiteral("AudioFeedback"), true});
        auto *raise = alerts->addSwitch(i18n("Allow volume above 100 %"), i18n("Lets the volume sliders and keys go up to 150 %"));
        Binding::bind(raise, Cfg{QStringLiteral("plasmaparc"), QStringLiteral("General"), QStringLiteral("RaiseMaximumVolume"), false});

        Card *out = addCard(i18n("Output"));
        m_sink = out->addPopup(i18n("Output device"));
        m_sinkVolume = out->addSlider(i18n("Output volume"), 0, 100);
        m_sinkMute = out->addSwitch(i18n("Mute"));
        Card *in = addCard(i18n("Input"));
        m_source = in->addPopup(i18n("Input device"));
        m_sourceVolume = in->addSlider(i18n("Input volume"), 0, 100);
        m_sourceMute = in->addSwitch(i18n("Mute"));
        m_status = addFootnote(QString());
        addStretch();

        for (Slider *s : {m_sinkVolume, m_sourceVolume}) {
            s->setFormatter([](int v) {
                return QStringLiteral("%1 %").arg(v);
            });
        }
        connect(m_sink, &PopupButton::activated, this, [this]() {
            m_ctx->setDefaultSink(m_sink->currentData().toString());
        });
        connect(m_source, &PopupButton::activated, this, [this]() {
            m_ctx->setDefaultSource(m_source->currentData().toString());
        });
        connect(m_sinkVolume, &Slider::changed, this, [this](int v) {
            if (auto *s = m_ctx->server()->defaultSink()) {
                s->setVolume(fromPercent(v));
            }
        });
        connect(m_sourceVolume, &Slider::changed, this, [this](int v) {
            if (auto *s = m_ctx->server()->defaultSource()) {
                s->setVolume(fromPercent(v));
            }
        });
        connect(m_sinkMute, &Switch::toggled, this, [this](bool on) {
            if (auto *s = m_ctx->server()->defaultSink()) {
                s->setMuted(on);
            }
        });
        connect(m_sourceMute, &Switch::toggled, this, [this](bool on) {
            if (auto *s = m_ctx->server()->defaultSource()) {
                s->setMuted(on);
            }
        });

        // PulseAudioQt fills its lists asynchronously and changes come in bursts.
        m_refresh.setSingleShot(true);
        m_refresh.setInterval(100);
        connect(&m_refresh, &QTimer::timeout, this, &SoundPage::refresh);
        auto queue = [this]() {
            m_refresh.start();
        };
        connect(m_ctx, &PulseAudioQt::Context::sinkAdded, this, [this, queue](PulseAudioQt::Sink *s) {
            watchVolume(s);
            queue();
        });
        connect(m_ctx, &PulseAudioQt::Context::sourceAdded, this, [this, queue](PulseAudioQt::Source *s) {
            watchVolume(s);
            queue();
        });
        connect(m_ctx, &PulseAudioQt::Context::streamRestoreAdded, this, [this, queue](PulseAudioQt::StreamRestore *r) {
            connect(r, &PulseAudioQt::StreamRestore::volumeChanged, this, [this]() {
                m_refresh.start();
            });
            queue();
        });
        connect(m_ctx, &PulseAudioQt::Context::sinkRemoved, this, queue);
        connect(m_ctx, &PulseAudioQt::Context::sourceRemoved, this, queue);
        connect(m_ctx, &PulseAudioQt::Context::stateChanged, this, queue);
        connect(m_ctx->server(), &PulseAudioQt::Server::defaultSinkChanged, this, queue);
        connect(m_ctx->server(), &PulseAudioQt::Server::defaultSourceChanged, this, queue);
        for (auto *s : m_ctx->sinks()) {
            watchVolume(s);
        }
        for (auto *s : m_ctx->sources()) {
            watchVolume(s);
        }
        for (auto *r : m_ctx->streamRestores()) {
            connect(r, &PulseAudioQt::StreamRestore::volumeChanged, this, queue);
        }
        refresh();
    }

private:
    void watchVolume(PulseAudioQt::VolumeObject *o)
    {
        connect(o, &PulseAudioQt::VolumeObject::volumeChanged, this, [this]() {
            m_refresh.start();
        });
        connect(o, &PulseAudioQt::VolumeObject::mutedChanged, this, [this]() {
            m_refresh.start();
        });
    }

    PulseAudioQt::StreamRestore *eventStream() const
    {
        for (auto *r : m_ctx->streamRestores()) {
            if (r->name() == eventRole) {
                return r;
            }
        }
        return nullptr;
    }

    template<typename T>
    void fill(PopupButton *popup, const QList<T *> &devices, T *current)
    {
        popup->clear();
        for (T *d : devices) {
            // Monitor sources ("Monitor of …") aren't microphones.
            if (d->name().endsWith(QLatin1String(".monitor"))) {
                continue;
            }
            popup->addItem(d->description(), d->name());
        }
        if (current) {
            popup->setCurrentData(current->name());
        }
        popup->setEnabled(popup->count() > 0);
    }

    void refresh()
    {
        if (!m_ctx->isValid()) {
            m_status->setText(i18n("The sound server (PipeWire) isn't running."));
            return;
        }
        m_status->clear();
        auto *sink = m_ctx->server()->defaultSink();
        auto *source = m_ctx->server()->defaultSource();
        fill(m_sink, m_ctx->sinks(), sink);
        fill(m_source, m_ctx->sources(), source);
        // Don't fight the user's drag.
        if (!m_sinkVolume->slider()->isSliderDown()) {
            m_sinkVolume->setValue(sink ? std::min(100, toPercent(sink->volume())) : 0);
        }
        if (!m_sourceVolume->slider()->isSliderDown()) {
            m_sourceVolume->setValue(source ? std::min(100, toPercent(source->volume())) : 0);
        }
        m_sinkVolume->setEnabled(sink);
        m_sourceVolume->setEnabled(source);
        m_sinkMute->setCheckedSilently(sink && sink->isMuted());
        m_sourceMute->setCheckedSilently(source && source->isMuted());
        auto *event = eventStream();
        m_alert->setEnabled(event);
        if (event && !m_alert->slider()->isSliderDown()) {
            m_alert->setValue(std::min(100, toPercent(event->volume())));
        }
    }

    PulseAudioQt::Context *m_ctx;
    PopupButton *m_theme;
    Slider *m_alert;
    PopupButton *m_sink;
    Slider *m_sinkVolume;
    Switch *m_sinkMute;
    PopupButton *m_source;
    Slider *m_sourceVolume;
    Switch *m_sourceMute;
    QLabel *m_status;
    QTimer m_refresh;
};

LIQUID_SETTINGS_PAGE(SoundPage, [] {
    PageInfo i;
    i.id = QStringLiteral("sound");
    i.name = i18n("Sound");
    i.icon = QStringLiteral("audio-volume-high");
    i.tint = QColor(255, 45, 85);
    i.category = Category::Notifications;
    i.order = 10;
    i.keywords = {i18n("Volume"), i18n("Speakers"), i18n("Headphones"), i18n("Microphone"), i18n("Output"), i18n("Input"), i18n("Alert"), QStringLiteral("PipeWire")};
    return i;
})
