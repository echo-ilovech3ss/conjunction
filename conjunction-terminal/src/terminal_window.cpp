#include "terminal_window.h"
#include "terminal_session.h"
#include "terminal_find_bar.h"
#include "pane_area.h"
#include "paste_guard_bar.h"
#include "display_text.h"
#include "theme_bridge.h"
#include "shell_escape.h"

#include <QMenuBar>
#include <QMenu>
#include <QAction>
#include <QTabBar>
#include <QToolButton>
#include <QMessageBox>
#include <QMimeData>
#include <QUrl>
#include <QDir>
#include <QApplication>
#include <QCloseEvent>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

namespace Conjunction {

// A pane that shows a terminal and owns its session.
class TerminalPane : public Pane {
public:
    explicit TerminalPane(TerminalSession *session)
        : Pane(session->widget())
        , m_session(session)
    {
        session->setParent(this);
    }

    ~TerminalPane() override
    {
        delete m_session; // takes the terminal widget with it, before ~QWidget would
    }

    TerminalSession *session() const { return m_session; }

private:
    TerminalSession *m_session;
};

namespace {

constexpr int kRefreshIntervalMs = 1000;
constexpr QSize kMinimumPaneSize(160, 80);

// A window outline with a divider: | for "split right", - for "split down".
QIcon splitIcon(Qt::Orientation orientation, const QColor &color)
{
    constexpr int size = 16;
    constexpr int scale = 3; // stays sharp up to 300 %
    QPixmap pixmap(size * scale, size * scale);
    pixmap.setDevicePixelRatio(scale);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 1.4));
    const QRectF frame(2, 3, 12, 10);
    painter.drawRoundedRect(frame, 2, 2);
    if (orientation == Qt::Horizontal) {
        painter.drawLine(QPointF(frame.center().x(), frame.top()), QPointF(frame.center().x(), frame.bottom()));
    } else {
        painter.drawLine(QPointF(frame.left(), frame.center().y()), QPointF(frame.right(), frame.center().y()));
    }
    return QIcon(pixmap);
}

} // namespace

TerminalWindow::TerminalWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setAcceptDrops(true);
    resize(840, 520);
    setWindowTitle(QStringLiteral("Terminal — Conjunction"));
    QFont termFont(QStringLiteral("JetBrains Mono"));
    termFont.setPointSizeF(12.0 * 0.9652); // SPEC §2.4 Option A optical cap-height scaling
    setFont(termFont);

    setupUi();
    setupMenus();

    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setInterval(kRefreshIntervalMs);
    connect(m_refreshTimer, &QTimer::timeout, this, &TerminalWindow::refreshTabs);
    m_refreshTimer->start();

    connect(&ThemeBridge::instance(), &ThemeBridge::themeChanged, this, &TerminalWindow::applyTheme);
    applyTheme();
}

TerminalWindow::~TerminalWindow()
{
    m_tabWidget->disconnect(this); // the tabs go away in ~QWidget, when our slots no longer work
}

void TerminalWindow::setupUi()
{
    QWidget *centralWidget = new QWidget(this);
    QVBoxLayout *mainLayout = new QVBoxLayout(centralWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    m_tabWidget = new QTabWidget(centralWidget);
    m_tabWidget->setObjectName(QStringLiteral("TerminalTabs"));
    m_tabWidget->setAttribute(Qt::WA_StyledBackground);
    m_tabWidget->setDocumentMode(true);
    m_tabWidget->setTabsClosable(true);
    m_tabWidget->setMovable(true);

    // Split and new tab buttons in the corner of the tab bar
    auto *corner = new QWidget(m_tabWidget);
    auto *cornerLayout = new QHBoxLayout(corner);
    cornerLayout->setContentsMargins(4, 0, 4, 0);
    cornerLayout->setSpacing(2);

    m_splitRightButton = new QToolButton(corner);
    m_splitRightButton->setToolTip(QStringLiteral("Split Right (Ctrl+Shift+D)"));
    m_splitRightButton->setAccessibleName(QStringLiteral("Split Right"));
    connect(m_splitRightButton, &QToolButton::clicked, this, [this]() { splitActivePane(Qt::Horizontal); });

    m_splitDownButton = new QToolButton(corner);
    m_splitDownButton->setToolTip(QStringLiteral("Split Down (Ctrl+Shift+E)"));
    m_splitDownButton->setAccessibleName(QStringLiteral("Split Down"));
    connect(m_splitDownButton, &QToolButton::clicked, this, [this]() { splitActivePane(Qt::Vertical); });

    QToolButton *newTabBtn = new QToolButton(corner);
    newTabBtn->setText(QStringLiteral("+"));
    newTabBtn->setToolTip(QStringLiteral("New Tab (Ctrl+Shift+T)"));
    newTabBtn->setStyleSheet("font-size: 16px; font-weight: bold; padding: 2px 8px;");
    connect(newTabBtn, &QToolButton::clicked, this, [this]() {
        newTab();
    });

    for (QToolButton *button : {m_splitRightButton, m_splitDownButton, newTabBtn}) {
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::NoFocus);
        cornerLayout->addWidget(button);
    }
    m_tabWidget->setCornerWidget(corner, Qt::TopRightCorner);

    m_findBar = new TerminalFindBar(centralWidget);
    m_pasteGuard = new PasteGuardBar(centralWidget);

    mainLayout->addWidget(m_tabWidget, 1);
    mainLayout->addWidget(m_pasteGuard);
    mainLayout->addWidget(m_findBar);

    setCentralWidget(centralWidget);

    connect(m_tabWidget, &QTabWidget::tabCloseRequested, this, &TerminalWindow::onTabCloseRequested);
    connect(m_tabWidget, &QTabWidget::currentChanged, this, &TerminalWindow::onCurrentTabChanged);
}

