@ECHO OFF
REM the new ess3d on Windows 98: shots of the panel, exact round trips,
REM the new tray and its panel, then a forced restart back to Gentoo
DEL "C:\WINDOWS\STARTM~1\PROGRAMS\STARTUP\ESS3DT.BAT"
C:
CD \ESS3DT
CHOICE /C:Y /T:Y,25 /N > NUL
ECHO start > STEPS.TXT
START /W ESS3D.EXE /shot=C:\ESS3DT\SHOT1.BMP /log=C:\ESS3DT\LOG.TXT
ECHO shot1 %ERRORLEVEL% >> STEPS.TXT
START /W ESS3D.EXE show /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE limit toggle /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE /shot=C:\ESS3DT\SHOT2.BMP
START /W ESS3D.EXE limit toggle /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE mono toggle /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE /shot=C:\ESS3DT\SHOT3.BMP
START /W ESS3D.EXE mono toggle /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE /shot=C:\ESS3DT\SHOT4.BMP
START /W ESS3D.EXE /sim /shot=C:\ESS3DT\SIM.BMP
ECHO shots done >> STEPS.TXT
REM the new tray in place of the installed one, its panel shown for a while
START /W C:\ESS\ESS3D.EXE exit
START ESS3D.EXE tray /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,8 /N > NUL
START ESS3D.EXE tray
CHOICE /C:Y /T:Y,20 /N > NUL
ECHO panel shown >> STEPS.TXT
START /W ESS3D.EXE exit
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO restart >> STEPS.TXT
RUNDLL32.EXE SHELL32.DLL,SHExitWindowsEx 6
