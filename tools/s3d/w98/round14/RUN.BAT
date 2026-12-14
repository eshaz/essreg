@ECHO OFF
REM ess3d on Windows 98, round 14, unattended: the panel's two helpers,
REM ESS3DDD.DLL (DirectDraw) and ESS3DTK.DLL (the 16-bit tick of 40 ms),
REM with VxD 1.32's bursts. The /sim shot, a shot over PROG60.WAV, then the
REM tray's panel opened for 10 s with both helpers, 10 s with the tick
REM alone, 10 s with neither, all over the music, and 10 s with both in
REM quiet. The log times the bursts, draws, paints and DirectDraw's blits.
DEL "C:\WINDOWS\STARTM~1\PROGRAMS\STARTUP\ESS3DT.BAT"
C:
CD \ESS3DT
CHOICE /C:Y /T:Y,30 /N > NUL
ECHO start > STEPS.TXT
IF EXIST C:\WINDOWS\ESS3D.INI COPY C:\WINDOWS\ESS3D.INI C:\ESS3DT\OLD.INI > NUL
IF EXIST C:\WINDOWS\ESS3D.INI DEL C:\WINDOWS\ESS3D.INI
ECHO 01 exit q >> STEPS.TXT
START C:\ESS\ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 02 exit q >> STEPS.TXT
START C:\ESS\ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 03 sim shot >> STEPS.TXT
START ESS3D.EXE /sim /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SIM.BMP
CHOICE /C:Y /T:Y,6 /N > NUL
IF NOT EXIST SIM.BMP ECHO sim missing >> STEPS.TXT
ECHO 04 play >> STEPS.TXT
START C:\WINDOWS\SNDREC32.EXE /PLAY /CLOSE C:\ESS3DT\PROG60.WAV
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 05 real shot >> STEPS.TXT
START ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\REAL.BMP
CHOICE /C:Y /T:Y,6 /N > NUL
IF NOT EXIST REAL.BMP ECHO real missing >> STEPS.TXT
ECHO 06 tray >> STEPS.TXT
START ESS3D.EXE tray /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,4 /N > NUL
ECHO 07 panel with both helpers >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,10 /N > NUL
ECHO 08 close >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,2 /N > NUL
REN ESS3DDD.DLL ESS3DDD.OFF
IF EXIST ESS3DDD.DLL ECHO DirectDraw helper not renamed >> STEPS.TXT
ECHO 09 panel with the tick alone >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,10 /N > NUL
ECHO 10 close >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,2 /N > NUL
REN ESS3DTK.DLL ESS3DTK.OFF
IF EXIST ESS3DTK.DLL ECHO tick not renamed >> STEPS.TXT
ECHO 11 panel with neither >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,10 /N > NUL
ECHO 12 close >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,2 /N > NUL
REN ESS3DDD.OFF ESS3DDD.DLL
REN ESS3DTK.OFF ESS3DTK.DLL
CHOICE /C:Y /T:Y,15 /N > NUL
ECHO 13 panel in quiet >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,10 /N > NUL
ECHO 14 close >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 15 exit q >> STEPS.TXT
START ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,4 /N > NUL
REM TIPS and STREAM as they were before the round
IF EXIST C:\ESS3DT\OLD.INI COPY C:\ESS3DT\OLD.INI C:\WINDOWS\ESS3D.INI > NUL
ECHO 16 restart >> STEPS.TXT
START WSCRIPT.EXE C:\ESS3DT\RESTART.VBS
