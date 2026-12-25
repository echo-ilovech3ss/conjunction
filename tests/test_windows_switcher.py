"""Windows side of the dual boot: Reboot-To-Conjunction.ps1 and the tray switcher.

The PowerShell tests run the real scripts under Windows PowerShell 5.1 with `bcdedit`,
`shutdown` and `Start-Process` replaced by recording functions, so they never touch the
firmware, never restart the PC and never raise a UAC prompt.
"""

from __future__ import annotations

import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import uuid

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SWITCHER = ROOT / "scripts/dual-boot/Reboot-To-Conjunction.ps1"
TRAY = ROOT / "scripts/dual-boot/Conjunction-Tray.ps1"
SCRIPTS = [SWITCHER, TRAY]

POWERSHELL = shutil.which("powershell.exe") if sys.platform == "win32" else None
needs_powershell = pytest.mark.skipif(POWERSHELL is None, reason="needs Windows PowerShell 5.1")

CONJ = "{7c1f0a52-d3a1-11f0-9d3e-806e6f6e6963}"
ARCH = "{2b9d6c11-88aa-11ef-9c55-806e6f6e6963}"
USB = "{5f00d1ce-88aa-11ef-9c55-806e6f6e6963}"

WINDOWS_ENTRY = """\
Windows Boot Manager
--------------------
identifier              {bootmgr}
device                  partition=\\Device\\HarddiskVolume1
path                    \\EFI\\Microsoft\\Boot\\bootmgfw.efi
description             Windows Boot Manager
locale                  en-US
inherit                 {globalsettings}
default                 {current}
displayorder            {current}
toolsdisplayorder       {memdiag}
timeout                 30
"""


def _app(guid: str, path: str, description: str) -> str:
    return f"""\
Firmware Application (101fffff)
-------------------------------
identifier              {guid}
device                  partition=\\Device\\HarddiskVolume6
path                    {path}
description             {description}
"""


ARCH_ENTRY = _app(ARCH, "\\EFI\\systemd\\systemd-bootx64.efi", "Linux Boot Manager")
FEDORA_ENTRY = _app(CONJ, "\\EFI\\fedora\\shimx64.efi", "Fedora")
USB_ENTRY = f"""\
Firmware Application (101fffff)
-------------------------------
identifier              {USB}
description             UEFI: USB Device
"""


def _fwbootmgr(order: list[str], sequence: list[str] = ()) -> str:
    pad = "\n" + " " * 24
    text = "Firmware Boot Manager\n---------------------\nidentifier              {fwbootmgr}\n"
    text += f"displayorder            {pad.join(order)}\n"
    if sequence:
        text += f"bootsequence            {pad.join(sequence)}\n"
    return text + "timeout                 1\n"


ORDER = ["{bootmgr}", ARCH, CONJ]
ALL_ENTRIES = [WINDOWS_ENTRY, ARCH_ENTRY, FEDORA_ENTRY, USB_ENTRY]

# Calls are recorded as "CALL <command> <args>" lines on stdout.
STUBS = r"""
$ErrorActionPreference = 'Stop'
function global:bcdedit {
    if ($args[0] -ne '/enum') { Write-Host "CALL bcdedit $args" }
    $global:LASTEXITCODE = 0
    if ($args[0] -ne '/enum') { return }
    if (Test-Path "$PSScriptRoot\denied") {
        $global:LASTEXITCODE = 1
        return 'The boot configuration data store could not be opened.', 'Access is denied.'
    }
    $name = if ($args[1] -eq '{fwbootmgr}') { 'fwbootmgr.txt' } else { 'firmware.txt' }
    Get-Content -LiteralPath "$PSScriptRoot\$name"
}
function global:shutdown { Write-Host "CALL shutdown $args" }
function global:Start-Process {
    param($FilePath, $ArgumentList, $Verb)
    Write-Host "CALL Start-Process $Verb $ArgumentList"
}
"""


