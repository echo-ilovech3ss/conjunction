"""Settings cards "Sync Bluetooth Keys from Windows" and "System Health & Recovery".

The first half runs anywhere and checks the C++ against the real conj-sync-bt-keys and
conj-health-check. The second half needs the `cjbuild` dev container to be running already: it builds
Settings, opens the real window with fake tools on PATH, presses the real buttons and reads what is
on screen. Without the container those tests are skipped.
"""

from __future__ import annotations

import importlib.machinery
import importlib.util
import json
import pathlib
import re
import subprocess
import sys

import pytest
from test_startup_disk_ui import code_only, container_command, cpp_function, read

ROOT = pathlib.Path(__file__).resolve().parents[1]
SETTINGS = ROOT / "conjunction-settings"
BT_PAGE = SETTINGS / "qml/pages/BluetoothPage.qml"
UPDATES_PAGE = SETTINGS / "qml/pages/UpdatesPage.qml"
BT_CPP = SETTINGS / "src/bt_sync_backend.cpp"
HEALTH_CPP = SETTINGS / "src/boot_health_backend.cpp"
UPDATES_CPP = SETTINGS / "src/updates_backend.cpp"
SYNC_TOOL = ROOT / "scripts/dual-boot/sync-bt-keys-from-windows.py"
HEALTH_TOOL = ROOT / "os/files/usr/bin/conj-health-check"

ADAPTER, KEYBOARD, MOUSE = "00:1A:7D:DA:71:13", "AA:BB:CC:DD:EE:01", "11:22:33:44:55:66"
CLASSIC_KEY, BLE_KEY = "0F1E2D3C4B5A69788796A5B4C3D2E1F0", "A1B2C3D4E5F60718293A4B5C6D7E8F90"


def reg_bytes(key: str) -> str:
    return ",".join(re.findall("..", key.lower()))


KEYS = r"HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\BTHPORT\Parameters\Keys"
REG = f"""Windows Registry Editor Version 5.00

[{KEYS}\\001a7dda7113]
"aabbccddee01"=hex:{reg_bytes(CLASSIC_KEY)}

[{KEYS}\\001a7dda7113\\112233445566]
"LTK"=hex:{reg_bytes(BLE_KEY)}
"KeyLength"=dword:00000010
"EDIV"=dword:00001234
"ERand"=hex(b):01,02,03,04,05,06,07,08
"""


def load_script(path: pathlib.Path, name: str):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    before, sys.dont_write_bytecode = sys.dont_write_bytecode, True  # no __pycache__ in the OS image files
    try:
        loader.exec_module(module)
    finally:
        sys.dont_write_bytecode = before
    return module


# --------------------------------------------------------------------------- everywhere


@pytest.mark.parametrize("path", [BT_PAGE, UPDATES_PAGE], ids=lambda p: p.name)
def test_pages_are_plain_and_balanced(path):
    pairs, stack = {")": "(", "]": "[", "}": "{"}, []
    for ch in code_only(read(path)):
        if ch in "([{":
            stack.append(ch)
        elif ch in pairs:
            assert stack and stack.pop() == pairs[ch]
    assert not stack
    # No foreign artwork, and nothing Lite Mode would have to turn off.
    assert not re.search(r"\bImage\s*\{|https?://|/System/Library|SF Pro|SF Symbols", read(path))
    assert not re.search(r"GlassSurface|MultiEffect|ShaderEffect|layer\.enabled|Animation", read(path))


@pytest.mark.parametrize("page, name, header", [
    (BT_PAGE, "BtSyncBackend", "bt_sync_backend.h"),
    (UPDATES_PAGE, "BootHealthBackend", "boot_health_backend.h"),
    (UPDATES_PAGE, "UpdatesBackend", "updates_backend.h"),
])
def test_pages_only_use_what_the_backends_expose(page, name, header):
    text = read(SETTINGS / "src" / header)
    exposed = set(re.findall(r"Q_PROPERTY\(\w+ (\w+)", text)) | set(re.findall(r"Q_INVOKABLE void (\w+)", text))
    used = set(re.findall(rf"\b{name}\.(\w+)", read(page)))
    assert used and used <= exposed


def test_backends_are_built_and_registered():
    cmake, main = read(SETTINGS / "CMakeLists.txt"), read(SETTINGS / "src/main.cpp")
    for name, var in (("bt_sync_backend", "BtSyncBackend"), ("boot_health_backend", "BootHealthBackend")):
        assert f"src/{name}.cpp" in cmake and f"src/{name}.h" in cmake
        assert f'setContextProperty("{var}"' in main


def test_nothing_blocks_the_window_or_uses_a_shell():
    ours = read(BT_CPP) + read(HEALTH_CPP) + cpp_function(read(UPDATES_CPP), "refreshStatus")
    assert not re.search(r"waitFor|\.exec\(|getOpenFileName", ours)
    assert not re.search(r'"(?:/usr)?(?:/bin/)?(?:ba)?sh"|"-c"|\bsystem\(|popen|startCommand', ours)