void TerminalWindow::setupMenus()
{
    QMenuBar *mb = menuBar();
    // Hide redundant in-window menu bar when Conjunction's global AppMenu registrar is running
    // (KDE Qt platform theme still exports QMenuBar actions over DBusMenu to the TopBar!).
    auto *dbusIface = QDBusConnection::sessionBus().interface();
    if (dbusIface && dbusIface->isServiceRegistered(QStringLiteral("com.canonical.AppMenu.Registrar"))) {
        mb->setNativeMenuBar(true);
    }

    // 1. File Menu
    m_fileMenu = mb->addMenu(QStringLiteral("&File"));
    QAction *newWinAct = m_fileMenu->addAction(QStringLiteral("New Window"), this, [this]() { newWindow(); });
    newWinAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+N")));

    QAction *newTabAct = m_fileMenu->addAction(QStringLiteral("New Tab"), this, [this]() { newTab(); });
    newTabAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+T")));

    m_fileMenu->addSeparator();
    m_fileMenu->addAction(QStringLiteral("Open Current Folder in Files"), this, &TerminalWindow::openCurrentFolder);

    m_fileMenu->addSeparator();
    QAction *closePaneAct = m_fileMenu->addAction(QStringLiteral("Close Pane"), this, &TerminalWindow::closeActivePane);
    closePaneAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+W")));
    m_fileMenu->addAction(QStringLiteral("Close Tab"), this, &TerminalWindow::closeCurrentTab);

    QAction *closeWinAct = m_fileMenu->addAction(QStringLiteral("Close Window"), this, &QWidget::close);
    closeWinAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Q")));

    // 2. Edit Menu
    m_editMenu = mb->addMenu(QStringLiteral("&Edit"));
    QAction *copyAct = m_editMenu->addAction(QStringLiteral("Copy"), this, &TerminalWindow::copyText);
    copyAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+C")));

    QAction *pasteAct = m_editMenu->addAction(QStringLiteral("Paste"), this, &TerminalWindow::pasteText);
    pasteAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+V")));

    QAction *selAllAct = m_editMenu->addAction(QStringLiteral("Select All"), this, &TerminalWindow::selectAllText);
    selAllAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+A")));

    m_editMenu->addSeparator();
    QAction *findAct = m_editMenu->addAction(QStringLiteral("Find..."), this, &TerminalWindow::toggleFind);
    findAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F")));

    // 3. View Menu
    m_viewMenu = mb->addMenu(QStringLiteral("&View"));
    m_toggleTabBarAction = m_viewMenu->addAction(QStringLiteral("Show Tab Bar"), this, [this]() {
        m_tabWidget->tabBar()->setVisible(!m_tabWidget->tabBar()->isVisible());
    });
    m_toggleTabBarAction->setCheckable(true);
    m_toggleTabBarAction->setChecked(true);

    m_viewMenu->addSeparator();
    QAction *zoomInAct = m_viewMenu->addAction(QStringLiteral("Zoom In"), this, &TerminalWindow::zoomIn);
    zoomInAct->setShortcuts({QKeySequence(QStringLiteral("Ctrl++")), QKeySequence(QStringLiteral("Ctrl+="))});

    QAction *zoomOutAct = m_viewMenu->addAction(QStringLiteral("Zoom Out"), this, &TerminalWindow::zoomOut);
    zoomOutAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+-")));

    QAction *actualSizeAct = m_viewMenu->addAction(QStringLiteral("Actual Size"), this, &TerminalWindow::actualSize);
    actualSizeAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+0")));

    m_viewMenu->addSeparator();
    QAction *fullScreenAct = m_viewMenu->addAction(QStringLiteral("Toggle Full Screen"), this, &TerminalWindow::toggleFullScreenMode);
    fullScreenAct->setShortcut(QKeySequence(Qt::Key_F11));

    // 4. Shell Menu
    m_shellMenu = mb->addMenu(QStringLiteral("&Shell"));
    QAction *splitRightAct = m_shellMenu->addAction(QStringLiteral("Split Right"), this, [this]() { splitActivePane(Qt::Horizontal); });
    splitRightAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+D")));
    QAction *splitDownAct = m_shellMenu->addAction(QStringLiteral("Split Down"), this, [this]() { splitActivePane(Qt::Vertical); });
    splitDownAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+E")));

    m_shellMenu->addSeparator();
    m_shellMenu->addAction(QStringLiteral("Clear Scrollback"), this, &TerminalWindow::clearScrollback);
    QAction *clearAct = m_shellMenu->addAction(QStringLiteral("Clear Scrollback && Reset"), this, &TerminalWindow::clearScrollbackAndReset);
    clearAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+K")));
    m_shellMenu->addSeparator();

    m_profilesMenu = m_shellMenu->addMenu(QStringLiteral("Profiles"));
    populateProfilesMenu();

    // 5. Window Menu
    m_windowMenu = mb->addMenu(QStringLiteral("&Window"));
    QAction *nextTabAct = m_windowMenu->addAction(QStringLiteral("Select Next Tab"), this, &TerminalWindow::selectNextTab);
    nextTabAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+]")));

    QAction *prevTabAct = m_windowMenu->addAction(QStringLiteral("Select Previous Tab"), this, &TerminalWindow::selectPreviousTab);
    prevTabAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+[")));

    m_windowMenu->addSeparator();
    const auto addPaneAction = [this](const QString &text, const QString &shortcut, PaneDirection direction) {
        QAction *action = m_windowMenu->addAction(text, this, [this, direction]() { focusPane(direction); });
        action->setShortcut(QKeySequence(shortcut));
        m_paneFocusActions.append(action);
    };
    addPaneAction(QStringLiteral("Focus Pane Left"), QStringLiteral("Ctrl+Alt+Left"), PaneDirection::Left);
    addPaneAction(QStringLiteral("Focus Pane Right"), QStringLiteral("Ctrl+Alt+Right"), PaneDirection::Right);
    addPaneAction(QStringLiteral("Focus Pane Up"), QStringLiteral("Ctrl+Alt+Up"), PaneDirection::Up);
    addPaneAction(QStringLiteral("Focus Pane Down"), QStringLiteral("Ctrl+Alt+Down"), PaneDirection::Down);

    m_windowMenu->addSeparator();
    m_windowMenu->addAction(QStringLiteral("Move Tab to New Window"), this, &TerminalWindow::moveTabToNewWindow);

    // 6. Help Menu
    m_helpMenu = mb->addMenu(QStringLiteral("&Help"));
    m_helpMenu->addAction(QStringLiteral("About Conjunction Terminal"), this, [this]() {
        QMessageBox::about(this, QStringLiteral("About Conjunction Terminal"),
            QStringLiteral("<h3>Conjunction Terminal</h3>"
                           "<p>Version 1.0.0</p>"
                           "<p>A modern Liquid Glass desktop terminal for Conjunction OS.<br>"
                           "Powered by KDE KonsolePart architecture.</p>"));
    });

    const QList<QAction *> menus = mb->actions();
    for (const QAction *menu : menus) {
        const QList<QAction *> actions = menu->menu()->actions();
        for (const QAction *action : actions) {
            m_shortcuts += action->shortcuts();
        }
    }
}

