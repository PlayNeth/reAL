@echo off
rem Runs in Windows 98: start it from the CD's window.
cls
echo A3D test for Windows 98 with an Aureal card.
echo.
echo Put the floppy image (A3DOUT.IMG) in drive A: now, with a3dapi.dll on it.
pause
if not exist c:\a3dkit\nul md c:\a3dkit
copy *.exe c:\a3dkit > nul
c:
cd \a3dkit
if exist *.txt del *.txt
if exist a:\a3dapi.dll copy a:\a3dapi.dll c:\a3dkit > nul
if exist a3dapi.dll goto have
if exist c:\windows\system\a3dapi.dll goto have
echo.
echo There is no a3dapi.dll on the floppy or in Windows: parts 2, 3 and 5
echo will say so and no more. Close this window to stop and put it there,
pause
:have
echo 1 of 6: which Windows and driver this is
a3dtest about to:about.txt
echo 2 of 6: A3D 2.0's answers
a3dtest to:two.txt
echo 3 of 6: A3D 2.0's walls
a3dtest occlude to:walls.txt
echo 4 of 6: A3D 1.x's answers
a3d1test to:one.txt
if exist a:*.txt del a:*.txt
copy *.txt a: > nul
echo.
echo Start the recording on your PC now, then press a key here.
echo Then a white window comes up, twice: if it does not start by itself, click in it.
echo It takes two minutes. Leave the mouse and both PCs alone meanwhile.
pause
echo 5 of 6: A3D 2.0's sounds
a3dtest record to:rec2.txt
echo 6 of 6: A3D 1.x's sounds
a3d1test record to:rec1.txt
copy *.txt a:
echo.
echo Done: stop the recording. The results are on the floppy image.
pause
