@ECHO OFF
REM the new ess3d on Windows 98, round 9, unattended: ESS3D.HLP, the manual
REM made by tools/winhelp.py, in Windows' own WinHelp, which writes
REM ESS3D.GID next to a help file it has read, and at a topic by number;
REM the panel's /sim shot, and the tray opened and closed. No command
REM waits with /W, and RESTART.VBS asks for the restart until it comes.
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
CHOICE /C:Y /T:Y,5 /N > NUL
IF NOT EXIST SIM.BMP ECHO sim missing >> STEPS.TXT
ECHO 04 winhelp >> STEPS.TXT
START C:\WINDOWS\WINHLP32.EXE C:\ESS3DT\ESS3D.HLP
CHOICE /C:Y /T:Y,12 /N > NUL
IF EXIST ESS3D.GID ECHO gid ok >> STEPS.TXT
IF NOT EXIST ESS3D.GID ECHO gid missing >> STEPS.TXT
ECHO 05 winhelp n 112 >> STEPS.TXT
START C:\WINDOWS\WINHLP32.EXE -N 112 C:\ESS3DT\ESS3D.HLP
CHOICE /C:Y /T:Y,8 /N > NUL
ECHO 06 tray >> STEPS.TXT
START ESS3D.EXE tray /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,8 /N > NUL
ECHO 07 tray panel >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,4 /N > NUL
ECHO 08 tray panel >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 09 exit q >> STEPS.TXT
START ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,4 /N > NUL
REM TIPS as it was before the round
IF EXIST C:\ESS3DT\OLD.INI COPY C:\ESS3DT\OLD.INI C:\WINDOWS\ESS3D.INI > NUL
ECHO 10 restart >> STEPS.TXT
START WSCRIPT.EXE C:\ESS3DT\RESTART.VBS
