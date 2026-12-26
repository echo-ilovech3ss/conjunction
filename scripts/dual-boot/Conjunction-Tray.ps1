<#
.SYNOPSIS
    System tray switcher for a Windows + Conjunction OS dual boot.

.DESCRIPTION
    Shows which OS is the default and which one boots next, restarts into Conjunction OS,
    and cancels a queued one-time boot. All boot changes go through
    Reboot-To-Conjunction.ps1, which must sit in the same folder.

    The tray itself runs unprivileged. Windows only lets Administrators read the UEFI
    boot order, so "Refresh status" and the two boot actions each show one UAC prompt.
    Nothing prompts until it is clicked.

    Needs nothing beyond Windows: WinForms and System.Drawing, with the icon drawn in code.

.PARAMETER NoRun
    Define the functions and return. For dot-sourcing from tests.

.EXAMPLE
    powershell.exe -NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File .\Conjunction-Tray.ps1
#>
[CmdletBinding()]
param(
    [switch]$NoRun
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

$MutexName = 'Local\ConjunctionDualBootTray'
$RunKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$RunName = 'ConjunctionTray'
$SwitchScript = Join-Path $PSScriptRoot 'Reboot-To-Conjunction.ps1'
$PowerShellExe = "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"
$AppName = 'Conjunction OS'
# Built from its code point: Windows PowerShell 5.1 misreads non-ASCII source without a BOM.
$Ellipsis = [string][char]0x2026

# Last known boot status (the -StatusJson object), or $null when it was never read.
$script:Status = $null

function Test-IsAdmin {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

# --- Icon ---------------------------------------------------------------------------

# Two discs meeting: a conjunction. Drawn at 32x32 and wrapped in an in-memory .ico, so
# the Icon owns its handle and Dispose() frees it.
function New-ConjunctionIcon {
    $bitmap = [System.Drawing.Bitmap]::new(32, 32, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $left = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(255, 58, 123, 243))
    $right = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(255, 255, 159, 28))
    $lens = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::White)
    $overlap = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $ico = [System.IO.MemoryStream]::new()
    try {
        $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $graphics.Clear([System.Drawing.Color]::Transparent)
        $graphics.FillEllipse($left, 1, 6, 20, 20)
        $graphics.FillEllipse($right, 11, 6, 20, 20)
        # The overlap as a path: clipping would leave its edge jagged.
        $overlap.AddArc(1, 6, 20, 20, -60, 120)
        $overlap.AddArc(11, 6, 20, 20, 120, 120)
        $graphics.FillPath($lens, $overlap)

        # A 32-bit DIB frame, not PNG: .NET Framework cannot draw icons with PNG frames.
        $pixels = [byte[]]::new(32 * 32 * 4)
        $area = [System.Drawing.Rectangle]::new(0, 0, 32, 32)
        $data = $bitmap.LockBits($area, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, $bitmap.PixelFormat)
        [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $pixels, 0, $pixels.Length)
        $bitmap.UnlockBits($data)
        $mask = [byte[]]::new(32 * 4)                                     # all zero: alpha decides

        $writer = [System.IO.BinaryWriter]::new($ico)
        foreach ($word in 0, 1, 1) { $writer.Write([uint16]$word) }       # ICONDIR: one icon
        foreach ($byte in 32, 32, 0, 0) { $writer.Write([byte]$byte) }    # width, height, colours, reserved
        foreach ($word in 1, 32) { $writer.Write([uint16]$word) }         # planes, bits per pixel
        $writer.Write([uint32](40 + $pixels.Length + $mask.Length))
        $writer.Write([uint32]22)                                         # image offset
        foreach ($dword in 40, 32, 64) { $writer.Write([int]$dword) }     # BITMAPINFOHEADER: image + mask height
        foreach ($word in 1, 32) { $writer.Write([uint16]$word) }
        foreach ($dword in 0, $pixels.Length, 0, 0, 0, 0) { $writer.Write([int]$dword) }
        for ($y = 31; $y -ge 0; $y--) { $writer.Write($pixels, $y * 128, 128) }    # bottom-up
        $writer.Write($mask)
        $writer.Flush()
        $ico.Position = 0
        return [System.Drawing.Icon]::new($ico)
    } finally {
        foreach ($item in $graphics, $bitmap, $left, $right, $lens, $overlap, $ico) { $item.Dispose() }
    }
}

# --- Status -------------------------------------------------------------------------