void TerminalWindow::populateProfilesMenu()
{
    m_profilesMenu->clear();
    TerminalSession *s = activeSession();
    QStringList profiles = s ? s->availableProfiles() : QStringList();
    QString current = s ? s->currentProfileName() : QString();

    if (profiles.isEmpty()) {
        profiles << QStringLiteral("Built-in");
    }

    for (const QString &prof : profiles) {
        QAction *act = m_profilesMenu->addAction(prof, this, [this, prof]() {
            switchProfile(prof);
        });
        act->setCheckable(true);
        if (prof == current || (current.isEmpty() && prof == QStringLiteral("Built-in"))) {
            act->setChecked(true);
        }
    }
}

bool TerminalWindow::openSession(const QString &workingDir, const QString &profile)
{
    TerminalSession *session = new TerminalSession(this);
    if (!session->initialize(workingDir, profile)) {
        delete session;
        return false;
    }
    addTab(session);
    return true;
}

bool TerminalWindow::openProgram(const QString &program, const QStringList &args, const QString &workingDir)
{
    TerminalSession *session = new TerminalSession(this);
    if (!session->startProgram(program, args, workingDir)) {
        delete session;
        return false;
    }
    addTab(session);
    return true;
}

PaneArea *TerminalWindow::areaAt(int index) const
{
    return qobject_cast<PaneArea *>(m_tabWidget->widget(index));
}

PaneArea *TerminalWindow::activeArea() const
{
    return areaAt(m_tabWidget->currentIndex());
}

TerminalPane *TerminalWindow::activePane() const
{
    PaneArea *area = activeArea();
    return area ? static_cast<TerminalPane *>(area->activePane()) : nullptr;
}

PaneArea *TerminalWindow::areaOf(TerminalPane *pane) const
{
    for (int i = 0; i < m_tabWidget->count(); ++i) {
        if (areaAt(i)->panes().contains(pane)) {
            return areaAt(i);
        }
    }
    return nullptr;
}

QList<TerminalPane *> TerminalWindow::allPanes() const
{
    QList<TerminalPane *> panes;
    for (int i = 0; i < m_tabWidget->count(); ++i) {
        const QList<Pane *> inTab = areaAt(i)->panes();
        for (Pane *pane : inTab) {
            panes.append(static_cast<TerminalPane *>(pane));
        }
    }
    return panes;
}

TerminalSession *TerminalWindow::activeSession() const
{
    TerminalPane *pane = activePane();
    return pane ? pane->session() : nullptr;
}

int TerminalWindow::sessionCount() const
{
    return allPanes().size();
}

void TerminalWindow::addTab(TerminalSession *session)
{
    adoptArea(new PaneArea(createPane(session)));
}

