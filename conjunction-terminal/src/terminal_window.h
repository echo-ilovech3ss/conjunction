#pragma once

#include <QMainWindow>
#include <QTabWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QList>

class QTimer;
class QToolButton;

namespace Conjunction {

class PaneArea;
class PasteGuardBar;
class TerminalFindBar;
class TerminalPane;
class TerminalSession;
enum class PaneDirection;
struct PasteRequest;

class TerminalWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit TerminalWindow(QWidget *parent = nullptr);
    ~TerminalWindow() override;

    bool openSession(const QString &workingDir = QString(), const QString &profile = QString());
    bool openProgram(const QString &program, const QStringList &args, const QString &workingDir = QString());

    TerminalSession *activeSession() const;
    int sessionCount() const;

public slots:
    void newTab(const QString &workingDir = QString());
    void newWindow(const QString &workingDir = QString());
    void closeCurrentTab();
    bool closeTab(int index);
    void selectNextTab();
    void selectPreviousTab();
    void moveTabToNewWindow();

    void splitActivePane(Qt::Orientation orientation);
    void closeActivePane();
    void focusPane(Conjunction::PaneDirection direction);

    void copyText();
    void pasteText();
    void selectAllText();
    void toggleFind();

    void zoomIn();
    void zoomOut();
    void actualSize();
    void toggleFullScreenMode();

    void clearScrollback();
    void clearScrollbackAndReset();
    void openCurrentFolder();
    void switchProfile(const QString &name);

    void applyTheme();

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onTabCloseRequested(int index);
    void onCurrentTabChanged(int index);

private:
    void setupUi();
    void setupMenus();
    void populateProfilesMenu();

    PaneArea *areaAt(int index) const;
    PaneArea *activeArea() const;
    TerminalPane *activePane() const;
    PaneArea *areaOf(TerminalPane *pane) const;
    QList<TerminalPane *> allPanes() const;

    void addTab(TerminalSession *session);
    void adoptArea(PaneArea *area);
    TerminalPane *createPane(TerminalSession *session);
    void connectPane(TerminalPane *pane);
    void removePane(TerminalPane *pane);
    void closePane(TerminalPane *pane);
    bool confirmTermination(const QList<TerminalPane *> &panes, const QString &title, const QString &closing);

    void onActivePaneChanged(PaneArea *area);
    void onPasteConfirmationNeeded(TerminalSession *session, const PasteRequest &request);
    void updateTab(PaneArea *area);
    void refreshTabs();
    void updatePaneActions();
    void zoomBy(int steps);

    QTabWidget *m_tabWidget = nullptr;
    TerminalFindBar *m_findBar = nullptr;
    PasteGuardBar *m_pasteGuard = nullptr;
    QToolButton *m_splitRightButton = nullptr;
    QToolButton *m_splitDownButton = nullptr;
    QTimer *m_refreshTimer = nullptr;

    QMenu *m_fileMenu = nullptr;
    QMenu *m_editMenu = nullptr;
    QMenu *m_viewMenu = nullptr;
    QMenu *m_shellMenu = nullptr;
    QMenu *m_profilesMenu = nullptr;
    QMenu *m_windowMenu = nullptr;
    QMenu *m_helpMenu = nullptr;

    QAction *m_toggleTabBarAction = nullptr;
    QList<QAction *> m_paneFocusActions;
    QList<QKeySequence> m_shortcuts;
    int m_zoomLevel = 0;
};

} // namespace Conjunction