@pytest.fixture
def ps(tmp_path):
    """Run a PowerShell snippet against stubbed commands and fixture bcdedit output."""

    def run(body: str, order=ORDER, sequence=(), entries=ALL_ENTRIES, denied=False, env=None):
        manager = _fwbootmgr(list(order), list(sequence))
        (tmp_path / "fwbootmgr.txt").write_text("\n" + manager, encoding="ascii")
        (tmp_path / "firmware.txt").write_text("\n" + "\n".join([manager, *entries]), encoding="ascii")
        if denied:
            (tmp_path / "denied").touch()
        harness = tmp_path / "harness.ps1"
        header = f"$Switcher = '{SWITCHER}'\n$Tray = '{TRAY}'\n"
        harness.write_text(STUBS + header + body, encoding="utf-8-sig")
        return subprocess.run(
            [POWERSHELL, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", str(harness)],
            capture_output=True, text=True, timeout=120, env={**os.environ, **(env or {})},
        )

    return run


def _ok(result: subprocess.CompletedProcess) -> str:
    assert result.returncode == 0, result.stdout + result.stderr
    assert not result.stderr.strip(), result.stderr
    return result.stdout


def _calls(stdout: str) -> list[str]:
    return [line[5:].strip() for line in stdout.splitlines() if line.startswith("CALL ")]


# --- Static checks (every platform) ---------------------------------------------------


@pytest.mark.parametrize("script", SCRIPTS, ids=lambda p: p.name)
def test_source_is_plain_ascii(script):
    # Without a BOM, Windows PowerShell 5.1 reads non-ASCII UTF-8 as the ANSI code page.
    script.read_bytes().decode("ascii")


def test_only_the_one_time_bootsequence_is_ever_written():
    code = re.sub(r"<#.*?#>", "", SWITCHER.read_text(encoding="utf-8"), flags=re.S)
    commands = [line.strip() for line in code.splitlines() if re.search(r"&\s*bcdedit\b", line)]
    assert commands == [
        '$raw = (& bcdedit /enum $Target 2>&1) -join "`n"',
        '& bcdedit /deletevalue "{fwbootmgr}" bootsequence',
        '& bcdedit /set "{fwbootmgr}" bootsequence "$matchedGuid"',
    ]
    for script in SCRIPTS:
        text = script.read_text(encoding="utf-8")
        assert not re.search(r"/delete(?!value\b)", text, re.I)
        assert not re.search(r"/(set|deletevalue)\b.*displayorder", text, re.I)
    assert not re.search(r"&\s*bcdedit\b", TRAY.read_text(encoding="utf-8"))


# --- Windows PowerShell 5.1 -----------------------------------------------------------


@needs_powershell
@pytest.mark.parametrize("script", SCRIPTS, ids=lambda p: p.name)
def test_parses_without_syntax_errors(ps, script):
    out = _ok(ps(f"""
$errors = $null
$null = [System.Management.Automation.Language.Parser]::ParseFile('{script}', [ref]$null, [ref]$errors)
$errors | ForEach-Object {{ "$($_.Extent.StartLineNumber): $($_.Message)" }}
"PS $($PSVersionTable.PSVersion.Major).$($PSVersionTable.PSVersion.Minor)"
"""))
    assert out.split("\n")[0].strip() == "PS 5.1"


@needs_powershell
def test_status_windows_default_nothing_queued(ps):
    out = json.loads(_ok(ps("& $Switcher -StatusJson")))
    assert isinstance(out.pop("elevated"), bool)
    assert out == {
        "defaultOs": "windows",
        "defaultLabel": "Windows Boot Manager",
        "nextBootOs": "windows",
        "nextBootLabel": "Windows Boot Manager",
        "hasPendingBootSequence": False,
        "conjunctionFound": True,
        "conjunctionGuid": CONJ,
    }


@needs_powershell
def test_status_conjunction_queued_once(ps):
    out = json.loads(_ok(ps("& $Switcher -StatusJson", sequence=[CONJ])))
    assert (out["defaultOs"], out["nextBootOs"]) == ("windows", "conjunction")
    assert out["nextBootLabel"] == "Fedora"
    assert out["hasPendingBootSequence"] is True


@needs_powershell
def test_status_conjunction_default(ps):
    out = json.loads(_ok(ps("& $Switcher -StatusJson", order=[CONJ, "{bootmgr}"])))
    assert (out["defaultOs"], out["nextBootOs"]) == ("conjunction", "conjunction")
    assert out["hasPendingBootSequence"] is False


@needs_powershell
def test_status_never_mistakes_the_dead_arch_entry_for_conjunction(ps):
    entries = [WINDOWS_ENTRY, ARCH_ENTRY, USB_ENTRY]
    out = json.loads(_ok(ps("& $Switcher -StatusJson", order=[ARCH, "{bootmgr}"], entries=entries)))
    assert (out["defaultOs"], out["defaultLabel"]) == ("other", "Linux Boot Manager")
    assert out["conjunctionFound"] is False
    assert out["conjunctionGuid"] is None


@needs_powershell
def test_status_without_permission_is_unknown_not_a_guess(ps):
    result = ps("& $Switcher -StatusJson", denied=True)
    out = json.loads(result.stdout)
    assert (out["defaultOs"], out["nextBootOs"]) == ("unknown", "unknown")
    assert out["hasPendingBootSequence"] is None
    assert out["conjunctionFound"] is None
    # Only a failure for an Administrator, who should have been able to read it.
    assert result.returncode == (1 if out["elevated"] else 0)


@needs_powershell
def test_status_never_mutates_even_with_other_switches(ps):
    out = _ok(ps("& $Switcher -StatusJson -CancelNextBoot -InstallTray", sequence=[CONJ]))
    assert _calls(out) == []
    assert json.loads(out)["nextBootOs"] == "conjunction"


@needs_powershell
@pytest.mark.parametrize(
    "path, label",
    [
        ("\\EFI\\fedora\\shimx64.efi", "Fedora"),
        ("\\EFI\\FEDORA\\SHIMX64.EFI", "UEFI OS"),
        ("\\EFI\\other\\grubx64.efi", "Conjunction"),
    ],
)
def test_dry_run_matches_by_loader_or_label(ps, path, label):
    entries = [WINDOWS_ENTRY, ARCH_ENTRY, _app(CONJ, path, label)]
    out = _ok(ps("& $Switcher -DryRun", entries=entries))
    assert f"Matched UEFI target: {label} ({CONJ})" in out
    assert f'[DryRun] Would run: bcdedit /set "{{fwbootmgr}}" bootsequence "{CONJ}"' in out
    assert "[DryRun] Would run: shutdown /r /t 0" in out
    assert _calls(out) == []


@needs_powershell
def test_the_loader_path_beats_the_label(ps):
    decoy = _app(USB, "\\EFI\\BOOT\\BOOTX64.EFI", "Conjunction installer")
    out = _ok(ps("& $Switcher -DryRun", entries=[WINDOWS_ENTRY, decoy, FEDORA_ENTRY]))
    assert f"({CONJ})" in out


@needs_powershell
def test_dry_run_without_a_conjunction_entry_fails(ps):
    result = ps("& $Switcher -DryRun", entries=[WINDOWS_ENTRY, ARCH_ENTRY])
    assert result.returncode != 0
    assert "Could not find a Conjunction" in result.stderr


@needs_powershell
def test_cancel_clears_only_a_queued_bootsequence(ps):
    body = ". $Switcher -NoRun\nClear-NextBoot $false"
    assert _calls(_ok(ps(body))) == []
    assert _calls(_ok(ps(body, sequence=[CONJ]))) == ["bcdedit /deletevalue {fwbootmgr} bootsequence"]


@needs_powershell
def test_cancel_dry_run_changes_nothing(ps):
    out = _ok(ps("& $Switcher -CancelNextBoot -DryRun", sequence=[CONJ]))
    assert '[DryRun] Would run: bcdedit /deletevalue "{fwbootmgr}" bootsequence' in out
    assert _calls(out) == []


@needs_powershell
@pytest.mark.parametrize(
    "switch, elevated_calls",
    [
        ("-CancelNextBoot", ["bcdedit /deletevalue {fwbootmgr} bootsequence"]),
        ("", [f"bcdedit /set {{fwbootmgr}} bootsequence {CONJ}", "shutdown /r /t 0"]),
    ],
)
def test_real_run_elevates_with_the_same_action(ps, switch, elevated_calls):
    out = _ok(ps(f". $Switcher -NoRun\n\"ADMIN $(Test-IsAdmin)\"\n& $Switcher {switch}", sequence=[CONJ]))
    calls = _calls(out)
    if "ADMIN True" in out:
        assert calls == elevated_calls
    else:
        assert len(calls) == 1
        assert calls[0].startswith("Start-Process RunAs ")
        assert ("-CancelNextBoot" in calls[0]) == (switch == "-CancelNextBoot")


@needs_powershell
def test_start_menu_shortcut(ps, tmp_path):
    out = _ok(ps("& $Switcher -CreateStartMenuShortcut", env={"APPDATA": str(tmp_path)}))
    assert _calls(out) == []
    lnk = tmp_path / "Microsoft/Windows/Start Menu/Programs/Conjunction OS/Boot into Conjunction OS.lnk"
    assert lnk.read_bytes()[21] & 0x20, "Run as administrator is not set"
    out = _ok(ps(f"""
$sc = (New-Object -ComObject WScript.Shell).CreateShortcut('{lnk}')
$sc.TargetPath
$sc.Arguments
"""))
    target, arguments = out.strip().splitlines()
    assert target.lower().endswith("\\windowspowershell\\v1.0\\powershell.exe")
    assert arguments == f'-NoProfile -ExecutionPolicy Bypass -File "{SWITCHER}"'


@needs_powershell
def test_install_tray_registers_a_hidden_start(ps):
    # A throwaway key: the test must not change what this PC starts at sign-in.
    out = _ok(ps(f"""
. $Switcher -NoRun
$key = 'HKCU:\\Software\\ConjunctionTest-{uuid.uuid4()}'
try {{
    Register-TrayStartup $Tray $key
    (Get-Item $key).GetValue('ConjunctionTray')
}} finally {{ Remove-Item $key -Recurse }}
"""))
    assert "powershell.exe\" -NoProfile -WindowStyle Hidden " in out
    assert out.strip().endswith(f'-File "{TRAY}"')


@needs_powershell
def test_tray_icon_is_drawn_at_32px(ps):
    out = _ok(ps("""
. $Tray -NoRun
$icon = New-ConjunctionIcon
# Through the handle, as the taskbar draws it.
$bitmap = [System.Drawing.Bitmap]::new(32, 32)
$graphics = [System.Drawing.Graphics]::FromImage($bitmap)
$graphics.Clear([System.Drawing.Color]::Lime)
$graphics.DrawIcon($icon, 0, 0)
$graphics.Dispose()
"$($icon.Width)x$($icon.Height)"
foreach ($x in 0, 5, 16, 26) { $bitmap.GetPixel($x, 16).Name }
$bitmap.Dispose(); $icon.Dispose()
"""))
    assert out.split() == ["32x32", "ff00ff00", "ff3a7bf3", "ffffffff", "ffff9f1c"]


def _menu(ps, **kwargs) -> dict:
    return json.loads(_ok(ps("""
. $Tray -NoRun
$menu = New-TrayMenu
$status = (& $SwitchScript -StatusJson) -join "`n" | ConvertFrom-Json
if (Test-Path "$PSScriptRoot\\denied") { $status = $null }
Update-TrayMenu $menu $status
$items = [ordered]@{ tooltip = Get-TooltipText $status }
foreach ($item in $menu.Items) {
    if ($item.Name) {
        $items[$item.Name] = @{ text = $item.Text.Replace([string][char]0x2026, '...'); enabled = $item.Enabled; shown = $item.Available }
    }
}
$items | ConvertTo-Json
$menu.Dispose()
""", **kwargs)))


@needs_powershell
def test_tray_menu_without_a_queued_boot(ps):
    menu = _menu(ps)
    assert menu["status"] == {
        "text": "Default: Windows  |  Next boot: Windows", "enabled": False, "shown": True,
    }
    assert menu["restart"]["text"] == "Restart into Conjunction OS..."
    assert menu["cancel"]["shown"] is False
    assert menu["startup"]["text"] == "Start tray with Windows"
    assert menu["exit"]["text"] == "Exit"


@needs_powershell
def test_tray_menu_with_conjunction_queued(ps):
    menu = _menu(ps, sequence=[CONJ])
    assert menu["status"]["text"] == "Default: Windows  |  Next boot: Conjunction OS (one time)"
    assert menu["tooltip"] == "Next boot: Conjunction OS"
    assert menu["cancel"] == {"text": "Cancel queued Conjunction boot", "enabled": True, "shown": True}


@needs_powershell
def test_tray_menu_names_a_queued_boot_of_something_else(ps):
    menu = _menu(ps, sequence=[USB])
    assert menu["status"]["text"].endswith("Next boot: UEFI: USB Device (one time)")
    assert menu["cancel"]["text"] == "Cancel queued one-time boot"


@needs_powershell
def test_tray_menu_unprivileged(ps):
    menu = _menu(ps, denied=True) if not _is_admin() else pytest.skip("needs a standard token")
    assert menu["status"]["text"] == "Run elevated to inspect UEFI boot order"
    assert menu["refresh"] == {"text": "Refresh status", "enabled": True, "shown": True}
    assert menu["cancel"]["shown"] is False


def _is_admin() -> bool:
    import ctypes

    return bool(ctypes.windll.shell32.IsUserAnAdmin())


@needs_powershell
def test_tray_cancel_updates_the_shown_status(ps):
    out = _ok(ps("""
. $Tray -NoRun
function Invoke-Elevated([string]$Arguments) { Write-Host "CALL elevated $Arguments"; return 0 }
$script:Status = Read-StatusDirect
Invoke-CancelNextBoot
Get-StatusText $script:Status
""", sequence=[CONJ]))
    assert _calls(out) == [f'elevated -File "{SWITCHER}" -CancelNextBoot']
    assert "Default: Windows  |  Next boot: Windows" in out.splitlines()


@needs_powershell
def test_tray_elevated_refresh_round_trips_through_the_temp_file(ps):
    # Runs the exact command line the UAC path uses, only without the elevation.
    out = _ok(ps("""
. $Tray -NoRun
function Invoke-Elevated([string]$Arguments) {
    $info = [System.Diagnostics.ProcessStartInfo]::new($PowerShellExe, "-NoProfile -ExecutionPolicy Bypass $Arguments")
    $info.UseShellExecute = $false
    $process = [System.Diagnostics.Process]::Start($info)
    $process.WaitForExit()
    return $process.ExitCode
}
$status = Read-StatusElevated
($status.PSObject.Properties | ForEach-Object Name) -join ','
"""))
    assert out.strip() == (
        "defaultOs,defaultLabel,nextBootOs,nextBootLabel,"
        "hasPendingBootSequence,conjunctionFound,conjunctionGuid,elevated"
    )
