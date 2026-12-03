#pragma once

#include <QString>
#include <QVariant>

// Edits the font rendering rules in the user's fontconfig file the way KDE's Fonts settings
// (KXftConfig) write them: one <match target="pattern"> per property with a single
// <edit mode="assign" name="…">. Only those blocks are touched; every other rule, comment and
// <dir> in the file is kept.
namespace FontConfigFile
{
// ~/.config/fontconfig/fonts.conf (or an existing ~/.fonts.conf, as KXftConfig prefers).
QString path();

// Returns `xml` with property `name` ("antialias", "hinting", "hintstyle", "rgba") set to
// `value`: a bool becomes <bool>, a string <const>. Empty or invalid input gives a new file.
QString setProperty(const QString &xml, const QString &name, const QVariant &value);

// The current value of `name`, or an invalid QVariant when the file doesn't set it.
QVariant property(const QString &xml, const QString &name);

// Reads, updates and atomically rewrites the file at `file`.
bool update(const QString &file, const QString &name, const QVariant &value);
}
