@echo off
rem reAL / ALchemy comparison kit, tenth pass: ALchemy's surround panning on speakers made up by spkprobe.exe, and
rem Microsoft's own DirectMusic and DirectSound on this Windows (run10.txt has the list, kitrun.exe runs it).
setlocal
cd /d "%~dp0"
if not exist "ALchemy\dsound.dll" (
    echo Copy ALchemy's dsound.dll into the ALchemy folder first, then run this again.
    pause
    exit /b 1
)
if exist "Microsoft\dsound.dll" (
    echo There must be no dsound.dll in the Microsoft folder: delete it, then run this again.
    pause
    exit /b 1
)
if exist results10 rmdir /s /q results10
if exist results10.zip del results10.zip
mkdir results10
set SPK_TRACE=1
ver > results10\system.txt
certutil -hashfile ALchemy\dsound.dll MD5 >> results10\system.txt 2>&1
for %%F in (dsound dmusic dmime dmloader dmsynth dmband dswave dmstyle dmcompos dmscript dsdmo) do (
    powershell -NoProfile -Command "$f = Get-Item \"$env:windir\SysWOW64\%%F.dll\" -ErrorAction SilentlyContinue; if ($f) { '%%F ' + $f.VersionInfo.FileVersion } else { '%%F is not there' }" >> results10\system.txt 2>&1
)
echo COM: >> results10\system.txt
reg query "HKCU\Software\Classes\WOW6432Node\CLSID\{47D4D946-62E8-11CF-93BC-444553540000}" /s >> results10\system.txt 2>&1
reg query "HKLM\Software\Classes\WOW6432Node\CLSID\{47D4D946-62E8-11CF-93BC-444553540000}" /s >> results10\system.txt 2>&1
reg query "HKLM\Software\Classes\WOW6432Node\CLSID\{D2AC2881-B39B-11D1-8704-00600893B1BD}" /s >> results10\system.txt 2>&1
echo Leave the volume up a little and nothing else playing. This takes about half an hour; each line shows how far it is.
kitrun.exe run10.txt results10
echo.
echo Packing results10.zip ...
tar -a -c -f results10.zip results10 >nul 2>nul
if exist results10.zip (
    echo Done. Send results10.zip.
) else (
    echo Done. Zip the results10 folder and send it.
)
pause
exit /b 0
