@echo off
rem Runs in Windows 98: echoes from all round, coming and going, and the rest of A3D 1.x.
cls
echo A3D test, third and last part. Put the floppy image in drive A:.
pause
if not exist c:\a3dkit\nul md c:\a3dkit
copy *.exe c:\a3dkit > nul
c:
cd \a3dkit
if exist a:\a3dapi.dll copy a:\a3dapi.dll c:\a3dkit > nul
if exist rec*.txt del rec*.txt
echo.
echo Start the recording on your PC now, then press a key here.
echo A white window comes up, twice: if nothing starts, click in it once.
echo It takes about three minutes. Leave the mouse alone meanwhile.
pause
echo 1 of 2: A3D 2.0's echoes
a3dtest angles to:rec6.txt
echo 2 of 2: A3D 1.x
a3d1test more to:rec7.txt
if exist a:*.txt del a:*.txt
copy rec*.txt a:
echo.
echo Done: stop the recording. The results are on the floppy image.
pause
