# W3 acceptance: background enrichment (real sizes, icon refs, disk cache).
# GUI automation must live in ONE self-contained command: the sandbox reaps
# GUI processes between separate commands, so this whole script launches the
# app, polls it, reads cross-process window text via WM_GETTEXT, and inspects
# cache.xml inside a single PowerShell process.
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$exe  = Join-Path $root 'build\x64\unst64.exe'
if (-not (Test-Path $exe)) { throw "unst64.exe not found; run build.ps1 first" }

# cache.xml lives next to prefs.xml (portable flag or %APPDATA%\Unst).
$portable = Join-Path $root 'build\x64\portable.flag'
if (Test-Path $portable) {
    $cachePath = Join-Path $root 'build\x64\cache.xml'
} else {
    $cachePath = Join-Path $env:APPDATA 'Unst\cache.xml'
}
if (Test-Path $cachePath) { Remove-Item $cachePath -Force }

$proc = Start-Process -FilePath $exe -PassThru
try {
    # Find the main window (title "Unst"); wait up to 20 s.
    $main = $null
    for ($i = 0; $i -lt 40; ++$i) {
        Start-Sleep -Milliseconds 500
        $main = Get-Process -Id $proc.Id -ErrorAction SilentlyContinue |
            Where-Object { $_.MainWindowTitle -eq 'Unst' }
        if ($main -and $main.MainWindowHandle -ne 0) { break }
    }
    if (-not $main) { throw 'main window never appeared' }
    Write-Host 'PASS  main window appeared'

    # Wait for enrichment workers to persist at least one cache batch.
    # The UI flushes every 16 produced entries; with 4 workers this happens
    # within seconds. Poll up to 45 s.
    $cacheOk = $false
    for ($i = 0; $i -lt 90; ++$i) {
        Start-Sleep -Milliseconds 500
        if (Test-Path $cachePath) {
            $xml = Get-Content $cachePath -Raw
            if ($xml -match '<Entry ' -and $xml -match 'sizeKnown="1"') {
                $cacheOk = $true
                break
            }
        }
    }
    if (-not $cacheOk) {
        throw 'cache.xml with measured entries never appeared'
    }
    Write-Host 'PASS  cache.xml created with measured entries'

    # Cross-process read of the status bar: send WM_GETTEXT (0x000D) to the
    # status bar child window (control id 4002).
    Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class UnstWin32 {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern IntPtr GetDlgItem(IntPtr hWnd, int id);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern int SendMessage(IntPtr hWnd, int msg,
        IntPtr wp, StringBuilder lp);
    [DllImport("user32.dll")]
    public static extern bool EnumWindows(EnumProc cb, IntPtr lp);
    [DllImport("user32.dll")]
    public static extern uint GetWindowThreadProcessId(IntPtr hWnd,
        out uint pid);
    public delegate bool EnumProc(IntPtr hWnd, IntPtr lp);
}
"@
    $sb = [UnstWin32]::GetDlgItem($main.MainWindowHandle, 4002)
    if ($sb -eq [IntPtr]::Zero) { throw 'status bar not found' }
    $text = New-Object System.Text.StringBuilder 512
    [void][UnstWin32]::SendMessage($sb, 0x000D, [IntPtr]512, $text)
    $status = $text.ToString()
    if ($status -match '\d+\s*\S+\s*\d*') {
        Write-Host "PASS  status bar populated: $status"
    } else {
        throw "status bar empty: '$status'"
    }
}
finally {
    if (-not $proc.HasExited) {
        Stop-Process -Id $proc.Id -Force
    }
}

# Final assertion on the persisted cache (batched flushes already wrote it).
if (-not (Test-Path $cachePath)) { throw 'cache.xml missing after exit' }
$xml = Get-Content $cachePath -Raw
if ($xml -notmatch '<UnstEnrichCache') { throw 'cache.xml has no root element' }
$entryCount = ([regex]::Matches($xml, '<Entry ')).Count
if ($entryCount -lt 1) { throw 'cache.xml has no entries' }
$measured = ([regex]::Matches($xml, 'sizeKnown="1"')).Count
$icons = ([regex]::Matches($xml, 'iconPath="[^"]+"')).Count
Write-Host "PASS  cache persisted: $entryCount entries, $measured measured, $icons icon refs"
if ($measured -lt 1) { throw 'no entry with a real measured size' }

# Second launch: cache-hit path must not crash and cache must survive.
$proc2 = Start-Process -FilePath $exe -PassThru
try {
    for ($i = 0; $i -lt 20; ++$i) {
        Start-Sleep -Milliseconds 500
        $main2 = Get-Process -Id $proc2.Id -ErrorAction SilentlyContinue |
            Where-Object { $_.MainWindowTitle -eq 'Unst' }
        if ($main2 -and $main2.MainWindowHandle -ne 0) { break }
    }
    if (-not $main2) { throw 'second launch never showed window' }
    Write-Host 'PASS  second launch (cache-hit path) alive'
    Start-Sleep -Seconds 2
}
finally {
    if (-not $proc2.HasExited) { Stop-Process -Id $proc2.Id -Force }
}
Write-Host 'ALL W3 CHECKS PASSED'
