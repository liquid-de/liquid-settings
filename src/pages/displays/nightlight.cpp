#include "binding.h"
#include "controls.h"
#include "page.h"
#include "system.h"

#include <KLocalizedString>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDateTime>
#include <QDoubleValidator>
#include <QTimeEdit>
#include <QTimer>

namespace
{
const QString kwinrc = QStringLiteral("kwinrc");
const QString nightColor = QStringLiteral("NightColor"); // KWin's group name (nightlightsettings.kcfg)
const QString knighttimerc = QStringLiteral("knighttimerc");

QVariant nightLight(const QString &property)
{
    return Sys::property(QStringLiteral("org.kde.KWin"), QStringLiteral("/org/kde/KWin/NightLight"), QStringLiteral("org.kde.KWin.NightLight"), property);
}

void callNightLight(const QString &method, const QVariantList &args = {})
{
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/org/kde/KWin/NightLight"), QStringLiteral("org.kde.KWin.NightLight"),
                                              method);
    msg.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(msg);
}

QString kelvin(int v)
{
    return i18nc("colour temperature", "%1 K", v);
}
} // namespace

// Night Light (KWin's Night Color): on/off, schedule, warmth, and when night starts
// (kwinrc [NightColor] + knighttimerc, from nightlightsettings.kcfg / nighttimesettings.kcfg).
class NightLightPage : public SettingsPage
{
public:
    explicit NightLightPage(QWidget *parent)
        : SettingsPage(parent)
    {
        const Reload kwin = Reloads::debounced(Reloads::kwin(), 300);
        const auto refreshSoon = [this]() {
            QTimer::singleShot(800, this, &NightLightPage::refreshStatus);
        };
        const Reload apply = [kwin, refreshSoon]() {
            kwin();
            refreshSoon();
        };

        Card *main = addCard({}, i18n("Night Light makes the screen warmer, with less blue light, which can be easier on the eyes in the evening."));
        m_status = new Row(QString());
        m_status->setLeading(new IconTile(QStringLiteral("redshift-status-on"), QColor(255, 149, 0), 36));
        main->addWidget(m_status, false);
        m_active = main->addSwitch(i18n("Night Light"));
        Binding::bind(m_active, Cfg{kwinrc, nightColor, QStringLiteral("Active"), false}, apply);
        m_mode = main->addPopup(i18n("Schedule"));
        m_mode->addItem(i18n("Sunset to sunrise"), QStringLiteral("DarkLight"));
        m_mode->addItem(i18n("Always on"), QStringLiteral("Constant"));
        Binding::bind(m_mode, Cfg{kwinrc, nightColor, QStringLiteral("Mode"), QStringLiteral("DarkLight")}, apply);

        Card *warmth = addCard(i18n("Color Temperature"));
        auto addTemperature = [this, warmth, apply](const QString &label, const QString &key, int def) {
            auto *slider = warmth->addSlider(label, 1000, 6500);
            slider->setFormatter(kelvin);
            slider->setLabels(i18n("Warm"), i18n("Cool"));
            Binding::bind(slider, Cfg{kwinrc, nightColor, key, def}, apply);
            // Show the colour while dragging, even when Night Light isn't active right now.
            connect(slider, &Slider::changed, this, [](int v) {
                callNightLight(QStringLiteral("preview"), {uint(v)});
            });
            connect(slider, &Slider::released, this, []() {
                callNightLight(QStringLiteral("stopPreview"));
            });
            return slider;
        };
        addTemperature(i18n("At night"), QStringLiteral("NightTemperature"), 4500);
        m_day = addTemperature(i18n("During the day"), QStringLiteral("DayTemperature"), 6500);

        // When night is: from the location (sunset/sunrise) or fixed times (knighttimed).
        m_scheduleHeading = addHeading(i18n("Sunset and Sunrise"));
        m_schedule = addCard();
        m_source = m_schedule->addPopup(i18n("Use"));
        m_source->addItem(i18n("Sunset and sunrise at my location"), QStringLiteral("Location"));
        m_source->addItem(i18n("Custom times"), QStringLiteral("Times"));
        Binding::bind(m_source, Cfg{knighttimerc, QStringLiteral("General"), QStringLiteral("Source"), QStringLiteral("Location")}, apply);

        m_auto = m_schedule->addSwitch(i18n("Find my location automatically"));
        Binding::bind(m_auto, Cfg{knighttimerc, QStringLiteral("Location"), QStringLiteral("Automatic"), true}, apply);
        auto coordinate = [this, apply](const QString &label, const QString &key, double range) {
            auto *field = Controls::field();
            field->setValidator(new QDoubleValidator(-range, range, 4, field));
            field->setPlaceholderText(QStringLiteral("0.0000"));
            field->setMaximumWidth(140);
            Binding::bind(field, Cfg{knighttimerc, QStringLiteral("Location"), key, 0.0}, apply);
            return m_schedule->addRow(label, field);
        };
        m_latitude = coordinate(i18n("Latitude"), QStringLiteral("Latitude"), 90);
        m_longitude = coordinate(i18n("Longitude"), QStringLiteral("Longitude"), 180);

        auto time = [this, apply](const QString &label, const QString &key, const QTime &def) {
            auto *edit = new QTimeEdit;
            edit->setDisplayFormat(QLocale().timeFormat(QLocale::ShortFormat));
            const Cfg cfg{knighttimerc, QStringLiteral("Times"), key, def};
            edit->setTime(cfg.read().toTime());
            connect(edit, &QTimeEdit::editingFinished, this, [edit, cfg, apply]() {
                if (cfg.read().toTime() != edit->time()) {
                    cfg.write(edit->time());
                    apply();
                }
            });
            return m_schedule->addRow(label, edit);
        };
        m_sunset = time(i18n("Night starts at"), QStringLiteral("SunsetStart"), QTime(18, 0));
        m_sunrise = time(i18n("Day starts at"), QStringLiteral("SunriseStart"), QTime(6, 0));
        auto *fade = m_schedule->addPopup(i18n("Change gradually over"));
        for (int min : {1, 5, 15, 30, 60, 90, 120}) {
            fade->addItem(i18np("1 minute", "%1 minutes", min), uint(min * 60));
        }
        Binding::bind(fade, Cfg{knighttimerc, QStringLiteral("Times"), QStringLiteral("TransitionDuration"), 1800u}, apply);
        m_fade = m_schedule->rows().constLast();

        connect(m_active, &Switch::toggled, this, [this]() {
            updateVisibility();
        });
        connect(m_auto, &Switch::toggled, this, [this]() {
            updateVisibility();
        });
        connect(m_mode, &QComboBox::activated, this, [this]() {
            updateVisibility();
        });
        connect(m_source, &QComboBox::activated, this, [this]() {
            updateVisibility();
        });

        m_timer.setInterval(30000);
        connect(&m_timer, &QTimer::timeout, this, &NightLightPage::refreshStatus);
        addStretch();
        updateVisibility();
        refreshStatus();
    }

