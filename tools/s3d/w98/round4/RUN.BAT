@ECHO OFF
REM the new ess3d on Windows 98, round 4. While a copy of ess3d runs, every
REM ess3d starts from it, whatever its file, so the installed tray goes first.
REM Then shots of the panel and round trips, the new tray's panel to try, and
REM a forced restart back to Gentoo. Every command has /q: no box waits.
DEL "C:\WINDOWS\STARTM~1\PROGRAMS\STARTUP\ESS3DT.BAT"
C:
CD \ESS3DT
CHOICE /C:Y /T:Y,30 /N > NUL
ECHO start > STEPS.TXT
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
REM the new tray, its panel open to try
START ESS3D.EXE tray /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,8 /N > NUL
START ESS3D.EXE tray /q
ECHO panel shown >> STEPS.TXT
ECHO.
ECHO The new 3-D panel is open: try it. Its three graphs follow the
ECHO sliders, MONITOR plays the effect alone, and each part's help says what
ECHO it shows. A left click on the icon opens the panel again, and a right
ECHO click opens the icon's menu.
ECHO Press Y in this window when you are done (it goes on in 10 minutes).
CHOICE /C:YN /T:N,60 Done
IF ERRORLEVEL 2 CHOICE /C:YN /T:N,60 Done
IF ERRORLEVEL 2 CHOICE /C:YN /T:N,60 Done
IF ERRORLEVEL 2 CHOICE /C:YN /T:N,60 Done
IF ERRORLEVEL 2 CHOICE /C:YN /T:N,60 Done
IF ERRORLEVEL 2 CHOICE /C:YN /T:N,60 Done
IF ERRORLEVEL 2 CHOICE /C:YN /T:N,60 Done
IF ERRORLEVEL 2 CHOICE /C:YN /T:N,60 Done
IF ERRORLEVEL 2 CHOICE /C:YN /T:N,60 Done
IF ERRORLEVEL 2 CHOICE /C:YN /T:N,60 Done
ECHO tried >> STEPS.TXT
START /W ESS3D.EXE show /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO restart >> STEPS.TXT
RUNDLL32.EXE SHELL32.DLL,SHExitWindowsEx 6
