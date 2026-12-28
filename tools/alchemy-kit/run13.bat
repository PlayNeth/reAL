@echo off
rem reAL / ALchemy comparison kit, thirteenth pass: which banks Windows' MIDI synthesizer plays, recorded, and loudness and
rem other output rates under ALchemy again (run13.txt has the list, kitrun.exe runs it).
setlocal
cd /d "%~dp0"
if not exist "ALchemy\dsound.dll" (
    echo Copy ALchemy's dsound.dll into the ALchemy folder first, then run this again.
    pause
    exit /b 1
)
if exist results13 rmdir /s /q results13
if exist results13.zip del results13.zip
mkdir results13
set SPK_TRACE=1
ver > results13\system.txt
certutil -hashfile ALchemy\dsound.dll MD5 >> results13\system.txt 2>&1
echo This takes about 6 minutes. Leave the PC quiet for the first one: what it plays is recorded.
kitrun.exe run13.txt results13
echo.
echo Packing results13.zip ...
tar -a -c -f results13.zip results13 >nul 2>nul
if exist results13.zip (
    echo Done. Send results13.zip.
) else (
    echo Done. Zip the results13 folder and send it.
)
pause
exit /b 0
