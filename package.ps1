<#
.SYNOPSIS
  Prépare la version à distribuer de DS Launcher : dist\DS-Launcher-<version>\ et son .zip.

.DESCRIPTION
  Compile la version Release (sans console), puis copie seulement ce qu'il faut pour jouer :
  l'exe, les DLL, cores\, assets\ et le LISEZMOI. Les données personnelles (settings.json,
  saves\, cache\, logs\, jaquettes) ne sont jamais copiées.

.EXAMPLE
  .\package.ps1            # compile puis prépare le dossier et l'archive
  .\package.ps1 -NoBuild   # utilise la Release déjà compilée
#>
param([switch]$NoBuild)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

# Version : celle de src\app\Version.h (affichée aussi dans les Réglages)
$match = Select-String -Path "src\app\Version.h" -Pattern 'kAppVersion = "([^"]+)"'
if (-not $match) { Write-Host "Version introuvable dans src\app\Version.h" -ForegroundColor Red; exit 1 }
$version = $match.Matches[0].Groups[1].Value

if (-not $NoBuild) {
    & .\build.ps1 -Release -NoRun
    if ($LASTEXITCODE -ne 0) { Write-Host "Échec de la compilation." -ForegroundColor Red; exit 1 }
}

$src = "build\Release"
if (-not (Test-Path "$src\ds-launcher.exe")) { Write-Host "$src\ds-launcher.exe introuvable." -ForegroundColor Red; exit 1 }
if (-not (Test-Path "$src\cores\melondsds_libretro.dll")) { Write-Host "Cœur absent de $src\cores." -ForegroundColor Red; exit 1 }

$name = "DS-Launcher-$version"
$dest = "dist\$name"
if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
New-Item -ItemType Directory -Force $dest | Out-Null

Copy-Item "$src\ds-launcher.exe" $dest
Copy-Item "$src\*.dll" $dest                 # SDL3, SDL3_image, RmlUi, FreeType... (copiées par vcpkg)
Copy-Item -Recurse "$src\assets" "$dest\assets"
Copy-Item -Recurse "$src\cores" "$dest\cores"
New-Item -ItemType Directory "$dest\roms", "$dest\covers" | Out-Null  # pour montrer où mettre jeux et jaquettes
# Licences : le cœur melonDS DS est sous GPL-3, son texte complet doit l'accompagner
Copy-Item -Recurse "res\licences" "$dest\licences"
(Get-Content "res\LISEZMOI.txt" -Raw -Encoding UTF8).Replace("{VERSION}", $version) |
    Set-Content "$dest\LISEZMOI.txt" -Encoding UTF8

$zip = "dist\$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path "$dest\*" -DestinationPath $zip

$size = [Math]::Round((Get-Item $zip).Length / 1MB, 1)
Write-Host "Prêt : $dest" -ForegroundColor Green
Write-Host "Archive : $zip ($size Mo)" -ForegroundColor Green
