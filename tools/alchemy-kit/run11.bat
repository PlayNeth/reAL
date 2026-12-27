@echo off
rem reAL / ALchemy comparison kit, eleventh pass: EAX as it is heard under ALchemy, measured by eaxprobe.exe on an output
rem of its own (run11.txt has the list, kitrun.exe runs it).
setlocal
cd /d "%~dp0"
if not exist "ALchemy\dsound.dll" (
    echo Copy ALchemy's dsound.dll into the ALchemy folder first, then run this again.
    pause
    exit /b 1
)
if exist results11 rmdir /s /q results11
if exist results11.zip del results11.zip
mkdir results11
set SPK_TRACE=1
ver > results11\system.txt
certutil -hashfile ALchemy\dsound.dll MD5 >> results11\system.txt 2>&1
echo This takes about 20 minutes and should make no sound. You can use the PC meanwhile, but not for games.
kitrun.exe run11.txt results11
echo.
echo Packing results11.zip ...
tar -a -c -f results11.zip results11 >nul 2>nul
if exist results11.zip (
    echo Done. Send results11.zip.
) else (
    echo Done. Zip the results11 folder and send it.
)
pause
exit /b 0
