<#
.SYNOPSIS
    One-click UEFI BootNext switcher from Windows 11 directly into Conjunction OS
    without needing BIOS hotkeys or a wired keyboard at boot.

.DESCRIPTION
    Finds the Conjunction OS / Fedora EFI firmware entry via `bcdedit /enum firmware`,
    sets it as a one-shot UEFI BootNext (`bcdedit /set {fwbootmgr} bootsequence`),
    and optionally restarts Windows immediately.

    Matching prefers the loader path bootupd registers (\EFI\fedora\shimx64.efi), then
    the labels. 'Linux Boot Manager' is deliberately NOT matched: that is the old Arch
    systemd-boot entry on the same HDD ESP, whose kernels are gone after Conjunction
    replaces the Arch partition.

    The only firmware setting this script ever changes is the one-shot bootsequence.
    It never reorders displayorder and never removes a boot entry.

    Keep the script somewhere permanent before creating a shortcut, e.g.
    C:\ProgramData\Conjunction\Reboot-To-Conjunction.ps1, because the shortcut points
    at this file's path. Clicking the shortcut shows one UAC prompt (mouse is enough).
    Conjunction-Tray.ps1 must sit in the same folder for -InstallTray.

.PARAMETER StatusJson
    Print the default OS and the next boot target as JSON. Read-only, never elevates.
    Reading the firmware entries needs Administrator: without it the OS fields are
    "unknown", the values that could not be read are null, and "elevated" is false.

.PARAMETER CancelNextBoot
    Drop a queued one-time bootsequence, so the PC boots its default OS again.

.PARAMETER CreateStartMenuShortcut
    Add 'Conjunction OS\Boot into Conjunction OS' to the current user's Start Menu.

.PARAMETER InstallTray
    Start Conjunction-Tray.ps1 with Windows for the current user (HKCU Run key).

.PARAMETER NoRun
    Define the functions and return. For dot-sourcing from tests.

.EXAMPLE
    .\Reboot-To-Conjunction.ps1
.EXAMPLE
    .\Reboot-To-Conjunction.ps1 -CreateDesktopShortcut
.EXAMPLE
    .\Reboot-To-Conjunction.ps1 -CreateStartMenuShortcut -InstallTray
.EXAMPLE
    .\Reboot-To-Conjunction.ps1 -StatusJson
.EXAMPLE
    .\Reboot-To-Conjunction.ps1 -CancelNextBoot
.EXAMPLE
    .\Reboot-To-Conjunction.ps1 -DryRun
