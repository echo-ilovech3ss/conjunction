"""Signing in without a working keyboard: on-screen keyboard at SDDM, Bluetooth reconnect at boot."""
import configparser
import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
THEME = ROOT / "data" / "sddm-theme" / "conjunction"
STYLE = THEME / "imports" / "QtQuick" / "VirtualKeyboard" / "Styles" / "conjunction"
SDDM_DIR = ROOT / "os" / "files" / "etc" / "sddm.conf.d"
BLUEZ = ROOT / "os" / "files" / "etc" / "bluetooth" / "main.conf"
INSTALLED_THEME = "/usr/share/sddm/themes/conjunction"

QML_FILES = [THEME / "Main.qml", THEME / "OnScreenKeyboard.qml", STYLE / "style.qml", STYLE / "GlassKey.qml"]
OWNED_FILES = QML_FILES + [THEME / "theme.conf", BLUEZ, Path(__file__), *sorted(SDDM_DIR.glob("*.conf"))]


def read_ini(*paths):
    parser = configparser.ConfigParser(interpolation=None, strict=True, delimiters=("=",))
    parser.optionxform = str
    for path in paths:
        parser.read_string(path.read_text(encoding="utf-8"), source=str(path))
    return parser


def code_only(qml):
    """Drop strings and comments, so braces and words inside them do not count."""
    return re.sub(r'"(?:\\.|[^"\\\n])*"|//[^\n]*|/\*.*?\*/', "", qml, flags=re.S)


def qml(name):
    return (THEME / name).read_text(encoding="utf-8")


@pytest.fixture
def sddm():
    # SDDM applies the drop-ins in name order; later files win per key.
    return read_ini(*sorted(SDDM_DIR.glob("*.conf")))


@pytest.fixture
def greeter_env(sddm):
    return dict(entry.split("=", 1) for entry in sddm["General"]["GreeterEnvironment"].split(","))


# --- SDDM configuration ---

def test_input_method_is_qt_virtual_keyboard(sddm):
    assert sddm["General"]["InputMethod"] == "qtvirtualkeyboard"


def test_greeter_environment_connects_the_keyboard(greeter_env):
    # SDDM drops InputMethod=qtvirtualkeyboard on Wayland. Without QT_IM_MODULE the keys type nothing.
    assert greeter_env["QT_IM_MODULE"] == "qtvirtualkeyboard"
    # Without this Qt opens a second keyboard window, which takes focus from the password field.
    assert greeter_env["QT_VIRTUALKEYBOARD_DESKTOP_DISABLE"] == "1"


def test_existing_sddm_settings_are_kept(sddm, greeter_env):
    assert sddm["General"]["DisplayServer"] == "wayland"
    assert sddm["Theme"]["Current"] == "conjunction"
    assert sddm["Wayland"]["CompositorCommand"].startswith("kwin_wayland ")
    assert greeter_env["QT_QPA_PLATFORM"] == "wayland"
    assert greeter_env["QT_WAYLAND_SHELL_INTEGRATION"] == "layer-shell"
    assert greeter_env["XCURSOR_THEME"] == "Bibata-Modern-Classic"


def test_keyboard_style_is_on_the_import_path(greeter_env):
    path = greeter_env["QML_IMPORT_PATH"]
    assert path.startswith(INSTALLED_THEME + "/")
    # Qt looks for <import path>/QtQuick/VirtualKeyboard/Styles/<styleName>/style.qml
    name = re.search(r'VirtualKeyboardSettings\.styleName = "(\w+)"', qml("OnScreenKeyboard.qml")).group(1)
    local = THEME / path[len(INSTALLED_THEME) + 1:]
    assert (local / "QtQuick" / "VirtualKeyboard" / "Styles" / name / "style.qml").is_file()


# --- BlueZ configuration ---

def test_bluez_reconnects_paired_devices():
    conf = read_ini(BLUEZ)
    assert conf["General"]["FastConnectable"] == "true"
    assert conf["Policy"]["AutoEnable"] == "true"
    assert conf["Policy"]["ReconnectAttempts"] == "7"
    assert conf["Policy"]["ReconnectIntervals"] == "1,2,4,8,16,32,64"


