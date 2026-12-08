#include "general.h"
#include "region.h"

#include "binding.h"
#include "controls.h"
#include "page.h"
#include "system.h"

#include <KLocalizedString>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QSet>
#include <QTime>
#include <QToolButton>

#include <unistd.h>

namespace Region
{
QStringList parseSupported(const QString &text)
{
    QStringList out;
    for (const QStringView line : QStringView(text).split(QLatin1Char('\n'))) {
        const auto parts = line.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() == 2 && parts.at(1) == QLatin1String("UTF-8") && !parts.at(0).startsWith(QLatin1Char('#'))) {
            out.append(parts.at(0).toString());
        }
    }
    return out;
}

QString generatedName(const QString &name)
{
    QString n = name;
    n.replace(QLatin1String(".UTF-8"), QLatin1String(".utf8"));
    return n;
}

QString code(const QString &name)
{
    QString n = name;
    n.remove(QLatin1String(".UTF-8"));
    return n;
}

QString label(const QString &name)
{
    const QLocale l(code(name));
    if (l.language() == QLocale::C) {
        return code(name);
    }
    QString out = QStringLiteral("%1 (%2)").arg(QLocale::territoryToString(l.territory()), QLocale::languageToString(l.language()));
    const int at = name.indexOf(QLatin1Char('@'));
    if (at > 0) {
        out += QLatin1Char(' ') + name.mid(at);
    }
    return out;
}

QString sample(const QString &name)
{
    const QLocale l(code(name));
    return QStringLiteral("%1 · %2 · %3 · %4")
        .arg(l.toString(QDate(2026, 12, 3), QLocale::ShortFormat), l.toString(QTime(14, 30), QLocale::ShortFormat), l.toString(1234567.89, 'f', 2),
             l.toCurrencyString(1234.5));
}

bool uses24h(const QString &name)
{
    return !QLocale(code(name)).timeFormat(QLocale::ShortFormat).contains(QLatin1Char('a'), Qt::CaseInsensitive);
}

QString timeLocaleFor(const QString &region, bool want24h, const QStringList &supported)
{
    if (uses24h(region) == want24h) {
        return region;
    }
    const QLocale r(code(region));
    if (r.language() == QLocale::English) {
        const QString preferred = want24h ? QStringLiteral("en_GB.UTF-8") : QStringLiteral("en_US.UTF-8");
        if (supported.contains(preferred)) {
            return preferred;
        }
    }
    QString first;
    for (const QString &s : supported) {
        const QLocale l(code(s));
        if (l.language() != r.language() || uses24h(s) != want24h) {
            continue;
        }
        if (l.territory() == r.territory()) {
            return s;
        }
        if (first.isEmpty()) {
            first = s;
        }
    }
    return first;
}

QString languageEnv(const QStringList &languages)
{
    QStringList out;
    bool stopped = false;
    for (const QString &l : languages) {
        out.append(l);
        if (!stopped && (l == QLatin1String("en") || l.startsWith(QLatin1String("en_")))) {
            out.append(QStringLiteral("C"));
            stopped = true;
        }
    }
    return out.join(QLatin1Char(':'));
}

QStringList parseLanguageEnv(const QString &value)
{
    QStringList out = value.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    out.removeAll(QStringLiteral("C"));
    return out;
}
}

