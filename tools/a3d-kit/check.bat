@echo off
rem Fifteen seconds in Windows 98: does the card's own 3D sound?  Nothing to record.
cls
if not exist c:\a3dkit\nul md c:\a3dkit
copy *.exe c:\a3dkit > nul
c:
cd \a3dkit
a3dtest about to:driver.txt
echo.
echo You should hear a noise from the right THREE times, a second each.
echo The first two are the card's own 3D sound, the third is made by Windows.
echo A white window comes up: if nothing starts, click in it once.
echo.
a3dtest quick to:quick.txt
choice /c:0123 How many of the three noises did you hear
if errorlevel 4 goto three
if errorlevel 3 echo heard 2 >> driver.txt
if errorlevel 3 goto silent
if errorlevel 2 echo heard 1 >> driver.txt
if errorlevel 2 goto silent
echo heard 0 >> driver.txt
:silent
echo The card's 3D is still silent, so RUN.BAT can wait: send the floppy image.
goto copy
:three
echo heard 3 >> driver.txt
echo The card's 3D sounds. Go on with RUN.BAT.
:copy
echo Press a key to copy driver.txt and quick.txt to the floppy.
pause > nul
copy driver.txt a:
copy quick.txt a:
