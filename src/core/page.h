#pragma once

#include <QColor>
#include <QPointer>
#include <QScrollArea>

#include <functional>

#include "liquidsettings_export.h"

class Card;
class QLabel;
class QVBoxLayout;
class SettingsPage;

// Sidebar groups, in the order they appear (macOS System Settings order).
enum class Category {
    Account,
    Connectivity,
    Notifications,
    System,
    Desktop,
    Windows,
    Input,
    Other,
};

// A page reachable inside another page ("general/about"). Listed so search can find it
// and so the parent can draw its navigation rows without hard-coding them.
struct SubPageInfo {
    QString id;
    QString name;
    QString icon;
    QColor tint;
    QStringList keywords;
};

// Everything the window needs to know about a section without creating it.
struct LIQUIDSETTINGS_EXPORT PageInfo {
    QString id;            // "appearance": used on the command line, over D-Bus and in config
    QString name;          // translated
    QString icon;          // theme icon, drawn white on a rounded tile of `tint`
    QColor tint;
    Category category = Category::Other;
    int order = 100;       // position inside its category
    QStringList keywords;  // extra search words (translated)
    QList<SubPageInfo> subPages;
    std::function<bool()> available;                 // empty = always
    std::function<SettingsPage *(QWidget *)> create; // the page itself
    QString pluginFile;                              // set for plugin pages

    bool isAvailable() const { return !available || available(); }
};

// Base class of every section and sub-page: a scroll area holding a column of cards,
// scrolling underneath the window's glass toolbar. Settings apply immediately.
class LIQUIDSETTINGS_EXPORT SettingsPage : public QScrollArea
{
    Q_OBJECT
public:
    explicit SettingsPage(QWidget *parent = nullptr);

    // Title shown in the toolbar. Top-level pages default to their PageInfo name.
    QString title() const { return m_title; }
    void setTitle(const QString &title);

    // "appearance" or "general/about"; set by the window.
    QString path() const { return m_path; }
    void setPath(const QString &path) { m_path = path; }

    // Sub-pages: override to create one by id; openSubPage() asks the window to show it.
    virtual SettingsPage *createSubPage(const QString &id);
    void openSubPage(const QString &id);

    // Building blocks.
    QVBoxLayout *body() const { return m_body; }
    Card *addCard(const QString &heading = {}, const QString &footnote = {});
    QLabel *addHeading(const QString &text);
    QLabel *addFootnote(const QString &text);
    // Big header: icon tile + title + description (top of most macOS panes).
    void addHero(const QString &icon, const QColor &tint, const QString &title, const QString &text);
    void addWidget(QWidget *w);
    void addStretch();

    // Space above the content for the window's toolbar.
    void setTopInset(int px);

    // Search: scroll to the first row whose text matches and flash it.
    bool highlight(const QString &text);

    // Called each time the page is shown (refresh live state cheaply here).
    virtual void activated() {}

    // Runs a named action (`liquid-settings <page> --action <name>`), e.g. "update" on
    // general/software-update. Returns false when the page has no such action.
    virtual bool runAction(const QString &action)
    {
        Q_UNUSED(action);
        return false;
    }

Q_SIGNALS:
    void titleChanged(const QString &title);
    void navigateRequested(const QString &path);
    void scrolled();

private:
    QString m_title;
    QString m_path;
    QWidget *m_inner = nullptr;
    QVBoxLayout *m_body = nullptr;
    int m_topInset = 0;
};
