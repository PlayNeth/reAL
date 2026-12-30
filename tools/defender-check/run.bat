@echo off
rem Right-click: "Run as administrator".  What it does is in check.ps1.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0check.ps1"
