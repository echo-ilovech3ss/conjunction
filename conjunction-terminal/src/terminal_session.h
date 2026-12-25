#pragma once

#include <QClipboard>
#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "git_head.h"

class KActionCollection;
class QAction;
class QKeyEvent;
class QLineEdit;
class QMouseEvent;
namespace KParts {
    class ReadOnlyPart;
}
class TerminalInterface;

namespace Conjunction {

struct PasteRequest {
    QString text;
    QClipboard::Mode source = QClipboard::Clipboard;
    bool appendEnter = false;
};

// One shell hosted by KonsolePart. KonsolePart owns the PTY, the emulation and the display; this
// class only talks to it through TerminalInterface, its actions and its slots.
class TerminalSession : public QObject {
    Q_OBJECT
public:
    explicit TerminalSession(QObject *parent = nullptr);
    ~TerminalSession() override;

    bool initialize(const QString &workingDir = QString(), const QString &profile = QString());
    bool startProgram(const QString &program, const QStringList &args, const QString &workingDir = QString());
    void sendInput(const QString &text);

    QWidget *widget() const;
    void focusTerminal();

    int terminalProcessId() const;
    int foregroundProcessId() const;
    QString foregroundProcessName() const;
    QString currentWorkingDirectory() const;
    QStringList availableProfiles() const;
    QString currentProfileName() const;
    bool setCurrentProfile(const QString &profileName);

    bool hasActiveForegroundProcess() const;
    QString sessionTitle() const;
    GitHead gitHead() const { return m_gitHead; }

    // Shortcuts of the window that must win over KonsolePart's own and over the running program.
    void setHostShortcuts(const QList<QKeySequence> &shortcuts);

    // Every way of pasting ends here. Text that would run commands on its own is held back and
    // announced with pasteConfirmationNeeded() instead.
    void requestPaste(QClipboard::Mode source = QClipboard::Clipboard, bool appendEnter = false);
    // Pastes a request the user has agreed to. If the clipboard has changed in the meantime the new
    // text goes through requestPaste() instead, and this returns false.
    bool confirmPaste(const PasteRequest &request);
    void trustPastes() { m_pastesTrusted = true; }

    void copySelection();
    void selectAll();
    void clearScrollback();
    void clearScrollbackAndReset();
    bool canZoomOut() const;
    void zoom(int steps); // 0 returns to the profile's font size

    // Drives KonsolePart's search from our own find bar. beginFind() returns the selected text.
    QString beginFind();
    void setFindText(const QString &text);
    void findNext();
    void findPrevious();
    void endFind();

    // Picks up a new foreground process, directory or git branch.
    void refresh();

signals:
    void directoryChanged(const QString &dir);
    void titleChanged(const QString &title);
    void gitHeadChanged();
    void finished();
    void pasteConfirmationNeeded(const Conjunction::PasteRequest &request);
    void splitRequested(Qt::Orientation orientation);
    void openFolderRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onDirectoryChanged(const QString &dir);
    void onOverrideShortcut(QKeyEvent *event, bool &override);

private:
    bool createPart();
    void onPartDestroyed();
    void checkTitleUpdate();
    void lookUpGitHead();

    QList<KActionCollection *> actionCollections() const;
    bool triggerAction(const QString &name);
    template<typename Handler>
    void redirectAction(const QString &name, Handler handler, const QString &text = QString());
    QObject *controller() const;
    QLineEdit *findInput() const;

    void paste(QClipboard::Mode source, bool appendEnter);
    bool pastesOnClick(const QMouseEvent *event, QClipboard::Mode *source) const;

    KParts::ReadOnlyPart *m_part = nullptr;
    TerminalInterface *m_iface = nullptr;
    QPointer<QWidget> m_display;
    QList<QKeySequence> m_hostShortcuts;
    QString m_currentDir;
    QString m_program;
    bool m_runsCommand = false;
    QString m_lastTitle;
    GitHead m_gitHead;
    bool m_gitLookupRunning = false;
    bool m_pastesTrusted = false;
};

} // namespace Conjunction