def test_bluez_file_is_the_one_bluetoothd_reads():
    # bluetoothd has no drop-in directory, so any other file name would be ignored.
    assert [p.name for p in BLUEZ.parent.rglob("*")] == ["main.conf"]


# --- Login screen ---

def test_missing_keyboard_package_cannot_break_login():
    main = code_only(qml("Main.qml"))
    # A failed import in Main.qml would take the whole login screen down.
    assert "VirtualKeyboard" not in main
    assert "InputPanel" not in main
    loader = re.search(r"Loader \{\s*id: vkbLoader.*?\n    \}", qml("Main.qml"), re.S).group(0)
    assert 'source: "OnScreenKeyboard.qml"' in loader
    assert "vkbAvailable: vkbLoader.status === Loader.Ready" in main
    helper = qml("OnScreenKeyboard.qml")
    assert "import QtQuick.VirtualKeyboard\n" in helper
    assert "InputPanel {" in helper


def test_toggle_is_clickable_and_accessible():
    main = qml("Main.qml")
    toggle = main[main.index("id: oskBtn"):main.index("// 6. Bottom-Right Power Controls")]
    assert "onClicked: root.toggleKeyboard()" in toggle
    assert "Accessible.onPressAction: root.toggleKeyboard()" in toggle
    assert "Accessible.name:" in toggle
    assert "activeFocusOnTab: true" in toggle


def test_open_keyboard_moves_everything_out_of_its_way():
    main = qml("Main.qml")
    card = main[main.index("id: loginCluster"):main.index("// Previous user button")]
    assert "root.oskHeight + root.px(24)" in card
    # The toggle and the power buttons sit above the keyboard too.
    assert main.count("root.oskOpen ? root.oskHeight + root.px(10) : root.px(22)") == 2


def test_reduced_motion_and_light_mode():
    main = qml("Main.qml")
    behaviours = re.findall(r"Behavior on [\w.]+ \{.*?duration: ([^;]+);?", main, re.S)
    assert behaviours
    assert all(d.startswith("root.dur(") for d in behaviours), behaviours
    assert "if (!root.reducedMotion) shakeAnim.restart();" in main
    theme = read_ini(THEME / "theme.conf")["General"]
    assert theme["appearance"] in ("dark", "light")
    assert theme["reducedMotion"] in ("true", "false")


def test_password_is_not_shown_by_key_previews():
    preview = re.search(r"characterPreviewDelegate: Item \{([^}]*)\}", (STYLE / "style.qml").read_text(encoding="utf-8"))
    assert preview.group(1).strip() == "property string text"


def test_language_key_opens_a_list():
    # Otherwise the key silently steps through every language Qt ships.
    assert "languagePopupListEnabled: true" in (STYLE / "style.qml").read_text(encoding="utf-8")


# --- Every file ---

@pytest.mark.parametrize("path", QML_FILES, ids=lambda p: p.name)
def test_qml_brackets_balance(path):
    closing = {"}": "{", ")": "(", "]": "["}
    stack = []
    for char in code_only(path.read_text(encoding="utf-8")):
        if char in "{([":
            stack.append(char)
        elif char in closing:
            assert stack and stack.pop() == closing[char]
    assert not stack


@pytest.mark.parametrize("path", QML_FILES, ids=lambda p: p.name)
def test_no_apple_assets(path):
    text = path.read_text(encoding="utf-8")
    assert not re.search(r"SF Pro|SF Compact|SF Mono|San Francisco|Helvetica Neue|\.icns|apple", text, re.I)
    assert "\uf8ff" not in text  # the Apple logo character


@pytest.mark.parametrize("path", OWNED_FILES, ids=lambda p: p.name)
def test_lf_line_endings(path):
    data = path.read_bytes()
    assert b"\r" not in data
    assert data.endswith(b"\n")
