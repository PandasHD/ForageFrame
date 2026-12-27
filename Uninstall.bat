@echo off
rem Author: Pandas
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install\uninstall.ps1" %*
pause