namespace
{
const QString rc = QStringLiteral("plasma-localerc");

Cfg formatCfg(const QString &key)
{
    return Cfg{rc, QStringLiteral("Formats"), key, QString()};
}

Cfg languagesCfg()
{
    return Cfg{rc, QStringLiteral("Translations"), QStringLiteral("LANGUAGE"), QString()};
}

QStringList readSupported()
{
    QFile f(QStringLiteral("/usr/share/i18n/SUPPORTED"));
    return f.open(QIODevice::ReadOnly) ? Region::parseSupported(QString::fromUtf8(f.readAll())) : QStringList{};
}

// Languages the desktop is translated into (plus English, which needs no translation).
QStringList translations()
{
    QStringList out{QStringLiteral("en_US")};
    const QDir dir(QStringLiteral("/usr/share/locale"));
    for (const QString &d : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (QFile::exists(dir.filePath(d + QStringLiteral("/LC_MESSAGES/plasmashell.mo")))) {
            out.append(d);
        }
    }
    return out;
}

QString languageName(const QString &code)
{
    const QLocale l(code);
    QString name = l.nativeLanguageName();
    if (name.isEmpty() || l.language() == QLocale::C) {
        return code;
    }
    // "suomi" → "Suomi"; add the territory where the name alone doesn't tell variants apart.
    name[0] = name.at(0).toUpper();
    const QLocale plain(l.language());
    if (code.contains(QLatin1Char('_')) && l.territory() != plain.territory() && name == plain.nativeLanguageName()) {
        name += QStringLiteral(" (%1)").arg(l.nativeTerritoryName());
    }
    return name;
}
} // namespace

// General → Language & Region: preferred languages, region formats and the 24-hour clock,
// stored in plasma-localerc like KDE's Region & Language settings. Formats that aren't
// generated yet are installed with a small root helper through pkexec.
class LanguageRegionPage : public SettingsPage
{
public:
    explicit LanguageRegionPage(QWidget *parent)
        : SettingsPage(parent)
        , m_supported(readSupported())
    {
        refreshInstalled();

        m_languagesCard = addCard(i18n("Preferred Languages"), i18n("Apps and the desktop use the first language in the list that they're translated into."));

        Card *region = addCard(i18n("Region"), i18n("Sets how dates, times, numbers and money are written."));
        m_region = region->addPopup(i18n("Region"));
        fillLocales(m_region, false);
        m_sample = region->addInfo(i18n("Example"), QString());
        m_24h = region->addSwitch(i18n("24-hour time"));
        connect(m_region, &QComboBox::activated, this, [this](int i) {
            choose(QStringLiteral("LANG"), m_region->itemData(i).toString());
        });
        connect(m_24h, &Switch::toggled, this, &LanguageRegionPage::set24h);

        Card *formats = addCard(i18n("Formats"), i18n("Use another region's way of writing some things."));
        const QList<std::pair<QString, QString>> keys = {
            {QStringLiteral("LC_TIME"), i18n("Date and time")},
            {QStringLiteral("LC_NUMERIC"), i18n("Numbers")},
            {QStringLiteral("LC_MONETARY"), i18n("Currency")},
            {QStringLiteral("LC_MEASUREMENT"), i18n("Measurement units")},
            {QStringLiteral("LC_PAPER"), i18n("Paper size")},
        };
        for (const auto &[key, text] : keys) {
            auto *p = formats->addPopup(text);
            fillLocales(p, true);
            m_formats.insert(key, p);
            connect(p, &QComboBox::activated, this, [this, key, p](int i) {
                choose(key, p->itemData(i).toString());
            });
        }

        m_status = addFootnote(QString());
        m_status->hide();

        m_banner = addCard();
        auto *logout = Controls::button(i18n("Log Out…"));
        m_banner->addRow(i18n("Changes apply after you log out"), logout, i18n("Apps that are already open keep the old settings until then"));
        connect(logout, &QPushButton::clicked, this, []() {
            QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(QStringLiteral("org.kde.LogoutPrompt"), QStringLiteral("/LogoutPrompt"),
                                                                                   QStringLiteral("org.kde.LogoutPrompt"), QStringLiteral("promptLogout")));
        });
        m_banner->hide();
        addStretch();
        load();
    }

    void activated() override
    {
        if (!m_busy) {
            refreshInstalled();
            load();
        }
    }