// Shows a tab's panes in this window, whether they are new or come from another window.
void TerminalWindow::adoptArea(PaneArea *area)
{
    const QList<Pane *> panes = area->panes();
    for (Pane *pane : panes) {
        connectPane(static_cast<TerminalPane *>(pane));
    }
    area->setAccentColor(ThemeBridge::instance().accentColor());
    connect(area, &PaneArea::activePaneChanged, this, [this, area]() { onActivePaneChanged(area); });

    m_tabWidget->setCurrentIndex(m_tabWidget->addTab(area, QString()));
    onActivePaneChanged(area);
    activeSession()->focusTerminal();
}

TerminalPane *TerminalWindow::createPane(TerminalSession *session)
{
    session->setHostShortcuts(m_shortcuts);
    if (m_zoomLevel != 0) {
        session->zoom(m_zoomLevel);
    }
    return new TerminalPane(session);
}

void TerminalWindow::connectPane(TerminalPane *pane)
{
    TerminalSession *session = pane->session();
    const auto update = [this, pane]() {
        if (PaneArea *area = areaOf(pane)) {
            updateTab(area);
        }
    };
    connect(session, &TerminalSession::titleChanged, this, update);
    connect(session, &TerminalSession::directoryChanged, this, update);
    connect(session, &TerminalSession::gitHeadChanged, this, update);
    connect(session, &TerminalSession::finished, this, [this, pane]() { removePane(pane); });
    connect(session, &TerminalSession::pasteConfirmationNeeded, this, [this, session](const PasteRequest &request) {
        onPasteConfirmationNeeded(session, request);
    });
    connect(session, &TerminalSession::openFolderRequested, this, &TerminalWindow::openCurrentFolder);
    // Queued: this comes from KonsolePart's context menu, which is still closing.
    connect(session, &TerminalSession::splitRequested, this, &TerminalWindow::splitActivePane, Qt::QueuedConnection);
}

void TerminalWindow::splitActivePane(Qt::Orientation orientation)
{
    TerminalPane *pane = activePane();
    if (!pane) {
        return;
    }
    const bool fits = orientation == Qt::Horizontal ? pane->width() >= 2 * kMinimumPaneSize.width()
                                                    : pane->height() >= 2 * kMinimumPaneSize.height();
    if (isVisible() && !fits) {
        QApplication::beep();
        return;
    }

    TerminalSession *session = new TerminalSession(this);
    if (!session->initialize(pane->session()->currentWorkingDirectory())) {
        delete session;
        return;
    }
    const QString profile = pane->session()->currentProfileName();
    if (session->currentProfileName() != profile) {
        session->setCurrentProfile(profile);
    }

    TerminalPane *added = createPane(session);
    connectPane(added);
    activeArea()->splitPane(pane, added, orientation);
    session->focusTerminal();
}

void TerminalWindow::closeActivePane()
{
    if (TerminalPane *pane = activePane()) {
        closePane(pane);
    }
}

void TerminalWindow::closePane(TerminalPane *pane)
{
    const QPointer<TerminalPane> guarded(pane); // its shell can exit while we ask
    if (confirmTermination({pane}, QStringLiteral("Terminate Process?"), QStringLiteral("this pane")) && guarded) {
        removePane(guarded);
    }
}

void TerminalWindow::removePane(TerminalPane *pane)
{
    PaneArea *area = areaOf(pane);
    if (!area) {
        return;
    }
    if (pane == activePane()) {
        m_findBar->dismiss();
        m_pasteGuard->cancel();
    }

    area->takePane(pane);
    pane->deleteLater();
    if (area->count() == 0) {
        m_tabWidget->removeTab(m_tabWidget->indexOf(area));
        area->deleteLater();
        if (m_tabWidget->count() == 0) {
            close();
            return;
        }
    } else {
        updateTab(area);
        updatePaneActions();
    }
    if (TerminalSession *session = activeSession()) {
        session->focusTerminal();
    }
}

