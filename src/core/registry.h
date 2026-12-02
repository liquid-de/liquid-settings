#pragma once

#include "page.h"

#include "liquidsettings_export.h"

class KPluginMetaData;

// All sections: the in-tree ones (registered statically with LIQUID_SETTINGS_PAGE) plus
// plugins found in <plugindir>/liquidsettings and $LIQUID_SETTINGS_PLUGIN_PATH.
class LIQUIDSETTINGS_EXPORT PageRegistry
{
public:
    static bool add(const PageInfo &info);

    // Scans for plugin pages (once). A plugin with the id of an in-tree page replaces it.
    static void loadPlugins();
    static PageInfo fromMetaData(const KPluginMetaData &md, QString *error = nullptr);

    // Available pages, in sidebar order.
    static QList<PageInfo> pages();
    static QList<PageInfo> allPages(); // including unavailable ones
    static const PageInfo *page(const QString &id);

    struct Match {
        QString path;  // "appearance" or "general/about"
        QString pageId;
        QString label; // what matched, for highlighting
        int score = 0;
    };
    // Best matches first. Searches names, keywords and sub-pages.
    static QList<Match> search(const QString &text);

    static QString categoryName(Category c);

    // Tests: forget everything plugin-loaded.
    static void resetPlugins();
};

#define LIQUID_SETTINGS_CONCAT_(a, b) a##b
#define LIQUID_SETTINGS_CONCAT(a, b) LIQUID_SETTINGS_CONCAT_(a, b)

// Registers an in-tree page. Use at namespace scope in the page's .cpp:
//   LIQUID_SETTINGS_PAGE(AppearancePage, [] { PageInfo i; i.id = ...; return i; })
// The create function is filled in from the class.
#define LIQUID_SETTINGS_PAGE(Class, ...)                                                                                   \
    static const bool LIQUID_SETTINGS_CONCAT(liquidSettingsRegistered_, Class) = [] {                                             \
        PageInfo info = (__VA_ARGS__)();                                                                                            \
        info.create = [](QWidget *parent) -> SettingsPage * {                                                                     \
            return new Class(parent);                                                                                              \
        };                                                                                                                         \
        return PageRegistry::add(info);                                                                                            \
    }();