private:
    QString lang() const
    {
        const QString v = formatCfg(QStringLiteral("LANG")).read().toString();
        return v.isEmpty() ? QString::fromLocal8Bit(qgetenv("LANG")) : v;
    }

    bool isInstalled(const QString &name) const
    {
        return m_installed.contains(Region::generatedName(name).toLower());
    }

    void refreshInstalled()
    {
        m_installed.clear();
        for (const QString &l : Sys::output(QStringLiteral("locale"), {QStringLiteral("-a")}).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            m_installed.insert(l.trimmed().toLower());
        }
    }

    void fillLocales(PopupButton *p, bool sameAsRegion)
    {
        p->setMaxVisibleItems(20);
        if (sameAsRegion) {
            p->addItem(i18n("Same as region"), QString());
        }
        QList<std::pair<QString, QString>> items;
        for (const QString &s : std::as_const(m_supported)) {
            items.append({QStringLiteral("%1 — %2").arg(Region::label(s), Region::code(s)), s});
        }
        std::sort(items.begin(), items.end());
        for (const auto &[text, name] : items) {
            p->addItem(text, name);
        }
    }

    void load()
    {
        const QString region = lang();
        m_region->setCurrentData(region, true);
        for (auto it = m_formats.cbegin(); it != m_formats.cend(); ++it) {
            it.value()->setCurrentData(formatCfg(it.key()).read().toString(), true);
        }
        const QString time = formatCfg(QStringLiteral("LC_TIME")).read().toString();
        m_24h->setCheckedSilently(Region::uses24h(time.isEmpty() ? region : time));
        m_sample->setText(Region::sample(region));

        m_languages = Region::parseLanguageEnv(languagesCfg().read().toString());
        if (m_languages.isEmpty()) {
            m_languages = {Region::code(region).section(QLatin1Char('@'), 0, 0)};
        }
        rebuildLanguages();
    }

    void rebuildLanguages()
    {
        m_languagesCard->clear();
        const auto toolButton = [](const QString &icon, const QString &tip) {
            auto *b = new QToolButton;
            b->setIcon(QIcon::fromTheme(icon));
            b->setToolTip(tip);
            b->setAutoRaise(true);
            return b;
        };
        for (int i = 0; i < m_languages.size(); ++i) {
            auto *up = toolButton(QStringLiteral("go-up-symbolic"), i18n("Move up"));
            auto *down = toolButton(QStringLiteral("go-down-symbolic"), i18n("Move down"));
            auto *remove = toolButton(QStringLiteral("list-remove-symbolic"), i18n("Remove"));
            up->setEnabled(i > 0);
            down->setEnabled(i < m_languages.size() - 1);
            remove->setEnabled(m_languages.size() > 1);
            m_languagesCard->addRow(languageName(m_languages.at(i)), Controls::hbox({up, down, remove}), i == 0 ? i18n("Primary") : QString());
            connect(up, &QToolButton::clicked, this, [this, i]() {
                m_languages.swapItemsAt(i, i - 1);
                saveLanguages();
            });
            connect(down, &QToolButton::clicked, this, [this, i]() {
                m_languages.swapItemsAt(i, i + 1);
                saveLanguages();
            });
            connect(remove, &QToolButton::clicked, this, [this, i]() {
                m_languages.removeAt(i);
                saveLanguages();
            });
        }
        auto *add = m_languagesCard->addPopup(i18n("Add a language"));
        add->addItem(i18n("Choose…"), QString());
        QList<std::pair<QString, QString>> items;
        for (const QString &code : translations()) {
            if (!m_languages.contains(code)) {
                items.append({languageName(code), code});
            }
        }
        std::sort(items.begin(), items.end());
        for (const auto &[text, code] : items) {
            add->addItem(text, code);
        }
        connect(add, &QComboBox::activated, this, [this, add](int i) {
            const QString code = add->itemData(i).toString();
            if (!code.isEmpty()) {
                m_languages.append(code);
                saveLanguages();
            }
        });
    }

    void saveLanguages()
    {
        languagesCfg().write(Region::languageEnv(m_languages));
        changed();
        // The buttons that called this are about to be deleted with the card's rows.
        QMetaObject::invokeMethod(this, &LanguageRegionPage::rebuildLanguages, Qt::QueuedConnection);
    }

    // Sets `key` to locale `value` ("" = same as region), installing the locale first if needed.
    void choose(const QString &key, const QString &value)
    {
        const Cfg cfg = formatCfg(key);
        if (m_busy || value == cfg.read().toString()) {
            load();
            return;
        }
        const auto commit = [this, cfg, value]() {
            if (value.isEmpty()) {
                cfg.reset();
            } else {
                cfg.write(value);
            }
            changed();
            load();
        };
        if (value.isEmpty() || isInstalled(value)) {
            commit();
            return;
        }
        install(value, commit);
    }

    void install(const QString &name, const std::function<void()> &done)
    {
        const QString helper = QStringLiteral(LOCALEGEN_HELPER);
        if (!QFile::exists(helper)) {
            showStatus(i18n("%1 isn't installed on this computer, and the helper that installs it (%2) is missing.", Region::code(name), helper));
            load();
            return;
        }
        m_busy = true;
        showStatus(i18n("Installing %1… This asks for an administrator password.", Region::code(name)));
        Sys::run(QStringLiteral("pkexec"), {helper, name}, this, [this, name, done](int code, const QString &, const QString &err) {
            m_busy = false;
            refreshInstalled();
            if (code == 0 && isInstalled(name)) {
                m_status->hide();
                done();
                return;
            }
            showStatus(code == 126 || code == 127 ? i18n("Not changed (authentication was cancelled).")
                                                  : i18n("Couldn't install %1: %2", Region::code(name), err.trimmed().section(QLatin1Char('\n'), -1)));
            load();
        });
    }

    void set24h(bool on)
    {
        const QString region = lang();
        const QString target = Region::timeLocaleFor(region, on, m_supported);
        if (target.isEmpty()) {
            showStatus(on ? i18n("%1 has no 24-hour clock format.", QLocale::languageToString(QLocale(Region::code(region)).language()))
                          : i18n("%1 has no 12-hour clock format.", QLocale::languageToString(QLocale(Region::code(region)).language())));
            load();
            return;
        }
        choose(QStringLiteral("LC_TIME"), target == region ? QString() : target);
    }

    void showStatus(const QString &text)
    {
        m_status->setText(text);
        m_status->show();
    }

    // The login screen and other users' tools read the language from AccountsService.
    void changed()
    {
        m_banner->show();
        QStringList locales;
        for (const QString &code : std::as_const(m_languages)) {
            const QString exact = code + QStringLiteral(".UTF-8");
            if (m_supported.contains(exact)) {
                locales.append(exact);
                continue;
            }
            for (const QString &s : std::as_const(m_supported)) {
                if (s.startsWith(code + QLatin1Char('_'))) {
                    locales.append(s);
                    break;
                }
            }
        }
        if (locales.isEmpty()) {
            locales.append(lang());
        }
        auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Accounts"), QStringLiteral("/org/freedesktop/Accounts/User%1").arg(getuid()),
                                                  QStringLiteral("org.freedesktop.Accounts.User"), QStringLiteral("SetLanguages"));
        msg << locales;
        QDBusConnection::systemBus().asyncCall(msg);
    }

    QStringList m_supported;
    QSet<QString> m_installed;
    QStringList m_languages;
    Card *m_languagesCard;
    PopupButton *m_region;
    QLabel *m_sample;
    Switch *m_24h;
    QMap<QString, PopupButton *> m_formats;
    QLabel *m_status;
    Card *m_banner;
    bool m_busy = false;
};

SettingsPage *createLanguageRegionPage(QWidget *parent)
{
    return new LanguageRegionPage(parent);
}