def test_keys_are_never_requested_and_one_prompt_is_enough():
    source = read(BT_CPP)
    assert "show-keys" not in source and "extended" not in source
    assert source.count('"pkexec"') == 1 and '"pkexec"' in cpp_function(source, "sync")


def test_every_phrase_the_backend_looks_for_is_printed_by_the_real_tool():
    phrases = re.findall(r'(?:out|err)\.contains\(QLatin1String\("([^"]+)"\)\)', read(BT_CPP))
    assert len(phrases) >= 5
    for phrase in phrases:
        assert phrase in read(SYNC_TOOL)


def sync_patterns() -> list[str]:
    """The regular expressions in the C++: device line, choice of drives, drive that was read."""
    found = re.findall(r'QStringLiteral\("(\^[^"]*)"\)', read(BT_CPP))
    assert len(found) == 3
    return [p.replace("\\\\", "\\") for p in found]


def test_real_sync_tool_output_is_understood(tmp_path, capsys):
    tool = load_script(SYNC_TOOL, "bt_sync_tool")
    reg = tmp_path / "bt-keys.reg"
    reg.write_text(REG, encoding="utf-8")
    line = sync_patterns()[0]

    assert tool.main(["--reg", str(reg), "--dry-run"]) == 0
    out = capsys.readouterr().out
    assert re.findall(line, out, re.M) == [
        (ADAPTER, MOUSE, "'LongTermKey'"), (ADAPTER, KEYBOARD, "'LinkKey'")]
    assert CLASSIC_KEY not in out.upper() and BLE_KEY not in out.upper()

    # Success is reported even though nothing was written, so the exit code alone proves nothing.
    assert tool.main(["--reg", str(reg), "--apply", "--bluez-root", str(tmp_path / "bluez")]) == 0
    assert capsys.readouterr().err.count("info exists.") == 2


def test_real_sync_tool_names_the_windows_drive(monkeypatch, capsys):
    tool = load_script(SYNC_TOOL, "bt_sync_tool")
    _, choice, found = sync_patterns()
    hives = [pathlib.PurePosixPath(p) for p in ("/run/media/me/Win (C)/Windows/System32/config/SYSTEM", "/mnt/b/SYSTEM")]
    keys = {(ADAPTER, KEYBOARD): {"LinkKey": bytes.fromhex(CLASSIC_KEY)}}
    monkeypatch.setattr(tool, "read_windows_hive",
                        lambda path: tool.HiveKeys(keys, {ADAPTER: bytes(16)}, "ControlSet001", True, []))

    monkeypatch.setattr(tool, "find_system_hives", lambda: hives[:1])
    assert tool.main(["--auto-find", "--dry-run"]) == 0
    assert re.findall(found, capsys.readouterr().out, re.M) == [str(hives[0])]

    monkeypatch.setattr(tool, "find_system_hives", lambda: hives)
    assert tool.main(["--auto-find", "--dry-run"]) == 1
    assert re.findall(choice, capsys.readouterr().err, re.M) == [str(p) for p in hives]


def test_real_health_tool_has_every_field_the_backend_reads(tmp_path, monkeypatch):
    tool = load_script(HEALTH_TOOL, "conj_health_check")
    monkeypatch.setattr(tool, "STATE_DIR", str(tmp_path))
    monkeypatch.setattr(tool, "run", lambda *a, **k: (1, ""))  # `bootc status` as a normal user
    (tmp_path / "state.json").write_text(json.dumps({"deployments": {"sha256:a": {"healthy": True}}}))
    status = tool.show_status()
    asked = set(re.findall(r'health\.value\(QLatin1String\("(\w+)"\)\)', read(HEALTH_CPP)))
    assert asked == {"deployments", "digest", "max_failures", "rollback_available", "rollback_queued"}
    assert asked <= set(status)
    # Why os-state.json is needed as well: a normal user is not told which version is running.
    assert status["digest"] == "" and status["deployments"]
    source = read(HEALTH_TOOL)
    for field in re.findall(r'record\.value\(QLatin1String\("(\w+)"\)\)', read(HEALTH_CPP)):
        assert field in source


# The files .gitattributes pins to LF; C++ sources follow each checkout's autocrlf.
@pytest.mark.parametrize("path", [BT_PAGE, UPDATES_PAGE, pathlib.Path(__file__)], ids=lambda p: p.name)
def test_lf_line_endings(path):
    assert b"\r" not in path.read_bytes()


# --------------------------------------------------------------------------- in cjbuild

