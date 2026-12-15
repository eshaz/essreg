@ECHO OFF
REM the new ess3d on Windows 98, round 5. While a copy of ess3d runs, every
REM ess3d starts from it, whatever its file, so the installed tray goes first.
REM Then shots of the panel and round trips, the new tray's panel to try, and
REM a forced restart back to Gentoo. Every command has /q: no box waits.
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
REM the new tray, its panel open to try
START ESS3D.EXE tray /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,8 /N > NUL
START ESS3D.EXE tray /q
ECHO panel shown >> STEPS.TXT
ECHO.
ECHO The new 3-D panel is open: try it. Rest the pointer on each block of
ECHO the diagram at the top: it lights, and its help says what it does.
ECHO Untick TIPS at the top right to keep the help away (F1 still shows it).
ECHO A left click on the icon opens the panel again, a right click its menu.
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
REM TIPS as it was left, in the file and in a new ess3d's shot
IF EXIST C:\WINDOWS\ESS3D.INI COPY C:\WINDOWS\ESS3D.INI C:\ESS3DT\TRY.INI > NUL
START /W ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SHOT5.BMP
IF NOT EXIST SHOT5.BMP ECHO shot5 missing >> STEPS.TXT
START /W ESS3D.EXE show /q /log=C:\ESS3DT\LOG.TXT
START /W ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO restart >> STEPS.TXT
RUNDLL32.EXE SHELL32.DLL,SHExitWindowsEx 6
