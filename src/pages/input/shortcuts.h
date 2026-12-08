#pragma once

#include <QKeySequence>
#include <QList>
#include <QString>
#include <QStringList>

class SettingsPage;
class QWidget;

SettingsPage *createShortcutsPage(QWidget *parent);

// Helpers of the Keyboard Shortcuts page, here so the tests can reach them.
namespace Shortcuts
{
// One global shortcut action as kglobalaccel reports it.
struct Action {
    QString component;     // "kwin"
    QString componentName; // "KWin"
    QString id;            // "Window Quick Tile Left"
    QString name;          // "Quick Tile Window to the Left"
    QList<QKeySequence> keys;
    QList<QKeySequence> defaults;
};

// kglobalaccel's action id: component and action, unique and friendly names.
QStringList actionId(const Action &a);

// "Meta+Left" / "Meta+Left, Meta+Shift+A" in the platform's text; empty for none.
QString keysText(const QList<QKeySequence> &keys);

// The keys after recording `seq` as the main shortcut: replaces the first key and keeps any
// alternatives; an empty `seq` removes it.
QList<QKeySequence> withPrimary(QList<QKeySequence> keys, const QKeySequence &seq);

bool isDefault(const Action &a);

// Actions whose name, id, component or shortcut contains every word of `text` (case ignored).
QList<Action> filter(const QList<Action> &all, const QString &text);

// Display name for a component (a few raw ones get a readable name).
QString componentName(const QString &unique, const QString &friendly);

// KWin first, then the Plasma shell, then by name.
bool componentLess(const QString &uniqueA, const QString &nameA, const QString &uniqueB, const QString &nameB);
}