DRIVER_CMAKE = """
cmake_minimum_required(VERSION 3.16)
project(driver LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml DBus Widgets)
find_package(KF6Config REQUIRED)
find_package(KF6Solid REQUIRED)
find_package(KF6NetworkManagerQt REQUIRED)
qt_standard_project_setup()
file(GLOB BACKENDS ${SRC}/conjunction-settings/src/*.cpp ${SRC}/conjunction-settings/src/*.h)
list(FILTER BACKENDS EXCLUDE REGEX "main.cpp$")
add_executable(driver driver.cpp ${BACKENDS})
target_include_directories(driver PRIVATE ${SRC}/conjunction-settings/src)
target_link_libraries(driver PRIVATE Qt6::Quick Qt6::DBus Qt6::Widgets KF6::ConfigCore KF6::ConfigGui
    KF6::Solid KF6::NetworkManagerQt)
"""

# Opens SettingsWindow.qml like main.cpp does, then follows the steps in argv:
#   click:<button text>  pick:<path, in the open file dialog>  wait  dump  shot:<png>
DRIVER_CPP = r"""
#include <QApplication>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaProperty>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <cstdio>
#include "../src/conjunction-design/common/overflow_audit.h"
#include "audio_backend.h"
#include "bluetooth_backend.h"
#include "boot_health_backend.h"
#include "bt_sync_backend.h"
#include "display_backend.h"
#include "network_backend.h"
#include "settings_manager.h"
#include "startup_disk_backend.h"
#include "system_info.h"
#include "updates_backend.h"
#include "windows_backend.h"

static void walk(QQuickItem *item, const std::function<void(QQuickItem *)> &f)
{
    if (!item->isVisible()) return;
    f(item);
    for (QQuickItem *child : item->childItems()) walk(child, f);
}

static QJsonObject properties(const QObject *o)
{
    QJsonObject r;
    for (int i = QObject::staticMetaObject.propertyCount(); i < o->metaObject()->propertyCount(); ++i) {
        const QMetaProperty p = o->metaObject()->property(i);
        r[QString::fromLatin1(p.name())] = QJsonValue::fromVariant(p.read(o));
    }
    return r;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const QString page = qEnvironmentVariable("T_PAGE");
    const bool rtl = qEnvironmentVariableIsSet("T_RTL");
    if (rtl) app.setLayoutDirection(Qt::RightToLeft);
    SettingsManager settings;
    BtSyncBackend sync;
    UpdatesBackend updates;
    BootHealthBackend health(nullptr, qEnvironmentVariable("T_OS_STATE"));
    settings.setAppearanceMode(qEnvironmentVariable("T_MODE", "light"));
    settings.navigateTo(page, QString());

    QQmlApplicationEngine engine;
    engine.addImportPath(qEnvironmentVariable("T_QML"));
    QQmlContext *c = engine.rootContext();
    c->setContextProperty("SettingsManager", &settings);
    c->setContextProperty("SystemInfo", new SystemInfo(&app));
    c->setContextProperty("NetworkBackend", new NetworkBackend(&app));
    c->setContextProperty("BluetoothBackend", new BluetoothBackend(&app));
    c->setContextProperty("DisplayBackend", new DisplayBackend(&app));
    c->setContextProperty("AudioBackend", new AudioBackend(&app));
    c->setContextProperty("WindowsBackend", new WindowsBackend(&app));
    c->setContextProperty("UpdatesBackend", &updates);
    c->setContextProperty("StartupDiskBackend", new StartupDiskBackend(&app));
    c->setContextProperty("BtSyncBackend", &sync);
    c->setContextProperty("BootHealthBackend", &health);
    c->setContextProperty("initialRtl", rtl);
    c->setContextProperty("initialFontScale", qEnvironmentVariable("T_FONT", "1.0").toDouble());
    c->setContextProperty("initialStressMode", false);
    c->setContextProperty("initialWidth", qEnvironmentVariable("T_WIDTH", "740").toInt());
    c->setContextProperty("initialHeight", qEnvironmentVariable("T_HEIGHT", "625").toInt());
    engine.load(QUrl::fromLocalFile(qEnvironmentVariable("T_WINDOW")));
    if (engine.rootObjects().isEmpty()) return 3;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());

    // The longest time the event loop stood still while a tool was running.
    QElapsedTimer beat;
    beat.start();
    qint64 stall = 0;
    QTimer ticker;
    QObject::connect(&ticker, &QTimer::timeout, [&] { stall = qMax(stall, beat.restart()); });
    ticker.start(5);
    auto spin = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };

    spin(300);
    for (const QString &step : app.arguments().mid(1)) {
        const QString arg = step.section(':', 1);
        if (step.startsWith("click:")) {
            QQuickItem *target = nullptr;
            walk(window->contentItem(), [&](QQuickItem *i) {
                if (i->inherits("QQuickAbstractButton") && i->isEnabled() && i->property("text") == arg) target = i;
            });
            if (!target) { fprintf(stderr, "no enabled button: %s\n", qPrintable(arg)); return 4; }
            beat.restart();
            stall = 0;
            QMetaObject::invokeMethod(target, "clicked");
        } else if (step.startsWith("pick:")) {
            QList<QFileDialog *> open;
            for (QWidget *w : QApplication::topLevelWidgets())
                if (auto *d = qobject_cast<QFileDialog *>(w); d && d->isVisible()) open << d;
            if (open.size() != 1) { fprintf(stderr, "file dialogs open: %d\n", int(open.size())); return 5; }
            open.first()->selectFile(arg);
            spin(300);
            QMetaObject::invokeMethod(open.first(), "accept");
        } else if (step == "wait") {
            for (int i = 0; i < 400 && (sync.busy() || health.busy()); ++i) spin(50);
            spin(400); // conj-update status and the new layout
        } else if (step.startsWith("shot:")) {
            window->grabWindow().save(arg);
        } else if (step == "dump") {
            spin(150); // let the last change be laid out
            QJsonArray texts, buttons, overflow;
            walk(window->contentItem(), [&](QQuickItem *i) {
                const QString text = i->property("text").toString();
                if (text.isEmpty()) return;
                if (i->inherits("QQuickAbstractButton")) { if (i->isEnabled()) buttons << text; }
                else if (i->inherits("QQuickText")) texts << text;
            });
            for (const auto &f : Conjunction::OverflowAudit::auditWindow(window))
                overflow << f.kind + " | " + f.itemDesc + " | " + f.detail;
            // The shared audit leaves out what is inside a scrolling page, so check its width here.
            walk(window->contentItem(), [&](QQuickItem *i) {
                if (!i->inherits("QQuickText") || i->property("text").toString().isEmpty() || !i->parentItem()) return;
                const QRectF r = i->mapRectToScene(QRectF(0, 0, i->width(), i->height()));
                if (r.left() < -1 || r.right() > window->width() + 1
                    || i->property("paintedWidth").toReal() > i->width() + 2.5
                    || i->property("paintedHeight").toReal() > i->height() + 2.5)
                    overflow << "text outside its box | " + i->property("text").toString();
            });
            const QJsonObject o{{"sync", properties(&sync)}, {"health", properties(&health)}, {"texts", texts},
                                {"buttons", buttons}, {"overflow", overflow}, {"stall", stall}};
            printf("DUMP %s\n", QJsonDocument(o).toJson(QJsonDocument::Compact).constData());
            fflush(stdout);
        }
    }
    return 0;
}
"""

