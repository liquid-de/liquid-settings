#include "controls.h"
#include "registry.h"
#include "system.h"

#include <KLocalizedString>
#include <KUser>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDir>
#include <QFileDialog>
#include <QImage>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>

namespace
{
const QString accounts = QStringLiteral("org.freedesktop.Accounts");
const QString userIface = QStringLiteral("org.freedesktop.Accounts.User");

QDBusMessage userCall(const QString &path, const QString &method, const QVariantList &args)
{
    auto msg = QDBusMessage::createMethodCall(accounts, path, userIface, method);
    msg.setArguments(args);
    msg.setInteractiveAuthorizationAllowed(true); // polkit may ask for the password itself
    return msg;
}

QVariant userProp(const QString &path, const QString &name)
{
    return Sys::property(accounts, path, userIface, name, true);
}

QPixmap roundAvatar(const QString &file, const QString &fallbackName, int size, qreal dpr)
{
    QPixmap out(QSize(size, size) * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath circle;
    circle.addEllipse(QRectF(0, 0, size, size));
    p.setClipPath(circle);
    QImage img;
    if (!file.isEmpty() && img.load(file)) {
        p.drawImage(QRectF(0, 0, size, size), img.scaled(QSize(size, size) * dpr, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
    } else {
        QLinearGradient g(0, 0, 0, size);
        g.setColorAt(0, QColor(160, 160, 168));
        g.setColorAt(1, QColor(120, 120, 128));
        p.fillPath(circle, g);
        p.setPen(Qt::white);
        QFont f;
        f.setBold(true);
        f.setPixelSize(size * 4 / 10);
        p.setFont(f);
        p.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, fallbackName.left(1).toUpper());
    }
    return out;
}

QString accountType(int type)
{
    return type == 1 ? i18n("Admin") : i18n("Standard");
}
} // namespace

// Users & Accounts: your name, picture and password, plus the other accounts on this computer.
// Changes go through AccountsService; polkit asks for authentication when it's needed.
class UsersPage : public SettingsPage
{
public:
    explicit UsersPage(QWidget *parent)
        : SettingsPage(parent)
    {
        auto *hero = new QWidget;
        auto *hl = new QVBoxLayout(hero);
        hl->setContentsMargins(0, 8, 0, 8);
        hl->setSpacing(6);
        m_avatar = new QPushButton;
        m_avatar->setFlat(true);
        m_avatar->setCursor(Qt::PointingHandCursor);
        m_avatar->setIconSize(QSize(88, 88));
        m_avatar->setFixedSize(96, 96);
        m_avatar->setStyleSheet(QStringLiteral("QPushButton { border: none; background: transparent; }"));
        m_avatar->setToolTip(i18n("Change picture"));
        m_heroName = new QLabel;
        m_heroName->setObjectName(QStringLiteral("LiquidHeading"));
        QFont f = m_heroName->font();
        f.setPointSizeF(f.pointSizeF() * 1.4);
        f.setBold(true);
        m_heroName->setFont(f);
        m_heroType = Controls::secondaryLabel(QString());
        hl->addWidget(m_avatar, 0, Qt::AlignHCenter);
        hl->addWidget(m_heroName, 0, Qt::AlignHCenter);
        hl->addWidget(m_heroType, 0, Qt::AlignHCenter);
        addWidget(hero);
        connect(m_avatar, &QPushButton::clicked, this, &UsersPage::pickAvatar);

        Card *me = addCard();
        m_name = Controls::field();
        m_name->setMinimumWidth(220);
        me->addRow(i18n("Full name"), m_name);
        connect(m_name, &QLineEdit::editingFinished, this, [this]() {
            const QString name = m_name->text().trimmed();
            if (!name.isEmpty() && name != userProp(m_path, QStringLiteral("RealName")).toString()) {
                apply(userCall(m_path, QStringLiteral("SetRealName"), {name}));
            }
        });
        m_login = me->addInfo(i18n("Account name"), QString());
        m_home = me->addInfo(i18n("Home folder"), QString());
        auto *password = Controls::button(i18n("Change…"));
        me->addRow(i18n("Password"), password);
        connect(password, &QPushButton::clicked, this, []() {
            // passwd asks for the old and new password itself; this app never sees them.
            Sys::runInTerminal(QStringLiteral("passwd"));
        });
        m_autologin = me->addSwitch(i18n("Log in automatically"), i18n("Start the session at boot without asking for the password"));
        connect(m_autologin, &Switch::toggled, this, [this](bool on) {
            apply(userCall(m_path, QStringLiteral("SetAutomaticLogin"), {on}));
        });

        m_others = addCard(i18n("Other Users"));
        m_message = addFootnote(QString());
        addStretch();
    }

    void activated() override
    {
        const KUser user;
        if (m_path.isEmpty()) {
            auto msg = QDBusMessage::createMethodCall(accounts, QStringLiteral("/org/freedesktop/Accounts"), accounts, QStringLiteral("FindUserByName"));
            msg << user.loginName();
            const QDBusMessage reply = QDBusConnection::systemBus().call(msg, QDBus::Block, 2000);
            if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
                m_path = reply.arguments().constFirst().value<QDBusObjectPath>().path();
            }
        }
        const bool service = !m_path.isEmpty();
        const QString realName = service ? userProp(m_path, QStringLiteral("RealName")).toString() : user.property(KUser::FullName).toString();
        const QString icon = service ? userProp(m_path, QStringLiteral("IconFile")).toString() : user.faceIconPath();
        m_heroName->setText(realName.isEmpty() ? user.loginName() : realName);
        m_heroType->setText(service ? accountType(userProp(m_path, QStringLiteral("AccountType")).toInt()) : QString());
        m_avatar->setIcon(QIcon(roundAvatar(icon, m_heroName->text(), 88, devicePixelRatioF())));
        m_avatar->setEnabled(service);
        if (!m_name->hasFocus()) {
            m_name->setText(realName);
        }
        m_name->setEnabled(service);
        m_login->setText(user.loginName());
        m_home->setText(user.homeDir());
        m_autologin->setCheckedSilently(service && userProp(m_path, QStringLiteral("AutomaticLogin")).toBool());
        m_autologin->setEnabled(service);
        if (!service) {
            m_message->setText(i18n("AccountsService isn't running, so these settings can't be changed here."));
        }
        rebuildOthers(user.loginName());
    }

private:
    void rebuildOthers(const QString &me)
    {
        m_others->clear();
        auto msg = QDBusMessage::createMethodCall(accounts, QStringLiteral("/org/freedesktop/Accounts"), accounts, QStringLiteral("ListCachedUsers"));
        const QDBusMessage reply = QDBusConnection::systemBus().call(msg, QDBus::Block, 2000);
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const auto paths = qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().constFirst());
            for (const QDBusObjectPath &p : paths) {
                const QString login = userProp(p.path(), QStringLiteral("UserName")).toString();
                if (login == me || userProp(p.path(), QStringLiteral("SystemAccount")).toBool()) {
                    continue;
                }
                QString name = userProp(p.path(), QStringLiteral("RealName")).toString();
                Row *row = m_others->addRow(name.isEmpty() ? login : name, nullptr, accountType(userProp(p.path(), QStringLiteral("AccountType")).toInt()));
                auto *pic = new QLabel;
                pic->setPixmap(roundAvatar(userProp(p.path(), QStringLiteral("IconFile")).toString(), name.isEmpty() ? login : name, 28, devicePixelRatioF()));
                row->setLeading(pic);
            }
        }
        if (m_others->isEmpty()) {
            m_others->addRow(i18n("No other users"))->setEnabled(false);
        }
    }

    void pickAvatar()
    {
        const QString file = QFileDialog::getOpenFileName(this, i18n("Choose a Picture"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                                                          i18n("Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
        if (file.isEmpty()) {
            return;
        }
        QImage img(file);
        if (img.isNull()) {
            m_message->setText(i18n("That file isn't an image this app can read."));
            return;
        }
        // Centre-crop to a square, 512 px, like the KDE users module does.
        const int side = std::min(img.width(), img.height());
        img = img.copy((img.width() - side) / 2, (img.height() - side) / 2, side, side).scaled(512, 512, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        QDir().mkpath(dir);
        const QString out = dir + QStringLiteral("/avatar.png");
        if (!img.save(out, "PNG")) {
            m_message->setText(i18n("Couldn't prepare the picture."));
            return;
        }
        apply(userCall(m_path, QStringLiteral("SetIconFile"), {out}));
    }

    void apply(const QDBusMessage &msg)
    {
        m_message->clear();
        Sys::call(
            msg, this,
            [this](const QDBusMessage &reply) {
                if (reply.type() == QDBusMessage::ErrorMessage) {
                    m_message->setText(i18n("Couldn't save the change: %1", reply.errorMessage()));
                }
                activated();
                if (QWidget *header = window()->findChild<QWidget *>(QStringLiteral("LiquidAccountHeader"))) {
                    QMetaObject::invokeMethod(header, "reload");
                }
            },
            true);
    }

    QString m_path;
    QPushButton *m_avatar;
    QLabel *m_heroName;
    QLabel *m_heroType;
    QLineEdit *m_name;
    QLabel *m_login;
    QLabel *m_home;
    Switch *m_autologin;
    Card *m_others;
    QLabel *m_message;
};

LIQUID_SETTINGS_PAGE(UsersPage, [] {
    PageInfo i;
    i.id = QStringLiteral("users");
    i.name = i18n("Users & Accounts");
    i.icon = QStringLiteral("user-identity");
    i.tint = QColor(142, 142, 147);
    i.category = Category::Account;
    i.order = 0;
    i.keywords = {i18n("Password"), i18n("Picture"), i18n("Avatar"), i18n("Name"), i18n("Automatic login"), i18n("Users")};
    return i;
})