    void activated() override
    {
        refreshStatus();
        m_timer.start();
    }

private:
    void updateVisibility()
    {
        const bool scheduled = m_mode->currentData().toString() != QLatin1String("Constant");
        const bool times = m_source->currentData().toString() == QLatin1String("Times");
        m_day->parentWidget()->setVisible(scheduled);
        m_scheduleHeading->setVisible(scheduled);
        m_schedule->setVisible(scheduled);
        m_auto->parentWidget()->setVisible(!times);
        m_latitude->setVisible(!times && !m_auto->isChecked());
        m_longitude->setVisible(!times && !m_auto->isChecked());
        m_sunset->setVisible(times);
        m_sunrise->setVisible(times);
        m_fade->setVisible(times);
    }

    void refreshStatus()
    {
        if (!nightLight(QStringLiteral("available")).toBool()) {
            m_status->setText(i18n("Night Light isn't available"));
            m_status->setSubtitle(i18n("KWin doesn't support it on this display setup."));
            return;
        }
        const bool running = nightLight(QStringLiteral("running")).toBool();
        const bool daylight = nightLight(QStringLiteral("daylight")).toBool();
        const uint temperature = nightLight(QStringLiteral("currentTemperature")).toUInt();
        qulonglong next = nightLight(QStringLiteral("scheduledTransitionDateTime")).toULongLong();
        const QDateTime when = next > 100000000000ULL ? QDateTime::fromMSecsSinceEpoch(qint64(next)) : QDateTime::fromSecsSinceEpoch(qint64(next));
        const QString time = QLocale().toString(when.time(), QLocale::ShortFormat);

        if (!m_active->isChecked() || !running) {
            m_status->setText(i18n("Night Light is off"));
            m_status->setSubtitle(QString());
        } else if (m_mode->currentData().toString() == QLatin1String("Constant")) {
            m_status->setText(i18n("Night Light is on"));
            m_status->setSubtitle(kelvin(int(temperature)));
        } else if (daylight) {
            m_status->setText(i18n("Night Light is waiting for the evening"));
            m_status->setSubtitle(next ? i18n("Turns on at %1", time) : QString());
        } else {
            m_status->setText(i18n("Night Light is on"));
            m_status->setSubtitle(next ? i18n("%1 · until %2", kelvin(int(temperature)), time) : kelvin(int(temperature)));
        }
    }

    Row *m_status;
    Switch *m_active;
    PopupButton *m_mode;
    Slider *m_day;
    QLabel *m_scheduleHeading;
    Card *m_schedule;
    PopupButton *m_source;
    Switch *m_auto;
    Row *m_latitude;
    Row *m_longitude;
    Row *m_sunset;
    Row *m_sunrise;
    Row *m_fade;
    QTimer m_timer;
};

SettingsPage *createNightLightPage(QWidget *parent)
{
    return new NightLightPage(parent);
}
