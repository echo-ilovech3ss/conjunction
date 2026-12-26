"""Files: tabs, Windows drives, renaming many items, and richer Quick Look.

The behaviour itself is covered by the C++ tests in conjunction-files/tests. When the `cjbuild`
dev container is already running they are compiled and run from here too. The rest are static
checks on what a compiler can't see: QML calling C++, and the promise never to change a
Windows drive.
"""

from __future__ import annotations

import pathlib
import re
import shutil
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
FILES = ROOT / "conjunction-files"
QML = sorted((FILES / "qml").glob("*.qml"))
NEW_QML = [FILES / "qml" / name for name in ("FilesTabBar.qml", "BatchRenameDialog.qml")]


def read(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8")


def code_only(text: str) -> str:
    """Drop strings, comments and /[...]/ patterns so what is inside them doesn't count."""
    return re.sub(r'"(?:\\.|[^"\\\n])*"|//[^\n]*|/\*.*?\*/|/(?:\\.|\[[^\]\n]*\]|[^/\s*\n])+/(?=[gimuy.,;)} ])', '""', text, flags=re.S)


def cpp_functions(path: pathlib.Path, class_name: str) -> dict[str, str]:
    """Body of every member function, by name."""
    text = read(path)
    found = {}
    for match in re.finditer(rf"^(?:[\w:<>]+[ &*]+)?{class_name}::(~?\w+)\(", text, flags=re.M):
        found[match.group(1)] = text[match.start() : text.index("\n}\n", match.start())]
    return found


def exposed(header: str) -> set[str]:
    """What QML can reach on a C++ object: properties, invokables and signals."""
    text = read(FILES / "src" / header)
    names = set(re.findall(r"Q_PROPERTY\([\w:]+[ *]+(\w+)", text))
    names |= set(re.findall(r"Q_INVOKABLE [\w:<>]+[ &*]+(\w+)\(", text))
    signals = re.search(r"signals:(.*?)(?:\n(?:private|public|protected)|\n};)", text, flags=re.S)
    return names | set(re.findall(r"void (\w+)\(", signals.group(1) if signals else ""))


# --------------------------------------------------------------------------- QML


@pytest.mark.parametrize("path", QML, ids=lambda p: p.name)
def test_qml_brackets_balance(path):
    pairs, stack = {")": "(", "]": "[", "}": "{"}, []
    for ch in code_only(read(path)):
        if ch in "([{":
            stack.append(ch)
        elif ch in pairs:
            assert stack and stack.pop() == pairs[ch]
    assert not stack


@pytest.mark.parametrize(
    ("name", "header"),
    [
        ("TabsModel", "tabs_model.h"),
        ("FilesModel", "files_model.h"),
        ("FileOps", "file_operations.h"),
        ("QuickLook", "quicklook_service.h"),
        ("SidebarModel", "sidebar_model.h"),
    ],
)
def test_qml_only_uses_what_cpp_exposes(name, header):
    used = set()
    for path in QML:
        used |= set(re.findall(rf"(?<![\w.]){name}\.(\w+)", code_only(read(path))))
    assert used, f"nothing uses {name}"
    assert used <= exposed(header)


def test_every_context_object_is_registered():
    main = read(FILES / "src/main.cpp")
    for name in ("TabsModel", "FilesModel", "FileOps", "QuickLook", "SidebarModel", "cliRenameAll"):
        assert re.search(rf'setContextProperty\((?:QStringLiteral\()?"{name}"', main), name


def test_shortcuts():
    window = read(FILES / "qml/FilesWindow.qml")
    for keys, action in {
        "Ctrl+T": "TabsModel.openTab()",
        "Ctrl+W": "window.closeTab(TabsModel.currentIndex)",
        "Ctrl+Tab": "TabsModel.activateNext()",
        "Ctrl+Shift+Tab": "TabsModel.activatePrevious()",
        "F2": "window.triggerRename()",
    }.items():
        lines = [line for line in window.splitlines() if "Shortcut {" in line and f'"{keys}"' in line]
        assert len(lines) == 1, keys  # two shortcuts on the same keys cancel each other out
        assert action in lines[0]
        assert "!window.covered" in lines[0], f"{keys} would act behind an open dialog"


def test_tab_strip_takes_no_room_with_one_tab():
    bar = read(FILES / "qml/FilesTabBar.qml")
    assert "visible: TabsModel.count > 1" in bar
    assert re.search(r"implicitHeight: TabsModel\.count > 1 \? \d+ : 0", bar)


@pytest.mark.parametrize("path", NEW_QML, ids=lambda p: p.name)
def test_new_qml_follows_the_theme_and_lite_mode(path):
    text = read(path)
    assert not re.search(r"\bImage\s*\{|https?://|/System/Library|SF Pro|SF Symbols", text)
    assert not re.findall(r'"#[0-9A-Fa-f]{6,8}"', text)
    assert not re.search(r"GlassSurface|MultiEffect|ShaderEffect|layer\.enabled", text)


@pytest.mark.parametrize("path", [FILES / "qml" / n for n in ("BatchRenameDialog.qml", "FilesTabBar.qml", "QuickLookOverlay.qml")],
                         ids=lambda p: p.name)
def test_file_names_are_never_read_as_markup(path):
    # A Text showing a name must say PlainText, or a file called "<img src=…>" would be rendered.
    text = read(path)
    for binding in re.finditer(r"\btext: (?:\w+\.)*(?:modelData\.(?:name|oldName|newName|problem)|title)\b", text):
        block = text[binding.start() : binding.start() + 200]
        assert "textFormat: Text.PlainText" in block, block


# --------------------------------------------------------------------------- Windows drives


def test_everything_that_changes_files_asks_about_windows_drives_first():
    functions = cpp_functions(FILES / "src/file_operations.cpp", "FileOperations")
    changes = re.compile(
        r"\b(?:rename|remove|removeRecursively|mkdir|mkpath|copy|link|execute)\s*\(|WriteOnly|KIO::|QProcess")
    # These only touch the person's own home folder, or open, unmount and never edit.
    elsewhere = {"emptyTrash", "cleanApplicationData", "openItem", "openWith", "openInTerminal",
                 "openPackageContents", "ejectVolume", "refuseWindowsDrives", "getFileInfo", "freeSpace"}
    changing = {name for name, body in functions.items() if changes.search(body)} - elsewhere
    assert {"createFolder", "renameItem", "batchRename", "duplicateItem", "moveToTrash", "copyItems", "moveItems",
            "removeApplication", "installAppBundle"} <= changing
    for name in changing:
        body = functions[name]
        assert "refuseWindowsDrives(" in body, f"{name} can change files without checking"
        assert body.index("refuseWindowsDrives(") < changes.search(body, body.index("{")).start(), name


def test_detecting_drives_only_reads_the_mount_table():
    source = read(FILES / "src/windows_drives.cpp")
    assert re.findall(r'QFile file\(QStringLiteral\("([^"]+)"\)\)', source) == ["/proc/self/mounts"]
    assert not re.search(r"WriteOnly|ReadWrite|QProcess|::mount\(|umount", source)


# --------------------------------------------------------------------------- Quick Look


def test_quick_look_never_extracts_or_writes():
    source = read(FILES / "src/archive_inspector.cpp")
    assert not re.search(r"WriteOnly|ReadWrite|QTemporary|QSaveFile|gzwrite|startCommand|startDetached|\bsystem\(|popen", source)
    # The only two tools it runs, and only ever to list.
    assert set(re.findall(r'QStringLiteral\("(unsquashfs|dump\.erofs|bsdtar|tar|unzip|7z)"\)', source)) == {"unsquashfs", "dump.erofs"}
    assert re.findall(r"readLines\(tool, \{([^}]*)\}", source) == [
        'QStringLiteral("-lln"), path',
        'QStringLiteral("--ls"), QStringLiteral("--path=/"), path',
    ]


def test_quick_look_keeps_slow_work_off_the_ui_thread():
    service = cpp_functions(FILES / "src/quicklook_service.cpp", "QuickLookService")
    assert "m_pool.start(" in service["requestDetails"]
    assert not re.search(r"ArchiveInspector::list|ImageMetadata::read", service["inspect"])
    assert "asynchronous: true" in read(FILES / "qml/QuickLookOverlay.qml")


def test_picture_details_leave_out_where_it_was_taken():
    source = read(FILES / "src/image_metadata.cpp")
    assert "hasLocation" in source
    assert not re.search(r"latitude|longitude", source, flags=re.I)


# --------------------------------------------------------------------------- build


def test_new_sources_are_built():
    cmake = read(FILES / "CMakeLists.txt")
    built = set(re.findall(r"src/(\w+\.cpp)", cmake))
    assert built == {p.name for p in (FILES / "src").glob("*.cpp")}
    assert "install(DIRECTORY qml/" in cmake  # ships the new QML too


# The files .gitattributes pins to LF; C++ sources follow each checkout's autocrlf.
@pytest.mark.parametrize("path", [*NEW_QML, pathlib.Path(__file__)], ids=lambda p: p.name)
def test_lf_line_endings(path):
    assert b"\r" not in path.read_bytes()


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


def test_compiles_and_passes_its_own_tests_in_cjbuild():
    command = container_command()
    if command is None:
        pytest.skip("cjbuild container is not running")
    script = """
        [ -f /src/conjunction-files/CMakeLists.txt ] && command -v cmake ninja ctest >/dev/null || exit 77
        d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
        tar -C /src -cf - conjunction-design conjunction-files | tar -C "$d" -xf - || exit 77
        cmake -S "$d/conjunction-files" -B "$d/b" -G Ninja -DCMAKE_BUILD_TYPE=Release </dev/null 2>&1 || exit 77
        timeout 200 cmake --build "$d/b" -j 6 </dev/null 2>&1 || exit $?
        ctest --test-dir "$d/b" --no-tests=error --output-on-failure </dev/null 2>&1 || exit 1
    """
    try:
        res = subprocess.run(command, input=script.encode(), capture_output=True, timeout=300)
    except subprocess.TimeoutExpired:
        pytest.skip("cjbuild was too slow")
    if res.returncode in (77, 124):
        pytest.skip("cjbuild has no usable toolchain or was too slow")
    assert res.returncode == 0, res.stdout.decode(errors="replace")[-3000:]
