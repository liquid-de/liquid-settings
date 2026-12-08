#pragma once

#include <QString>
#include <QStringList>

// Locale helpers for Language & Region (pure functions, tested in regiontest).
namespace Region
{
// Locale names with the UTF-8 charset from /usr/share/i18n/SUPPORTED text, in file order:
// "en_GB.UTF-8", "aa_ER", "be_BY@latin", …
QStringList parseSupported(const QString &text);

// The name `locale -a` lists once it's generated: "en_GB.UTF-8" → "en_GB.utf8".
QString generatedName(const QString &name);

// "en_GB.UTF-8" → "en_GB"; "be_BY@latin" stays.
QString code(const QString &name);

// "United Kingdom (English)".
QString label(const QString &name);

// Date, time, number and currency written the locale's way.
QString sample(const QString &name);

// Whether the locale's short time format is 24-hour (no AM/PM).
bool uses24h(const QString &name);

// The LC_TIME locale that gives `region`'s language a 24-hour (or 12-hour) clock: `region`
// itself when it already does, en_GB / en_US for English, otherwise the first supported
// locale of the same language (same territory first). Empty when there is none.
QString timeLocaleFor(const QString &region, bool want24h, const QStringList &supported);

// The LANGUAGE value for a preferred-languages list. English is every program's built-in
// text, so few ship an en_US catalog: gettext would skip it and fall through to the next
// language, or to the region's language that Plasma appends at login. A "C" right after the
// first English entry stops the search there: {"en_US", "fi"} → "en_US:C:fi".
QString languageEnv(const QStringList &languages);

// The preferred-languages list in a LANGUAGE value, without the "C" stop: "en_US:C:fi" → {"en_US", "fi"}.
QStringList parseLanguageEnv(const QString &value);
}
