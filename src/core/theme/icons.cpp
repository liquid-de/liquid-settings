#include "icons.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QPainter>
#include <QStandardPaths>

namespace Icons
{
QPixmap tinted(const QIcon &icon, const QColor &color, int size, qreal dpr)
{
    QPixmap pm = icon.pixmap(QSize(size, size), dpr);
    if (pm.isNull()) {
        return pm;
    }
    QPixmap out(pm.size());
    out.setDevicePixelRatio(pm.devicePixelRatio());
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.drawPixmap(0, 0, pm);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(QRect(QPoint(0, 0), pm.size()), color);
    return out;
}

QPixmap tinted(const QString &name, const QColor &color, int size, qreal dpr)
{
    return tinted(QIcon::fromTheme(name), color, size, dpr);
}

QIcon firstOf(const QStringList &names)
{
    for (const QString &n : names) {
        if (QIcon::hasThemeIcon(n)) {
            return QIcon::fromTheme(n);
        }
    }
    return names.isEmpty() ? QIcon() : QIcon::fromTheme(names.constFirst());
}

QIcon glyph(const QString &rawName)
{
    static QHash<QString, QIcon> cache;
    if (auto it = cache.constFind(rawName); it != cache.constEnd()) {
        return it.value();
    }
    QString name = rawName;
    if (name.endsWith(QLatin1String("-symbolic"))) {
        name.chop(9);
    }
    QIcon icon;
    static const QStringList contexts{QStringLiteral("actions"), QStringLiteral("devices"), QStringLiteral("status"), QStringLiteral("places"),
                                      QStringLiteral("applets"), QStringLiteral("apps"), QStringLiteral("categories")};
    static const QStringList bases = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("icons/breeze"), QStandardPaths::LocateDirectory);
    for (const QString &base : bases) {
        for (const char *size : {"22", "24", "16"}) {
            for (const QString &ctx : contexts) {
                for (const QString &n : QStringList{name, name + QStringLiteral("-symbolic")}) {
                    const QString path = base + QLatin1Char('/') + ctx + QLatin1Char('/') + QLatin1String(size) + QLatin1Char('/') + n + QStringLiteral(".svg");
                    if (QFile::exists(path)) {
                        icon = QIcon(path);
                        break;
                    }
                }
                if (!icon.isNull()) {
                    break;
                }
            }
            if (!icon.isNull()) {
                break;
            }
        }
        if (!icon.isNull()) {
            break;
        }
    }
    if (icon.isNull()) {
        icon = QIcon::fromTheme(rawName, QIcon::fromTheme(name));
    }
    cache.insert(rawName, icon);
    return icon;
}

static QString tileGlyphPath(const QString &rawName)
{
    QString name = rawName;
    if (name.endsWith(QLatin1String("-symbolic"))) {
        name.chop(9);
    }
    const QString path = QStringLiteral(":/liquidsettings/glyphs/") + name + QStringLiteral(".svg");
    return QFile::exists(path) ? path : QString();
}

bool hasTileGlyph(const QString &name)
{
    return !tileGlyphPath(name).isEmpty();
}

QIcon tileGlyph(const QString &rawName)
{
    const QString path = tileGlyphPath(rawName);
    return path.isEmpty() ? glyph(rawName) : QIcon(path);
}
}