void TerminalWindow::focusPane(PaneDirection direction)
{
    PaneArea *area = activeArea();
    if (!area) {
        return;
    }
    if (Pane *target = area->paneTowards(area->activePane(), direction)) {
        area->setActivePane(target);
        static_cast<TerminalPane *>(target)->session()->focusTerminal();
    }
}

bool TerminalWindow::confirmTermination(const QList<TerminalPane *> &panes, const QString &title, const QString &closing)
{
    QStringList running;
    for (const TerminalPane *pane : panes) {
        const TerminalSession *session = pane->session();
        if (session->hasActiveForegroundProcess()) {
            running.append(QStringLiteral("'%1' (PID %2)")
                               .arg(displayText(session->foregroundProcessName()))
                               .arg(session->foregroundProcessId()));
        }
    }
    if (running.isEmpty()) {
        return true;
    }

    const QString what = running.size() == 1
        ? running.first()
        : QStringLiteral("%1 running processes:\n%2").arg(running.size()).arg(running.join(QLatin1Char('\n')));
    // If the last shell exits while we ask, this window goes away and takes the question with it.
    const QPointer<QMessageBox> box = new QMessageBox(
        QMessageBox::Warning, title, QStringLiteral("Closing %1 will terminate %2.\nDo you want to continue?").arg(closing, what),
        QMessageBox::Yes | QMessageBox::Cancel, this);
    box->setDefaultButton(QMessageBox::Cancel);
    box->setTextFormat(Qt::PlainText);
    const bool confirmed = box->exec() == QMessageBox::Yes;
    delete box;
    return confirmed;
}

void TerminalWindow::onActivePaneChanged(PaneArea *area)
{
    if (area != activeArea() || !activePane()) {
        return;
    }
    m_findBar->dismiss();
    m_pasteGuard->cancel();
    activeSession()->refresh();
    updateTab(area);
    updatePaneActions();
    populateProfilesMenu();
}

void TerminalWindow::onPasteConfirmationNeeded(TerminalSession *session, const PasteRequest &request)
{
    if (session == activeSession()) {
        m_pasteGuard->ask(session, request);
    }
}

void TerminalWindow::updateTab(PaneArea *area)
{
    const auto *pane = static_cast<TerminalPane *>(area->activePane());
    if (!pane) {
        return;
    }
    const TerminalSession *session = pane->session();
    const GitHead head = session->gitHead();
    const QString title = session->sessionTitle();

    QString text = title;
    if (head.isValid()) {
        text += QLatin1Char(' ') + gitBadge(head);
    }
    text.replace(QLatin1Char('&'), QStringLiteral("&&")); // not a mnemonic
    const int index = m_tabWidget->indexOf(area);
    m_tabWidget->setTabText(index, text);

    QStringList details = {session->currentWorkingDirectory()};
    if (head.isValid()) {
        details << (head.detached ? QStringLiteral("Detached at %1") : QStringLiteral("Branch: %1")).arg(head.name);
    }
    if (area->count() > 1) {
        details << QStringLiteral("%1 panes").arg(area->count());
    }
    for (QString &line : details) {
        line = displayText(line).toHtmlEscaped();
    }
    m_tabWidget->setTabToolTip(index, QStringLiteral("<qt>%1</qt>").arg(details.join(QStringLiteral("<br>"))));

    if (area == activeArea()) {
        setWindowTitle(QStringLiteral("%1 — Terminal").arg(title));
    }
}

void TerminalWindow::refreshTabs()
{
    if (!isVisible() || isMinimized()) {
        return;
    }
    for (int i = 0; i < m_tabWidget->count(); ++i) {
        if (Pane *pane = areaAt(i)->activePane()) {
            static_cast<TerminalPane *>(pane)->session()->refresh();
        }
    }
}

void TerminalWindow::updatePaneActions()
{
    // Disabled actions leave their keys to the program in the terminal.
    const PaneArea *area = activeArea();
    for (QAction *action : std::as_const(m_paneFocusActions)) {
        action->setEnabled(area && area->count() > 1);
    }
}

