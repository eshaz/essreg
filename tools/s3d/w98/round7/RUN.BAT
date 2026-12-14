@ECHO OFF
REM the new ess3d on Windows 98, round 7, unattended. While a copy of ess3d
REM runs, every ess3d starts from it, whatever its file, so the installed
REM tray goes first. Then shots of the panel and round trips, the new tray
REM with its panel opened and closed by a second ess3d tray, timed in the
REM log, and a restart back to Gentoo. Every command has /q: no box waits.
DEL "C:\WINDOWS\STARTM~1\PROGRAMS\STARTUP\ESS3DT.BAT"
C:
CD \ESS3DT
CHOICE /C:Y /T:Y,30 /N > NUL
ECHO start > STEPS.TXT
REM the shots with TIPS as it starts: ESS3D.INI goes aside
IF EXIST C:\WINDOWS\ESS3D.INI COPY C:\WINDOWS\ESS3D.INI C:\ESS3DT\OLD.INI > NUL
IF EXIST C:\WINDOWS\ESS3D.INI DEL C:\WINDOWS\ESS3D.INI
START /W C:\ESS\ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,5 /N > NUL
START /W C:\ESS\ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,3 /N > NUL
START /W ESS3D.EXE show /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SHOT1.BMP
IF EXIST SHOT1.BMP ECHO shot1 ok >> STEPS.TXT
IF NOT EXIST SHOT1.BMP ECHO shot1 missing >> STEPS.TXT
START /W ESS3D.EXE toggle /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE level +32 /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE limit toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,2 /N > NUL
START /W ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SHOT2.BMP
IF NOT EXIST SHOT2.BMP ECHO shot2 missing >> STEPS.TXT
START /W ESS3D.EXE monitor toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,2 /N > NUL
START /W ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SHOT3.BMP
IF NOT EXIST SHOT3.BMP ECHO shot3 missing >> STEPS.TXT
START /W ESS3D.EXE monitor toggle /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE limit toggle /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE level -32 /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE toggle /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SHOT4.BMP
IF NOT EXIST SHOT4.BMP ECHO shot4 missing >> STEPS.TXT
START /W ESS3D.EXE /sim /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SIM.BMP
IF NOT EXIST SIM.BMP ECHO sim missing >> STEPS.TXT
ECHO shots done >> STEPS.TXT
REM the new tray draws its panel as it starts, and a second ess3d tray
REM opens it and the next closes it, three times, the log timing each
START ESS3D.EXE tray /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,8 /N > NUL
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,3 /N > NUL
REM changes from outside while it shows, which it draws, timed at its close
START /W ESS3D.EXE level -8 /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE level +8 /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE limit toggle /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE limit toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,2 /N > NUL
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,2 /N > NUL
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,3 /N > NUL
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,2 /N > NUL
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,3 /N > NUL
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,2 /N > NUL
ECHO opened >> STEPS.TXT
START /W ESS3D.EXE show /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,3 /N > NUL
REM TIPS as it was before the round
IF EXIST C:\ESS3DT\OLD.INI COPY C:\ESS3DT\OLD.INI C:\WINDOWS\ESS3D.INI > NUL
ECHO restart >> STEPS.TXT
RUNDLL32.EXE SHELL32.DLL,SHExitWindowsEx 6
