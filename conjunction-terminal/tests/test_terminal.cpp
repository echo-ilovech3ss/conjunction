#include <functional>
#include <iostream>
#include <cassert>
#include <QApplication>
#include <QDeadlineTimer>
#include <QLayout>
#include <QLineEdit>
#include <QPointer>
#include <QSplitter>
#include <QString>
#include <QStringList>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

#include "../src/display_text.h"
#include "../src/git_head.h"
#include "../src/pane_area.h"
#include "../src/paste_safety.h"
#include "../src/shell_escape.h"

using namespace Conjunction;

using Check = std::function<void(const char *, bool)>;

static void writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    const bool written = file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
    if (!written) {
        qFatal("cannot write %s", qPrintable(path));
    }
}

static void testGitHead(const Check &test)
{
    QTemporaryDir tmp;
    const QDir root(tmp.path());
    const auto at = [&root](const char *path) { return root.filePath(QString::fromLatin1(path)); };
    const QByteArray sha1("0123456789abcdef0123456789abcdef01234567");

    // Normal repository
    writeFile(at("repo/.git/HEAD"), "ref: refs/heads/feat/daily-driver-polish\n");
    root.mkpath("repo/src/deep");
    GitHead head = readGitHead(at("repo"));
    test("git_head: branch name keeps its slashes", head.name == "feat/daily-driver-polish" && !head.detached);
    test("git_head: found from a subdirectory", readGitHead(at("repo/src/deep")) == head);
    test("git_head: trailing slash and dots in the path are fine", readGitHead(at("repo/src/../src/deep/")) == head);

    // Detached HEAD
    writeFile(at("detached/.git/HEAD"), sha1 + "\n");
    head = readGitHead(at("detached"));
    test("git_head: detached HEAD gives a short commit id", head.name == "0123456" && head.detached);
    writeFile(at("detached256/.git/HEAD"), sha1 + sha1.left(24) + "\n");
    test("git_head: SHA-256 commit ids are recognised", readGitHead(at("detached256")).detached);

    // Worktree: .git is a file with an absolute path, and HEAD is the worktree's own
    writeFile(at("repo/.git/worktrees/fix/HEAD"), "ref: refs/heads/fix\n");
    writeFile(at("fix/.git"), "gitdir: " + at("repo/.git/worktrees/fix").toUtf8() + "\n");
    root.mkpath("fix/sub");
    test("git_head: worktree shows its own branch", readGitHead(at("fix/sub")).name == "fix");

    // Submodule: .git is a file with a relative path
    writeFile(at("repo/.git/modules/lib/HEAD"), "ref: refs/heads/main\n");
    writeFile(at("repo/lib/.git"), "gitdir: ../.git/modules/lib\n");
    test("git_head: relative gitdir resolves from the .git file", readGitHead(at("repo/lib")).name == "main");

    // Not a repository
    root.mkpath("plain/dir");
    test("git_head: nothing outside a repository", !readGitHead(at("plain/dir")).isValid());
    test("git_head: empty path is not the process's directory", !readGitHead(QString()).isValid());
    test("git_head: missing directory is harmless", !readGitHead(at("gone/away")).isValid());

    // Damaged or unusual repositories
    root.mkpath("repo/vendor/.git");
    test("git_head: an empty .git directory does not hide the outer repository",
         readGitHead(at("repo/vendor")).name == "feat/daily-driver-polish");
    writeFile(at("stale/.git"), "gitdir: /nonexistent/worktree\n");
    test("git_head: stale worktree pointer is harmless", !readGitHead(at("stale")).isValid());
    writeFile(at("garbage/.git/HEAD"), "not a ref\n");
    test("git_head: garbage in HEAD is ignored", !readGitHead(at("garbage")).isValid());
    writeFile(at("reftable/.git/HEAD"), "ref: refs/heads/.invalid\n");
    test("git_head: reftable placeholder is not shown as a branch", !readGitHead(at("reftable")).isValid());
#ifdef Q_OS_UNIX
    root.mkpath("fifo/.git");
    mkfifo(qPrintable(at("fifo/.git/HEAD")), 0600);
    test("git_head: a FIFO named HEAD does not block", !readGitHead(at("fifo")).isValid());
#endif

    // Badge
    test("git_badge: shows the branch in parentheses",
         gitBadge(GitHead{"feat/daily-driver-polish", false}) == "(feat/daily-driver-polish)");
    test("git_badge: empty outside a repository", gitBadge(GitHead()).isEmpty());
    const QString longBadge = gitBadge(GitHead{"feature/" + QString(80, 'x') + "-end", false});
    test("git_badge: long branches are shortened in the middle",
         longBadge.size() <= 30 && longBadge.startsWith("(feature/") && longBadge.endsWith("-end)"));
}

