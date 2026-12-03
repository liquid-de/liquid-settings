#pragma once

#include <QString>

// Small helpers of the Energy page, kept here so the tests can reach them.
namespace Energy
{
// "30 seconds", "5 minutes", "1 hour", "1 hour 30 minutes".
QString durationText(int seconds);
}
