#include "datetime.h"
#include "general.h"

#include "controls.h"
#include "page.h"
#include "system.h"

#include <KLocalizedString>

#include <QDBusMessage>
#include <QDateTimeEdit>
#include <QTimeZone>
#include <QTimer>

namespace DateTimeText
{
QString utcOffset(int seconds)
{
    if (seconds == 0) {
        return QStringLiteral("UTC");
    }
    const QChar sign = seconds < 0 ? QChar(0x2212) : QLatin1Char('+');
    const int abs = std::abs(seconds);
    const int h = abs / 3600;
    const int m = (abs % 3600) / 60;
    return m ? QStringLiteral("UTC%1%2:%3").arg(sign).arg(h).arg(m, 2, 10, QLatin1Char('0')) : QStringLiteral("UTC%1%2").arg(sign).arg(h);
}

QString zoneLabel(const QString &ianaId, int offsetSeconds)
{
    const int slash = ianaId.lastIndexOf(QLatin1Char('/'));
    if (slash < 0) {
        return ianaId == QLatin1String("UTC") ? ianaId : QStringLiteral("%1 (%2)").arg(ianaId, utcOffset(offsetSeconds));
    }
    QString city = ianaId.mid(slash + 1);
    city.replace(QLatin1Char('_'), QLatin1Char(' '));
    return QStringLiteral("%1, %2 (%3)").arg(city, ianaId.left(slash), utcOffset(offsetSeconds));
}
}

namespace
{
const QString service = QStringLiteral("org.freedesktop.timedate1");
const QString path = QStringLiteral("/org/freedesktop/timedate1");
const QString iface = QStringLiteral("org.freedesktop.timedate1");

QVariant timedate(const QString &property)
{
    return Sys::property(service, path, iface, property, true);
}

QDBusMessage timedateCall(const QString &method, const QVariantList &args)
{
    auto msg = QDBusMessage::createMethodCall(service, path, iface, method);
    msg.setArguments(args);
    return msg;
}
} // namespace

// Date & Time: network time, time zone and the clock itself, through systemd-timedated
// (system bus; polkit asks for the password where it has to).
class DateTimePage : public SettingsPage
{
public:
    explicit DateTimePage(QWidget *parent)
        : SettingsPage(parent)
    {
        Card *now = addCard();
        m_clock = new Row(QString());
        m_clock->setLeading(new IconTile(QStringLiteral("preferences-system-time"), QColor(0, 122, 255), 36));
        now->addWidget(m_clock, false);

        Card *time = addCard();
        m_ntp = time->addSwitch(i18n("Set time and date automatically"));
        connect(m_ntp, &Switch::toggled, this, [this](bool on) {
            run(timedateCall(QStringLiteral("SetNTP"), {on, true}));
        });
        m_edit = new QDateTimeEdit;
        m_edit->setCalendarPopup(true);
        m_edit->setDisplayFormat(QLocale().dateTimeFormat(QLocale::ShortFormat));
        m_set = Controls::button(i18n("Set"));
        m_manual = time->addRow(i18n("Date and time"), Controls::hbox({m_edit, m_set}));
        connect(m_set, &QPushButton::clicked, this, [this]() {
            const qint64 usec = m_edit->dateTime().toMSecsSinceEpoch() * 1000;
            run(timedateCall(QStringLiteral("SetTime"), {usec, false, true}));
        });

        Card *zone = addCard(i18n("Time Zone"));
        m_zone = zone->addPopup(i18n("Time zone"));
        m_zone->setMaxVisibleItems(20);
        connect(m_zone, &QComboBox::activated, this, [this](int i) {
            run(timedateCall(QStringLiteral("SetTimezone"), {m_zone->itemData(i).toString(), true}));
        });
        m_rtc = zone->addInfo(i18n("Hardware clock"), QString());
        m_error = addFootnote(QString());
        m_error->hide();
        addStretch();

        // The zone list comes from timedated, so it matches what it accepts.
        Sys::call(timedateCall(QStringLiteral("ListTimezones"), {}), this, [this](const QDBusMessage &reply) {
            if (reply.type() != QDBusMessage::ReplyMessage) {
                return;
            }
            const QDateTime at = QDateTime::currentDateTimeUtc();
            for (const QString &id : reply.arguments().value(0).toStringList()) {
                const QTimeZone tz(id.toUtf8());
                m_zone->addItem(DateTimeText::zoneLabel(id, tz.isValid() ? tz.offsetFromUtc(at) : 0), id);
            }
            refresh();
        }, true);

        m_tick.setInterval(1000);
        connect(&m_tick, &QTimer::timeout, this, &DateTimePage::updateClock);
        m_tick.start();
        refresh();
    }

    void activated() override
    {
        refresh();
    }

private:
    void run(const QDBusMessage &msg)
    {
        m_error->hide();
        Sys::call(msg, this, [this](const QDBusMessage &reply) {
            if (reply.type() == QDBusMessage::ErrorMessage) {
                m_error->setText(reply.errorName().endsWith(QLatin1String("AuthenticationRequired")) || reply.errorName().contains(QLatin1String("Denied"))
                                     ? i18n("The change needs an administrator password, and it wasn't given.")
                                     : i18n("Couldn't change it: %1", reply.errorMessage()));
                m_error->show();
            }
            refresh();
        }, true);
    }

    void refresh()
    {
        const bool canNtp = timedate(QStringLiteral("CanNTP")).toBool();
        const bool ntp = timedate(QStringLiteral("NTP")).toBool();
        m_synced = timedate(QStringLiteral("NTPSynchronized")).toBool();
        m_ntp->setCheckedSilently(ntp);
        m_ntp->setEnabled(canNtp);
        m_manual->setEnabled(!ntp);
        if (!m_edit->hasFocus()) {
            m_edit->setDateTime(QDateTime::currentDateTime());
        }
        const QString tz = timedate(QStringLiteral("Timezone")).toString();
        if (m_zone->findData(tz) < 0 && !tz.isEmpty()) {
            m_zone->addItem(DateTimeText::zoneLabel(tz, QTimeZone(tz.toUtf8()).offsetFromUtc(QDateTime::currentDateTimeUtc())), tz);
        }
        m_zone->setCurrentData(tz);
        m_rtc->setText(timedate(QStringLiteral("LocalRTC")).toBool() ? i18n("Local time") : i18n("UTC"));
        updateClock();
    }

    void updateClock()
    {
        // Follow timedated's zone even before this process notices TZ changes.
        const QString tz = m_zone->currentData().toString();
        const QTimeZone zone = tz.isEmpty() ? QTimeZone::systemTimeZone() : QTimeZone(tz.toUtf8());
        const QDateTime now = QDateTime::currentDateTime().toTimeZone(zone);
        m_clock->setText(QLocale().toString(now.date(), QLocale::LongFormat) + QStringLiteral("  ") + QLocale().toString(now.time(), QLocale::ShortFormat));
        QString sub = DateTimeText::zoneLabel(tz, zone.offsetFromUtc(now));
        if (m_ntp->isChecked()) {
            sub += QStringLiteral(" · ") + (m_synced ? i18n("Synchronized with network time") : i18n("Waiting for network time"));
        }
        m_clock->setSubtitle(sub);
    }

    Row *m_clock;
    Switch *m_ntp;
    QDateTimeEdit *m_edit;
    QPushButton *m_set;
    Row *m_manual;
    PopupButton *m_zone;
    QLabel *m_rtc;
    QLabel *m_error;
    QTimer m_tick;
    bool m_synced = false;
};

SettingsPage *createDateTimePage(QWidget *parent)
{
    return new DateTimePage(parent);
}
