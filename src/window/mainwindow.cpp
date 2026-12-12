#include "mainwindow.h"

#include "chrome.h"
#include "controls.h"
#include "framelesshelper.h"
#include "page.h"
#include "registry.h"
#include "sidebar.h"
#include "theme/theme.h"
#include "toolbararea.h"
#include "windowbuttons.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainterPath>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QVBoxLayout>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlag(Qt::FramelessWindowHint);
    setObjectName(QStringLiteral("LiquidSettingsWindow"));
    setWindowTitle(i18n("System Settings"));
    setMinimumSize(760, 480);
    m_frameless = new FramelessHelper(this);

    const KConfigGroup ui(KSharedConfig::openConfig(), QStringLiteral("UI"));
    m_sidebarWidth = ui.readEntry("SidebarWidth", 240);
    resize(ui.readEntry("WindowSize", QSize(940, 720)));

    buildUi();
}

MainWindow::~MainWindow() = default;

void MainWindow::buildUi()
{
    m_root = new RootFrame(this);
    setCentralWidget(m_root);

    // Content (right side): page stack with the glass toolbar overlaid on top.
    m_content = new QWidget(m_root);
    m_content->setObjectName(QStringLiteral("LiquidContent"));
    m_content->setAttribute(Qt::WA_TranslucentBackground);
    auto *cl = new QVBoxLayout(m_content);
    cl->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget(m_content);
    cl->addWidget(m_stack);

    m_toolbar = new ToolbarArea(m_content);
    m_toolbar->setBackdropSource(m_stack);
    m_backAction = new QAction(QIcon::fromTheme(QStringLiteral("go-previous-symbolic")), i18n("Back"), this);
    m_forwardAction = new QAction(QIcon::fromTheme(QStringLiteral("go-next-symbolic")), i18n("Forward"), this);
    m_backAction->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_Left), QKeySequence(Qt::CTRL | Qt::Key_BracketLeft), QKeySequence::Back});
    m_forwardAction->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_Right), QKeySequence(Qt::CTRL | Qt::Key_BracketRight), QKeySequence::Forward});
    addAction(m_backAction);
    addAction(m_forwardAction);
    connect(m_backAction, &QAction::triggered, this, &MainWindow::goBack);
    connect(m_forwardAction, &QAction::triggered, this, &MainWindow::goForward);
    m_back = new PillButton;
    m_back->setAction(m_backAction);
    m_back->setIconName(QStringLiteral("go-previous-symbolic"));
    m_back->setChevron(Qt::LeftArrow);
    m_forward = new PillButton;
    m_forward->setAction(m_forwardAction);
    m_forward->setIconName(QStringLiteral("go-next-symbolic"));
    m_forward->setChevron(Qt::RightArrow);
    m_toolbar->addPill({m_back, m_forward});
    m_toolbar->raise();

    // Sidebar: the sections (account row first) scroll up under the glass search field.
    m_sidebarPanel = new SidebarPanel(m_root);
    auto *sl = new QVBoxLayout(m_sidebarPanel);
    // No right/bottom margin so the list's scrollbar sits flush against the panel edge
    // and runs to the bottom; the list keeps that padding inside itself instead.
    sl->setContentsMargins(10, 0, 0, 0);
    m_sidebar = new Sidebar(m_sidebarPanel);
    sl->addWidget(m_sidebar, 1);
    m_account = new AccountHeader(m_sidebarPanel);
    if (PageRegistry::page(QStringLiteral("users"))) {
        m_sidebar->setHeaderWidget(m_account);
    } else {
        m_account->hide();
    }
    m_searchArea = new SearchArea(m_sidebarPanel);
    m_searchArea->setSource(m_sidebar);
    m_search = m_searchArea->field();
    m_sidebar->setTopInset(SearchArea::listInset);
    connect(m_sidebar->verticalScrollBar(), &QScrollBar::valueChanged, m_searchArea, &SearchArea::refreshBackdrop);

    connect(m_account, &AccountHeader::clicked, this, [this]() {
        navigate(QStringLiteral("users"));
    });
    connect(m_sidebar, &Sidebar::pageActivated, this, [this](const QString &id) {
        if (!m_search->text().trimmed().isEmpty()) {
            openSearchResult(id);
        } else {
            navigate(id);
        }
    });
    connect(m_search, &QLineEdit::textChanged, this, &MainWindow::onSearchChanged);
    connect(m_search, &QLineEdit::returnPressed, this, [this]() {
        const auto matches = PageRegistry::search(m_search->text());
        if (!matches.isEmpty()) {
            openSearchResult(matches.constFirst().pageId);
        }
    });
    auto *find = new QShortcut(QKeySequence::Find, this);
    connect(find, &QShortcut::activated, this, [this]() {
        m_search->setFocus();
        m_search->selectAll();
    });
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), m_search);
    escape->setContext(Qt::WidgetShortcut);
    connect(escape, &QShortcut::activated, m_search, &QLineEdit::clear);
    auto *close = new QShortcut(QKeySequence::Close, this);
    connect(close, &QShortcut::activated, this, &QWidget::close);
    auto *quit = new QShortcut(QKeySequence::Quit, this);
    connect(quit, &QShortcut::activated, this, &QWidget::close);

    m_sidebarHandle = new SidebarHandle(m_root);
    connect(m_sidebarHandle, &SidebarHandle::dragged, this, [this](int gx) {
        if (m_dragStartX < 0) {
            m_dragStartX = gx;
            m_dragStartWidth = m_sidebarWidth;
        }
        m_sidebarWidth = std::clamp(m_dragStartWidth + gx - m_dragStartX, 190, 360);
        layoutChrome();
    });
    connect(m_sidebarHandle, &SidebarHandle::released, this, [this]() {
        m_dragStartX = -1;
    });

    m_windowButtons = new WindowButtons(this, m_root);
    m_windowButtons->raise();

    connect(m_root, &RootFrame::resized, this, &MainWindow::layoutChrome);
    connect(Theme::self(), &Theme::changed, this, [this]() {
        qApp->setStyleSheet(Theme::self()->styleSheet());
        layoutChrome();
        update();
    });
    qApp->setStyleSheet(Theme::self()->styleSheet());
    updateNavButtons();
}

