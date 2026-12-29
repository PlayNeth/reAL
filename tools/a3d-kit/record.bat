@echo off
rem On Windows: records what the PC plays into a3d.wav, next to this file.
cd /d "%~dp0"
kitrun.exe rec a3d.wav
pause
