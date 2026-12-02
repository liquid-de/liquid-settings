#include "general.h"

#include "controls.h"
#include "page.h"
#include "system.h"

#include <KCoreAddons>
#include <KFormat>
#include <KLocalizedString>

#include <QApplication>
#include <QClipboard>
#include <QDBusMessage>
#include <QFile>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSysInfo>
#include <QThread>

#include <algorithm>

namespace
{
QString readFirstLine(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromUtf8(f.readLine()).trimmed();
}

QString cpuName()
{
    QFile f(QStringLiteral("/proc/cpuinfo"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    const QString text = QString::fromUtf8(f.readAll());
    const auto m = QRegularExpression(QStringLiteral("^model name\\s*:\\s*(.+)$"), QRegularExpression::MultilineOption).match(text);
    QString name = m.hasMatch() ? m.captured(1).trimmed() : QSysInfo::currentCpuArchitecture();
    name.remove(QRegularExpression(QStringLiteral("\\s*\\d+-Core Processor$")));
    return i18nc("CPU name × thread count", "%1 × %2", name, QThread::idealThreadCount());
}

QString memory()
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    const QString text = QString::fromUtf8(f.readAll());
    const auto m = QRegularExpression(QStringLiteral("MemTotal:\\s*(\\d+)\\s*kB")).match(text);
    if (!m.hasMatch()) {
        return {};
    }
    return KFormat().formatByteSize(m.captured(1).toDouble() * 1024, 1, KFormat::IECBinaryDialect);
}

QString graphics()
{
    // lspci gives readable names; fall back to the DRM driver.
    if (Sys::hasProgram(QStringLiteral("lspci"))) {
        const QString out = Sys::output(QStringLiteral("lspci"), {QStringLiteral("-mm")}, 1500);
        QStringList gpus;
        for (const QString &line : out.split(QLatin1Char('\n'))) {
            if (line.contains(QLatin1String("\"VGA compatible controller\"")) || line.contains(QLatin1String("\"3D controller\""))
                || line.contains(QLatin1String("\"Display controller\""))) {
                const QStringList parts = line.split(QLatin1Char('"'));
                if (parts.size() > 5) {
                    QString vendor = parts[3];
                    vendor.remove(QRegularExpression(QStringLiteral("\\s*(Corporation|Inc\\.|\\[AMD/ATI\\])")));
                    QString device = parts[5];
                    const auto bracket = QRegularExpression(QStringLiteral("\\[(.+)\\]")).match(device);
                    if (bracket.hasMatch()) {
                        device = bracket.captured(1);
                    }
                    gpus << vendor.trimmed() + QLatin1Char(' ') + device.trimmed();
                }
            }
        }
        if (!gpus.isEmpty()) {
            return gpus.join(QStringLiteral(", "));
        }
    }
    return readFirstLine(QStringLiteral("/sys/class/drm/card0/device/uevent")).section(QLatin1Char('='), 1);
}

QString plasmaVersion()
{
    // plasmashell writes "plasmashell 6.8.3".
    const QString out = Sys::output(QStringLiteral("plasmashell"), {QStringLiteral("--version")}, 2000).trimmed();
    return out.section(QLatin1Char(' '), -1);
}

const QString hostnameService = QStringLiteral("org.freedesktop.hostname1");
const QString hostnamePath = QStringLiteral("/org/freedesktop/hostname1");
} // namespace

class AboutPage : public SettingsPage
{
public:
    explicit AboutPage(QWidget *parent)
        : SettingsPage(parent)
    {
        const auto os = Sys::keyValueFile(QStringLiteral("/etc/os-release"));
        const QString osName = os.value(QStringLiteral("PRETTY_NAME"), os.value(QStringLiteral("NAME"), QStringLiteral("Linux")));
        const QString vendor = readFirstLine(QStringLiteral("/sys/class/dmi/id/sys_vendor"));
        const QString product = readFirstLine(QStringLiteral("/sys/class/dmi/id/product_name"));
        QString model = product;
        if (!vendor.isEmpty() && !product.startsWith(vendor) && !vendor.contains(QLatin1String("To Be Filled"))) {
            model = vendor + QLatin1Char(' ') + product;
        }
        // Desktop boards often leave the product as a placeholder: use the board instead.
        static const QStringList placeholders{QStringLiteral("To Be Filled"), QStringLiteral("System Product Name"), QStringLiteral("Default string"),
                                              QStringLiteral("To be filled")};
        if (std::any_of(placeholders.begin(), placeholders.end(), [&model](const QString &p) {
                return model.contains(p);
            })) {
            const QString boardVendor = readFirstLine(QStringLiteral("/sys/class/dmi/id/board_vendor"));
            const QString board = readFirstLine(QStringLiteral("/sys/class/dmi/id/board_name"));
            model = board.isEmpty() ? QString() : QString(boardVendor.section(QLatin1Char(' '), 0, 0) + QLatin1Char(' ') + board).trimmed();
        }
        if (model.trimmed().isEmpty()) {
            model = QSysInfo::machineHostName();
        }
        const QString logo = os.value(QStringLiteral("LOGO"), QStringLiteral("distributor-logo"));
        addHero(logo, QColor(), model, osName);

        Card *name = addCard();
        m_name = Controls::field();
        m_name->setAlignment(Qt::AlignRight);
        m_name->setFrame(false);
        name->addRow(i18n("Name"), m_name, i18n("Shown on the network and in Bluetooth"));
        connect(m_name, &QLineEdit::editingFinished, this, &AboutPage::rename);

        Card *hw = addCard();
        hw->addInfo(i18n("Model"), model);
        hw->addInfo(i18n("Processor"), cpuName());
        hw->addInfo(i18n("Memory"), memory());
        hw->addInfo(i18n("Graphics"), graphics());

        Card *sw = addCard();
        sw->addInfo(i18n("Operating System"), osName);
        const QString plasma = plasmaVersion();
        if (!plasma.isEmpty()) {
            sw->addInfo(i18n("KDE Plasma Version"), plasma);
        }
        sw->addInfo(i18n("KDE Frameworks Version"), KCoreAddons::versionString());
        sw->addInfo(i18n("Qt Version"), QString::fromLatin1(qVersion()));
        sw->addInfo(i18n("Kernel Version"), QSysInfo::kernelVersion());
        const QString session = QGuiApplication::platformName().startsWith(QLatin1String("wayland")) ? i18n("Wayland") : i18n("X11");
        sw->addInfo(i18n("Graphics Platform"), session);

        auto *copy = Controls::button(i18n("Copy to Clipboard"));
        connect(copy, &QPushButton::clicked, this, [hw, sw]() {
            QStringList lines;
            for (Card *c : {hw, sw}) {
                for (Row *r : c->rows()) {
                    if (auto *l = qobject_cast<QLabel *>(r->trailing())) {
                        lines << r->text() + QStringLiteral(": ") + l->text();
                    }
                }
            }
            QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
        });
        auto *row = new QWidget;
        auto *rl = new QHBoxLayout(row);
        rl->setContentsMargins(0, 0, 0, 0);
        rl->addStretch();
        rl->addWidget(copy);
        addWidget(row);
        addStretch();
    }

