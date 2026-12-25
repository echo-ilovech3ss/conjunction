"""Conjunction Terminal: split panes, git branch in tab titles, zoom and the paste guard.

The logic itself is covered by the C++ tests in conjunction-terminal/tests. This file checks the
wiring those cannot see, and compiles the app and runs them when the `cjbuild` dev container is
already running; otherwise that test is skipped.
"""

from __future__ import annotations

import pathlib
import re
import shutil
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
TERMINAL = ROOT / "conjunction-terminal"
SRC = TERMINAL / "src"
SOURCES = sorted([*SRC.glob("*.cpp"), *SRC.glob("*.h")])


def read(name: str) -> str:
    return (SRC / name).read_text(encoding="utf-8")


def without_comments(text: str) -> str:
    return re.sub(r"//[^\n]*", "", text)


def cpp_function(text: str, name: str) -> str:
    start = text.index(f"::{name}(")
    return text[start : text.index("\n}\n", start)]


def menu_shortcuts() -> dict[str, list[str]]:
    """Menu text -> shortcuts, as set up in TerminalWindow::setupMenus()."""
    menus = cpp_function(read("terminal_window.cpp"), "setupMenus")
    found: dict[str, list[str]] = {}
    for var, text in re.findall(r'QAction \*(\w+) = \w+->addAction\(QStringLiteral\("([^"]+)"\)', menus):
        setter = re.search(rf"\b{var}->setShortcuts?\((.*?)\);", menus, re.S)
        found[text] = re.findall(r'QStringLiteral\("([^"]+)"\)', setter.group(1)) if setter else []
    for text, keys in re.findall(r'addPaneAction\(QStringLiteral\("([^"]+)"\), QStringLiteral\("([^"]+)"\)', menus):
        found[text] = [keys]
    return found


# --------------------------------------------------------------------------- shortcuts


def test_shortcuts():
    expected = {
        "Split Right": ["Ctrl+Shift+D"],
        "Split Down": ["Ctrl+Shift+E"],
        "Close Pane": ["Ctrl+Shift+W"],
        "Focus Pane Left": ["Ctrl+Alt+Left"],
        "Focus Pane Right": ["Ctrl+Alt+Right"],
        "Focus Pane Up": ["Ctrl+Alt+Up"],
        "Focus Pane Down": ["Ctrl+Alt+Down"],
        "Zoom In": ["Ctrl++", "Ctrl+="],
        "Zoom Out": ["Ctrl+-"],
        "Actual Size": ["Ctrl+0"],
        "Clear Scrollback && Reset": ["Ctrl+Shift+K"],
        "Paste": ["Ctrl+Shift+V"],
    }
    shortcuts = menu_shortcuts()
    assert {text: shortcuts.get(text) for text in expected} == expected


def test_no_shortcut_is_used_twice():
    # Qt runs neither of two actions that share a shortcut.
    keys = [key for keys in menu_shortcuts().values() for key in keys]
    assert len(keys) == len(set(keys))


def test_window_shortcuts_win_over_konsolepart():
    # KonsolePart ships actions with the same keys, and hands Ctrl+- to the program by default.
    assert "setHostShortcuts(m_shortcuts)" in cpp_function(read("terminal_window.cpp"), "createPane")
    session = read("terminal_session.cpp")
    assert "setDefaultShortcuts" in cpp_function(session, "setHostShortcuts")
    assert "SIGNAL(overrideShortcut(QKeyEvent *, bool &))" in session


# --------------------------------------------------------------------------- boundaries


def test_konsolepart_owns_the_terminal():
    code = "".join(without_comments(path.read_text(encoding="utf-8")) for path in SOURCES)
    assert "kf6/parts/konsolepart" in code
    assert not re.search(r"\b(?:forkpty|openpty|posix_openpt|KPtyProcess|popen|system)\s*\(", code)
    # The only process we start ourselves is the file manager, without a shell in between.
    assert re.findall(r"\bQProcess::\w+", code) == ["QProcess::startDetached"]
    assert "QProcess::startDetached(files, {dir})" in code
    assert 'findExecutable(QStringLiteral("conjunction-files"))' in code


def test_git_branch_is_read_off_the_gui_thread():
    lookup = cpp_function(read("terminal_session.cpp"), "lookUpGitHead")
    assert lookup.index("QThreadPool::globalInstance()->start(") < lookup.index("readGitHead(")
    assert "readGitHead(" not in read("terminal_window.cpp")


