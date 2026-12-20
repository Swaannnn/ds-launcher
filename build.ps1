<#
.SYNOPSIS
  Compile et lance DS Launcher.

.EXAMPLE
  .\build.ps1                  # compile (Debug) puis lance le launcher
  .\build.ps1 -Rom "D:\Jeux\DS\MonJeu.nds"   # lance directement un jeu (mode test)
  .\build.ps1 -Release         # version optimisée
  .\build.ps1 -NoRun           # compile seulement
  .\build.ps1 -Clean           # supprime build\ et reconfigure tout
#>
param(
    [string]$Rom = "",
    [switch]$Release,
    [switch]$NoRun,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

# --- 1. Trouver CMake (PATH, sinon celui fourni avec Visual Studio) -------------
$vsPath = $null
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}

$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake -and $vsPath) {
    $candidate = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    if (Test-Path $candidate) { $cmake = $candidate }
}
if (-not $cmake) {
    Write-Host "CMake introuvable. Installe Visual Studio (Developpement Desktop en C++) ou 'winget install Kitware.CMake'." -ForegroundColor Red
    exit 1
}

# --- 2. Trouver vcpkg (VCPKG_ROOT, sinon celui fourni avec Visual Studio) -------
if (-not $env:VCPKG_ROOT -and $vsPath) {
    $vsVcpkg = Join-Path $vsPath "VC\vcpkg"
    if (Test-Path $vsVcpkg) { $env:VCPKG_ROOT = $vsVcpkg }
}
if (-not $env:VCPKG_ROOT) {
    Write-Host "VCPKG_ROOT n'est pas defini et vcpkg n'a pas ete trouve dans Visual Studio." -ForegroundColor Red
    exit 1
}

# --- 3. Configurer (seulement si necessaire) -----------------------------------
if ($Clean -and (Test-Path build)) {
    Write-Host "Suppression de build\ ..." -ForegroundColor Yellow
    Remove-Item -Recurse -Force build
}
if (-not (Test-Path "build\CMakeCache.txt")) {
    Write-Host "Configuration (la 1re fois, vcpkg compile les dependances : patience)..." -ForegroundColor Cyan
    & $cmake --preset default
    if ($LASTEXITCODE -ne 0) { Write-Host "Echec de la configuration." -ForegroundColor Red; exit 1 }
}

# --- 4. Compiler (CMake se reconfigure tout seul si CMakeLists/vcpkg.json changent)
$config = if ($Release) { "release" } else { "debug" }
Write-Host "Compilation ($config)..." -ForegroundColor Cyan
& $cmake --build --preset $config
if ($LASTEXITCODE -ne 0) { Write-Host "Echec de la compilation." -ForegroundColor Red; exit 1 }

# --- 5. Lancer -----------------------------------------------------------------
if ($NoRun) { exit 0 }
$exeDir = if ($Release) { "build\Release" } else { "build\Debug" }
$exe = Join-Path $exeDir "ds-launcher.exe"
Write-Host "Lancement : $exe $Rom" -ForegroundColor Green
if ($Rom) { & $exe $Rom } else { & $exe }