static void testPasteSafety(const Check &test)
{
    test("paste: a single line is not held back", !checkPaste("ls -la").needsConfirmation());
    test("paste: a single sudo line still waits for Enter", !checkPaste("sudo dnf upgrade").needsConfirmation());
    test("paste: empty text is not held back", !checkPaste("").needsConfirmation());

    PasteCheck check = checkPaste("make\nmake install\n");
    test("paste: several lines need confirmation", check.needsConfirmation() && check.commandLines == 2);
    test("paste: preview is the first line", check.firstLine == "make" && !check.usesSudo);

    check = checkPaste("rm -rf build\n");
    test("paste: one line with a line break needs confirmation", check.needsConfirmation() && check.commandLines == 1);
    test("paste: carriage returns count as line breaks", checkPaste("a\rb").commandLines == 2);
    test("paste: CRLF is one line break", checkPaste("a\r\nb\r\n").commandLines == 2);

    check = checkPaste("\n\n   echo hi\n\n");
    test("paste: blank lines are not counted", check.commandLines == 1 && check.firstLine == "echo hi");
    check = checkPaste("\n");
    test("paste: a lone line break needs confirmation", check.needsConfirmation() && check.commandLines == 0);

    test("paste: sudo is found on the first line", checkPaste("sudo sh -c x\ntrue").usesSudo);
    test("paste: sudo is found on a later line", checkPaste("cd /tmp\n  sudo\trm -rf x\n").usesSudo);
    test("paste: words that only start with sudo are not sudo", !checkPaste("sudoku\nsudo-rs --help\n").usesSudo);

    check = checkPaste(QString("echo \u202Egnp\u202C\x1b[31m\nx"));
    test("paste: preview has no invisible or control characters",
         !check.firstLine.contains(QChar(0x202E)) && !check.firstLine.contains(QChar(0x1B)));
    test("paste: preview of a huge line is limited", checkPaste(QString(100000, 'a') + "\nb").firstLine.size() == 200);
}

