#pragma once

#include <QString>

// Text helpers of the Date & Time page, here so the tests can reach them.
namespace DateTimeText
{
// "UTC", "UTC+2", "UTC+5:30", "UTC−3" (with a real minus sign).
QString utcOffset(int seconds);
// "Europe/Helsinki" at +7200 s → "Helsinki, Europe (UTC+2)"; "America/Argentina/Salta" →
// "Salta, America/Argentina (UTC−3)"; "UTC" stays "UTC".
QString zoneLabel(const QString &ianaId, int offsetSeconds);
}
