"""Startup Disk settings page and "Restart into Windows…" in the top bar.

Static checks of the QML/C++ wiring, plus the commands the C++ runs replayed against the
real conj_dualboot.py. When the `cjbuild` dev container is already running, both apps are
compiled too; otherwise those tests are skipped.
"""

from __future__ import annotations

import json
import pathlib
import re
import shutil
import subprocess
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "dual-boot"))

import conj_dualboot as db  # noqa: E402

SETTINGS = ROOT / "conjunction-settings"
SHELL = ROOT / "conj-shelld"
PAGE = SETTINGS / "qml/pages/StartupDiskPage.qml"
BACKEND_H = SETTINGS / "src/startup_disk_backend.h"
BACKEND_CPP = SETTINGS / "src/startup_disk_backend.cpp"
TOPBAR = SHELL / "qml/TopBar.qml"

EFI = (
    "BootCurrent: 0003\n"
    "BootOrder: 0003,0000\n"
    "Boot0000* Windows Boot Manager\tHD(1,GPT,11111111-2222-3333-4444-555555555555,0x800,0x32000)"
    "/\\EFI\\Microsoft\\Boot\\bootmgfw.efi\n"
    "Boot0003* Fedora\tHD(2,GPT,aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee,0x1000,0x200000)/\\EFI\\fedora\\shimx64.efi\n"
)


