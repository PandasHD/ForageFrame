@echo off
rem Author: Pandas
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install\install.ps1" %*
pause