# Fake tools. Each one appends its command line to $T_LOG.
FAKES = {
    "conj-sync-bt-keys": f"""#!/bin/bash
echo "conj-sync-bt-keys $*" >> "$T_LOG"
hive=/run/media/me/Windows/Windows/System32/config/SYSTEM
case "$T_BT" in
  real) exec python3 -I "$T_SRC/scripts/dual-boot/sync-bt-keys-from-windows.py" --bluez-root "$T_BLUEZ" "$@" ;;
  none) echo "No Windows drive found under /mnt, /run/media, /media. Mount (and unlock) it first." >&2; exit 1 ;;
  many) if [ "$1" = --auto-find ]; then
          echo "Found more than one Windows installation. Choose one with --hive:" >&2
          echo "  /run/media/me/A/Windows/System32/config/SYSTEM" >&2; echo "  /mnt/b/Windows/System32/config/SYSTEM" >&2
          exit 1
        fi; hive=$2 ;;
  broken) echo "Traceback (most recent call last): {CLASSIC_KEY}" >&2; exit 1 ;;
esac
sleep "${{T_SLEEP:-0}}"
echo "Windows registry: $hive (ControlSet001, read-only)"
echo "WARNING: Windows has not finished saving this registry, so recent pairings may be missing." >&2
echo "NOTE: {ADAPTER} has its own identity key (CentralIRK) in Windows; it is not copied: {BLE_KEY}"
echo "{ADAPTER} / {KEYBOARD} -> ['LinkKey'] (/var/lib/bluetooth/{ADAPTER}/{KEYBOARD}/info)"
echo "  LinkKey: {CLASSIC_KEY}"
echo "{ADAPTER} / {MOUSE} -> ['LongTermKey', 'IdentityResolvingKey'] (/var/lib/bluetooth/{ADAPTER}/{MOUSE}/info)"
case "$*" in *--apply*) echo "Done. Run: sudo systemctl restart bluetooth" ;; esac
""",
    "pkexec": """#!/bin/bash
echo "pkexec $*" >> "$T_LOG"
[ -z "$T_PKEXEC" ] || exit "$T_PKEXEC"
exec "$@"
""",
    "systemctl": """#!/bin/bash
echo "systemctl $*" >> "$T_LOG"
exit "${T_SYSTEMCTL:-0}"
""",
    "conj-health-check": """#!/bin/bash
echo "conj-health-check $*" >> "$T_LOG"
sleep "${T_SLEEP:-0}"
printf '%s' "$T_HEALTH"
""",
    "conj-update": """#!/bin/bash
echo "conj-update $*" >> "$T_LOG"
printf '%s' "$T_UPDATE"
""",
}