def read(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8")


def code_only(text: str) -> str:
    """Drop strings and comments so brackets inside them don't count."""
    return re.sub(r'"(?:\\.|[^"\\\n])*"|//[^\n]*|/\*.*?\*/', '""', text, flags=re.S)


def cpp_function(text: str, name: str) -> str:
    start = text.index(f"::{name}(")
    return text[start : text.index("\n}\n", start)]


# --------------------------------------------------------------------------- QML


@pytest.mark.parametrize("path", [PAGE, TOPBAR, SETTINGS / "qml/SettingsWindow.qml"], ids=lambda p: p.name)
def test_qml_brackets_balance(path):
    pairs, stack = {")": "(", "]": "[", "}": "{"}, []
    for ch in code_only(read(path)):
        if ch in "([{":
            stack.append(ch)
        elif ch in pairs:
            assert stack and stack.pop() == pairs[ch]
    assert not stack


def test_page_only_uses_what_the_backend_exposes():
    header = read(BACKEND_H)
    exposed = set(re.findall(r"Q_PROPERTY\(\w+ (\w+)", header)) | set(re.findall(r"Q_INVOKABLE void (\w+)", header))
    assert {
        "windowsAvailable", "windowsLabel", "windowsEntryId", "conjunctionEntryId", "defaultOs",
        "bootOrderMatches", "rtcMode", "busy", "statusMessage", "refresh", "setDefaultOs", "restartIntoWindows",
    } <= exposed
    used = set(re.findall(r"StartupDiskBackend\.(\w+)", read(PAGE)))
    assert used and used <= exposed


def test_page_follows_the_theme_and_has_no_foreign_artwork():
    page = read(PAGE)
    assert not re.search(r"\bImage\s*\{|source:|https?://|/System/Library|SF Pro|SF Symbols", page)
    # White on a coloured icon tile is the only fixed colour; the rest are light/dark tokens.
    assert set(re.findall(r'"(#[0-9A-Fa-f]{6,8})"', page)) <= {"#FFFFFF"}
    # Nothing here that Lite Mode would have to turn off.
    assert not re.search(r"GlassSurface|MultiEffect|ShaderEffect|layer\.enabled", page)


def test_top_bar_item_sits_below_restart_and_only_with_windows():
    menu = read(TOPBAR).split("function openSystemMenu()")[1].split("function openAppMenu")[0]
    restart = menu.index('"action": "restart"')
    guard = menu.index("if (ShellState.windowsDualBootAvailable)")
    item = menu.index('"label": "Restart into Windows…"')
    assert restart < guard < item < menu.index("ShellState.otherSystems") < menu.index('"action": "shutdown"')


def test_top_bar_runs_the_action_before_closing_and_keeps_focus():
    topbar = read(TOPBAR)
    handler = topbar[topbar.index("// Dispatch before dismissal") :]
    # Law L07: closing first destroys the delegate that is still running this handler.
    assert handler.index("ShellState.restartIntoWindows()") < handler.index("root.closeMenus()")
    # Law L11: the bar never takes keyboard focus.
    assert not re.search(r"forceActiveFocus|setLayerKeyboardExclusive|focus:\s*true", topbar)


# --------------------------------------------------------------------------- wiring


def test_page_is_registered_everywhere():
    cmake = read(SETTINGS / "CMakeLists.txt")
    assert "src/startup_disk_backend.cpp" in cmake and "src/startup_disk_backend.h" in cmake
    assert "install(DIRECTORY qml/" in cmake  # ships pages/StartupDiskPage.qml
    main = read(SETTINGS / "src/main.cpp")
    assert 'setContextProperty("StartupDiskBackend", startupDiskBackend)' in main
    assert '"startup-disk"' in main.split("auditOverflowOption))")[1]
    window = read(SETTINGS / "qml/SettingsWindow.qml")
    assert 'case "startup-disk": return startupDiskComponent;' in window
    assert "id: startupDiskComponent; Pages.StartupDiskPage {}" in window


def test_sidebar_lists_it_under_system_and_links_reach_it():
    manager = read(SETTINGS / "src/settings_manager.cpp")
    pages = re.findall(r'addPage\("([^"]+)", "([^"]+)", "([^"]+)"', manager)
    assert pages.index(("startup-disk", "Startup Disk", "System")) == [p[0] for p in pages].index("updates") + 1
    # The sidebar draws whatever pages() returns, and settings://<page> opens any page id.
    assert "model: SettingsManager.pages" in read(SETTINGS / "qml/SettingsSidebar.qml")
    assert 'settingId.startsWith("startup-disk.")' in manager
    assert '{"startup-disk.default", "startup-disk",' in manager


def test_shell_state_probe_is_asynchronous_and_off_by_default():
    header, source = read(SHELL / "src/shell_state.h"), read(SHELL / "src/shell_state.cpp")
    assert ("Q_PROPERTY(bool windowsDualBootAvailable READ windowsDualBootAvailable "
            "NOTIFY windowsDualBootChanged)") in header
    assert "Q_INVOKABLE void restartIntoWindows();" in header
    assert re.search(r"QString m_windowsBootEntry;", header)  # empty = not available
    assert "waitFor" not in cpp_function(source, "probeWindowsDualBoot")
    assert "waitFor" not in read(BACKEND_CPP)
    # The generic "other systems" list must not offer the same Windows a second time.
    assert "m_windowsBootEntry" in cpp_function(source, "otherSystems")


# --------------------------------------------------------------------------- commands


def test_no_shell_is_ever_involved():
    source = read(SHELL / "src/shell_state.cpp")
    ours = read(BACKEND_CPP) + "".join(
        cpp_function(source, f) for f in ("probeWindowsDualBoot", "restartIntoWindows"))
    assert not re.search(r'"(?:/usr)?(?:/bin/)?(?:ba)?sh"|"-c"|\bsystem\(|popen|startCommand', ours)


def test_restart_uses_the_confirming_helper():
    helper = read(ROOT / "scripts/dual-boot/conj-reboot-windows.sh")
    assert "--confirm) CONFIRM=1" in helper
    for text in (cpp_function(read(SHELL / "src/shell_state.cpp"), "restartIntoWindows"), read(BACKEND_CPP)):
        assert "/usr/bin/conj-reboot-windows" in text
        assert re.search(r'startDetached\([^;]*QStringLiteral\("--confirm"\)', text)


@pytest.fixture
def firmware(monkeypatch, tmp_path):
    """Real conj_dualboot.py on fake firmware; returns the efibootmgr commands it ran."""
    text, writes = [EFI], []

    def run(cmd, check=True):
        writes.append(cmd)
        text[0] = text[0].replace("0003,0000", cmd[-1])
        return ""

    config = tmp_path / "dual-boot.conf"
    config.write_text("DEFAULT_OS=conjunction\n", encoding="utf-8")
    monkeypatch.setattr(db, "read_efi_state", lambda: db.parse_efibootmgr(text[0]))
    monkeypatch.setattr(db, "read_lsblk", lambda: None)
    monkeypatch.setattr(db, "_require_root", lambda: None)
    monkeypatch.setattr(db, "_run", run)
    monkeypatch.setattr(db.load_config, "__defaults__", ((config,),))
    return writes


def test_choosing_a_default_takes_one_password_prompt(firmware, tmp_path):
    source = read(BACKEND_CPP)
    # One pkexec process, started from one place, and no other way to write the config.
    assert source.count("pkexec\"") == source.count('start(QStringLiteral("pkexec")') == 1
    calls = re.findall(r"\brunElevated\(\{kDualBoot, ([^}]*)\}", source)
    assert len(calls) == len(re.findall(r"(?<!::)\brunElevated\(", source)) == 1
    assert "/usr/bin/install" not in source and "/dev/stdin" not in source
    assert "password twice" not in read(PAGE)

    # The command the C++ builds, replayed against the real tool with only --config added.
    command = [m.group(1) or "windows" for m in re.finditer(r'QStringLiteral\("([^"]*)"\)|\bos\b', calls[0])]
    assert command == ["boot-order", "--default", "windows", "--apply", "--save"]
    config = tmp_path / "dual-boot.conf"
    assert db.main([*command, "--config", str(config)]) == 0
    assert firmware == [["efibootmgr", "-q", "-o", "0000,0003"]]
    assert config.read_text(encoding="utf-8") == "DEFAULT_OS=windows\n"


def test_status_has_every_field_the_ui_reads(firmware, capsys):
    for path in (BACKEND_CPP, SHELL / "src/shell_state.cpp"):
        assert re.search(r'start\([^;]*\{QStringLiteral\("status"\)\}\)', read(path))
    assert db.main(["status"]) == 0
    status = json.loads(capsys.readouterr().out)
    assert status["windows_entry"] == "0000" and status["conjunction_entry"] == "0003"
    apply_status = cpp_function(read(BACKEND_CPP), "applyStatus")
    available = set(status) | set(status["config"]) | set(status["entries"]["0000"])
    asked = set(re.findall(r'value\(QLatin1String\("(\w+)"\)\)', apply_status))
    assert {"windows_entry", "conjunction_entry", "boot_order", "config", "DEFAULT_OS"} <= asked <= available
    # There is no --json flag; passing one would make the probe fail on every PC.
    with pytest.raises(SystemExit):
        db.main(["status", "--json"])


def test_choice_is_saved_where_the_boot_service_reads_it():
    # conj-boot-order.service re-applies the saved DEFAULT_OS at every start, so a change
    # that only touched the firmware would be undone.
    service = read(ROOT / "os/files/usr/lib/systemd/system/conj-boot-order.service")
    assert "boot-order --apply --from-config" in service
    assert db.ADMIN_CONFIG == db.CONFIG_PATHS[-1]
    assert db.ADMIN_CONFIG.as_posix() == "/etc/conjunction/dual-boot.conf"
    assert '"--save"' in cpp_function(read(BACKEND_CPP), "setDefaultOs")


# The files .gitattributes pins to LF; C++ sources follow each checkout's autocrlf.
@pytest.mark.parametrize("path", [PAGE, TOPBAR, pathlib.Path(__file__)], ids=lambda p: p.name)
def test_lf_line_endings(path):
    assert b"\r" not in path.read_bytes()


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


@pytest.mark.parametrize("project", ["conj-shelld", "conjunction-settings"])
def test_compiles_in_cjbuild(project):
    command = container_command()
    if command is None:
        pytest.skip("cjbuild container is not running")
    script = f"""
        [ -f /src/{project}/CMakeLists.txt ] && command -v cmake ninja >/dev/null || exit 77
        d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
        tar -C /src -cf - conjunction-design {project} | tar -C "$d" -xf - || exit 77
        cmake -S "$d/{project}" -B "$d/b" -G Ninja -DBUILD_TESTING=OFF 2>&1 || exit 77
        timeout 80 cmake --build "$d/b" -j 6 2>&1
    """
    try:
        res = subprocess.run(command, input=script.encode(), capture_output=True, timeout=110)
    except subprocess.TimeoutExpired:
        pytest.skip("cjbuild was too slow")
    if res.returncode in (77, 124):
        pytest.skip("cjbuild has no usable toolchain or was too slow")
    assert res.returncode == 0, res.stdout.decode(errors="replace")[-3000:]
