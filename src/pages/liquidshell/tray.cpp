#include "liquidshell.h"

#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QTimer>
#include <QToolButton>
#include <QtEndian>

#include <algorithm>

// Tray Icons: other apps' icons in the top bar (StatusNotifierItems). The bar reads [Tray] in
// liquidshellrc and follows it live (KConfigWatcher), so writing with KConfig::Notify is enough.
// Apps are named by their StatusNotifierItem Id, made stable across restarts by trayId().
namespace
{
const QString s_watcherService = QStringLiteral("org.kde.StatusNotifierWatcher");
const QString s_watcherPath = QStringLiteral("/StatusNotifierWatcher");
const QString s_itemInterface = QStringLiteral("org.kde.StatusNotifierItem");
const QString s_propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");

Cfg trayKey(const QString &key, const QVariant &def)
{
    return Cfg{QStringLiteral("liquidshellrc"), QStringLiteral("Tray"), key, def};
}

// A system battery, as UPower's display device sees it (peripherals like a mouse aren't in it).
// The bar's battery item is shown by default only then: keep this alike with liquid-shell's
// topbar/plugin/powersource.cpp ([Tray] ShowBattery, ShowBatteryPercentage).
bool hasSystemBattery()
{
    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.UPower"),
                                                      QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
                                                      s_propertiesInterface,
                                                      QStringLiteral("GetAll"));
    msg << QStringLiteral("org.freedesktop.UPower.Device");
    const QDBusReply<QVariantMap> reply = QDBusConnection::systemBus().call(msg, QDBus::Block, 1000);
    if (!reply.isValid()) {
        return false;
    }
    return reply.value().value(QStringLiteral("IsPresent")).toBool() && reply.value().value(QStringLiteral("Type")).toUInt() == 2;
}

KConfigGroup trayGroup(KSharedConfig::Ptr *keep)
{
    *keep = KSharedConfig::openConfig(QStringLiteral("liquidshellrc"), KConfig::NoGlobals);
    (*keep)->reparseConfiguration(); // the bar writes [Tray][Known]
    return (*keep)->group(QStringLiteral("Tray"));
}

QStringList readList(const char *key)
{
    KSharedConfig::Ptr keep;
    return trayGroup(&keep).readEntry(key, QStringList());
}

void writeList(const char *key, const QStringList &value)
{
    KSharedConfig::Ptr keep;
    KConfigGroup g = trayGroup(&keep);
    g.writeEntry(key, value, KConfig::Notify);
    g.sync();
}

// Some tray libraries put the process ID in the Id (Go's systray: "systray_<pid>"), so the app
// would be a new one on every launch. There the number is swapped for the program's name.
// The bar does the same (liquid-shell's topbar/plugin/trayitems.cpp), and it merges the entries
// earlier launches left in [Tray]: keep the two alike.
QString trayId(const QString &id, uint pid)
{
    const QString number = QString::number(pid);
    if (pid == 0 || !id.endsWith(number) || (id.size() > number.size() && id.at(id.size() - number.size() - 1).isDigit())) {
        return id;
    }
    QString program = QFileInfo(QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid))).fileName();
    if (program.isEmpty()) {
        QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
        if (comm.open(QIODevice::ReadOnly)) {
            program = QString::fromLocal8Bit(comm.readAll()).trimmed();
        }
    }
    return program.isEmpty() ? id : id.chopped(number.size()) + program;
}

// a(iiay): images as ARGB32 in network byte order. Takes the largest. (As in liquid-shell's
// topbar/plugin/trayitems.cpp.)
QImage readPixmaps(const QVariant &value)
{
    if (!value.canConvert<QDBusArgument>()) {
        return {};
    }
    const QDBusArgument arg = value.value<QDBusArgument>();
    QImage best;
    arg.beginArray();
    while (!arg.atEnd()) {
        int width = 0;
        int height = 0;
        QByteArray data;
        arg.beginStructure();
        arg >> width >> height >> data;
        arg.endStructure();
        if (width <= 0 || height <= 0 || data.size() < qsizetype(width) * height * 4 || width * height <= best.width() * best.height()) {
            continue;
        }
        QImage image(width, height, QImage::Format_ARGB32);
        const auto *source = reinterpret_cast<const quint32 *>(data.constData());
        for (int y = 0; y < height; ++y) {
            auto *line = reinterpret_cast<quint32 *>(image.scanLine(y));
            for (int x = 0; x < width; ++x) {
                line[x] = qFromBigEndian(source[y * width + x]);
            }
        }
        best = image;
    }
    arg.endArray();
    return best;
}