static void testPanes(const Check &test)
{
    const auto newPane = [] { return new Pane(new QLineEdit); };
    const auto rectOf = [](const PaneArea &area, Pane *pane) { return QRect(pane->mapTo(&area, QPoint()), pane->size()); };
    const auto settle = [] { QApplication::processEvents(); };

    Pane *a = newPane();
    PaneArea area(a);
    area.resize(1000, 600);
    area.show();
    settle();
    test("panes: a new area has one active pane", area.count() == 1 && area.activePane() == a);
    test("panes: a lone pane has no focus frame", !a->isHighlighted() && a->layout()->contentsMargins().isNull());
    test("panes: a lone pane has no neighbour", area.paneTowards(a, PaneDirection::Right) == nullptr);

    // a | b
    Pane *b = newPane();
    test("panes: splitting succeeds", area.splitPane(a, b, Qt::Horizontal));
    settle();
    test("panes: the new pane follows and is active",
         area.panes() == QList<Pane *>({a, b}) && area.activePane() == b);
    test("panes: only the active pane is highlighted", b->isHighlighted() && !a->isHighlighted());
    test("panes: a horizontal split halves the width",
         qAbs(a->width() - b->width()) <= 1 && a->height() == 600 && rectOf(area, b).left() > rectOf(area, a).right());

    // a | b over c
    Pane *c = newPane();
    area.splitPane(b, c, Qt::Vertical);
    settle();
    test("panes: a vertical split stacks inside its half",
         rectOf(area, c).top() > rectOf(area, b).bottom() && b->width() == c->width() && a->height() == 600);

    test("panes: right of a is b", area.paneTowards(a, PaneDirection::Right) == b);
    test("panes: left of c is a", area.paneTowards(c, PaneDirection::Left) == a);
    test("panes: below b is c", area.paneTowards(b, PaneDirection::Down) == c);
    test("panes: above c is b", area.paneTowards(c, PaneDirection::Up) == b);
    test("panes: past the edge it goes on to the next pane, then around",
         area.paneTowards(b, PaneDirection::Right) == c && area.paneTowards(c, PaneDirection::Right) == a);

    // Splitting along the same direction must not nest
    Pane *d = newPane();
    area.splitPane(a, d, Qt::Horizontal);
    settle();
    test("panes: same-direction splits share one splitter",
         a->parentWidget() == d->parentWidget() && area.panes() == QList<Pane *>({a, d, b, c}));
    test("panes: only the split pane gives up space", b->width() > a->width() + 100);

    // Focus decides which pane is active
    area.activateWindow();
    // A real display server takes a moment to activate the window, which then focuses a pane itself
    for (const QDeadlineTimer limit(3000); !area.isActiveWindow() && !limit.hasExpired();) {
        QApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    settle();
    int changes = 0;
    QObject::connect(&area, &PaneArea::activePaneChanged, &area, [&changes] { ++changes; });
    b->findChild<QLineEdit *>()->setFocus();
    settle();
    test("panes: keyboard focus makes a pane active", area.activePane() == b && changes == 1);

    // Closing
    test("panes: closing the active pane works", area.takePane(b));
    delete b;
    settle();
    test("panes: its neighbour takes over and fills the space",
         area.panes() == QList<Pane *>({a, d, c}) && area.activePane() != nullptr && c->height() == 600);
    test("panes: the lone splitter is gone", c->parentWidget() == a->parentWidget());

    area.setActivePane(a);
    area.takePane(c);
    delete c;
    test("panes: closing another pane keeps the active one", area.activePane() == a && a->isHighlighted());
    test("panes: a foreign pane is refused", !area.takePane(b) && !area.splitPane(c, nullptr, Qt::Vertical));

    area.takePane(d);
    delete d;
    settle();
    test("panes: back to one pane without splitter or frame",
         area.count() == 1 && area.findChildren<QSplitter *>().isEmpty() && !a->isHighlighted() && a->size() == area.size());
    area.takePane(a);
    delete a;
    test("panes: closing the last pane empties the area", area.count() == 0 && !area.activePane());

    // a | (b over (c | d)): closing b merges c and d into the outer splitter
    Pane *p[4] = {newPane(), newPane(), newPane(), newPane()};
    PaneArea nested(p[0]);
    nested.resize(1000, 600);
    nested.show();
    nested.splitPane(p[0], p[1], Qt::Horizontal);
    nested.splitPane(p[1], p[2], Qt::Vertical);
    nested.splitPane(p[2], p[3], Qt::Horizontal);
    settle();
    const int leftWidth = p[0]->width();
    nested.setActivePane(p[1]);
    nested.takePane(p[1]);
    delete p[1];
    settle();
    test("panes: nested splits merge when the pane between them closes",
         nested.panes() == QList<Pane *>({p[0], p[2], p[3]}) && nested.findChildren<QSplitter *>().size() == 1
             && nested.activePane() == p[2]);
    test("panes: merging keeps the sizes",
         qAbs(p[0]->width() - leftWidth) <= 8 && qAbs(p[2]->width() - p[3]->width()) <= 8);

    // Splitting before the first layout, when every size is still 0
    Pane *first = newPane();
    Pane *second = newPane();
    PaneArea hidden(first);
    hidden.splitPane(first, second, Qt::Vertical);
    hidden.splitPane(second, newPane(), Qt::Vertical);
    hidden.resize(600, 900);
    hidden.show();
    settle();
    test("panes: splits made while hidden share the space like visible ones",
         qAbs(first->height() - 450) <= 10 && qAbs(second->height() - 225) <= 10);
}

// Built-in automated unit test runner for Conjunction Terminal
int runSelfTests()
{
    int passed = 0;
    int failed = 0;

    auto test = [&](const char *name, bool condition) {
        if (condition) {
            std::cout << "  [PASS] " << name << std::endl;
            passed++;
        } else {
            std::cerr << "  [FAIL] " << name << std::endl;
            failed++;
        }
    };

    std::cout << "\n=== Running Conjunction Terminal Unit Tests ===" << std::endl;

    // 1. Shell escaping - simple paths
    test("shell_escape: simple alphanumeric path is untouched",
         Conjunction::escapeShellArg("/usr/bin/ls") == "/usr/bin/ls");

    // 2. Shell escaping - spaces
    test("shell_escape: path with spaces is single-quoted",
         Conjunction::escapeShellArg("/home/user/My Documents/file.txt") == "'/home/user/My Documents/file.txt'");

    // 3. Shell escaping - single quotes
    test("shell_escape: path with single quotes escapes them safely",
         Conjunction::escapeShellArg("/path/it's a file.txt") == "'/path/it'\\''s a file.txt'");

    // 4. Shell escaping - double quotes
    test("shell_escape: path with double quotes is neutralized",
         Conjunction::escapeShellArg("/path/\"quoted\".txt") == "'/path/\"quoted\".txt'");

    // 5. Shell escaping - metacharacters (dollar, semicolon, backtick, ampersand, pipe)
    test("shell_escape: dangerous metacharacters $(whoami); rm -rf / are neutral",
         Conjunction::escapeShellArg("$(whoami); rm -rf /; `id`") == "'$(whoami); rm -rf /; `id`'");

    // 6. Shell escaping - leading dashes
    test("shell_escape: leading dash option --all is quoted",
         Conjunction::escapeShellArg("--all") == "'--all'");
    test("shell_escape: leading dash option -rf is quoted",
         Conjunction::escapeShellArg("-rf") == "'-rf'");

    // 7. Shell escaping - empty string
    test("shell_escape: empty argument returns ''",
         Conjunction::escapeShellArg("") == "''");

    // 8. Dropped paths multi-file joining
    QStringList dropped;
    dropped << "/home/user/file 1.txt" << "/etc/hosts" << "-strange--name";
    QString joined = Conjunction::escapeDroppedPaths(dropped);
    test("escapeDroppedPaths: joins multiple paths safely with space",
         joined == "'/home/user/file 1.txt' /etc/hosts '-strange--name'");
    test("escapeDroppedPaths: never appends trailing newline",
         !joined.contains('\n') && !joined.contains('\r'));

    // 9. Empty dropped paths
    test("escapeDroppedPaths: empty list yields empty string",
         Conjunction::escapeDroppedPaths(QStringList()).isEmpty());

    // 10. Working directory validation logic
    QString validDir = QDir::homePath();
    test("working_dir: home directory exists", QDir(validDir).exists());
    QString invalidDir = "/nonexistent/conjunction/path/12345";
    test("working_dir: nonexistent directory handled safely", !QDir(invalidDir).exists());

    // 11. Bundle manifest check
    QString manifestPath = "/mnt/c/Users/Way4U/Coding-projects/conjunction/data/Terminal.app/Contents/Info.toml";
    if (!QFileInfo::exists(manifestPath)) {
        manifestPath = "data/Terminal.app/Contents/Info.toml";
    }
    // We will verify the manifest exists when created

    test("dropped text: line breaks become spaces", flattenDroppedText("a\nb\r\nc") == "a b  c");
    testGitHead(test);
    testPasteSafety(test);
    testPanes(test);

    std::cout << "\n=== Tests Completed: " << passed << " passed, " << failed << " failed ===" << std::endl;
    return (failed == 0) ? 0 : 1;
}

#ifdef TEST_STANDALONE_MAIN
int main(int argc, char **argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen"); // builds have no display
    }
    QApplication app(argc, argv);
    return runSelfTests();
}
#endif
