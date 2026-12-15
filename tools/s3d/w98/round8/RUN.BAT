@ECHO OFF
REM the new ess3d on Windows 98, round 8, unattended. While a copy of ess3d
REM runs, every ess3d starts from it, whatever its file, so the installed
REM tray goes first. Then shots of the panel and round trips, the new tray
REM with its panel opened and closed by a second ess3d tray, timed in the
REM log, and a restart back to Gentoo. Every command has /q: no box waits.
REM No command waits with /W: a program that stops can't hold the batch,
REM so the restart always comes, and STEPS.TXT says how far it got.
REM Then the limit with the effect on at level 63 and a tone that widens
REM in 3 s steps, each of the icon's colors in the tray's log. The restart
REM is RESTART.VBS's, which asks again every two minutes.
DEL "C:\WINDOWS\STARTM~1\PROGRAMS\STARTUP\ESS3DT.BAT"
C:
CD \ESS3DT
CHOICE /C:Y /T:Y,30 /N > NUL
ECHO start > STEPS.TXT
REM the shots with TIPS as it starts: ESS3D.INI goes aside
IF EXIST C:\WINDOWS\ESS3D.INI COPY C:\WINDOWS\ESS3D.INI C:\ESS3DT\OLD.INI > NUL
IF EXIST C:\WINDOWS\ESS3D.INI DEL C:\WINDOWS\ESS3D.INI
ECHO 01 exit q >> STEPS.TXT
START C:\ESS\ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,3 /N > NUL
CHOICE /C:Y /T:Y,5 /N > NUL
ECHO 02 exit q >> STEPS.TXT
START C:\ESS\ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,3 /N > NUL
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 03 show q logCESS3DTLOGTXT >> STEPS.TXT
START ESS3D.EXE show /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 04 q logCESS3DTLOGTXT shotCESS3DTSHOT1BMP >> STEPS.TXT
START ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SHOT1.BMP
CHOICE /C:Y /T:Y,3 /N > NUL
IF EXIST SHOT1.BMP ECHO shot1 ok >> STEPS.TXT
IF NOT EXIST SHOT1.BMP ECHO shot1 missing >> STEPS.TXT
ECHO 05 toggle q logCESS3DTLOGTXT >> STEPS.TXT
START ESS3D.EXE toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 06 level +32 q >> STEPS.TXT
START ESS3D.EXE level +32 /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 07 limit toggle q >> STEPS.TXT
START ESS3D.EXE limit toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
CHOICE /C:Y /T:Y,2 /N > NUL
ECHO 08 q logCESS3DTLOGTXT shotCESS3DTSHOT2BMP >> STEPS.TXT
START ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SHOT2.BMP
CHOICE /C:Y /T:Y,3 /N > NUL
IF NOT EXIST SHOT2.BMP ECHO shot2 missing >> STEPS.TXT
ECHO 09 monitor toggle q >> STEPS.TXT
START ESS3D.EXE monitor toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
CHOICE /C:Y /T:Y,2 /N > NUL
ECHO 10 q logCESS3DTLOGTXT shotCESS3DTSHOT3BMP >> STEPS.TXT
START ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SHOT3.BMP
CHOICE /C:Y /T:Y,3 /N > NUL
IF NOT EXIST SHOT3.BMP ECHO shot3 missing >> STEPS.TXT
ECHO 11 monitor toggle q >> STEPS.TXT
START ESS3D.EXE monitor toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 12 limit toggle q >> STEPS.TXT
START ESS3D.EXE limit toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 13 level -32 q >> STEPS.TXT
START ESS3D.EXE level -32 /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 14 toggle q logCESS3DTLOGTXT >> STEPS.TXT
START ESS3D.EXE toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 15 q logCESS3DTLOGTXT shotCESS3DTSHOT4BMP >> STEPS.TXT
START ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SHOT4.BMP
CHOICE /C:Y /T:Y,3 /N > NUL
IF NOT EXIST SHOT4.BMP ECHO shot4 missing >> STEPS.TXT
ECHO 16 sim q logCESS3DTLOGTXT >> STEPS.TXT
START ESS3D.EXE /sim /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SIM.BMP
CHOICE /C:Y /T:Y,3 /N > NUL
IF NOT EXIST SIM.BMP ECHO sim missing >> STEPS.TXT
ECHO shots done >> STEPS.TXT
REM the new tray draws its panel as it starts, and a second ess3d tray
REM opens it and the next closes it, three times, the log timing each
ECHO 17 tray q logCESS3DTLOGTXT >> STEPS.TXT
START ESS3D.EXE tray /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,8 /N > NUL
ECHO 18 tray q >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,3 /N > NUL
REM changes from outside while it shows, which it draws, timed at its close
ECHO 19 level -8 q >> STEPS.TXT
START ESS3D.EXE level -8 /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 20 level +8 q >> STEPS.TXT
START ESS3D.EXE level +8 /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 21 limit toggle q >> STEPS.TXT
START ESS3D.EXE limit toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 22 limit toggle q >> STEPS.TXT
START ESS3D.EXE limit toggle /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
CHOICE /C:Y /T:Y,2 /N > NUL
ECHO 23 tray q >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,2 /N > NUL
ECHO 24 tray q >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 25 tray q >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,2 /N > NUL
ECHO 26 tray q >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 27 tray q >> STEPS.TXT
START ESS3D.EXE tray /q
CHOICE /C:Y /T:Y,2 /N > NUL
ECHO opened >> STEPS.TXT
REM the icon's colors: the effect on at level 63 with the limit, and
REM WIDE.WAV, a tone that widens in 3 s steps, each step in the log
ECHO 31 on q >> STEPS.TXT
START ESS3D.EXE on /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 32 level 63 q >> STEPS.TXT
START ESS3D.EXE level 63 /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 33 limit on q >> STEPS.TXT
START ESS3D.EXE limit on /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 34 play WIDE.WAV >> STEPS.TXT
START C:\WINDOWS\SNDREC32.EXE /PLAY /CLOSE C:\ESS3DT\WIDE.WAV
CHOICE /C:Y /T:Y,14 /N > NUL
ECHO 35 q logCESS3DTLOGTXT shotCESS3DTSHOT5BMP >> STEPS.TXT
START ESS3D.EXE /q /log=C:\ESS3DT\LOG.TXT /shot=C:\ESS3DT\SHOT5.BMP
CHOICE /C:Y /T:Y,20 /N > NUL
ECHO 36 limit off q >> STEPS.TXT
START ESS3D.EXE limit off /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 37 level 8 q >> STEPS.TXT
START ESS3D.EXE level 8 /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 38 off q >> STEPS.TXT
START ESS3D.EXE off /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 28 show q logCESS3DTLOGTXT >> STEPS.TXT
START ESS3D.EXE show /q /log=C:\ESS3DT\LOG.TXT
CHOICE /C:Y /T:Y,3 /N > NUL
ECHO 29 exit q >> STEPS.TXT
START ESS3D.EXE exit /q
CHOICE /C:Y /T:Y,3 /N > NUL
CHOICE /C:Y /T:Y,3 /N > NUL
REM TIPS as it was before the round
IF EXIST C:\ESS3DT\OLD.INI COPY C:\ESS3DT\OLD.INI C:\WINDOWS\ESS3D.INI > NUL
ECHO restart >> STEPS.TXT
ECHO 30 restart >> STEPS.TXT
START WSCRIPT.EXE C:\ESS3DT\RESTART.VBS