def qml_warnings(log: str) -> list[str]:
    return [line for line in log.splitlines() if re.search(r"(Bluetooth|Updates)Page\.qml:\d+", line)]


def quote(text: str) -> str:
    return "'" + text.replace("'", "'\\''") + "'"


class Cjbuild:
    """A private folder in the container with Settings and the driver built in it."""

    def __init__(self, command):
        self.command = command
        self.dir = self.run("mktemp -d /tmp/settings-bt-up.XXXXXX").stdout.decode().strip()

    def run(self, script: str, timeout: int = 60):
        return subprocess.run(self.command, input=script.encode(), capture_output=True, timeout=timeout)

    def write(self, name: str, text: str) -> None:
        self.run(f"mkdir -p $(dirname {self.dir}/{name}); cat > {self.dir}/{name} <<'END_OF_FILE'\n{text}\nEND_OF_FILE\n"
                 f"chmod +x {self.dir}/{name}")

    def environment(self, without=(), **env) -> str:
        """Shell lines that give a run its own home, settings and fake tools."""
        d = self.dir
        env = {"T_SRC": f"{d}/src", "T_LOG": f"{d}/run/log", "T_BLUEZ": f"{d}/run/bluez",
               "T_OS_STATE": f"{d}/run/os-state.json", "T_WINDOW": f"{d}/src/conjunction-settings/qml/SettingsWindow.qml",
               "T_QML": f"{d}/src/conjunction-design/qml", "QML_IMPORT_PATH": f"{d}/src/conjunction-design/qml",
               "HOME": f"{d}/run", "XDG_CONFIG_HOME": f"{d}/run/config", "XDG_RUNTIME_DIR": f"{d}/run",
               "QT_QPA_PLATFORM": "offscreen", "QT_QUICK_BACKEND": "software", "QT_FORCE_STDERR_LOGGING": "1",
               "XDG_CACHE_HOME": f"{d}/cache", "LC_ALL": "C.UTF-8", **env}
        os_state = env.pop("os_state", "")
        lines = [f"rm -rf {d}/run {d}/path; mkdir -m 700 -p {d}/run/config; cp -r {d}/fakes {d}/path; : > {d}/run/log"]
        lines += [f"rm {d}/path/{name}" for name in without]
        lines += [f"export {k}={quote(str(v))}" for k, v in env.items()]
        if os_state:
            lines.append(f"printf '%s' {quote(os_state)} > {d}/run/os-state.json")
        lines += [f"export PATH={d}/path:$PATH", "unset WAYLAND_DISPLAY DISPLAY DBUS_SESSION_BUS_ADDRESS"]
        return "\n".join(lines) + "\n"

    def drive(self, page: str, *steps: str, setup: str = "", **env):
        """Run the steps; returns (one dict per dump, lines the fake tools logged)."""
        script = self.environment(T_PAGE=page, **env) + setup + "\n"
        script += f"timeout 50 {self.dir}/drv/driver " + " ".join(map(quote, steps)) + "\n"
        script += f'code=$?; echo; sed "s/^/LOG /" {self.dir}/run/log; exit $code\n'
        res = self.run(script)
        out = res.stdout.decode(errors="replace")
        err = res.stderr.decode(errors="replace")
        assert res.returncode == 0, out[-2000:] + err[-3000:]
        assert qml_warnings(err) == []
        dumps = [json.loads(line[5:]) for line in out.splitlines() if line.startswith("DUMP ")]
        for dump in dumps:
            assert dump["overflow"] == []
        return dumps, [line[4:].replace(f"{self.dir}/", "") for line in out.splitlines() if line.startswith("LOG ")]


@pytest.fixture(scope="module")
def cj():
    command = container_command()
    if command is None:
        pytest.skip("cjbuild container is not running")
    box = Cjbuild(command)
    try:
        box.write("drv-src/CMakeLists.txt", DRIVER_CMAKE)
        box.write("drv-src/driver.cpp", DRIVER_CPP)
        for name, text in FAKES.items():
            box.write(f"fakes/{name}", text)
        res = box.run(f"""
            set -e
            command -v cmake ninja >/dev/null && [ -f /src/conjunction-settings/CMakeLists.txt ] || exit 77
            cd {box.dir} && mkdir src
            tar -C /src -cf - conjunction-design conjunction-settings scripts/dual-boot | tar -C src -xf -
            # The compiled shaders are build output, so take them from an installed design module.
            for q in /tmp/build-design/qml /usr/share/conjunction/qml; do
              s=$q/Conjunction/Design/shaders
              [ ! -d $s ] || {{ cp -r $s src/conjunction-design/qml/Conjunction/Design/; break; }}
            done
            cmake -S src/conjunction-settings -B app -G Ninja -DCMAKE_BUILD_TYPE=Release 2>&1
            cmake --build app --parallel 2>&1
            cmake --install app --prefix {box.dir}/root 2>&1
            cmake -S drv-src -B drv -G Ninja -DSRC={box.dir}/src 2>&1
            cmake --build drv --parallel 2>&1
        """, timeout=600)
        if res.returncode == 77:
            pytest.skip("cjbuild has no usable toolchain")
        assert res.returncode == 0, res.stdout.decode(errors="replace")[-4000:]
        yield box
    finally:
        box.run(f"rm -rf {box.dir}")


