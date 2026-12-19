@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install\uninstall.ps1" %*
pause
