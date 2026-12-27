@echo off
rem reAL / ALchemy comparison kit, twelfth pass: DirectSound as it is heard under ALchemy, and the EAX that run11.bat left out, on an output
rem of its own (run12.txt has the list, kitrun.exe runs it).
setlocal
cd /d "%~dp0"
if not exist "ALchemy\dsound.dll" (
    echo Copy ALchemy's dsound.dll into the ALchemy folder first, then run this again.
    pause
    exit /b 1
)
if exist results12 rmdir /s /q results12
if exist results12.zip del results12.zip
mkdir results12
set SPK_TRACE=1
ver > results12\system.txt
certutil -hashfile ALchemy\dsound.dll MD5 >> results12\system.txt 2>&1
echo This takes about an hour and a half. It makes no sound but for some tones in the last minute. You can use the PC meanwhile, but not for games.
kitrun.exe run12.txt results12
echo.
echo Packing results12.zip ...
tar -a -c -f results12.zip results12 >nul 2>nul
if exist results12.zip (
    echo Done. Send results12.zip.
) else (
    echo Done. Zip the results12 folder and send it.
)
pause
exit /b 0
