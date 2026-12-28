@echo off
rem reAL / ALchemy comparison kit, fourteenth pass: what is left of a song in Windows' MIDI synthesizer after midiOutReset
rem and after the device was closed and opened, recorded (run14.txt has the list, kitrun.exe runs it).
setlocal
cd /d "%~dp0"
if exist results14 rmdir /s /q results14
if exist results14.zip del results14.zip
mkdir results14
ver > results14\system.txt
echo This takes about a minute. Leave the PC quiet meanwhile: what it plays is recorded.
kitrun.exe run14.txt results14
echo.
echo Packing results14.zip ...
tar -a -c -f results14.zip results14 >nul 2>nul
if exist results14.zip (
    echo Done. Send results14.zip.
) else (
    echo Done. Zip the results14 folder and send it.
)
pause
exit /b 0