function Get-OsName([string]$Os, [string]$Label) {
    switch ($Os) {
        'windows' { return 'Windows' }
        'conjunction' { return $AppName }
        default { if ($Label) { return $Label } else { return 'unknown' } }
    }
}

function Test-StatusKnown($Status) {
    return $null -ne $Status -and $Status.nextBootOs -ne 'unknown'
}

function Get-StatusText($Status) {
    if (-not (Test-StatusKnown $Status)) {
        if ($Status -and $Status.elevated) { return 'Could not read the UEFI boot order' }
        return 'Run elevated to inspect UEFI boot order'
    }
    $default = Get-OsName $Status.defaultOs $Status.defaultLabel
    $next = Get-OsName $Status.nextBootOs $Status.nextBootLabel
    if ($Status.hasPendingBootSequence) { $next += ' (one time)' }
    return "Default: $default  |  Next boot: $next"
}

function Get-TooltipText($Status) {
    $text = $AppName
    if (Test-StatusKnown $Status) {
        $text = "Next boot: $(Get-OsName $Status.nextBootOs $Status.nextBootLabel)"
    }
    # NotifyIcon.Text throws above 63 characters on .NET Framework.
    if ($text.Length -gt 63) { $text = $text.Substring(0, 63) }
    return $text
}

function Read-StatusDirect {
    return (& $SwitchScript -StatusJson) -join "`n" | ConvertFrom-Json
}

# --- Actions ------------------------------------------------------------------------

# Runs Windows PowerShell elevated and returns its exit code. Throws if UAC is declined.
function Invoke-Elevated([string]$Arguments) {
    $process = Start-Process -FilePath $PowerShellExe -Verb RunAs -WindowStyle Hidden -PassThru `
        -ArgumentList "-NoProfile -ExecutionPolicy Bypass $Arguments"
    try {
        $process.WaitForExit()
        return $process.ExitCode
    } finally {
        $process.Dispose()
    }
}

# A RunAs process cannot be piped, so the elevated read hands its JSON back in a temp file.
# The file is only displayed: no boot change is ever based on it.
function Read-StatusElevated {
    $file = [System.IO.Path]::GetTempFileName()
    try {
        $quoted = $SwitchScript.Replace("'", "''")
        $out = $file.Replace("'", "''")
        $null = Invoke-Elevated "-Command `"& '$quoted' -StatusJson | Out-File -LiteralPath '$out' -Encoding utf8`""
        $json = Get-Content -LiteralPath $file -Raw -Encoding UTF8
        if (-not $json) { throw 'The boot order could not be read.' }
        return $json | ConvertFrom-Json
    } finally {
        Remove-Item -LiteralPath $file -Force -ErrorAction SilentlyContinue
    }
}

function Update-Status {
    if (Test-IsAdmin) { $script:Status = Read-StatusDirect } else { $script:Status = Read-StatusElevated }
}

