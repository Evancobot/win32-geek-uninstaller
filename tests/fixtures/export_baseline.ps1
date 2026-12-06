# Exports a privacy-trimmed read-only baseline of the local machine, matching
# the plan's 283-sample regression set. Output is machine-independent JSON:
# no file paths under user profiles are modified, only captured as-is from
# the read-only registry view. Review before committing.
param(
    [string]$Exe = (Join-Path $PSScriptRoot "..\..\build\x64\unst64.exe"),
    [string]$Out = (Join-Path $PSScriptRoot "baseline.json")
)

$ErrorActionPreference = "Stop"
if (-not (Test-Path $Exe)) { throw "Executable not found: $Exe" }
& $Exe --list --json | Out-File -Encoding utf8 $Out
Write-Host "Baseline written to $Out"
