#include "registry.h"

#include <KLocalizedString>
#include <KPluginFactory>
#include <KPluginMetaData>

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace
{
struct Store {
    QList<PageInfo> builtin;
    QList<PageInfo> plugins;
    bool pluginsLoaded = false;
};

Store &store()
{
    static Store s;
    return s;
}

Category categoryFromString(const QString &s)
{
    static const QHash<QString, Category> map{
        {QStringLiteral("account"), Category::Account},
        {QStringLiteral("connectivity"), Category::Connectivity},
        {QStringLiteral("notifications"), Category::Notifications},
        {QStringLiteral("system"), Category::System},
        {QStringLiteral("desktop"), Category::Desktop},
        {QStringLiteral("windows"), Category::Windows},
        {QStringLiteral("input"), Category::Input},
    };
    return map.value(s.toLower(), Category::Other);
}

QStringList toStringList(const QJsonValue &v)
{
    QStringList out;
    if (v.isArray()) {
        for (const QJsonValue &e : v.toArray()) {
            out << e.toString();
        }
    } else if (v.isString()) {
        out = v.toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (QString &s : out) {
            s = s.trimmed();
        }
    }
    return out;
}

// Scores how well `text` matches `candidate`: 0 = no match.
int score(const QString &candidate, const QString &text)
{
    if (candidate.isEmpty()) {
        return 0;
    }
    if (candidate.compare(text, Qt::CaseInsensitive) == 0) {
        return 100;
    }
    if (candidate.startsWith(text, Qt::CaseInsensitive)) {
        return 80;
    }
    // Word start.
    const QStringList words = candidate.split(QRegularExpression(QStringLiteral("[\\s&/,-]+")), Qt::SkipEmptyParts);
    for (const QString &w : words) {
        if (w.startsWith(text, Qt::CaseInsensitive)) {
            return 60;
        }
    }
    return candidate.contains(text, Qt::CaseInsensitive) ? 30 : 0;
}
} // namespace

bool PageRegistry::add(const PageInfo &info)
{
    store().builtin.append(info);
    return true;
}

PageInfo PageRegistry::fromMetaData(const KPluginMetaData &md, QString *error)
{
    PageInfo info;
    const QJsonObject root = md.rawData();
    const QJsonObject o = root.value(QStringLiteral("LiquidSettings")).toObject();
    info.id = o.value(QStringLiteral("Id")).toString(md.pluginId());
    info.name = md.name().isEmpty() ? o.value(QStringLiteral("Name")).toString() : md.name();
    info.icon = o.value(QStringLiteral("Icon")).toString(md.iconName());
    info.tint = QColor(o.value(QStringLiteral("Tint")).toString(QStringLiteral("#8e8e93")));
    info.category = categoryFromString(o.value(QStringLiteral("Category")).toString());
    info.order = o.value(QStringLiteral("Order")).toInt(100);
    info.keywords = toStringList(o.value(QStringLiteral("Keywords")));
    for (const QJsonValue &v : o.value(QStringLiteral("SubPages")).toArray()) {
        const QJsonObject s = v.toObject();
        info.subPages.append({s.value(QStringLiteral("Id")).toString(),
                              s.value(QStringLiteral("Name")).toString(),
                              s.value(QStringLiteral("Icon")).toString(),
                              QColor(s.value(QStringLiteral("Tint")).toString()),
                              toStringList(s.value(QStringLiteral("Keywords")))});
    }
    info.pluginFile = md.fileName();
    info.create = [md](QWidget *parent) -> SettingsPage * {
        auto result = KPluginFactory::instantiatePlugin<SettingsPage>(md, parent);
        if (!result) {
            qWarning("liquid-settings: cannot load plugin %s: %s", qPrintable(md.fileName()), qPrintable(result.errorText));
            return nullptr;
        }
        return result.plugin;
    };
    if (error && (info.id.isEmpty() || info.name.isEmpty())) {
        *error = QStringLiteral("%1: plugin metadata needs an Id and a Name").arg(md.fileName());
    }
    return info;
}

