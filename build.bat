del *.obj
PATH C:\WINDOWS;C:\WINDOWS\COMMAND;C:\NETCOM;%PATH%;C:\WATCOM\BINNT;C:\WATCOM\BINW
SET INCLUDE=C:\WATCOM\H;C:\WATCOM\MFC\INCLUDE;C:\WATCOM\H\NT
SET WATCOM=C:\WATCOM
SET EDPATH=C:\WATCOM\EDDAT
wmake
copy essreg.exe build\essreg.exe /y
copy 1869opl3.com build\1869opl3.com /y
copy esfmpat.exe build\esfmpat.exe /y
copy essctl.exe build\essctl.exe /y
copy ess3d.exe build\ess3d.exe /y
copy ess3ddd.dll build\ESS3DDD.DLL /y
copy ess3dtk.dll build\ESS3DTK.DLL /y
copy esfmrec.exe build\esfmrec.exe /y
copy essinst.exe build\essinst.exe /y
copy sb16test.exe build\sb16test.exe /y
copy essprobe.exe build\essprobe.exe /y
copy esswchk.exe build\esswchk.exe /y
copy esfmcfg.dll build\ESFMCFG.DLL /y