BIG = {"T_FONT": "1.5", "T_WIDTH": "640"}
LAYOUTS = [{}, {"T_RTL": "1"}, BIG, {**BIG, "T_RTL": "1"}]
LAYOUT_IDS = ["default", "rtl", "1.5x-narrow", "1.5x-narrow-rtl"]


def health(digest="", deployments=None, **extra):
    return json.dumps({"result": "status", "digest": digest, "max_failures": 3, "rollback_available": False,
                       "rollback_queued": False, "deployments": deployments or {}, **extra})


def os_state(rollback=True, queued=False):
    return json.dumps({"booted": {"digest": "sha256:new"}, "staged": None, "rollback_queued": queued,
                       "rollback": {"digest": "sha256:old"} if rollback else None})


def update(state="up-to-date", staged="", can_rollback=True):
    return json.dumps({"state": state, "version": "45.1", "staged_version": staged, "can_rollback": can_rollback,
                       "last_checked": "", "message": "Conjunction is up to date."})


@pytest.mark.parametrize("args", ["", "--rtl", "--font-scale 1.5 --width 640", "--rtl --font-scale 1.5 --width 640"],
                         ids=LAYOUT_IDS)
def test_the_app_itself_opens_both_pages_without_overflow(cj, args):
    script = cj.environment(T_HEALTH=health("sha256:new", {"sha256:new": {"failures": 2}}, rollback_available=True),
                            T_UPDATE=update("staged", "45.2"))
    for page in ("bluetooth", "updates"):
        script += f"timeout 40 {cj.dir}/root/bin/conjunction-settings --page {page} --audit-overflow {args} 2>&1; echo CODE $?\n"
    out = cj.run(script).stdout.decode(errors="replace")
    assert out.count("CODE 0") == 2 and out.count("[OVERFLOW PASS]") == 2, out[-3000:]
    assert f"{cj.dir}/root/" in out  # not some other copy installed in the container
    assert qml_warnings(out) == []


# ---- Bluetooth


@pytest.mark.parametrize("layout", LAYOUTS, ids=LAYOUT_IDS)
def test_scan_sync_restart(cj, layout):
    (found, synced, done), log = cj.drive(
        "bluetooth", "click:Scan Windows Drive", "wait", "dump", "click:Sync Keys to Conjunction", "wait", "dump",
        "click:Restart Bluetooth", "wait", "dump", **layout)
    assert [(d["address"], d["kind"], d["result"]) for d in found["sync"]["devices"]] == [
        (KEYBOARD, "classic", ""), (MOUSE, "ble", "")]
    assert {KEYBOARD, MOUSE, f"Bluetooth Classic · Adapter {ADAPTER}", f"Bluetooth LE · Adapter {ADAPTER}"} <= set(found["texts"])
    assert "Found 2 Bluetooth devices in Windows. Windows wasn't fully shut down, so recent pairings may be missing." in found["texts"]
    assert "Restart Bluetooth" not in found["buttons"]
    assert synced["texts"].count("Synced") == 2
    assert "Bluetooth keys synced. Restart Bluetooth to start using them." in synced["texts"]
    assert "Bluetooth keys synced — turn your keyboard off and on to reconnect." in done["texts"]
    assert done["sync"]["statusKind"] == "success" and "Restart Bluetooth" not in done["buttons"]
    # The keys the fake tool printed are nowhere in the window or the backend.
    for dump in (found, synced, done):
        assert CLASSIC_KEY not in json.dumps(dump).upper() and BLE_KEY not in json.dumps(dump).upper()
    # One password prompt for the sync, and for exactly the drive that was shown.
    hive = "/run/media/me/Windows/Windows/System32/config/SYSTEM"
    log = [line for line in log if not line.startswith("conj-update")]  # Settings always asks that at start
    assert log == ["conj-sync-bt-keys --auto-find --dry-run",
                   f"pkexec path/conj-sync-bt-keys --hive {hive} --apply",
                   f"conj-sync-bt-keys --hive {hive} --apply",
                   "systemctl restart bluetooth.service"]