void TerminalWindow::newTab(const QString &workingDir)
{
    QString dir = workingDir;
    if (dir.isEmpty()) {
        TerminalSession *cur = activeSession();
        dir = cur ? cur->currentWorkingDirectory() : QDir::homePath();
    }
    openSession(dir);
}

void TerminalWindow::newWindow(const QString &workingDir)
{
    QString dir = workingDir;
    if (dir.isEmpty()) {
        TerminalSession *cur = activeSession();
        dir = cur ? cur->currentWorkingDirectory() : QDir::homePath();
    }
    TerminalWindow *win = new TerminalWindow();
    win->setAttribute(Qt::WA_DeleteOnClose);
    win->openSession(dir);
    win->show();
}

void TerminalWindow::closeCurrentTab()
{
    closeTab(m_tabWidget->currentIndex());
}

bool TerminalWindow::closeTab(int index)
{
    const QPointer<PaneArea> area(areaAt(index));
    if (!area) {
        return false;
    }

    QList<TerminalPane *> panes;
    const QList<Pane *> inTab = area->panes();
    for (Pane *pane : inTab) {
        panes.append(static_cast<TerminalPane *>(pane));
    }
    if (!confirmTermination(panes, QStringLiteral("Terminate Process?"), QStringLiteral("this tab"))) {
        return false;
    }

    // Shells can have exited while we asked, so only close what is still there.
    while (area && area->count() > 0) {
        removePane(static_cast<TerminalPane *>(area->panes().constLast()));
    }
    return true;
}

void TerminalWindow::selectNextTab()
{
    int count = m_tabWidget->count();
    if (count > 1) {
        int next = (m_tabWidget->currentIndex() + 1) % count;
        m_tabWidget->setCurrentIndex(next);
    }
}

void TerminalWindow::selectPreviousTab()
{
    int count = m_tabWidget->count();
    if (count > 1) {
        int prev = (m_tabWidget->currentIndex() - 1 + count) % count;
        m_tabWidget->setCurrentIndex(prev);
    }
}

void TerminalWindow::moveTabToNewWindow()
{
    if (m_tabWidget->count() <= 1) return;

    // The panes move as they are, with everything that runs in them.
    PaneArea *area = activeArea();
    m_findBar->dismiss();
    m_pasteGuard->cancel();
    const QList<Pane *> panes = area->panes();
    for (Pane *pane : panes) {
        static_cast<TerminalPane *>(pane)->session()->disconnect(this);
    }
    area->disconnect(this);
    m_tabWidget->removeTab(m_tabWidget->indexOf(area));

    TerminalWindow *win = new TerminalWindow();
    win->setAttribute(Qt::WA_DeleteOnClose);
    win->m_zoomLevel = m_zoomLevel;
    win->resize(size());
    win->adoptArea(area);
    win->show();
}

void TerminalWindow::copyText()
{
    if (TerminalSession *s = activeSession()) {
        s->copySelection();
    }
}

void TerminalWindow::pasteText()
{
    if (TerminalSession *s = activeSession()) {
        s->requestPaste();
    }
}

void TerminalWindow::selectAllText()
{
    if (TerminalSession *s = activeSession()) {
        s->selectAll();
    }
}

void TerminalWindow::toggleFind()
{
    if (m_findBar->isVisible()) {
        m_findBar->hideAndReturnFocus();
    } else {
        m_findBar->showForSession(activeSession());
    }
}

void TerminalWindow::zoomIn()
{
    zoomBy(1);
}

void TerminalWindow::zoomOut()
{
    zoomBy(-1);
}

// The whole window shares one zoom level; new panes and tabs start with it.
void TerminalWindow::zoomBy(int steps)
{
    bool changed = false;
    const QList<TerminalPane *> panes = allPanes();
    for (const TerminalPane *pane : panes) {
        if (steps > 0 || pane->session()->canZoomOut()) {
            pane->session()->zoom(steps);
            changed = true;
        }
    }
    if (changed) {
        m_zoomLevel += steps;
    }
}