void MainWindow::layoutChrome()
{
    const int W = m_root->width();
    const int H = m_root->height();
    const QRect sb(0, 0, m_sidebarWidth + Theme::sidebarInset, H);
    m_sidebarPanel->setGeometry(sb);
    m_sidebarHandle->setGeometry(sb.right() - 3, sb.top() + 40, 8, sb.height() - 40);
    m_sidebarHandle->raise();
    m_root->setHole(sb, 0);
    if (Theme::self()->translucentSidebar()) {
        // Blur only inside the window's rounded outline, or the square corners show.
        const qreal r = (isMaximized() || isFullScreen()) ? 0 : Theme::windowRadius;
        QPainterPath win;
        win.addRoundedRect(QRectF(0, 0, W, H), r, r);
        QPainterPath side;
        side.addRect(QRectF(sb));
        m_frameless->setBlurRegion(QRegion(win.intersected(side).toFillPolygon().toPolygon()));
    } else {
        m_frameless->setBlurRegion({});
    }
    m_searchArea->setGeometry(0, 0, sb.width() - 1, SearchArea::stripHeight);
    m_searchArea->raise();
    m_searchArea->refreshBackdrop();
    m_windowButtons->resize(m_windowButtons->sizeHint());
    m_windowButtons->placeFirstCentre(QPoint(Theme::trafficLightInset, Theme::trafficLightInset));
    m_windowButtons->raise();
    m_content->setGeometry(sb.right() + 1, 0, W - sb.right() - 1, H);
    updateToolbarInset();
}

void MainWindow::updateToolbarInset()
{
    const int h = Theme::toolbarHeight;
    m_toolbar->setGeometry(0, 0, m_content->width(), h);
    m_toolbar->raise();
    for (const auto &page : std::as_const(m_pages)) {
        if (page) {
            page->setTopInset(h);
        }
    }
    m_toolbar->refreshBackdrop();
}

void MainWindow::showEvent(QShowEvent *e)
{
    QMainWindow::showEvent(e);
    layoutChrome();
    m_frameless->updateShadow();
}

void MainWindow::changeEvent(QEvent *e)
{
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::WindowStateChange) {
        layoutChrome();
        update();
    } else if (e->type() == QEvent::ActivationChange && isActiveWindow()) {
        if (SettingsPage *p = currentPage()) {
            p->activated(); // other programs may have changed things meanwhile
        }
        m_account->reload();
    }
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    KConfigGroup ui(KSharedConfig::openConfig(), QStringLiteral("UI"));
    ui.writeEntry("SidebarWidth", m_sidebarWidth);
    if (!isMaximized() && !isFullScreen()) {
        ui.writeEntry("WindowSize", size());
    }
    ui.writeEntry("LastPage", currentPath());
    ui.sync();
    QMainWindow::closeEvent(e);
}