function Invoke-RestartToConjunction {
    $answer = [System.Windows.Forms.MessageBox]::Show(
        "Restart this PC into $AppName now? Save your work first.`n`nThis applies to one restart only and does not change the default OS.",
        "Restart into $AppName",
        [System.Windows.Forms.MessageBoxButtons]::OKCancel,
        [System.Windows.Forms.MessageBoxIcon]::Question,
        [System.Windows.Forms.MessageBoxDefaultButton]::Button2)
    if ($answer -ne [System.Windows.Forms.DialogResult]::OK) { return }
    if ((Invoke-Elevated "-File `"$SwitchScript`"") -ne 0) {
        throw 'Could not queue the restart. Is Conjunction OS installed on this PC?'
    }
}

function Invoke-CancelNextBoot {
    if ((Invoke-Elevated "-File `"$SwitchScript`" -CancelNextBoot") -ne 0) {
        throw 'Could not cancel the queued boot.'
    }
    # The one-shot is gone, so the default boots next. Saves a second UAC prompt.
    if ($script:Status) {
        $script:Status.hasPendingBootSequence = $false
        $script:Status.nextBootOs = $script:Status.defaultOs
        $script:Status.nextBootLabel = $script:Status.defaultLabel
    }
}

function Test-TrayStartup {
    $key = Get-Item -LiteralPath $RunKey -ErrorAction SilentlyContinue
    return $null -ne $key -and $null -ne $key.GetValue($RunName)
}

function Set-TrayStartup([bool]$Enabled) {
    if ($Enabled) {
        & $SwitchScript -InstallTray
    } elseif (Test-TrayStartup) {
        Remove-ItemProperty -LiteralPath $RunKey -Name $RunName
    }
}

# --- Tray ---------------------------------------------------------------------------

function New-TrayMenu {
    $menu = [System.Windows.Forms.ContextMenuStrip]::new()
    $names = 'status', 'refresh', '-', 'restart', 'cancel', '-', 'startup', '-', 'exit'
    foreach ($name in $names) {
        if ($name -eq '-') {
            $null = $menu.Items.Add([System.Windows.Forms.ToolStripSeparator]::new())
        } else {
            $item = [System.Windows.Forms.ToolStripMenuItem]::new()
            $item.Name = $name
            $null = $menu.Items.Add($item)
        }
    }
    $menu.Items['status'].Enabled = $false
    $menu.Items['refresh'].Text = 'Refresh status'
    $menu.Items['restart'].Text = "Restart into $AppName$Ellipsis"
    $menu.Items['startup'].Text = 'Start tray with Windows'
    $menu.Items['exit'].Text = 'Exit'
    return , $menu
}

function Update-TrayMenu($Menu, $Status) {
    $Menu.Items['status'].Text = Get-StatusText $Status
    $cancel = $Menu.Items['cancel']
    $pending = (Test-StatusKnown $Status) -and [bool]$Status.hasPendingBootSequence
    $cancel.Available = $pending
    $cancel.Enabled = $pending
    $cancel.Text = 'Cancel queued Conjunction boot'
    if ($pending -and $Status.nextBootOs -ne 'conjunction') { $cancel.Text = 'Cancel queued one-time boot' }
    $Menu.Items['startup'].Checked = Test-TrayStartup
}

function Start-Tray {
    $created = $false
    try {
        $mutex = [System.Threading.Mutex]::new($true, $MutexName, [ref]$created)
    } catch [System.UnauthorizedAccessException] {
        return    # An elevated tray already holds it.
    }
    if (-not $created) {
        $mutex.Dispose()
        return
    }

    $icon = $null
    $script:Menu = $null
    $script:Notify = $null
    try {
        [System.Windows.Forms.Application]::EnableVisualStyles()
        $icon = New-ConjunctionIcon
        $script:Menu = New-TrayMenu
        $script:Notify = [System.Windows.Forms.NotifyIcon]::new()

        # Every click goes through here: report a failure instead of losing the tray to it.
        $script:RunAction = {
            param([scriptblock]$Action)
            try { & $Action } catch {
                $script:Notify.ShowBalloonTip(5000, $AppName, $_.Exception.Message, [System.Windows.Forms.ToolTipIcon]::Warning)
            }
            Update-TrayMenu $script:Menu $script:Status
            $script:Notify.Text = Get-TooltipText $script:Status
        }
        # Only when already elevated: showing the menu must never raise a UAC prompt.
        $script:RefreshQuietly = { if (Test-IsAdmin) { Update-Status } }

        $script:Menu.add_Opening({ & $script:RunAction $script:RefreshQuietly })
        $script:Menu.Items['refresh'].add_Click({
            & $script:RunAction {
                Update-Status
                $script:Notify.ShowBalloonTip(5000, $AppName, (Get-StatusText $script:Status), [System.Windows.Forms.ToolTipIcon]::Info)
            }
        })
        $script:Menu.Items['restart'].add_Click({ & $script:RunAction { Invoke-RestartToConjunction } })
        $script:Menu.Items['cancel'].add_Click({ & $script:RunAction { Invoke-CancelNextBoot } })
        $script:Menu.Items['startup'].add_Click({ & $script:RunAction { Set-TrayStartup (-not (Test-TrayStartup)) } })
        $script:Menu.Items['exit'].add_Click({ [System.Windows.Forms.Application]::ExitThread() })

        $script:Notify.Icon = $icon
        $script:Notify.ContextMenuStrip = $script:Menu
        & $script:RunAction $script:RefreshQuietly
        $script:Notify.Visible = $true
        [System.Windows.Forms.Application]::Run()
    } finally {
        if ($script:Notify) {
            $script:Notify.Visible = $false
            $script:Notify.Dispose()
        }
        if ($script:Menu) { $script:Menu.Dispose() }
        if ($icon) { $icon.Dispose() }
        $mutex.ReleaseMutex()
        $mutex.Dispose()
    }
}

if ($NoRun) { return }
Start-Tray