void TerminalWindow::actualSize()
{
    m_zoomLevel = 0;
    const QList<TerminalPane *> panes = allPanes();
    for (const TerminalPane *pane : panes) {
        pane->session()->zoom(0);
    }
}

void TerminalWindow::toggleFullScreenMode()
{
    if (isFullScreen()) {
        showNormal();
    } else {
        showFullScreen();
    }
}

void TerminalWindow::clearScrollback()
{
    if (TerminalSession *s = activeSession()) {
        s->clearScrollback();
    }
}

void TerminalWindow::clearScrollbackAndReset()
{
    if (TerminalSession *s = activeSession()) {
        s->clearScrollbackAndReset();
    }
}

void TerminalWindow::openCurrentFolder()
{
    TerminalSession *s = activeSession();
    if (!s) return;

    const QString dir = s->currentWorkingDirectory();
    const QString files = QStandardPaths::findExecutable(QStringLiteral("conjunction-files"));
    if (files.isEmpty() || !QProcess::startDetached(files, {dir})) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    }
}

void TerminalWindow::switchProfile(const QString &name)
{
    TerminalSession *s = activeSession();
    if (s) {
        s->setCurrentProfile(name);
        populateProfilesMenu();
    }
}

void TerminalWindow::applyTheme()
{
    const ThemeBridge &theme = ThemeBridge::instance();
    setStyleSheet(theme.windowStyleSheet());
    m_splitRightButton->setIcon(splitIcon(Qt::Horizontal, theme.textPrimaryColor()));
    m_splitDownButton->setIcon(splitIcon(Qt::Vertical, theme.textPrimaryColor()));
    for (int i = 0; i < m_tabWidget->count(); ++i) {
        areaAt(i)->setAccentColor(theme.accentColor());
    }
}

void TerminalWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls() || event->mimeData()->hasText()) {
        event->acceptProposedAction();
    }
}

void TerminalWindow::dropEvent(QDropEvent *event)
{
    TerminalSession *s = activeSession();
    if (!s) return;

    if (event->mimeData()->hasUrls()) {
        QStringList filePaths;
        const auto urls = event->mimeData()->urls();
        for (const QUrl &url : urls) {
            if (url.isLocalFile()) {
                filePaths.append(url.toLocalFile());
            } else {
                filePaths.append(url.toString());
            }
        }

        if (!filePaths.isEmpty()) {
            QString escaped = escapeDroppedPaths(filePaths);
            // Append space but NEVER append newline or enter!
            s->sendInput(escaped + QStringLiteral(" "));
            event->acceptProposedAction();
            return;
        }
    }

    if (event->mimeData()->hasText()) {
        s->sendInput(flattenDroppedText(event->mimeData()->text()));
        event->acceptProposedAction();
    }
}

void TerminalWindow::closeEvent(QCloseEvent *event)
{
    // Without tabs there is nothing left to keep: every shell has exited while we asked.
    if (!confirmTermination(allPanes(), QStringLiteral("Terminate Processes and Close Window?"), QStringLiteral("this window"))
        && m_tabWidget->count() > 0) {
        event->ignore();
        return;
    }

    // End the shells now: another window may keep the application, and with it this object, alive.
    m_refreshTimer->stop();
    m_tabWidget->disconnect(this);
    while (m_tabWidget->count() > 0) {
        QWidget *area = m_tabWidget->widget(0);
        m_tabWidget->removeTab(0);
        area->deleteLater();
    }
    event->accept();
}

void TerminalWindow::onTabCloseRequested(int index)
{
    closeTab(index);
}

void TerminalWindow::onCurrentTabChanged(int index)
{
    if (PaneArea *area = areaAt(index)) {
        onActivePaneChanged(area);
        if (TerminalSession *session = activeSession()) {
            session->focusTerminal();
        }
    }
}

} // namespace Conjunction
