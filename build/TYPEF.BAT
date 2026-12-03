@ECHO OFF
REM TYPEF.BAT: essprobe's typef group, every DMA mode of the ES1869 with the
REM Intel PIIX4's Type F DMA timing off and then on, for the channel each
REM transfer uses: Audio 1's playback, Audio 2's and Audio 1's recording,
REM with the 8237 in single, demand and block mode and each of the chip's
REM request sizes. Under Linux a recording with Type F on stopped the laptop
REM until a power cycle, and this run finds out which modes do that.
REM
REM Start the machine straight in DOS, Command prompt only at Windows 98's
REM boot menu, so that the BIOS names the card's channels, and run TYPEF
REM from the folder of the programs, C:\ESS unless ESSDIR names another.
REM SMARTDRV's write-behind goes off first, so that each line of the report
REM reaches the disk. If the machine stops, power it off and on, start it
REM in DOS again and run TYPEF again: essprobe goes on after the case that
REM stopped it, which the report names. TYPEF.TXT in that folder is the
REM report; send it back once it ends with its summary.
REM
REM (c) 2026 Ethan Halsall, ethan.s.halsall@gmail.com
REM
REM Licensed under GPL Version 3.0

IF "%ESSDIR%"=="" SET ESSDIR=C:\ESS
IF EXIST %ESSDIR%\ESSPROBE.EXE GOTO HAVEPROG
ECHO essprobe isn't in %ESSDIR%: SET ESSDIR=its folder, then again.
GOTO QUIT
:HAVEPROG
C:
CD %ESSDIR%
IF EXIST C:\WINDOWS\SMARTDRV.EXE C:\WINDOWS\SMARTDRV.EXE /X
%ESSDIR%\ESSPROBE /C:typef /K /O:%ESSDIR%\TYPEF.TXT
ECHO The report is %ESSDIR%\TYPEF.TXT: if the machine stops, power it off
ECHO and on, start it in DOS and run TYPEF again.
:QUIT
