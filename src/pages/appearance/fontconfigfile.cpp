#include "fontconfigfile.h"

#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace
{
// The single <edit> of a KXftConfig-style <match target="pattern"> block, if it has exactly one.
QDomElement singleEdit(const QDomElement &match)
{
    QDomElement edit;
    for (QDomNode n = match.firstChild(); !n.isNull(); n = n.nextSibling()) {
        if (!n.isElement()) {
            continue; // comments and text
        }
        if (n.toElement().tagName() != QLatin1String("edit") || !edit.isNull()) {
            return {};
        }
        edit = n.toElement();
    }
    return edit;
}

QDomElement findEdit(const QDomDocument &doc, const QString &name)
{
    const QDomElement root = doc.documentElement();
    for (QDomElement m = root.firstChildElement(QStringLiteral("match")); !m.isNull(); m = m.nextSiblingElement(QStringLiteral("match"))) {
        if (m.attribute(QStringLiteral("target")) != QLatin1String("pattern")) {
            continue;
        }
        const QDomElement edit = singleEdit(m);
        if (!edit.isNull() && edit.attribute(QStringLiteral("name")) == name) {
            return edit;
        }
    }
    return {};
}

QDomDocument parse(const QString &xml)
{
    QDomDocument doc;
    if (xml.trimmed().isEmpty() || !doc.setContent(xml) || doc.documentElement().tagName() != QLatin1String("fontconfig")) {
        doc.setContent(QStringLiteral("<?xml version='1.0'?>\n<!DOCTYPE fontconfig SYSTEM 'urn:fontconfig:fonts.dtd'>\n<fontconfig/>\n"));
    }
    return doc;
}
} // namespace

namespace FontConfigFile
{
QString path()
{
    const QString legacy = QDir::homePath() + QStringLiteral("/.fonts.conf");
    if (QFileInfo::exists(legacy)) {
        return legacy;
    }
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/fontconfig/fonts.conf");
}

QVariant property(const QString &xml, const QString &name)
{
    const QDomDocument doc = parse(xml);
    const QDomElement value = findEdit(doc, name).firstChildElement();
    if (value.isNull()) {
        return {};
    }
    if (value.tagName() == QLatin1String("bool")) {
        return value.text().trimmed() == QLatin1String("true");
    }
    return value.text().trimmed();
}

QString setProperty(const QString &xml, const QString &name, const QVariant &value)
{
    QDomDocument doc = parse(xml);
    QDomElement edit = findEdit(doc, name);
    if (edit.isNull()) {
        QDomElement match = doc.createElement(QStringLiteral("match"));
        match.setAttribute(QStringLiteral("target"), QStringLiteral("pattern"));
        edit = doc.createElement(QStringLiteral("edit"));
        edit.setAttribute(QStringLiteral("mode"), QStringLiteral("assign"));
        edit.setAttribute(QStringLiteral("name"), name);
        match.appendChild(edit);
        doc.documentElement().appendChild(match);
    }
    while (!edit.firstChild().isNull()) {
        edit.removeChild(edit.firstChild());
    }
    const bool isBool = value.typeId() == QMetaType::Bool;
    QDomElement v = doc.createElement(isBool ? QStringLiteral("bool") : QStringLiteral("const"));
    v.appendChild(doc.createTextNode(isBool ? (value.toBool() ? QStringLiteral("true") : QStringLiteral("false")) : value.toString()));
    edit.appendChild(v);
    return doc.toString(1);
}

bool update(const QString &file, const QString &name, const QVariant &value)
{
    QString xml;
    if (QFile in(file); in.open(QIODevice::ReadOnly)) {
        xml = QString::fromUtf8(in.readAll());
    }
    const QString out = setProperty(xml, name, value);
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile save(file);
    if (!save.open(QIODevice::WriteOnly)) {
        return false;
    }
    save.write(out.toUtf8());
    return save.commit();
}
}
