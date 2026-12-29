@echo off
rem Runs in Windows 98: the echoes, with either a3dapi.dll, and A3D 1.x's sounds.
cls
echo A3D test, second part. Put the floppy image in drive A:.
pause
if not exist c:\a3dkit\nul md c:\a3dkit
copy *.exe c:\a3dkit > nul
c:
cd \a3dkit
if exist a:\a3dapi.dll copy a:\a3dapi.dll c:\a3dkit > nul
if exist a3dapi.dll goto have
echo.
echo There is no a3dapi.dll on the floppy: part 2 will be left out.
echo Close this window to stop and put it there, or go on without.
pause
:have
if exist rec*.txt del rec*.txt
echo.
echo Start the recording on your PC now, then press a key here.
echo A white window comes up, three times: if nothing starts, click in it once.
echo It takes about three minutes. Leave the mouse alone meanwhile.
pause
echo 1 of 3: A3D 2.0's echoes, with the driver's own a3dapi.dll
a3dtest echoes2 to:rec3.txt
echo 2 of 3: the same with the one from the floppy
a3dtest echoes to:rec5.txt
echo 3 of 3: A3D 1.x's sounds
a3d1test record to:rec4.txt
if exist a:*.txt del a:*.txt
copy rec*.txt a:
echo.
echo Done: stop the recording. The results are on the floppy image.
pause