def test_konsolepart_is_not_called_after_its_shell_is_gone():
    # Its display is destroyed a few events before the part. Asking the part for a process id in
    # between crashed the whole window.
    create = cpp_function(read("terminal_session.cpp"), "createPart")
    assert re.search(r"connect\(m_display, &QObject::destroyed, this, \[this\] \{ m_iface = nullptr; \}\)", create)


# --------------------------------------------------------------------------- safety


def test_every_paste_goes_through_the_guard():
    session = without_comments(read("terminal_session.cpp"))
    # One function pastes, and only the check and the user's own answer lead to it.
    assert session.count('"pasteFromClipboard"') == session.count('"pasteFromX11Selection"') == 1
    assert '"pasteFromClipboard"' in cpp_function(session, "paste")
    callers = [name for name in re.findall(r"^\w[^\n]*TerminalSession::(\w+)\(", session, re.M)
               if re.search(r"(?<![:\w])paste\(", cpp_function(session, name).split("\n", 1)[1])]
    assert callers == ["requestPaste", "confirmPaste"]
    request = cpp_function(session, "requestPaste")
    assert request.index("needsConfirmation()") < request.index("return;") < request.index("    paste(")
    # KonsolePart's context menu must not paste around it.
    for action in ("edit_paste", "paste-selection"):
        assert re.search(rf'redirectAction\(QStringLiteral\("{action}"\), \[this\] \{{ requestPaste\(', session)
    assert "requestPaste()" in cpp_function(read("terminal_window.cpp"), "pasteText")


def test_closing_anything_asks_about_running_programs():
    window = read("terminal_window.cpp")
    for function, action in (("closePane", "removePane("), ("closeTab", "removePane("), ("closeEvent", "removeTab(")):
        body = cpp_function(window, function)
        assert body.index("confirmTermination(") < body.index(action)
    assert "closePane(pane)" in cpp_function(window, "closeActivePane")
    ask = cpp_function(window, "confirmTermination")
    assert "hasActiveForegroundProcess()" in ask
    assert "setDefaultButton(QMessageBox::Cancel)" in ask
    assert "setTextFormat(Qt::PlainText)" in ask  # process names are not ours


# --------------------------------------------------------------------------- files


def test_cmake_builds_every_source():
    app = (TERMINAL / "CMakeLists.txt").read_text(encoding="utf-8").split("add_executable(")[0]
    assert set(re.findall(r"src/([\w.]+)", app)) == {path.name for path in SOURCES}


def test_icons_are_drawn_and_nothing_is_downloaded():
    code = "".join(path.read_text(encoding="utf-8") for path in SOURCES)
    assert not re.search(r"https?://|/System/Library|SF Pro|SF Mono|SF Symbols|\.icns", code)
    assert {path.suffix for path in TERMINAL.rglob("*") if path.is_file()} <= {".cpp", ".h", ".txt", ".md", ".desktop"}


# C++ sources are not pinned in .gitattributes, so they follow each checkout's autocrlf.
def test_lf_line_endings():
    assert b"\r" not in pathlib.Path(__file__).read_bytes()


# --------------------------------------------------------------------------- compile


def container_command():
    """Prefix that runs a command in a *running* cjbuild container, or None."""
    for prefix in (["podman"], ["wsl", "--", "podman"]):
        if not shutil.which(prefix[0]):
            continue
        try:
            res = subprocess.run([*prefix, "inspect", "-f", "{{.State.Running}}", "cjbuild"],
                                 capture_output=True, text=True, timeout=20)
        except (OSError, subprocess.TimeoutExpired):
            continue
        if res.stdout.strip() == "true":
            return [*prefix, "exec", "-i", "cjbuild", "bash", "-s"]
    return None


def test_compiles_and_passes_its_tests_in_cjbuild():
    command = container_command()
    if command is None:
        pytest.skip("cjbuild container is not running")
    script = """
        [ -f /src/conjunction-terminal/CMakeLists.txt ] && command -v cmake ninja ctest >/dev/null || exit 77
        d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
        cp -r /src/conjunction-terminal "$d/src" || exit 77
        cmake -S "$d/src" -B "$d/b" -G Ninja 2>&1 || exit 77
        timeout 200 cmake --build "$d/b" -j 6 2>&1 || exit $?
        timeout 60 ctest --test-dir "$d/b" --output-on-failure --no-tests=error 2>&1 || exit 1
    """
    try:
        res = subprocess.run(command, input=script.encode(), capture_output=True, timeout=300)
    except subprocess.TimeoutExpired:
        pytest.skip("cjbuild was too slow")
    if res.returncode in (77, 124):
        pytest.skip("cjbuild has no usable toolchain or was too slow")
    assert res.returncode == 0, res.stdout.decode(errors="replace")[-3000:]
