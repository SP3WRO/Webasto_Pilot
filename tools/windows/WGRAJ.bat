@echo off
chcp 65001 >nul
title Webasto Pilot
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0wgraj.ps1" -Lang pl
echo.
pause
