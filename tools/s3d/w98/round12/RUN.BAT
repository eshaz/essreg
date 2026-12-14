@ECHO OFF
REM the new ess3d on Windows 98, round 12, unattended: the panel's cost
REM with the STREAM card. The /sim shot, a shot of the chip's output while
REM PROG.WAV plays, then the tray's panel opened for 12 s over the music
REM and again for 12 s once it ended; the log gives each open's time in
REM the chip, drawing and reading bursts. RESTART.VBS asks for the restart.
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
ECHO 03a starts >> STEPS.TXT
START ESS3D.EXE /q nonsense
CHOICE /C:Y /T:Y,4 /N > NUL
IF EXIST ESS3D.LOG ECHO log written >> STEPS.TXT
ECHO 03 sim shot >> STEPS.TXT
START ESS3D.EXE /sim /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SIM.BMP
CHOICE /C:Y /T:Y,6 /N > NUL
IF NOT EXIST SIM.BMP ECHO sim missing >> STEPS.TXT
ECHO 04 play >> STEPS.TXT
START C:\WINDOWS\SNDREC32.EXE /PLAY /CLOSE C:\ESS3DT\PROG.WAV
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 05 real shot >> STEPS.TXT
START ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\REAL.BMP
CHOICE /C:Y /T:Y,6 /N > NUL
IF NOT EXIST REAL.BMP ECHO real missing >> STEPS.TXT
ECHO 06 tray >> STEPS.TXT
START ESS3D.EXE tray /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,6 /N > NUL
ECHO 07 tray panel >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,12 /N > NUL
ECHO 08 tray panel >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,8 /N > NUL
ECHO 08b tray panel quiet >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,12 /N > NUL
ECHO 08c tray panel >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 09 exit q >> STEPS.TXT
START ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,4 /N > NUL
REM TIPS and STREAM as they were before the round
IF EXIST C:\ESS3DT\OLD.INI COPY C:\ESS3DT\OLD.INI C:\WINDOWS\ESS3D.INI > NUL
ECHO 10 restart >> STEPS.TXT
START WSCRIPT.EXE C:\ESS3DT\RESTART.VBS
