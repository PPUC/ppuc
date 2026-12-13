@echo off
rem Installs the PPUC plugin into Visual Pinball X. See install.ps1.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" %*
pause