// IconName may be a theme name, a name inside the app's own IconThemePath, or a file.
QIcon resolveIcon(const QString &name, const QString &themePath, const QVariant &pixmaps = {})
{
    if (!name.isEmpty()) {
        if (name.startsWith(QLatin1Char('/')) && QFileInfo::exists(name)) {
            return QIcon(name);
        }
        if (!themePath.isEmpty()) {
            QDirIterator it(themePath,
                            {name + QStringLiteral(".svg"), name + QStringLiteral(".svgz"), name + QStringLiteral(".png"), name + QStringLiteral(".xpm")},
                            QDir::Files, QDirIterator::Subdirectories);
            QString best;
            while (it.hasNext()) {
                const QString file = it.next();
                if (best.isEmpty() || file.contains(QLatin1String(".svg"))) {
                    best = file;
                }
            }
            if (!best.isEmpty()) {
                return QIcon(best);
            }
        }
        const QIcon themed = QIcon::fromTheme(name);
        if (!themed.isNull()) {
            return themed;
        }
    }
    const QImage image = readPixmaps(pixmaps);
    if (!image.isNull()) {
        return QIcon(QPixmap::fromImage(image));
    }
    return {};
}

struct App {
    QString title;
    QIcon icon;
    int position = 0; // in the watcher's list, which is the order the bar got them in
};
} // namespace

// Forwards the watcher's item (un)registered signals (QDBusConnection::connect needs a slot).
class TrayWatcherSignals : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
public Q_SLOTS:
    void itemsChanged(const QString &)
    {
        Q_EMIT changed();
    }
Q_SIGNALS:
    void changed();
};

class TrayPage : public SettingsPage
{
public:
    explicit TrayPage(QWidget *parent)
        : SettingsPage(parent)
    {
        Card *look = addCard(i18n("Menu Bar"));
        Binding::bind(look->addSwitch(i18n("Show icons in white"), i18n("Like the menu bar's own icons. Off shows each app's colours.")),
                      trayKey(QStringLiteral("Monochrome"), true));
        Binding::bind(look->addSwitch(i18n("Show idle apps"), i18n("Apps that say they have nothing to show right now")),
                      trayKey(QStringLiteral("ShowPassive"), false));
        auto *battery = look->addSwitch(i18n("Show battery"), i18n("Its charge, and the power mode. Without a battery, a bolt for the power mode."));
        Binding::bind(battery, trayKey(QStringLiteral("ShowBattery"), hasSystemBattery()));
        auto *percentage = look->addSwitch(i18n("Show battery percentage"), i18n("Next to the battery symbol"));
        Binding::bind(percentage, trayKey(QStringLiteral("ShowBatteryPercentage"), false));
        percentage->setEnabled(battery->isChecked());
        connect(battery, &Switch::toggled, percentage, &QWidget::setEnabled);
        auto *click = new SegmentedControl({i18n("Menu"), i18n("App")});
        look->addRow(i18n("Left click opens"), click, i18n("The middle button opens the other"));
        Binding::bind(click, trayKey(QStringLiteral("LeftClick"), QStringLiteral("menu")), {QStringLiteral("menu"), QStringLiteral("activate")});

        m_appsCard = addCard(i18n("Apps"), i18n("Icons appear in this order, left of the built-in ones. Apps that aren't running are listed once they have shown an icon."));
        addStretch();

        m_rebuild = new QTimer(this);
        m_rebuild->setSingleShot(true);
        m_rebuild->setInterval(30);
        connect(m_rebuild, &QTimer::timeout, this, &TrayPage::rebuild);

        // Apps starting or quitting while the page is open.
        auto *signals_ = new TrayWatcherSignals(this);
        QDBusConnection bus = QDBusConnection::sessionBus();
        for (const char *signal : {"StatusNotifierItemRegistered", "StatusNotifierItemUnregistered"}) {
            bus.connect(s_watcherService, s_watcherPath, s_watcherService, QString::fromLatin1(signal), signals_, SLOT(itemsChanged(QString)));
        }
        auto *refresh = new QTimer(this);
        refresh->setSingleShot(true);
        refresh->setInterval(300);
        connect(refresh, &QTimer::timeout, this, &TrayPage::refresh);
        connect(signals_, &TrayWatcherSignals::changed, refresh, qOverload<>(&QTimer::start));
    }