@pytest.mark.parametrize("paired", [[], [KEYBOARD], [KEYBOARD, MOUSE]], ids=["none-paired", "one-paired", "both-paired"])
def test_with_the_real_tool(cj, paired):
    """Real conj-sync-bt-keys on an exported .reg file, writing to a BlueZ folder of our own."""
    reg = f"{cj.dir}/run/bt-keys.reg"
    setup = f"cat > {reg} <<'END'\n{REG}\nEND\n"
    for mac in paired:
        setup += f"mkdir -p $T_BLUEZ/{ADAPTER}/{mac}; printf '[General]\\nName=Mine\\n' > $T_BLUEZ/{ADAPTER}/{mac}/info\n"
    # Pressing the button twice must not open two dialogs.
    (found, synced), _ = cj.drive("bluetooth", "click:Choose File…", "click:Choose File…", f"pick:{reg}", "wait", "dump",
                                  "click:Sync Keys to Conjunction", "wait", "dump", setup=setup, T_BT="real")
    assert {d["address"]: d["kind"] for d in found["sync"]["devices"]} == {KEYBOARD: "classic", MOUSE: "ble"}
    assert {d["address"] for d in synced["sync"]["devices"] if d["result"] == "synced"} == set(paired)
    written = cj.run(f"cat {cj.dir}/run/bluez/*/*/info").stdout.decode()
    assert (f"Key={CLASSIC_KEY}" in written, f"Key={BLE_KEY}" in written) == (KEYBOARD in paired, MOUSE in paired)
    assert synced["sync"]["needsRestart"] == bool(paired)
    message = synced["sync"]["statusMessage"]
    if paired:
        assert synced["sync"]["statusKind"] == "success" and message.startswith("Bluetooth keys synced.")
        assert ("were skipped" in message) == (len(paired) == 1)
    else:  # the tool exits with 0 here, but claiming success would be wrong
        assert synced["sync"]["statusKind"] == "error" and message.startswith("Nothing was copied.")


@pytest.mark.parametrize("code, message", [
    (126, "Cancelled. Nothing was changed."),
    (127, "Administrator permission wasn't given. Nothing was changed."),
    (1, "The keys couldn't be copied. Check that the Windows drive is still mounted, then try again."),
])
def test_sync_that_does_not_happen(cj, code, message):
    (dump,), _ = cj.drive("bluetooth", "click:Scan Windows Drive", "wait", "click:Sync Keys to Conjunction", "wait", "dump",
                          T_PKEXEC=code)
    assert dump["sync"]["statusMessage"] == message and dump["sync"]["statusKind"] == "error"
    assert not dump["sync"]["needsRestart"] and "Synced" not in dump["texts"]
    assert "Sync Keys to Conjunction" in dump["buttons"]  # can be tried again


def test_bluetooth_restart_that_fails_keeps_the_keys(cj):
    (dump,), _ = cj.drive("bluetooth", "click:Scan Windows Drive", "wait", "click:Sync Keys to Conjunction", "wait",
                          "click:Restart Bluetooth", "wait", "dump", T_SYSTEMCTL=1)
    assert dump["sync"]["statusMessage"].startswith("Bluetooth wasn't restarted. Your keys are saved")
    assert "Restart Bluetooth" in dump["buttons"]


@pytest.mark.parametrize("layout", LAYOUTS, ids=LAYOUT_IDS)
def test_no_windows_drive(cj, layout):
    (dump,), _ = cj.drive("bluetooth", "click:Scan Windows Drive", "wait", "dump", T_BT="none", **layout)
    assert dump["sync"]["statusMessage"].startswith("Mount your Windows drive read-only in Files first, then scan again.")
    assert "Scan Windows Drive" in dump["buttons"] and "Sync Keys to Conjunction" not in dump["buttons"]


def test_several_windows_drives_can_be_chosen_from(cj):
    (dump, picked), log = cj.drive("bluetooth", "click:Scan Windows Drive", "wait", "dump", "click:Use", "wait", "dump",
                                   T_BT="many", **BIG)
    assert dump["sync"]["windowsDrives"] == ["/run/media/me/A/Windows/System32/config/SYSTEM",
                                             "/mnt/b/Windows/System32/config/SYSTEM"]
    assert len(picked["sync"]["devices"]) == 2 and picked["sync"]["windowsDrives"] == []
    assert log[-1] == "conj-sync-bt-keys --hive /mnt/b/Windows/System32/config/SYSTEM --dry-run"


def test_tool_errors_are_not_shown_raw(cj):
    (dump,), _ = cj.drive("bluetooth", "click:Scan Windows Drive", "wait", "dump", T_BT="broken")
    assert dump["sync"]["statusMessage"].startswith("The Windows registry couldn't be read.")
    assert "Traceback" not in json.dumps(dump) and CLASSIC_KEY not in json.dumps(dump)


def test_without_the_sync_tool(cj):
    (dump,), _ = cj.drive("bluetooth", "dump", without=["conj-sync-bt-keys"])
    assert "This version of Conjunction can't copy Bluetooth keys yet." in dump["texts"]
    assert "Scan Windows Drive" not in dump["buttons"]


