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
#include <QMessageBox>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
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

// Sub-page id of the Add User page; no account name can contain "+".
const QString addUserId = QStringLiteral("+add");

QString findUser(const QString &login)
{
    auto msg = QDBusMessage::createMethodCall(accounts, QStringLiteral("/org/freedesktop/Accounts"), accounts, QStringLiteral("FindUserByName"));
    msg << login;
    const QDBusMessage reply = QDBusConnection::systemBus().call(msg, QDBus::Block, 2000);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        return reply.arguments().constFirst().value<QDBusObjectPath>().path();
    }
    return {};
}

// What useradd accepts by default, and what is safe to pass to a shell.
bool validLogin(const QString &login)
{
    static const QRegularExpression re(QStringLiteral("^[a-z_][a-z0-9_-]{0,31}$"));
    return re.match(login).hasMatch();
}

// Someone else's regular account: what the Other Users list shows, so not yourself, root or a
// system account. Sub-pages can be opened by path ("liquid-settings users/<name>").
bool isOtherUser(const QString &login)
{
    if (!validLogin(login) || login == KUser().loginName()) {
        return false;
    }
    const QString path = findUser(login);
    return !path.isEmpty() && !userProp(path, QStringLiteral("SystemAccount")).toBool();
}

// "Jöhn Appleseed" → "johnappleseed", like macOS does.
QString suggestLogin(const QString &fullName)
{
    QString out;
    for (const QChar c : fullName.normalized(QString::NormalizationForm_KD).toLower()) {
        if ((c >= QLatin1Char('a') && c <= QLatin1Char('z')) || (c >= QLatin1Char('0') && c <= QLatin1Char('9'))) {
            out += c;
        }
    }
    while (!out.isEmpty() && out.front().isDigit()) {
        out.remove(0, 1);
    }
    return out.left(32);
}

} // namespace

// Reports a finished AccountsService call in `message`; true when it succeeded.
static bool reportReply(const QDBusMessage &reply, QLabel *message)
{
    if (reply.type() != QDBusMessage::ErrorMessage) {
        return true;
    }
    // Cancelling the polkit prompt isn't worth a message.
    if (reply.errorName() != QLatin1String("org.freedesktop.Accounts.Error.PermissionDenied")) {
        message->setText(i18n("Couldn't save the change: %1", reply.errorMessage()));
    }
    return false;
}

static PopupButton *addTypePopup(Card *card)
{
    PopupButton *popup = card->addPopup(i18n("Account type"), i18n("Admins can change settings for everyone and install software"));
    popup->addItem(i18n("Standard"), 0);
    popup->addItem(i18n("Admin"), 1);
    return popup;
}

// Another account on this computer: type, password reset, delete.
class UserDetailsPage : public SettingsPage
{
public:
    UserDetailsPage(const QString &login, QWidget *parent)
        : SettingsPage(parent)
        , m_login(login)
    {
        m_hero = new QLabel;
        m_hero->setAlignment(Qt::AlignHCenter);
        addWidget(m_hero);

        Card *card = addCard();
        m_name = card->addInfo(i18n("Full name"), QString());
        card->addInfo(i18n("Account name"), login);
        m_home = card->addInfo(i18n("Home folder"), QString());
        m_type = addTypePopup(card);
        connect(m_type, &PopupButton::activated, this, [this]() {
            apply(userCall(m_path, QStringLiteral("SetAccountType"), {m_type->currentData().toInt()}));
        });
        auto *password = Controls::button(i18n("Reset…"));
        card->addRow(i18n("Password"), password, i18n("Set a new password without knowing the old one"));
        connect(password, &QPushButton::clicked, this, [this]() {
            // validLogin() was checked before this page was made, so the name is shell-safe.
            Sys::runInTerminal(QStringLiteral("pkexec passwd ") + m_login);
        });

        m_delete = Controls::button(i18n("Delete User…"));
        auto *row = Controls::hbox({m_delete});
        static_cast<QBoxLayout *>(row->layout())->insertStretch(0);
        addWidget(row);
        connect(m_delete, &QPushButton::clicked, this, &UserDetailsPage::deleteUser);

        m_message = addFootnote(QString());
        addStretch();
    }

