#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>

#include "liquidsettings_export.h"

namespace Icons
{
// Monochrome rendering of a themed icon in the given colour (Finder-style symbols).
LIQUIDSETTINGS_EXPORT QPixmap tinted(const QString &name, const QColor &color, int size, qreal dpr);
LIQUIDSETTINGS_EXPORT QPixmap tinted(const QIcon &icon, const QColor &color, int size, qreal dpr);
// Monochrome glyph for `name` (with or without "-symbolic"): Breeze's 22/24/16 px action
// icons first, since they are always single-colour outlines and are installed with Plasma,
// whatever icon theme is active. Falls back to the active theme.
LIQUIDSETTINGS_EXPORT QIcon glyph(const QString &name);
// First icon name in the list that exists in the theme.
LIQUIDSETTINGS_EXPORT QIcon firstOf(const QStringList &names);
}
