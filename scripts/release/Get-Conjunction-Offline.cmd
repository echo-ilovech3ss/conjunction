@echo off
rem Downloads the offline Conjunction installer in parts, joins them and checks the result.
title Conjunction OS download
powershell -NoProfile -ExecutionPolicy Bypass -Command "$s = Get-Content -LiteralPath '%~f0' -Raw; Invoke-Expression ($s.Substring($s.IndexOf('#PS' + 'START')))"
echo.
pause
exit /b
#PSSTART
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$repo = 'echo-ilovech3ss/conjunction'
$dir = Join-Path $env:USERPROFILE 'Downloads'
$iso = Join-Path $dir 'Conjunction-Offline.iso'
try {
    $release = (Invoke-RestMethod "https://api.github.com/repos/$repo/releases?per_page=1") | Select-Object -First 1
    $parts = @($release.assets | Where-Object { $_.name -like 'Conjunction-Offline.iso.*.part' } | Sort-Object name)
    if ($parts.Count -eq 0) { throw 'The download could not be found. Please try again later.' }
    $total = ($parts | Measure-Object size -Sum).Sum
    $free = (Get-PSDrive ($dir.Substring(0, 1))).Free
    if ($free -lt 2 * $total) { throw ('Please free up some space first: {0:N0} GB is needed in Downloads.' -f (2 * $total / 1GB)) }
    $sums = @{}
    $sumFile = $release.assets | Where-Object name -eq 'SHA256SUMS.txt'
    $text = (New-Object Net.WebClient).DownloadString($sumFile.browser_download_url)
    foreach ($line in $text -split "`n") { if ($line -match '^(\w{64})\s+\*?(\S+)') { $sums[$Matches[2]] = $Matches[1] } }
    Write-Host ('Downloading {0:N1} GB into your Downloads folder. This can take a while.' -f ($total / 1GB))
    $n = 0
    foreach ($p in $parts) {
        $n++
        $file = Join-Path $dir $p.name
        Write-Host "Part $n of $($parts.Count)"
        & curl.exe -L --fail --retry 10 --retry-delay 5 -C - -o $file $p.browser_download_url
        if ((Get-FileHash $file -Algorithm SHA256).Hash -ne $sums[$p.name]) { Remove-Item $file; throw "Part $n was damaged while downloading. Please run this again." }
    }
    Write-Host 'Joining the parts...'
    $target = [IO.File]::Create($iso)
    try { foreach ($p in $parts) { $src = [IO.File]::OpenRead((Join-Path $dir $p.name)); try { $src.CopyTo($target, 4MB) } finally { $src.Close() } } } finally { $target.Close() }
    if ((Get-FileHash $iso -Algorithm SHA256).Hash -ne $sums['Conjunction-Offline.iso']) { throw 'The finished file did not match. Please run this again.' }
    foreach ($p in $parts) { Remove-Item (Join-Path $dir $p.name) }
    Write-Host "Done! Your installer is here: $iso" -ForegroundColor Green
} catch { Write-Host $_.Exception.Message -ForegroundColor Red }