#>
[CmdletBinding()]
param(
    [string[]]$EntryPatterns = @('\EFI\fedora\shimx64.efi', 'Conjunction', 'Fedora'),
    [switch]$CreateDesktopShortcut,
    [switch]$NoReboot,
    [switch]$DryRun,
    [switch]$CreateStartMenuShortcut,
    [switch]$InstallTray,
    [switch]$StatusJson,
    [switch]$CancelNextBoot,
    [switch]$NoRun
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$PowerShellExe = "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"

function Test-IsAdmin {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

# --- Reading the boot configuration -------------------------------------------------

function Read-BcdEnum([string]$Target) {
    # Windows PowerShell 5.1 turns redirected native stderr into a terminating error
    # under 'Stop', which would hide the message below.
    $ErrorActionPreference = 'Continue'
    $raw = (& bcdedit /enum $Target 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0) {
        throw "bcdedit /enum $Target failed (must run on UEFI Windows as Administrator):`n$raw"
    }
    return $raw
}

# All values of one element. Lists such as displayorder continue on indented lines.
function Get-BcdValue([string]$Block, [string]$Name) {
    $inside = $false
    foreach ($line in ($Block -split '\r?\n')) {
        if ($line -match '^(\S+)\s+(\S.*)$') {
            $inside = $Matches[1] -eq $Name
            if ($inside) { $Matches[2].Trim() }
        } elseif ($inside -and $line -match '^\s+(\S.*)$') {
            $Matches[1].Trim()
        } else {
            $inside = $false
        }
    }
}

function ConvertFrom-BcdText([string]$Text) {
    foreach ($block in ($Text -split '(?:\r?\n[ \t]*){2,}')) {
        $id = @(Get-BcdValue $block 'identifier')
        if ($id.Count -eq 0) { continue }
        [pscustomobject]@{
            Id           = $id[0]
            Path         = [string](@(Get-BcdValue $block 'path') + '')[0]
            Description  = [string](@(Get-BcdValue $block 'description') + '')[0]
            DisplayOrder = @(Get-BcdValue $block 'displayorder')
            BootSequence = @(Get-BcdValue $block 'bootsequence')
            Text         = $block
        }
    }
}

function Test-ConjunctionCandidate($Entry) {
    # {bootmgr}, {fwbootmgr} and other well-known names are never Linux entries.
    if ($Entry.Id -notmatch '^\{[0-9a-f-]+\}$') { return $false }
    if ($Entry.Path -match '\\bootmgfw\.efi$') { return $false }
    # The dead Arch install.
    if ($Entry.Path -match '\\systemd-boot[^\\]*\.efi$') { return $false }
    return $Entry.Description -ne 'Linux Boot Manager'
}

function Find-ConjunctionEntry($Entries, [string[]]$Patterns) {
    foreach ($pat in $Patterns) {
        foreach ($entry in $Entries) {
            if ((Test-ConjunctionCandidate $entry) -and $entry.Text -match [regex]::Escape($pat)) {
                return $entry
            }
        }
    }
}

# Which OS a boot entry id starts: windows, conjunction, other or unknown.
function Resolve-BootTarget([string]$Id, $Entries, $Conjunction) {
    if (-not $Id) { return [pscustomobject]@{ Os = 'unknown'; Label = $null } }
    $entry = @($Entries | Where-Object { $_.Id -eq $Id }) | Select-Object -First 1
    $label = if ($entry -and $entry.Description) { $entry.Description } else { $Id }
    $os = 'other'
    if ($Id -eq '{bootmgr}' -or ($entry -and $entry.Path -match '\\bootmgfw\.efi$')) {
        $os = 'windows'
    } elseif ($Conjunction -and $Id -eq $Conjunction.Id) {
        $os = 'conjunction'
    }
    return [pscustomobject]@{ Os = $os; Label = $label }
}

function Get-BootStatus([string]$FwBootMgrText, [string]$FirmwareText, [string[]]$Patterns, [bool]$Elevated) {
    $entries = @(ConvertFrom-BcdText $FirmwareText)
    $manager = @(ConvertFrom-BcdText $FwBootMgrText | Where-Object { $_.Id -eq '{fwbootmgr}' }) |
        Select-Object -First 1
    $order = @(if ($manager) { $manager.DisplayOrder })
    $sequence = @(if ($manager) { $manager.BootSequence })

    $conjunction = Find-ConjunctionEntry $entries $Patterns
    $default = Resolve-BootTarget ($order | Select-Object -First 1) $entries $conjunction
    $next = $default
    if ($sequence.Count -gt 0) { $next = Resolve-BootTarget $sequence[0] $entries $conjunction }

    return [pscustomobject][ordered]@{
        defaultOs              = $default.Os
        defaultLabel           = $default.Label
        nextBootOs             = $next.Os
        nextBootLabel          = $next.Label
        hasPendingBootSequence = $sequence.Count -gt 0
        conjunctionFound       = [bool]$conjunction
        conjunctionGuid        = $(if ($conjunction) { $conjunction.Id } else { $null })
        elevated               = $Elevated
    }
}

function Get-UnknownBootStatus([bool]$Elevated) {
    return [pscustomobject][ordered]@{
        defaultOs              = 'unknown'
        defaultLabel           = $null
        nextBootOs             = 'unknown'
        nextBootLabel          = $null
        hasPendingBootSequence = $null
        conjunctionFound       = $null
        conjunctionGuid        = $null
        elevated               = $Elevated
    }
}

# --- Changing things ----------------------------------------------------------------

function Clear-NextBoot([bool]$DryRun) {
    $status = Get-BootStatus (Read-BcdEnum '{fwbootmgr}') (Read-BcdEnum 'firmware') $EntryPatterns $true
    if (-not $status.hasPendingBootSequence) {
        Write-Host "No one-time boot is queued. Next boot: $($status.defaultLabel)" -ForegroundColor Cyan
        return
    }
    if ($DryRun) {
        Write-Host "[DryRun] Would run: bcdedit /deletevalue `"{fwbootmgr}`" bootsequence"
        return
    }
    & bcdedit /deletevalue "{fwbootmgr}" bootsequence
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to clear the UEFI bootsequence (queued: $($status.nextBootLabel))"
    }
    Write-Host "Cancelled the one-time boot into $($status.nextBootLabel). Next boot: $($status.defaultLabel)" -ForegroundColor Green
}

function New-ElevatedShortcut([string]$LnkPath) {
    $scriptPath = $PSCommandPath
    $shell = New-Object -ComObject WScript.Shell
    $sc = $shell.CreateShortcut($LnkPath)
    $sc.TargetPath = $PowerShellExe
    $sc.Arguments = "-NoProfile -ExecutionPolicy Bypass -File `"$scriptPath`""
    $sc.WorkingDirectory = Split-Path -Parent $scriptPath
    $sc.Description = 'Restart directly into Conjunction OS via UEFI BootNext (no keyboard needed)'
    $sc.Save()

    # Mark shortcut .lnk Run as Administrator bit (byte 21, bit 0x20)
    $bytes = [System.IO.File]::ReadAllBytes($LnkPath)
    if ($bytes.Length -gt 21) {
        $bytes[21] = $bytes[21] -bor 0x20
        [System.IO.File]::WriteAllBytes($LnkPath, $bytes)
    }
}

function Register-TrayStartup([string]$TrayPath, [string]$RunKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run') {
    if (-not (Test-Path -LiteralPath $TrayPath)) {
        throw "Conjunction-Tray.ps1 not found. Copy it next to this script first: $TrayPath"
    }
    if (-not (Test-Path -LiteralPath $RunKey)) { New-Item -Path $RunKey -Force | Out-Null }
    $command = "`"$PowerShellExe`" -NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File `"$TrayPath`""
    New-ItemProperty -LiteralPath $RunKey -Name 'ConjunctionTray' -Value $command -PropertyType String -Force | Out-Null
}

if ($NoRun) { return }

# --- Command line -------------------------------------------------------------------

# First, so that -StatusJson stays read-only whatever else is passed.
if ($StatusJson) {
    $elevated = Test-IsAdmin
    $code = 0
    try {
        $status = Get-BootStatus (Read-BcdEnum '{fwbootmgr}') (Read-BcdEnum 'firmware') $EntryPatterns $elevated
    } catch {
        $status = Get-UnknownBootStatus $elevated
        # Expected without Administrator; a real failure with it.
        if ($elevated) {
            [Console]::Error.WriteLine($_.Exception.Message)
            $code = 1
        }
    }
    $status | ConvertTo-Json
    exit $code
}

if ($CreateDesktopShortcut -or $CreateStartMenuShortcut -or $InstallTray) {
    if ($CreateDesktopShortcut) {
        $lnkPath = Join-Path ([Environment]::GetFolderPath('Desktop')) 'Boot into Conjunction OS.lnk'
        New-ElevatedShortcut $lnkPath
        Write-Host "Created elevated Desktop shortcut: $lnkPath" -ForegroundColor Green
    }
    if ($CreateStartMenuShortcut) {
        $folder = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\Conjunction OS'
        $lnkPath = Join-Path $folder 'Boot into Conjunction OS.lnk'
        if ($DryRun) {
            Write-Host "[DryRun] Would create: $lnkPath"
        } else {
            New-Item -ItemType Directory -Path $folder -Force | Out-Null
            New-ElevatedShortcut $lnkPath
            Write-Host "Created elevated Start Menu shortcut: $lnkPath" -ForegroundColor Green
        }
    }
    if ($InstallTray) {
        $trayPath = Join-Path $PSScriptRoot 'Conjunction-Tray.ps1'
        if ($DryRun) {
            Write-Host "[DryRun] Would start with Windows: $trayPath"
        } else {
            Register-TrayStartup $trayPath
            Write-Host "The Conjunction tray icon will start at your next sign-in: $trayPath" -ForegroundColor Green
        }
    }
    return
}

if (-not $DryRun -and -not (Test-IsAdmin)) {
    $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"")
    if ($NoReboot) { $argList += '-NoReboot' }
    if ($CancelNextBoot) { $argList += '-CancelNextBoot' }
    Start-Process -FilePath $PowerShellExe -ArgumentList $argList -Verb RunAs
    exit 0
}

if ($CancelNextBoot) {
    Clear-NextBoot $DryRun
    exit 0
}

$entry = Find-ConjunctionEntry @(ConvertFrom-BcdText (Read-BcdEnum 'firmware')) $EntryPatterns
if (-not $entry) {
    Write-Error @"
Could not find a Conjunction / Fedora / Linux UEFI boot entry in 'bcdedit /enum firmware'.
Ensure Conjunction OS is installed to a GPT EFI System Partition first, then re-run this script.
"@
    exit 1
}

$matchedGuid = $entry.Id
$matchedDesc = if ($entry.Description) { $entry.Description } else { $entry.Path }
Write-Host "Matched UEFI target: $matchedDesc ($matchedGuid)" -ForegroundColor Cyan

if ($DryRun) {
    Write-Host "[DryRun] Would run: bcdedit /set `"{fwbootmgr}`" bootsequence `"$matchedGuid`""
    if (-not $NoReboot) { Write-Host "[DryRun] Would run: shutdown /r /t 0" }
    exit 0
}

& bcdedit /set "{fwbootmgr}" bootsequence "$matchedGuid"
if ($LASTEXITCODE -ne 0) {
    throw "Failed to set UEFI bootsequence to $matchedGuid"
}

Write-Host "UEFI BootNext set to $matchedDesc ($matchedGuid)." -ForegroundColor Green
if (-not $NoReboot) {
    Write-Host "Restarting into Conjunction OS..." -ForegroundColor Yellow
    & shutdown /r /t 0
}