def test_window_stays_responsive_while_tools_run(cj):
    (busy, done), _ = cj.drive("bluetooth", "click:Scan Windows Drive", "dump", "wait", "dump", T_SLEEP=2)
    assert busy["sync"]["busy"] and "Scanning…" in busy["texts"]
    assert len(done["sync"]["devices"]) == 2
    assert done["stall"] < 1000  # the tool took 2000 ms


# ---- Updates


HEALTH_CASES = {
    # A normal user: conj-health-check can't name the running version, os-state.json can.
    "healthy": (dict(T_HEALTH=health(deployments={"sha256:new": {"healthy": True, "failures": 0}}), os_state=os_state()),
                "Confirmed Healthy", "manual"),
    "verifying": (dict(T_HEALTH=health(deployments={"sha256:new": {"failures": 2, "problems": ["the network is not running"]}}),
                       os_state=os_state()),
                  "Verifying New Update (2/3 failed starts)", "automatic"),
    "never-checked": (dict(T_HEALTH=health(), os_state=os_state(rollback=False)),
                      "Verifying New Update (0/3 failed starts)", "none"),
    "previous-is-broken-too": (dict(T_HEALTH=health(deployments={"sha256:old": {"failures": 3}}), os_state=os_state()),
                               "Verifying New Update (0/3 failed starts)", "manual"),
    "queued": (dict(T_HEALTH=health(deployments={"sha256:new": {"failures": 3}}), os_state=os_state(queued=True)),
               "Rollback Queued", "queued"),
    # As root the tool answers everything itself and wins over an older os-state.json.
    "root": (dict(T_HEALTH=health("sha256:x", {"sha256:x": {"healthy": True}}, rollback_queued=True, rollback_available=True),
                  os_state=os_state()),
             "Rollback Queued", "queued"),
}


@pytest.mark.parametrize("layout", [LAYOUTS[0], LAYOUTS[3]], ids=[LAYOUT_IDS[0], LAYOUT_IDS[3]])
@pytest.mark.parametrize("case", HEALTH_CASES)
def test_health_states(cj, case, layout):
    env, label, rollback = HEALTH_CASES[case]
    (dump,), log = cj.drive("updates", "wait", "dump", T_UPDATE=update(), **env, **layout)
    assert label in dump["texts"] and dump["health"]["rollback"] == rollback
    value = {"none": "None yet", "queued": "Starts next"}.get(rollback, "Ready")
    assert value in dump["texts"]
    promises_automatic = any("Conjunction goes back by itself" in t for t in dump["texts"])
    assert promises_automatic == (rollback == "automatic")
    assert "conj-health-check --status --json" in log
    if case == "verifying":
        assert any("Last problem: the network is not running." in t for t in dump["texts"])


@pytest.mark.parametrize("layout", LAYOUTS, ids=LAYOUT_IDS)
def test_staged_update_waits_for_the_user(cj, layout):
    (dump,), log = cj.drive("updates", "wait", "dump", T_HEALTH=health(deployments={"sha256:new": {"healthy": True}}),
                            os_state=os_state(), T_UPDATE=update("staged", "45.2"), **layout)
    assert "Ready to install on next restart — Conjunction never restarts automatically." in dump["texts"]
    assert "45.2" in dump["texts"]
    assert not [line for line in log if line.startswith(("systemctl", "pkexec"))]


def test_queued_rollback_is_not_called_an_update(cj):
    # conj-update reports "staged" for this too, with the label of the previous version.
    (dump,), _ = cj.drive("updates", "wait", "dump", T_HEALTH=health(), os_state=os_state(queued=True),
                          T_UPDATE=update("staged", "45.0", can_rollback=False))
    assert not any("Ready to install on next restart" in t for t in dump["texts"])


def test_refresh_reads_everything_again_without_blocking(cj):
    (dump,), log = cj.drive("updates", "wait", "click:Refresh", "wait", "dump", T_SLEEP=1, T_UPDATE=update(),
                            T_HEALTH=health(deployments={"sha256:new": {"healthy": True}}), os_state=os_state())
    assert log.count("conj-health-check --status --json") == 2
    assert log.count("conj-update status --json") == 3  # at start, when the page opened, and now
    assert dump["stall"] < 600 and "Refresh" in dump["buttons"]


@pytest.mark.parametrize("without", [["conj-health-check"], []], ids=["no-tool", "not-bootc"])
def test_other_systems_get_a_plain_answer(cj, without):
    (dump,), _ = cj.drive("updates", "wait", "dump", without=without, T_HEALTH=health(), T_UPDATE=update(can_rollback=False))
    assert {"Not Available", "Startup health isn't tracked on this system."} <= set(dump["texts"])
    assert "Previous version" not in dump["texts"] and "Refresh" in dump["buttons"]
