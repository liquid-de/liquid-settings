#pragma once

#include <QHash>
#include <QMainWindow>
#include <QPointer>

class AccountHeader;
class FramelessHelper;
class PillButton;
class QAction;
class QLineEdit;
class QStackedWidget;
class RootFrame;
class SearchArea;
class SettingsPage;
class Sidebar;
class SidebarHandle;
class SidebarPanel;
class ToolbarArea;
class WindowButtons;

// The settings window: frameless, translucent sidebar (account, search, sections) on the
// left, the current page on the right under a glass toolbar with back/forward and title.
class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // "appearance", "general/about". Unknown sub-pages fall back to their page.
    // Returns false when the path names no page.
    bool navigate(const QString &path, const QString &highlight = {}, bool record = true);
    QString currentPath() const;
    SettingsPage *currentPage() const;
    SettingsPage *pageFor(const QString &path); // created on demand

    bool canGoBack() const { return m_historyIndex > 0; }
    bool canGoForward() const { return m_historyIndex + 1 < m_history.size(); }
    void goBack();
    void goForward();

    void setSearchText(const QString &text);
    QLineEdit *searchField() const { return m_search; }
    Sidebar *sidebar() const { return m_sidebar; }

protected:
    void showEvent(QShowEvent *e) override;
    void changeEvent(QEvent *e) override;
    void closeEvent(QCloseEvent *e) override;

private:
    void buildUi();
    void layoutChrome();
    void updateToolbarInset();
    void updateNavButtons();
    void showPage(SettingsPage *page);
    void onSearchChanged(const QString &text);
    void openSearchResult(const QString &pageId);

    FramelessHelper *m_frameless = nullptr;
    RootFrame *m_root = nullptr;
    SidebarPanel *m_sidebarPanel = nullptr;
    SidebarHandle *m_sidebarHandle = nullptr;
    WindowButtons *m_windowButtons = nullptr;
    AccountHeader *m_account = nullptr;
    SearchArea *m_searchArea = nullptr;
    QLineEdit *m_search = nullptr;
    Sidebar *m_sidebar = nullptr;
    QWidget *m_content = nullptr;
    QStackedWidget *m_stack = nullptr;
    ToolbarArea *m_toolbar = nullptr;
    PillButton *m_back = nullptr;
    PillButton *m_forward = nullptr;
    QAction *m_backAction = nullptr;
    QAction *m_forwardAction = nullptr;

    QHash<QString, QPointer<SettingsPage>> m_pages;
    QStringList m_history;
    int m_historyIndex = -1;
    int m_sidebarWidth = 240;
    int m_dragStartWidth = 0;
    int m_dragStartX = -1;
};
