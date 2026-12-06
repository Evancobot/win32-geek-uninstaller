# Reproducible local build. Generates the Ninja generator project and builds
# the Release configuration for the requested architecture.
# Usage:
#   .\build.ps1 -Arch x64          (default)
#   .\build.ps1 -Arch x86
param(
    [ValidateSet("x64", "x86")]
    [string]$Arch = "x64",
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$buildDir = Join-Path $root "build\$Arch"

if ($Clean -and (Test-Path $buildDir)) { Remove-Item -Recurse -Force $buildDir }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found; install VS 2022 Build Tools first." }
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw "MSVC C++ tools component missing in VS installation." }

Import-Module (Join-Path $vsPath "Common7\Tools\Microsoft.VisualStudio.DevShell.dll")
Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -DevCmdArguments "-arch=$Arch" | Out-Null

# Prefer the CMake/Ninja shipped with Build Tools when the system PATH lacks them.
$cmakeBin = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
$ninjaBin = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja"
$env:PATH = "$cmakeBin;$ninjaBin;$env:PATH"

cmake -S $root -B $buildDir -G Ninja -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
cmake --build $buildDir --config Release
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

$exeName = if ($Arch -eq "x64") { "unst64.exe" } else { "unst.exe" }
$exe = Join-Path $buildDir $exeName
Write-Host ""
Write-Host "Built: $exe"
