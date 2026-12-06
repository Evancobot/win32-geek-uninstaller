# Read-only enumeration regression check (W2 exit criteria).
# Usage: powershell -ExecutionPolicy Bypass -File tests\cases\verify_enumeration.ps1
# Requires a built unst64.exe: build\Release\unst64.exe (or pass -Exe path).
param(
    [string]$Exe = (Join-Path $PSScriptRoot "..\..\build\x64\unst64.exe")
)

$ErrorActionPreference = "Stop"
if (-not (Test-Path $Exe)) { throw "Executable not found: $Exe (build the project first)" }

$json = & $Exe --list --json | Out-String
$data = $json | ConvertFrom-Json

$fail = 0
function Check($name, $condition) {
    if ($condition) { Write-Host "PASS  $name" }
    else { Write-Host "FAIL  $name"; $script:fail++ }
}

Check "items non-empty"            ($data.items.Count -gt 0)
Check "stats.deduped matches"      ($data.stats.deduped -eq $data.items.Count)
Check "stats.raw >= deduped"       ($data.stats.raw -ge $data.stats.deduped)
Check "every item has id"          (($data.items | Where-Object { -not $_.id }).Count -eq 0)
Check "every item has name/hidden" (($data.items | Where-Object { -not $_.name -and $_.category -ne "Hidden" }).Count -eq 0)
Check "categories valid"           (($data.items | Where-Object { $_.category -notin @("Apps","System","Hidden") }).Count -eq 0)
Check "roots valid"                (($data.items | Where-Object { $_.root -notin @("HKLM64","HKLM32","HKCU","MSI") }).Count -eq 0)

# Only named entries participate in dedup; unnamed Hidden entries are kept
# intentionally and may legitimately share a publisher.
$names = $data.items | Where-Object { $_.name } | ForEach-Object {
    ($_.name + "|" + $_.publisher).ToLowerInvariant()
}
Check "no duplicate name+publisher" ($names.Count -eq ($names | Select-Object -Unique).Count)

Write-Host ""
Write-Host ("raw={0} hklm64={1} hklm32={2} hkcu={3} msi={4} deduped={5}" -f `
    $data.stats.raw, $data.stats.hklm64, $data.stats.hklm32, $data.stats.hkcu, $data.stats.msi, $data.stats.deduped)

if ($fail -gt 0) { exit 1 }
Write-Host "ALL CHECKS PASSED"
