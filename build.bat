@echo off
rem Double-clic : compile et lance le launcher.
rem En ligne de commande, les options sont transmises : build.bat -Release, build.bat -Rom "D:\Jeux\DS\jeu.nds"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1" %*
if errorlevel 1 pause
