#pragma once

class SettingsPage;
class QWidget;

// General's sub-pages (each in its own file).
SettingsPage *createAboutPage(QWidget *parent);
SettingsPage *createSoftwareUpdatePage(QWidget *parent);
SettingsPage *createLoginItemsPage(QWidget *parent);
SettingsPage *createDefaultAppsPage(QWidget *parent);
SettingsPage *createBootSplashPage(QWidget *parent);
SettingsPage *createDateTimePage(QWidget *parent);
SettingsPage *createLanguageRegionPage(QWidget *parent);
SettingsPage *createStoragePage(QWidget *parent);
