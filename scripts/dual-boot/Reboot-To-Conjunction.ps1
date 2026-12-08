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

    Keep the script somewhere permanent before creating the shortcut, e.g.
    C:\ProgramData\Conjunction\Reboot-To-Conjunction.ps1, because the shortcut points
    at this file's path. Clicking the shortcut shows one UAC prompt (mouse is enough).

.EXAMPLE
    .\Reboot-To-Conjunction.ps1
.EXAMPLE
    .\Reboot-To-Conjunction.ps1 -CreateDesktopShortcut
.EXAMPLE
    .\Reboot-To-Conjunction.ps1 -DryRun
#>
[CmdletBinding()]
param(
    [string[]]$EntryPatterns = @('\EFI\fedora\shimx64.efi', 'Conjunction', 'Fedora'),
    [switch]$CreateDesktopShortcut,
    [switch]$NoReboot,
    [switch]$DryRun
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Test-IsAdmin {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

if ($CreateDesktopShortcut) {
    $desktop = [Environment]::GetFolderPath('Desktop')
    $lnkPath = Join-Path $desktop 'Boot into Conjunction OS.lnk'
    $scriptPath = $PSCommandPath
    $shell = New-Object -ComObject WScript.Shell
    $sc = $shell.CreateShortcut($lnkPath)
    $sc.TargetPath = "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"
    $sc.Arguments = "-NoProfile -ExecutionPolicy Bypass -File `"$scriptPath`""
    $sc.WorkingDirectory = Split-Path -Parent $scriptPath
    $sc.Description = 'Restart directly into Conjunction OS via UEFI BootNext (no keyboard needed)'
    $sc.Save()

    # Mark shortcut .lnk Run as Administrator bit (byte 21, bit 0x20)
    $bytes = [System.IO.File]::ReadAllBytes($lnkPath)
    if ($bytes.Length -gt 21) {
        $bytes[21] = $bytes[21] -bor 0x20
        [System.IO.File]::WriteAllBytes($lnkPath, $bytes)
    }
    Write-Host "Created elevated Desktop shortcut: $lnkPath" -ForegroundColor Green
    return
}

if (-not $DryRun -and -not (Test-IsAdmin)) {
    $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"")
    if ($NoReboot) { $argList += '-NoReboot' }
    Start-Process -FilePath "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe" -ArgumentList $argList -Verb RunAs
    exit 0
}

$raw = (& bcdedit /enum firmware 2>&1) -join "`n"
if ($LASTEXITCODE -ne 0) {
    throw "bcdedit /enum firmware failed (must run on UEFI Windows as Administrator):`n$raw"
}

$blocks = $raw -split "(\r?\n){2,}"
$matchedGuid = $null
$matchedDesc = $null

foreach ($pat in $EntryPatterns) {
    foreach ($blk in $blocks) {
        if ($blk -match '(?im)^identifier\s+(\{[0-9a-f-]+\})' -and $blk -match [regex]::Escape($pat)) {
            $guid = $Matches[1]
            if ($guid -ne '{fwbootmgr}') {
                $matchedGuid = $guid
                if ($blk -match '(?im)^description\s+(.+)$') {
                    $matchedDesc = $Matches[1].Trim()
                } else {
                    $matchedDesc = $pat
                }
                break
            }
        }
    }
    if ($matchedGuid) { break }
}

if (-not $matchedGuid) {
    Write-Error @"
Could not find a Conjunction / Fedora / Linux UEFI boot entry in 'bcdedit /enum firmware'.
Ensure Conjunction OS is installed to a GPT EFI System Partition first, then re-run this script.
"@
    exit 1
}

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