    void activated() override
    {
        m_path = findUser(m_login);
        const bool exists = !m_path.isEmpty();
        const QString realName = exists ? userProp(m_path, QStringLiteral("RealName")).toString() : QString();
        const QString shown = realName.isEmpty() ? m_login : realName;
        setTitle(shown);
        m_hero->setPixmap(roundAvatar(exists ? userProp(m_path, QStringLiteral("IconFile")).toString() : QString(), shown, 88, devicePixelRatioF()));
        m_name->setText(realName);
        m_home->setText(exists ? userProp(m_path, QStringLiteral("HomeDirectory")).toString() : QString());
        m_type->setCurrentData(exists ? userProp(m_path, QStringLiteral("AccountType")).toInt() : 0);
        m_type->setEnabled(exists);
        m_delete->setEnabled(exists);
        m_message->setText(exists ? QString() : i18n("This user no longer exists."));
    }

private:
    void deleteUser()
    {
        QMessageBox box(QMessageBox::Warning, i18n("Delete User"),
                        i18n("Delete the account “%1”?", title()), QMessageBox::NoButton, this);
        box.setInformativeText(i18n("Deleting the home folder removes all of this user's files. This can't be undone."));
        QPushButton *withFiles = box.addButton(i18n("Delete Home Folder"), QMessageBox::DestructiveRole);
        QPushButton *keepFiles = box.addButton(i18n("Keep Home Folder"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != withFiles && box.clickedButton() != keepFiles) {
            return;
        }
        const qint64 uid = userProp(m_path, QStringLiteral("Uid")).toLongLong();
        auto msg = QDBusMessage::createMethodCall(accounts, QStringLiteral("/org/freedesktop/Accounts"), accounts, QStringLiteral("DeleteUser"));
        msg << uid << (box.clickedButton() == withFiles);
        msg.setInteractiveAuthorizationAllowed(true);
        m_message->clear();
        Sys::call(
            msg, this,
            [this](const QDBusMessage &reply) {
                if (reportReply(reply, m_message)) {
                    Q_EMIT navigateRequested(path().section(QLatin1Char('/'), 0, 0));
                }
            },
            true);
    }

    void apply(const QDBusMessage &msg)
    {
        m_message->clear();
        Sys::call(
            msg, this,
            [this](const QDBusMessage &reply) {
                reportReply(reply, m_message);
                activated();
            },
            true);
    }

    QString m_login;
    QString m_path;
    QLabel *m_hero;
    QLabel *m_name;
    QLabel *m_home;
    PopupButton *m_type;
    QPushButton *m_delete;
    QLabel *m_message;
};

// Add User: name, account name and type. The password is set with passwd afterwards, so
// this app never sees it.
class NewUserPage : public SettingsPage
{
public:
    explicit NewUserPage(QWidget *parent)
        : SettingsPage(parent)
    {
        setTitle(i18n("Add User"));
        Card *card = addCard();
        m_fullName = Controls::field();
        m_fullName->setMinimumWidth(220);
        card->addRow(i18n("Full name"), m_fullName);
        m_login = Controls::field();
        m_login->setMinimumWidth(220);
        card->addRow(i18n("Account name"), m_login, i18n("Used for the home folder; can't be changed later"));
        m_type = addTypePopup(card);

        connect(m_fullName, &QLineEdit::textEdited, this, [this](const QString &text) {
            if (!m_loginEdited) {
                m_login->setText(suggestLogin(text));
            }
            validate();
        });
        connect(m_login, &QLineEdit::textEdited, this, [this]() {
            m_loginEdited = !m_login->text().isEmpty();
            validate();
        });

        m_create = Controls::button(i18n("Create User"), nullptr, true);
        auto *row = Controls::hbox({m_create});
        static_cast<QBoxLayout *>(row->layout())->insertStretch(0);
        addWidget(row);
        connect(m_create, &QPushButton::clicked, this, &NewUserPage::create);

        m_message = addFootnote(QString());
        addStretch();
    }

    void activated() override
    {
        // A fresh form each time, not the last user's details.
        m_fullName->clear();
        m_login->clear();
        m_loginEdited = false;
        m_type->setCurrentData(0);
        m_message->clear();
        validate();
        m_fullName->setFocus();
    }

private:
    void validate()
    {
        const QString login = m_login->text();
        QString problem;
        if (!login.isEmpty() && !validLogin(login)) {
            problem = i18n("Account names use lower-case letters, digits, “-” and “_”, start with a letter and are at most 32 characters.");
        } else if (!login.isEmpty() && KUser(login).isValid()) {
            problem = i18n("There's already an account named “%1”.", login);
        } else if (!login.isEmpty() && KUserGroup(login).isValid()) {
            // useradd makes a group named like the account and refuses if it exists.
            problem = i18n("There's already a group named “%1”; choose another account name.", login);
        }
        m_message->setText(problem);
        m_create->setEnabled(problem.isEmpty() && !login.isEmpty() && !m_busy);
    }

    void create()
    {
        const QString login = m_login->text();
        const QString fullName = m_fullName->text().trimmed();
        auto msg = QDBusMessage::createMethodCall(accounts, QStringLiteral("/org/freedesktop/Accounts"), accounts, QStringLiteral("CreateUser"));
        msg << login << fullName << m_type->currentData().toInt();
        msg.setInteractiveAuthorizationAllowed(true);
        m_busy = true;
        validate();
        Sys::call(
            msg, this,
            [this, login](const QDBusMessage &reply) {
                m_busy = false;
                if (!reportReply(reply, m_message)) {
                    validate();
                    return;
                }
                // New accounts are locked until they have a password.
                Sys::runInTerminal(QStringLiteral("pkexec passwd ") + login);
                Q_EMIT navigateRequested(path().section(QLatin1Char('/'), 0, 0) + QLatin1Char('/') + login);
            },
            true);
    }

    QLineEdit *m_fullName;
    QLineEdit *m_login;
    PopupButton *m_type;
    QPushButton *m_create;
    QLabel *m_message;
    bool m_loginEdited = false;
    bool m_busy = false;
};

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
        auto *add = Controls::button(i18n("Add User…"));
        auto *addRow = Controls::hbox({add});
        static_cast<QBoxLayout *>(addRow->layout())->insertStretch(0);
        addWidget(addRow);
        connect(add, &QPushButton::clicked, this, [this]() {
            openSubPage(addUserId);
        });
        m_message = addFootnote(QString());
        addStretch();
    }

    void activated() override
    {
        const KUser user;
        if (m_path.isEmpty()) {
            m_path = findUser(user.loginName());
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

    SettingsPage *createSubPage(const QString &id) override
    {
        if (id == addUserId) {
            return new NewUserPage(this);
        }
        if (isOtherUser(id)) {
            return new UserDetailsPage(id, this);
        }
        return nullptr;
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
                if (validLogin(login)) {
                    row->setNavigation(true);
                    connect(row, &Row::clicked, this, [this, login]() {
                        openSubPage(login);
                    });
                }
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
    i.keywords = {i18n("Password"), i18n("Picture"), i18n("Avatar"), i18n("Name"), i18n("Automatic login"), i18n("Users"), i18n("Add user"), i18n("Delete user"), i18n("Admin")};
    return i;
})
