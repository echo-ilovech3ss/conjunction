#include "terminal_session.h"
#include "display_text.h"
#include "paste_safety.h"
#include "shell_escape.h"

#include <KParts/ReadOnlyPart>

#if __has_include(<kde_terminal_interface.h>)
#include <kde_terminal_interface.h>
#elif __has_include(<KParts/kde_terminal_interface.h>)
#include <KParts/kde_terminal_interface.h>
#elif __has_include(<KF6/KParts/kde_terminal_interface.h>)
#include <KF6/KParts/kde_terminal_interface.h>
#endif
#include <KActionCollection>
#include <KPluginFactory>
#include <KPluginMetaData>
#include <KXMLGUIClient>
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace Conjunction {

namespace {

bool isShellName(const QString &processName)
{
    static const QStringList shells = {
        QStringLiteral("bash"), QStringLiteral("zsh"), QStringLiteral("fish"), QStringLiteral("sh"),
        QStringLiteral("dash"), QStringLiteral("csh"), QStringLiteral("tcsh"),
    };
    return shells.contains(QFileInfo(processName).fileName());
}

QString existingDirectory(const QString &dir)
{
    return dir.isEmpty() || !QDir(dir).exists() ? QDir::homePath() : dir;
}

// Where a process is right now, or an empty string if that cannot be read (other user, removed directory).
QString processDirectory(int pid)
{
    if (pid <= 0) {
        return QString();
    }
    const QString target = QFile::symLinkTarget(QStringLiteral("/proc/%1/cwd").arg(pid));
    return target.endsWith(QStringLiteral(" (deleted)")) ? QString() : target;
}

// The text KonsolePart would paste. File URLs become quoted paths there, which cannot run anything.
QString pasteText(QClipboard::Mode source)
{
    const QMimeData *data = QApplication::clipboard()->mimeData(source);
    if (!data) {
        return QString();
    }
    if (source == QClipboard::Clipboard && data->hasUrls()) {
        const QList<QUrl> urls = data->urls();
        if (std::all_of(urls.cbegin(), urls.cend(), [](const QUrl &url) { return url.isLocalFile(); })) {
            return QString();
        }
    }
    return data->text();
}

} // namespace

TerminalSession::TerminalSession(QObject *parent)
    : QObject(parent)
{
}

TerminalSession::~TerminalSession()
{
    if (m_part) {
        disconnect(m_part, nullptr, this, nullptr);
        delete m_part;
    }
}

bool TerminalSession::createPart()
{
    // KonsolePart starts $SHELL, which stripped container and systemd environments leave unset.
    if (qEnvironmentVariableIsEmpty("SHELL")) {
        qputenv("SHELL", "/bin/bash");
    }

    const KPluginMetaData metaData(QStringLiteral("kf6/parts/konsolepart"));
    const auto result = KPluginFactory::instantiatePlugin<KParts::ReadOnlyPart>(metaData, this);
    if (!result.plugin) {
        qCritical() << "[TerminalSession] Failed to instantiate KonsolePart (kf6/parts/konsolepart):" << result.errorString;
        return false;
    }

    m_part = result.plugin;
    m_iface = qobject_cast<TerminalInterface *>(m_part);
    if (!m_iface) {
        qCritical() << "[TerminalSession] KonsolePart does not implement TerminalInterface";
        delete m_part;
        m_part = nullptr;
        return false;
    }

    // KonsolePart deletes itself when the shell exits.
    connect(m_part, &QObject::destroyed, this, &TerminalSession::onPartDestroyed);
    connect(m_part, SIGNAL(currentDirectoryChanged(QString)), this, SLOT(onDirectoryChanged(QString)));
    connect(m_part, SIGNAL(overrideShortcut(QKeyEvent *, bool &)), this, SLOT(onOverrideShortcut(QKeyEvent *, bool &)));

    m_display = m_part->widget()->focusProxy();
    if (m_display && m_display->inherits("Konsole::TerminalDisplay")) {
        m_display->installEventFilter(this);
        // When the shell exits, its display goes first and KonsolePart a few events later. In
        // between, KonsolePart would crash if asked about the shell.
        connect(m_display, &QObject::destroyed, this, [this] { m_iface = nullptr; });
    } else {
        qWarning() << "[TerminalSession] KonsolePart has no terminal display; middle-click and drop are not checked";
        m_display = nullptr;
    }

    // KonsolePart's context menu keeps working, but what belongs to the window goes there.
    redirectAction(QStringLiteral("edit_paste"), [this] { requestPaste(QClipboard::Clipboard); });
    redirectAction(QStringLiteral("paste-selection"), [this] { requestPaste(QClipboard::Selection); });
    redirectAction(QStringLiteral("split-view-left-right"), [this] { emit splitRequested(Qt::Horizontal); });
    redirectAction(QStringLiteral("split-view-top-bottom"), [this] { emit splitRequested(Qt::Vertical); });
    redirectAction(QStringLiteral("split-view-auto"), [this] { emit splitRequested(Qt::Horizontal); });
    redirectAction(QStringLiteral("open-browser"), [this] { emit openFolderRequested(); },
                   QStringLiteral("Open Current Folder in Files"));
    return true;
}

bool TerminalSession::initialize(const QString &workingDir, const QString &profile)
{
    if (!createPart()) {
        return false;
    }
    if (!profile.isEmpty()) {
        m_iface->setCurrentProfile(profile);
    }

    m_currentDir = existingDirectory(workingDir);
    m_iface->showShellInDir(m_currentDir);
    QTimer::singleShot(200, this, &TerminalSession::refresh);
    return true;
}

bool TerminalSession::startProgram(const QString &program, const QStringList &args, const QString &workingDir)
{
    // KonsolePart starts a shell instead of a program that does not exist.
    if (!QStandardPaths::findExecutable(program).isEmpty()) {
        m_program = program;
        // `bash` waits for input, `bash -c "make"` and `bash build.sh` are at work.
        m_runsCommand = std::any_of(args.cbegin(), args.cend(), [](const QString &arg) { return !arg.startsWith(QLatin1Char('-')); });
    }
    m_currentDir = existingDirectory(workingDir);

    // KonsolePart runs programs in the directory we were in when it was created.
    const QString previousDir = QDir::currentPath();
    QDir::setCurrent(m_currentDir);
    const bool created = createPart();
    QDir::setCurrent(previousDir);
    if (!created) {
        return false;
    }
    m_iface->startProgram(program, QStringList(program) + args); // argv[0] comes first

    QTimer::singleShot(200, this, &TerminalSession::refresh);
    return true;
}

void TerminalSession::onPartDestroyed()
{
    m_part = nullptr;
    m_iface = nullptr;
    emit finished();
}

void TerminalSession::sendInput(const QString &text)
{
    if (m_iface) {
        m_iface->sendInput(text);
    }
}

QWidget *TerminalSession::widget() const
{
    return m_part ? m_part->widget() : nullptr;
}

void TerminalSession::focusTerminal()
{
    if (m_display) {
        m_display->setFocus();
    } else if (QWidget *w = widget()) {
        w->setFocus();
    }
}

int TerminalSession::terminalProcessId() const
{
    return m_iface ? m_iface->terminalProcessId() : 0;
}

int TerminalSession::foregroundProcessId() const
{
    if (!m_iface) {
        return -1;
    }
    const int pid = m_iface->foregroundProcessId();
    return pid <= 0 && !m_program.isEmpty() ? m_iface->terminalProcessId() : pid;
}

QString TerminalSession::foregroundProcessName() const
{
    if (!m_iface) {
        return QString();
    }
    // A program started instead of a shell is not "in the foreground" of one, but it is what runs.
    const QString name = m_iface->foregroundProcessName().trimmed();
    return name.isEmpty() ? m_program : name;
}

QString TerminalSession::currentWorkingDirectory() const
{
    if (m_iface) {
        // KonsolePart only updates its value now and then, so ask the kernel first. In a nested
        // shell the inner one counts.
        QString dir;
        const int foregroundPid = m_iface->foregroundProcessId();
        if (foregroundPid > 0 && isShellName(m_iface->foregroundProcessName())) {
            dir = processDirectory(foregroundPid);
        }
        if (dir.isEmpty()) {
            dir = processDirectory(m_iface->terminalProcessId());
        }
        if (dir.isEmpty()) {
            dir = m_iface->currentWorkingDirectory();
        }
        if (!dir.isEmpty()) {
            return dir;
        }
    }
    return m_currentDir;
}

QStringList TerminalSession::availableProfiles() const
{
    return m_iface ? m_iface->availableProfiles() : QStringList();
}

QString TerminalSession::currentProfileName() const
{
    return m_iface ? m_iface->currentProfileName() : QString();
}

bool TerminalSession::setCurrentProfile(const QString &profileName)
{
    if (!m_iface || !m_iface->setCurrentProfile(profileName)) {
        return false;
    }
    checkTitleUpdate();
    return true;
}

bool TerminalSession::hasActiveForegroundProcess() const
{
    const QString name = foregroundProcessName();
    if (foregroundProcessId() <= 0 || name.isEmpty()) {
        return false;
    }
    // A shell waiting for input is idle
    return m_runsCommand || !isShellName(name);
}

QString TerminalSession::sessionTitle() const
{
    // Priority:
    // 1. Foreground process name (e.g. "vim", "python")
    // 2. Current working directory basename
    // 3. Profile name if custom
    // 4. "Terminal"
    if (m_iface) {
        const QString process = foregroundProcessName();
        if (!process.isEmpty() && !isShellName(process)) {
            return displayText(QFileInfo(process).fileName());
        }

        const QString cwd = currentWorkingDirectory();
        if (cwd == QDir::homePath()) {
            return QStringLiteral("~");
        }
        if (cwd == QDir::rootPath()) {
            return cwd;
        }
        const QString dirName = QFileInfo(cwd).fileName();
        if (!dirName.isEmpty()) {
            return displayText(dirName);
        }

        const QString profile = m_iface->currentProfileName();
        if (!profile.isEmpty() && profile != QStringLiteral("Built-in")) {
            return profile;
        }
    }

    return QStringLiteral("Terminal");
}

void TerminalSession::refresh()
{
    if (!m_iface) {
        return;
    }
    const QString dir = currentWorkingDirectory();
    if (dir != m_currentDir) {
        m_currentDir = dir;
        emit directoryChanged(dir);
    }
    checkTitleUpdate();
    lookUpGitHead();
}

void TerminalSession::onDirectoryChanged(const QString &)
{
    refresh();
}

void TerminalSession::checkTitleUpdate()
{
    const QString newTitle = sessionTitle();
    if (newTitle != m_lastTitle) {
        m_lastTitle = newTitle;
        emit titleChanged(newTitle);
    }
}

void TerminalSession::lookUpGitHead()
{
    // Off the GUI thread: the directory may be on a network mount that does not answer.
    if (m_gitLookupRunning) {
        return;
    }
    m_gitLookupRunning = true;

    const QPointer<TerminalSession> self(this);
    QThreadPool::globalInstance()->start([self, dir = m_currentDir] {
        const GitHead head = readGitHead(dir);
        QMetaObject::invokeMethod(qApp, [self, dir, head] {
            if (!self) {
                return;
            }
            self->m_gitLookupRunning = false;
            if (dir != self->m_currentDir) {
                self->lookUpGitHead();
            } else if (head != self->m_gitHead) {
                self->m_gitHead = head;
                emit self->gitHeadChanged();
            }
        }, Qt::QueuedConnection);
    });
}

// KonsolePart's actions are spread over two collections: its own, and the one of the session
// controller it merges in as a child client. Copy, paste, find and clear are all in the second.
QList<KActionCollection *> TerminalSession::actionCollections() const
{
    QList<KActionCollection *> collections;
    if (m_iface) {
        collections.append(m_part->actionCollection());
        const QList<KXMLGUIClient *> clients = m_part->childClients();
        for (KXMLGUIClient *client : clients) {
            collections.append(client->actionCollection());
        }
    }
    return collections;
}

bool TerminalSession::triggerAction(const QString &name)
{
    const QList<KActionCollection *> collections = actionCollections();
    for (KActionCollection *collection : collections) {
        if (QAction *action = collection->action(name)) {
            action->trigger();
            return true;
        }
    }
    qWarning() << "[TerminalSession] KonsolePart has no action named" << name;
    return false;
}

template<typename Handler>
void TerminalSession::redirectAction(const QString &name, Handler handler, const QString &text)
{
    const QList<KActionCollection *> collections = actionCollections();
    for (KActionCollection *collection : collections) {
        if (QAction *action = collection->action(name)) {
            disconnect(action, &QAction::triggered, nullptr, nullptr);
            connect(action, &QAction::triggered, this, handler);
            if (!text.isEmpty()) {
                action->setText(text);
            }
        }
    }
}

QObject *TerminalSession::controller() const
{
    if (m_iface) {
        const QList<KXMLGUIClient *> clients = m_part->childClients();
        for (KXMLGUIClient *client : clients) {
            if (auto *object = dynamic_cast<QObject *>(client)) {
                return object;
            }
        }
    }
    return nullptr;
}

void TerminalSession::setHostShortcuts(const QList<QKeySequence> &shortcuts)
{
    m_hostShortcuts = shortcuts;

    // Two actions with the same shortcut cancel each other out, so take ours away from KonsolePart.
    const QList<KActionCollection *> collections = actionCollections();
    for (KActionCollection *collection : collections) {
        const QList<QAction *> actions = collection->actions();
        for (QAction *action : actions) {
            QList<QKeySequence> kept = action->shortcuts();
            const auto removed = kept.removeIf([&shortcuts](const QKeySequence &key) { return shortcuts.contains(key); });
            if (removed > 0) {
                KActionCollection::setDefaultShortcuts(action, kept);
            }
        }
    }
}

void TerminalSession::onOverrideShortcut(QKeyEvent *event, bool &override)
{
    // KonsolePart gives shortcuts with a single modifier to the program unless the host objects.
    if (m_hostShortcuts.contains(QKeySequence(event->keyCombination()))) {
        override = false;
    }
}

bool TerminalSession::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_display) {
        if (event->type() == QEvent::MouseButtonPress) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            QClipboard::Mode source = QClipboard::Selection;
            if (pastesOnClick(mouse, &source)) {
                // As KonsolePart does: a double-click selection still waiting to be copied comes first.
                QMetaObject::invokeMethod(m_display, "copyToX11Selection", Q_ARG(bool, true));
                focusTerminal();
                requestPaste(source, mouse->button() == Qt::MiddleButton && mouse->modifiers().testFlag(Qt::ControlModifier));
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto *drop = static_cast<QDropEvent *>(event);
            if (!drop->mimeData()->hasUrls() && drop->mimeData()->hasText()) {
                sendInput(flattenDroppedText(drop->mimeData()->text()));
                drop->acceptProposedAction();
                focusTerminal();
                return true;
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

// Whether KonsolePart would answer this click by pasting, and from where.
bool TerminalSession::pastesOnClick(const QMouseEvent *event, QClipboard::Mode *source) const
{
    if (!m_iface || !m_display) {
        return false;
    }
    // KonsolePart shows an arrow while the program handles the mouse itself (vim, tmux, ...).
    const bool programHasMouse = m_display->cursor().shape() == Qt::ArrowCursor
        && !event->modifiers().testFlag(Qt::ShiftModifier);

    if (event->button() == Qt::MiddleButton) {
        const int mode = m_iface->profileProperty(QStringLiteral("MiddleClickPasteMode")).toInt();
        *source = mode == 1 ? QClipboard::Clipboard : QClipboard::Selection;
        return !programHasMouse;
    }
    if (event->button() == Qt::RightButton) {
        const int mode = m_iface->profileProperty(QStringLiteral("RightClickPasteMode")).toInt();
        *source = mode == 2 ? QClipboard::Clipboard : QClipboard::Selection;
        return mode != 0 && !(programHasMouse && event->modifiers().testFlag(Qt::ControlModifier));
    }
    return false;
}

void TerminalSession::requestPaste(QClipboard::Mode source, bool appendEnter)
{
    const QString text = pasteText(source);
    if (!m_pastesTrusted && checkPaste(text).needsConfirmation()) {
        emit pasteConfirmationNeeded(PasteRequest{text, source, appendEnter});
        return;
    }
    paste(source, appendEnter);
}

bool TerminalSession::confirmPaste(const PasteRequest &request)
{
    if (pasteText(request.source) != request.text) {
        requestPaste(request.source, request.appendEnter);
        return false;
    }
    paste(request.source, request.appendEnter);
    return true;
}

void TerminalSession::paste(QClipboard::Mode source, bool appendEnter)
{
    // KonsolePart does the pasting, so bracketed paste and its control character check still apply.
    const char *slot = source == QClipboard::Clipboard ? "pasteFromClipboard" : "pasteFromX11Selection";
    if (!m_display || !QMetaObject::invokeMethod(m_display, slot, Q_ARG(bool, appendEnter))) {
        qWarning() << "[TerminalSession] KonsolePart cannot paste";
    }
}

void TerminalSession::copySelection()
{
    triggerAction(QStringLiteral("edit_copy"));
}

void TerminalSession::selectAll()
{
    triggerAction(QStringLiteral("select-all"));
}

void TerminalSession::clearScrollback()
{
    triggerAction(QStringLiteral("clear-history"));
}

void TerminalSession::clearScrollbackAndReset()
{
    triggerAction(QStringLiteral("clear-history-and-reset"));
}

bool TerminalSession::canZoomOut() const
{
    return m_display && m_display->font().pointSizeF() > 6; // KonsolePart's minimum
}

void TerminalSession::zoom(int steps)
{
    // KonsolePart has no actions for this, only the slots behind them.
    const char *slot = steps > 0 ? "increaseFontSize" : steps < 0 ? "decreaseFontSize" : "resetFontSize";
    QObject *target = controller();
    for (int i = 0; i < qMax(1, qAbs(steps)); ++i) {
        if (!target || !QMetaObject::invokeMethod(target, slot)) {
            qWarning() << "[TerminalSession] KonsolePart cannot change the font size";
            return;
        }
    }
}

QLineEdit *TerminalSession::findInput() const
{
    return m_display ? m_display->findChild<QLineEdit *>(QStringLiteral("search-edit")) : nullptr;
}

QString TerminalSession::beginFind()
{
    if (!triggerAction(QStringLiteral("edit_find"))) {
        return QString();
    }
    // The search is on now. KonsolePart's own bar only has to hold the text, not to be seen.
    QLineEdit *input = findInput();
    if (!input) {
        return QString();
    }
    input->parentWidget()->hide();
    return input->text();
}

void TerminalSession::setFindText(const QString &text)
{
    if (QLineEdit *input = findInput()) {
        input->setText(text);
    }
}

void TerminalSession::findNext()
{
    triggerAction(QStringLiteral("edit_find_next"));
}

void TerminalSession::findPrevious()
{
    triggerAction(QStringLiteral("edit_find_prev"));
}

void TerminalSession::endFind()
{
    // Its close button also removes the match marks from the scroll bar.
    const QLineEdit *input = findInput();
    auto *close = input ? input->parentWidget()->findChild<QAbstractButton *>(QStringLiteral("close-button")) : nullptr;
    if (close) {
        close->click();
    }
}

} // namespace Conjunction