    void activated() override
    {
        refresh();
    }

private:
    // Reads the running items from the StatusNotifierWatcher, then each item's properties.
    void refresh()
    {
        const int generation = ++m_generation;
        QDBusMessage call = QDBusMessage::createMethodCall(s_watcherService, s_watcherPath, s_propertiesInterface, QStringLiteral("Get"));
        call << s_watcherService << QStringLiteral("RegisteredStatusNotifierItems");
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 2000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, generation](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            if (generation != m_generation) {
                return;
            }
            const QDBusPendingReply<QDBusVariant> reply = *w;
            m_running.clear();
            m_rebuild->start();
            if (!reply.isValid()) {
                return;
            }
            const QStringList addresses = reply.value().variant().toStringList();
            for (int i = 0; i < addresses.size(); ++i) {
                readItem(addresses.at(i), i, generation);
            }
        });
    }

    void readItem(const QString &address, int position, int generation)
    {
        const int slash = address.indexOf(QLatin1Char('/'));
        const QString service = slash > 0 ? address.left(slash) : address;
        const QString path = slash > 0 ? address.mid(slash) : QStringLiteral("/StatusNotifierItem");
        QDBusMessage call = QDBusMessage::createMethodCall(service, path, s_propertiesInterface, QStringLiteral("GetAll"));
        call << s_itemInterface;
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 2000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, service, position, generation](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            const QDBusPendingReply<QVariantMap> reply = *w;
            if (generation != m_generation || !reply.isValid()) {
                return;
            }
            const QVariantMap p = reply.value();
            QString id = p.value(QStringLiteral("Id")).toString();
            if (id.isEmpty()) {
                return;
            }
            if (id.back().isDigit()) {
                id = trayId(id, QDBusConnection::sessionBus().interface()->servicePid(service).value());
            }
            App app;
            app.title = p.value(QStringLiteral("Title")).toString();
            app.icon = resolveIcon(p.value(QStringLiteral("IconName")).toString(), p.value(QStringLiteral("IconThemePath")).toString(),
                                   p.value(QStringLiteral("IconPixmap")));
            app.position = position;
            if (!m_running.contains(id) || m_running.value(id).position > position) {
                m_running.insert(id, app);
            }
            m_rebuild->start();
        });
    }

    // Every app we know of, in the bar's order: the saved Order, then running apps in the order
    // they started (as the bar places them), then the rest.
    void rebuild()
    {
        KSharedConfig::Ptr keep;
        const KConfigGroup tray = trayGroup(&keep);
        const KConfigGroup known = tray.group(QStringLiteral("Known"));
        const QStringList hidden = tray.readEntry("Hidden", QStringList());

        QStringList ids;
        const auto add = [&ids](const QString &id) {
            if (!id.isEmpty() && !ids.contains(id)) {
                ids.append(id);
            }
        };
        for (const QString &id : tray.readEntry("Order", QStringList())) {
            add(id);
        }
        QStringList running = m_running.keys();
        std::sort(running.begin(), running.end(), [this](const QString &a, const QString &b) {
            return m_running.value(a).position < m_running.value(b).position;
        });
        for (const QString &id : std::as_const(running)) {
            add(id);
        }
        QStringList rest = known.keyList() + hidden;
        const auto title = [this, &known](const QString &id) {
            QString t = m_running.value(id).title;
            if (t.isEmpty()) {
                t = known.readEntry(id, QStringList()).value(0);
            }
            return t.isEmpty() ? id : t;
        };
        std::sort(rest.begin(), rest.end(), [&title](const QString &a, const QString &b) {
            return title(a).localeAwareCompare(title(b)) < 0;
        });
        for (const QString &id : std::as_const(rest)) {
            add(id);
        }
        m_ids = ids;

        m_appsCard->clear();
        if (ids.isEmpty()) {
            m_appsCard->addRow(i18n("No apps have shown a tray icon yet"))->setEnabled(false);
            return;
        }
        const auto toolButton = [](const QString &icon, const QString &tip) {
            auto *b = new QToolButton;
            b->setIcon(QIcon::fromTheme(icon));
            b->setToolTip(tip);
            b->setAutoRaise(true);
            return b;
        };
        for (int i = 0; i < ids.size(); ++i) {
            const QString id = ids.at(i);
            const bool running = m_running.contains(id);
            QIcon icon = m_running.value(id).icon;
            if (icon.isNull()) {
                const QStringList entry = known.readEntry(id, QStringList());
                icon = resolveIcon(entry.value(1), entry.value(2));
            }
            if (icon.isNull()) {
                icon = QIcon::fromTheme(id.toLower(), QIcon::fromTheme(QStringLiteral("application-x-executable")));
            }

            auto *up = toolButton(QStringLiteral("go-up-symbolic"), i18n("Move left"));
            auto *down = toolButton(QStringLiteral("go-down-symbolic"), i18n("Move right"));
            up->setEnabled(i > 0);
            down->setEnabled(i < ids.size() - 1);
            auto *shown = new Switch;
            shown->setToolTip(i18n("Show in the menu bar"));
            shown->setCheckedSilently(!hidden.contains(id));

            QList<QWidget *> controls{up, down, shown};
            if (!running) {
                auto *forget = toolButton(QStringLiteral("list-remove-symbolic"), i18n("Remove from this list"));
                controls.prepend(forget);
                connect(forget, &QToolButton::clicked, this, [this, id]() {
                    forgetApp(id);
                });
            }
            Row *row = m_appsCard->addRow(title(id), Controls::hbox(controls), running ? QString() : i18n("Not running"));
            auto *iconLabel = new QLabel;
            iconLabel->setPixmap(icon.pixmap(24, 24));
            row->setLeading(iconLabel);

            connect(up, &QToolButton::clicked, this, [this, i]() {
                move(i, i - 1);
            });
            connect(down, &QToolButton::clicked, this, [this, i]() {
                move(i, i + 1);
            });
            connect(shown, &Switch::toggled, this, [id](bool on) {
                QStringList hidden = readList("Hidden");
                hidden.removeAll(id);
                if (!on) {
                    hidden.append(id);
                }
                writeList("Hidden", hidden);
            });
        }
    }

    void move(int from, int to)
    {
        if (from < 0 || to < 0 || from >= m_ids.size() || to >= m_ids.size()) {
            return;
        }
        m_ids.swapItemsAt(from, to);
        writeList("Order", m_ids);
        // After the click has been handled: rebuilding deletes the button.
        m_rebuild->start();
    }

    // An app that isn't running goes back to being unknown (it comes back if it shows an icon again).
    void forgetApp(const QString &id)
    {
        KSharedConfig::Ptr keep;
        KConfigGroup tray = trayGroup(&keep);
        tray.group(QStringLiteral("Known")).deleteEntry(id);
        for (const char *key : {"Hidden", "Order"}) {
            QStringList list = tray.readEntry(key, QStringList());
            if (list.removeAll(id) > 0) {
                tray.writeEntry(key, list, KConfig::Notify);
            }
        }
        tray.sync();
        m_rebuild->start();
    }

    Card *m_appsCard;
    QTimer *m_rebuild;
    int m_generation = 0;
    QHash<QString, App> m_running;
    QStringList m_ids;        // as listed
};

LIQUID_SETTINGS_PAGE(TrayPage, [] {
    PageInfo i;
    i.id = QStringLiteral("tray");
    i.name = i18n("Tray Icons");
    i.icon = QStringLiteral("view-more-symbolic");
    i.tint = QColor(88, 86, 214);
    i.category = Category::Desktop;
    i.order = 15;
    i.keywords = {i18n("Tray"), i18n("System tray"), i18n("Menu bar"), i18n("Top bar"), i18n("Status icons"), QStringLiteral("StatusNotifierItem"),
                  i18n("Hide"), i18n("Order")};
    i.available = [] {
        // Only with liquid-shell, whose top bar shows the icons.
        return Sys::hasProgram(LiquidShell::dockBinary) || LiquidShell::effectKey("CornerRadius", 0).isSet();
    };
    return i;
})

#include "tray.moc"