SettingsPage *MainWindow::pageFor(const QString &rawPath)
{
    const QString path = rawPath.trimmed();
    if (auto it = m_pages.constFind(path); it != m_pages.constEnd() && it.value()) {
        return it.value();
    }
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    SettingsPage *page = nullptr;
    QString title;
    if (slash < 0) {
        const PageInfo *info = PageRegistry::page(path);
        if (!info || !info->isAvailable() || !info->create) {
            return nullptr;
        }
        page = info->create(m_stack);
        title = info->name;
    } else {
        SettingsPage *parent = pageFor(path.left(slash));
        if (!parent) {
            return nullptr;
        }
        const QString sub = path.mid(slash + 1);
        page = parent->createSubPage(sub);
        const QString top = path.section(QLatin1Char('/'), 0, 0);
        if (const PageInfo *info = PageRegistry::page(top)) {
            for (const SubPageInfo &s : info->subPages) {
                if (s.id == sub) {
                    title = s.name;
                }
            }
        }
    }
    if (!page) {
        return nullptr;
    }
    page->setParent(m_stack);
    page->setPath(path);
    if (page->title().isEmpty()) {
        page->setTitle(title);
    }
    page->setTopInset(Theme::toolbarHeight);
    connect(page, &SettingsPage::navigateRequested, this, [this](const QString &p) {
        navigate(p);
    });
    connect(page, &SettingsPage::titleChanged, this, [this, page](const QString &t) {
        if (page == currentPage()) {
            m_toolbar->setTitle(t);
        }
    });
    connect(page, &SettingsPage::scrolled, m_toolbar, &ToolbarArea::refreshBackdrop);
    m_stack->addWidget(page);
    m_pages.insert(path, page);
    return page;
}

bool MainWindow::navigate(const QString &rawPath, const QString &highlight, bool record)
{
    QString path = rawPath.trimmed();
    while (path.endsWith(QLatin1Char('/'))) {
        path.chop(1);
    }
    // Page ids are lower case; sub-page ids may not be (desktop file names, UUIDs).
    const int slash = path.indexOf(QLatin1Char('/'));
    path = slash < 0 ? path.toLower() : path.left(slash).toLower() + path.mid(slash);
    // Read before pageFor(): adding the first page to the stack makes it current.
    const QString previous = currentPath();
    SettingsPage *page = pageFor(path);
    // Unknown sub-page: show the closest parent instead.
    while (!page && path.contains(QLatin1Char('/'))) {
        path = path.section(QLatin1Char('/'), 0, -2);
        page = pageFor(path);
    }
    if (!page) {
        return false;
    }
    if (record && previous != path) {
        m_history = m_history.mid(0, m_historyIndex + 1);
        m_history.append(path);
        m_historyIndex = int(m_history.size()) - 1;
    }
    showPage(page);
    if (!highlight.isEmpty()) {
        page->highlight(highlight);
    }
    return true;
}

void MainWindow::showPage(SettingsPage *page)
{
    const QString top = page->path().section(QLatin1Char('/'), 0, 0);
    m_sidebar->setCurrentId(top);
    m_account->setSelected(top == QLatin1String("users"));
    m_stack->setCurrentWidget(page);
    m_toolbar->setTitle(page->title());
    setWindowTitle(page->title().isEmpty() ? i18n("System Settings") : page->title());
    page->activated();
    updateNavButtons();
    m_toolbar->refreshBackdrop();
}

QString MainWindow::currentPath() const
{
    if (auto *p = currentPage()) {
        return p->path();
    }
    return {};
}

SettingsPage *MainWindow::currentPage() const
{
    return qobject_cast<SettingsPage *>(m_stack->currentWidget());
}

void MainWindow::goBack()
{
    if (!canGoBack()) {
        return;
    }
    --m_historyIndex;
    navigate(m_history[m_historyIndex], {}, false);
}

void MainWindow::goForward()
{
    if (!canGoForward()) {
        return;
    }
    ++m_historyIndex;
    navigate(m_history[m_historyIndex], {}, false);
}

void MainWindow::updateNavButtons()
{
    m_backAction->setEnabled(canGoBack());
    m_forwardAction->setEnabled(canGoForward());
}

void MainWindow::setSearchText(const QString &text)
{
    m_search->setText(text);
}

void MainWindow::onSearchChanged(const QString &text)
{
    if (text.trimmed().isEmpty()) {
        m_sidebar->setFilter({}, false);
        m_sidebar->setCurrentId(currentPath().section(QLatin1Char('/'), 0, 0));
        return;
    }
    QSet<QString> ids;
    for (const auto &m : PageRegistry::search(text)) {
        ids.insert(m.pageId);
    }
    m_sidebar->setFilter(ids, true);
}

void MainWindow::openSearchResult(const QString &pageId)
{
    const QString text = m_search->text().trimmed();
    for (const auto &m : PageRegistry::search(text)) {
        if (m.pageId == pageId) {
            navigate(m.path, text);
            if (SettingsPage *p = currentPage(); p && !p->highlight(text)) {
                p->highlight(m.label);
            }
            return;
        }
    }
    navigate(pageId);
}