void PageRegistry::loadPlugins()
{
    Store &s = store();
    if (s.pluginsLoaded) {
        return;
    }
    s.pluginsLoaded = true;
    QList<KPluginMetaData> found = KPluginMetaData::findPlugins(QStringLiteral("liquidsettings"));
    const QStringList extra = qEnvironmentVariable("LIQUID_SETTINGS_PLUGIN_PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts);
    for (const QString &dir : extra) {
        const QDir d(dir);
        for (const QString &file : d.entryList({QStringLiteral("*.so")}, QDir::Files)) {
            const KPluginMetaData md(d.absoluteFilePath(file));
            if (md.isValid()) {
                found.prepend(md); // dev builds take precedence over installed copies
            }
        }
    }
    QSet<QString> seen;
    for (const KPluginMetaData &md : std::as_const(found)) {
        QString error;
        PageInfo info = fromMetaData(md, &error);
        if (!error.isEmpty()) {
            qWarning("liquid-settings: %s", qPrintable(error));
            continue;
        }
        if (seen.contains(info.id)) {
            continue;
        }
        seen.insert(info.id);
        s.plugins.append(info);
    }
}

void PageRegistry::resetPlugins()
{
    store().plugins.clear();
    store().pluginsLoaded = false;
}

QList<PageInfo> PageRegistry::allPages()
{
    const Store &s = store();
    QList<PageInfo> out = s.plugins;
    for (const PageInfo &b : s.builtin) {
        const bool overridden = std::any_of(s.plugins.begin(), s.plugins.end(), [&b](const PageInfo &p) {
            return p.id == b.id;
        });
        if (!overridden) {
            out.append(b);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const PageInfo &a, const PageInfo &b) {
        if (a.category != b.category) {
            return int(a.category) < int(b.category);
        }
        if (a.order != b.order) {
            return a.order < b.order;
        }
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return out;
}

QList<PageInfo> PageRegistry::pages()
{
    QList<PageInfo> out;
    for (const PageInfo &p : allPages()) {
        if (p.isAvailable()) {
            out.append(p);
        }
    }
    return out;
}

const PageInfo *PageRegistry::page(const QString &id)
{
    const Store &s = store();
    for (const PageInfo &p : s.plugins) {
        if (p.id == id) {
            return &p;
        }
    }
    for (const PageInfo &p : s.builtin) {
        if (p.id == id) {
            return &p;
        }
    }
    return nullptr;
}

QList<PageRegistry::Match> PageRegistry::search(const QString &rawText)
{
    const QString text = rawText.trimmed();
    QList<Match> out;
    if (text.isEmpty()) {
        return out;
    }
    for (const PageInfo &p : pages()) {
        Match best{p.id, p.id, p.name, score(p.name, text) + 10};
        if (best.score == 10) {
            best.score = 0;
        }
        for (const QString &k : p.keywords) {
            const int s = score(k, text);
            if (s > best.score) {
                best = {p.id, p.id, k, s};
            }
        }
        for (const SubPageInfo &sp : p.subPages) {
            const QString path = p.id + QLatin1Char('/') + sp.id;
            int s = score(sp.name, text) + 5;
            QString label = sp.name;
            if (s == 5) {
                s = 0;
            }
            for (const QString &k : sp.keywords) {
                const int ks = score(k, text);
                if (ks > s) {
                    s = ks;
                    label = k;
                }
            }
            if (s > best.score) {
                best = {path, p.id, label, s};
            }
        }
        if (best.score > 0) {
            out.append(best);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Match &a, const Match &b) {
        return a.score > b.score;
    });
    return out;
}

QString PageRegistry::categoryName(Category c)
{
    switch (c) {
    case Category::Account:
        return i18n("Account");
    case Category::Connectivity:
        return i18n("Connectivity");
    case Category::Notifications:
        return i18n("Notifications");
    case Category::System:
        return i18n("System");
    case Category::Desktop:
        return i18n("Desktop");
    case Category::Windows:
        return i18n("Windows");
    case Category::Input:
        return i18n("Input");
    case Category::Other:
        break;
    }
    return i18n("Other");
}