    void activated() override
    {
        QString pretty = Sys::property(hostnameService, hostnamePath, hostnameService, QStringLiteral("PrettyHostname"), true).toString();
        if (pretty.isEmpty()) {
            pretty = Sys::property(hostnameService, hostnamePath, hostnameService, QStringLiteral("Hostname"), true).toString();
        }
        if (pretty.isEmpty()) {
            pretty = QSysInfo::machineHostName();
        }
        if (!m_name->hasFocus()) {
            m_name->setText(pretty);
        }
        m_current = pretty;
    }

private:
    void rename()
    {
        const QString name = m_name->text().trimmed();
        if (name.isEmpty() || name == m_current) {
            m_name->setText(m_current);
            return;
        }
        // hostnamed asks for authentication itself (interactive = true).
        auto pretty = QDBusMessage::createMethodCall(hostnameService, hostnamePath, hostnameService, QStringLiteral("SetPrettyHostname"));
        pretty << name << true;
        Sys::call(pretty, this, [this, name](const QDBusMessage &reply) {
            if (reply.type() == QDBusMessage::ErrorMessage) {
                m_name->setText(m_current);
                return;
            }
            // Static hostname: the pretty name reduced to a valid host name.
            QString host = name.toLower();
            host.replace(QRegularExpression(QStringLiteral("[^a-z0-9-]+")), QStringLiteral("-"));
            host = host.left(63);
            while (host.startsWith(QLatin1Char('-'))) {
                host.remove(0, 1);
            }
            while (host.endsWith(QLatin1Char('-'))) {
                host.chop(1);
            }
            if (!host.isEmpty()) {
                auto stat = QDBusMessage::createMethodCall(hostnameService, hostnamePath, hostnameService, QStringLiteral("SetStaticHostname"));
                stat << host << true;
                Sys::call(stat, this, {}, true);
            }
            m_current = name;
        }, true);
    }

    QLineEdit *m_name;
    QString m_current;
};

SettingsPage *createAboutPage(QWidget *parent)
{
    return new AboutPage(parent);
}
