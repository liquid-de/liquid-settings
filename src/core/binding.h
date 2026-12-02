#pragma once

#include <QString>
#include <QVariant>

#include <functional>

#include "liquidsettings_export.h"

class ColorDots;
class PopupButton;
class QLineEdit;
class SegmentedControl;
class Slider;
class Switch;
class ThumbnailPicker;

// A KConfig key. `group` may name nested groups with '/': "Containments/1/General".
struct LIQUIDSETTINGS_EXPORT Cfg {
    QString file;  // "kwinrc"
    QString group; // "Effect-liquidglass"
    QString key;   // "DodgeWindows"
    QVariant def;  // default; also fixes the value's type

    QVariant read() const;
    void write(const QVariant &value) const;
    void reset() const; // remove the key, back to default
    bool isSet() const;
};

// What to do after a write so the change takes effect.
using Reload = std::function<void()>;

namespace Reloads
{
LIQUIDSETTINGS_EXPORT Reload none();
LIQUIDSETTINGS_EXPORT Reload kwin();                           // KWin reconfigure
LIQUIDSETTINGS_EXPORT Reload effect(const QString &name);      // reconfigure one KWin effect
LIQUIDSETTINGS_EXPORT Reload globalSettings(int changeType);   // KGlobalSettings notifyChange
// Runs `r` at most once per `ms`, after the last call (for sliders).
LIQUIDSETTINGS_EXPORT Reload debounced(Reload r, int ms = 150);
}

// Two-way bindings: read the key now (never writing it), write it whenever the user
// changes the control, then call `reload`.
namespace Binding
{
LIQUIDSETTINGS_EXPORT void bind(Switch *s, const Cfg &cfg, Reload reload = {}, bool inverted = false);
// Stores slider value / scale (so a 0..100 slider can hold 0.0..1.0 with scale 100).
LIQUIDSETTINGS_EXPORT void bind(Slider *s, const Cfg &cfg, Reload reload = {}, double scale = 1.0);
// Stores the selected item's data.
LIQUIDSETTINGS_EXPORT void bind(PopupButton *p, const Cfg &cfg, Reload reload = {});
LIQUIDSETTINGS_EXPORT void bind(SegmentedControl *s, const Cfg &cfg, const QVariantList &values, Reload reload = {});
LIQUIDSETTINGS_EXPORT void bind(ThumbnailPicker *t, const Cfg &cfg, Reload reload = {}); // item data
LIQUIDSETTINGS_EXPORT void bind(QLineEdit *e, const Cfg &cfg, Reload reload = {});       // on editingFinished
}
