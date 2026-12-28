@echo off
rem Microsoft's DirectMusic, DirectSound and MIDI synthesizer on Windows XP, for comparing reDM with (runxp.txt has the
rem list, kitrun.exe runs it).  XP's own: no dsound.dll belongs in the XP folder.
cd /d "%~dp0"
if exist XP\dsound.dll (
    echo There is a dsound.dll in the XP folder: take it out first, then run this again.
    pause
    exit /b 1
)
if exist resultsxp rmdir /s /q resultsxp
mkdir resultsxp
ver > resultsxp\system.txt
echo For the recordings: Volume Control, Options, Properties, Recording, and pick "Stereo Mix"
echo (or "Wave Out Mix", "What U Hear") there. Without one the rest is still worth having.
echo Then leave the PC alone for about 40 minutes.
pause
rem (the effect that shows what the others made: registered for the run alone, which needs an administrator, as XP's users are)
regsvr32 /s XP\fxprobe.dll
set FXPROBE_LOG=fxlog.txt
set FXPROBE_DATA=fxdata.raw
set FXTEST_KEEP=..\resultsxp\fxdata
kitrun.exe runxp.txt resultsxp
regsvr32 /s /u XP\fxprobe.dll
echo.
echo Done. Right-click the resultsxp folder, Send To, Compressed Folder, and send that.
pause
