# essreg

This repository holds tools and rebuilt drivers for the ESS ES1869 sound
chip on DOS and Windows 9x. [README.md](README.md) is the user guide.

## Layout

* `src/*.c` holds the DOS programs (`essreg`, `1869opl3`, `esfmpat`,
  `sb16test` and `essprobe`) and the shared code: `esshw` (the port
  protocols), `esscat` (the register catalog, from `esscat.tbl`), `profile`,
  `vxdapi`, `simhw` (a simulated ES1869 for the tests), `ess3d` (the
  commands of `ess3d.exe`), `fmrec` (esfmrec's WAV header, file names and
  levels), `s3dmeas` (ess3d's measurement of the 3-D effect, with an effect
  in `s3dsim` that follows one card's measurement, for the tests and /sim,
  and beside it the structure fitted to every measurement of the Armada's
  card, for the panel's graphs and readouts, which `s3dmodel` turns into
  integers), `s3dstrm` (the processor's output read from 5Eh's port, as the
  panel's meters and goniometer, with its kernels in C, in MMX for ess3d.exe
  in `src/win/s3dmmx.asm`, and in GCC's MMX intrinsics), `s3dauto` (AUTO,
  the panel's automatic 3-D control on that output, the slow half of the
  Spatializer's AutoSpace loop), `wavestat` (what ES1869.DRV is doing, read
  from its data segment for essctl), `drvinst` (essinst's checks of the
  drivers, and its staging through WININIT.INI), `sb16t` (sb16test's checks
  of a Sound Blaster 16, which the tests also run on the host), `essp`
  (essprobe's cases of the bare chip, also run on the host), `tears` (the
  torn readings of a DMA count, for sb16test, essprobe and esswchk), `wchk`
  (esswchk's measures and verdicts, also run on the host), `midifile` (the
  standard MIDI files that esswchk plays to their end), `sbtsound` (the
  tones and DTMF markers of the recorded runs), `dosplat` (the DOS programs'
  clock, interrupt, report and crash-safe files) and `piix4` (the Intel
  PIIX4's Type F DMA registers, read for the machine lines of essprobe and
  sb16test, and changed by `essreg tf` and essprobe's typef group only in
  the register that names the card's channel). `src/essp0.asm` is essprobe's
  window on the 8237 under EMM386, a port trap's handler, which
  `tools/build_essp0.py` turns into `src/essp0.h`.
* `src/win/` holds `essctl.exe`, the 16-bit Windows control panel, and
  `ess3dw.c`, the Windows side of `ess3d.exe`, which sets the 3-D effect
  from the command line for keys. `ess3dtr.c` is ess3d's tray icon, whose
  icons come from `tools/ess3dico.py`, `ess3dpw.c` the window of its panel,
  `ess3dgx.c` its way to the panel's two helpers, `ess3ddd.c`
  (`ESS3DDD.DLL`, 32-bit through the generic thunks: the scope blitted with
  DirectDraw, with `DirectDraw=1` in `ESS3D.INI`) and `ess3dtk.c`
  (`ESS3DTK.DLL`, 16-bit: a multimedia timer's tick, its code and data
  fixed), and `ess3dms.c` its measurement of the 3-D effect, played on Audio
  2 and recorded from record source 7. `esfmrec.c` records the FM digitally
  to a WAV file, and `essinst.c` installs the rebuilt drivers and restarts
  Windows. `esswchk.c` checks the drivers' fixes on the card in Windows 98,
  which ESSCHECK starts through the StartUp folder; without options it runs
  the whole check from Windows, essinst and then ExitWindowsExec into
  `ESSCHECK.BAT /W`. `midireg.c` is the MIDI list of the Multimedia control
  panel and the card's MIDI drivers, where essinst adds ESFMOPL3.DRV, the
  OPL3 device's driver, and esswchk reads them. `wheel.c` gives the sliders
  of essctl and ess3d the mouse wheel. `esfmcfg.c` is `ESFMCFG.DLL`, the box
  of the two devices' patch banks (`Bank=` and `Opl3Bank=`), which the
  Settings button of either MIDI driver opens, and which essinst puts in the
  `SYSTEM` folder with the banks of `build/BANKS` in `SYSTEM\ESFMBANK`.
* `src/vxd/` holds `ES1869.VXD` as NASM source, made by `tools/vxd2asm.py`.
  `essext.asm` adds the register API, the DOS box improvements (the virtual
  FM chip, Windows' mixer around a DOS program, the DACs' modes for it, and
  a Sound Blaster 16 in front of the chip), DirectSound's Lock and Unlock on
  a 16-bit DMA channel, the DRQ latch, and ESFMOPL3.DRV's word to MMDEVLDR,
  and `essext.inc` has its layout.
* `src/esfm/` holds `ESFM.DRV` as NASM source, made by `tools/ne2asm.py`.
  `seg1-4.asm` is ESS's code. `esfmfix.asm`, `esfmfile.asm`, `esfmped.asm`
  and `esfmgm.asm` hold the fixes and General MIDI, `esfmopl.asm` the OPL3
  device (device 1: General MIDI on the chip's OPL3 mode), `esfmmpc.asm` the
  songs with two arrangements of both devices (`MpcSongs`), `esfmcfg.asm`
  the Settings button of the Multimedia control panel, and `esfmini.asm`
  their SYSTEM.INI switches, all assembled with `ESFM_FIX=1`. `esfmopl3.asm`
  is `ESFMOPL3.DRV`, a MIDI driver of its own whose one device is ESFM.DRV's
  device 1, so that Windows lists the OPL3 device in the Multimedia control
  panel, linked by `tools/build_esfm.py` with `esfmopl3.json`.
* `src/es1869/` holds `ES1869.DRV` (wave, mixer and aux) as NASM source,
  made by `tools/ne2asm.py` with `names.txt`. The changes are assembled with
  `ES1869_FIX=1`: `a2mode.asm` (the Audio 2 mode, its volume at a stop, and
  its clocks at the open and close), `a1wave.asm` and `a1play.asm` (the
  Audio 1 player's wave messages, and its interrupt code in fixed memory),
  `fmwave.asm` and `fmdac.asm` (the FM recording device: its wave-in
  messages, and mixer 7Fh while it records, and where ESS's code gives the
  music DAC to I2S, which `FMKeepsDAC` keeps on FM unless I2S data came in),
  `fmkeep.asm` (dev+117h at the FM driver's close, and the Synth volume),
  `settings.asm` (SYSTEM.INI, the Audio 2 mode after every mixer reset, and
  dev+117h at the enable and the MPU-401 release), `fixdata.asm` (their
  data) and `fix.inc` (constants and ESS's device fields).
* `driver/` holds ESS's original drivers, the reference for the
  byte-identical rebuilds, with ESS's ES1869F driver sets for Windows 3.1,
  NT 4.0, Windows 95 and OS/2 in `driver/es1869f/`, and `build/` the
  committed binaries, with `ESSCHECK.BAT`, which runs the checks of a
  machine in one go and asks nothing (essprobe, esssb16 and sb16test, the
  games only with `G`, then Windows with esswchk), and `TYPEF.BAT`, every
  DMA mode with the PIIX4's Type F off and on (essprobe's typef group).
  `third_party/hdpmi32i/` holds `HDPMI32i.EXE` as HX released it but for the
  fix of `tools/hdpmifix.py` (its emulation of STI before IRETD), for
  esssb16's protected-mode games, with its origin, the fix and the hashes in
  its README. `third_party/genmidi/` holds Freedoom's `GENMIDI.lmp`, the
  OPL3 device's instruments, with its origin, hashes and license in its
  README, and `third_party/windows_midi/` the MIDI files of Windows 3.0, 98
  and XP that the MIDI suite plays, with their arrangements and hashes in
  its README.
* `src/esssb16.asm` is `esssb16.com`, the DOS TSR that answers games as a
  Sound Blaster 16 and plays their sound on Audio 1, through the port traps
  of EMM386, QPI (QEMM, JEMM with QPIEMU) and HDPMI32i. It is the VxD's
  front (`ESSREG_S16_*` in `essext.asm`) in DOS: the same commands, operand
  table, transfer sequences and mixer mapping, with the game's 16-bit DMA
  channel trapped (QPI, HDPMI32i) or read back from the controller (EMM386)
  instead of VDMAD. The chip takes a byte per DMA cycle on any channel, so
  no transfer may go to a 16-bit channel as words.
* `src/ui/` holds the 3-D panel of ess3d on Windows and Linux alike, which
  draws itself in bands of 8-bit pixels without floating point (`panel`,
  `layout`, `widget`, `graph`, `gfx`, `font`, `theme`; the fonts, icons and
  the cards' print are text in `src/ui/glyphs`, which `tools/uifont.py`
  turns into `fontdat.c` and `artdat.c`, the print drawn by
  `tools/uipattern.py` into `pattern.txt`), and `src/lnx/` ess3d on Linux:
  the panel in an X11 window or on the console's framebuffer, and the chip
  through the snd-es1869 driver's ALSA controls and register hwdep
  (`lnxchip`). `tools/uishot.py` draws the panel's states to PNG files,
  `tools/uitips.py` writes the panel's help from `layout.c` into the manual,
  [ESS3D.md](docs/ESS3D.md), and `tools/ess3dman.py` makes the manual into
  the help file `build/ESS3D.HLP` and the man page `src/lnx/ess3d.1`, with
  `tools/winhelp.py`, which writes and reads WinHelp 4.0 files
  (`tests/test_winhelp.py`).
* `tools/` holds the builders, the RE tools, `guard.py`, `wineshot.sh`,
  `dualwav.py`, which makes 4-channel files for dual playback,
  `hdpmifix.py`, which fixes HDPMI32i, `sb16rec.py`, `essprec.py` and
  `wchkrec.py`, which analyze a recording of `SB16TEST /R`, `ESSPROBE /R`
  and `ESSWCHK /R` against its report, on `recan.py`'s markers, clock and
  measures, and the Spatializer's measurement tools (`s3drun.c`,
  `s3dvec.py`, `s3dfit.py`, and the oracle's `s3dprobe.c` and
  `s3doracle.py`). `tools/s3d/` holds the research behind
  [S3DMEASURE.md](docs/S3DMEASURE.md), as its README.txt lists it: the
  oracle's emulation (`s3demu.py`) and eigen analysis (`xeig.py`), the
  analysis scripts, the session scripts and the Windows 98 rounds' batches.
  `tests/` holds the Python tests (`esfmemu.py`, `vxdemu.py` and `drvemu.py`
  run the drivers in a CPU emulator, `tsremu.py` runs `esssb16.com` in one,
  with DOS, the memory managers and the DPMI host in Python, and `dosrun.py`
  a DOS program, `sb16test.exe` or `essprobe.exe`, in front of a card), and
  `tests/host/` the C tests. `sb16.py` is the Sound Blaster 16 that the
  fronts are tested against, `esschip.py` the chip's audio behind them,
  `dma8237.py` the DMA controllers, `sbgame.py` and `sbscenes.py` what games
  do, and `sbfronts.py` the fronts as cards, with a model of VDMAD for the
  VxD's, and the bare chip with a VGA (`ChipCard`); `emm386dma.py` is
  EMM386's DMA translation, `pcicfg.py` the PCI configuration space with the
  laptop's PIIX4, and `mpu401.py` the chip's MPU-401 UART with a loopback
  cable. `sbfsm.py` is the front as a state machine in Python, the reference
  of [SB16_FRONT.md](docs/SB16_FRONT.md), and `sbops.py` the operations that
  the chip's model records. `sbfuzz.py` makes random games, which
  `tests/test_sbfsm.py` plays on the fronts and the reference alike.
  `midiref.py` is what General MIDI asks of a device, the reference that
  `tests/test_midisuite.py` checks both MIDI devices of ESFM.DRV against,
  message by message, with songs ([MIDI_SUITE.md](docs/MIDI_SUITE.md)).
* `docs/` holds [TESTING.md](docs/TESTING.md),
  [ESFM_MIDI.md](docs/ESFM_MIDI.md), [ESFM_GM.md](docs/ESFM_GM.md),
  [ESFM_OPL3.md](docs/ESFM_OPL3.md), [ESFM_BANK.md](docs/ESFM_BANK.md),
  [MIDI_SUITE.md](docs/MIDI_SUITE.md), [VXD_API.md](docs/VXD_API.md),
  [VXD_INTERNALS.md](docs/VXD_INTERNALS.md),
  [SPATIALIZER.md](docs/SPATIALIZER.md),
  [S3DMEASURE.md](docs/S3DMEASURE.md), [ESS3D.md](docs/ESS3D.md),
  [DRIVER_CONFIG.md](docs/DRIVER_CONFIG.md),
  [AUDIO_PIPELINE.md](docs/AUDIO_PIPELINE.md), [AUDIO1.md](docs/AUDIO1.md),
  [SB16.md](docs/SB16.md), [ESSSB16.md](docs/ESSSB16.md),
  [ESSPROBE.md](docs/ESSPROBE.md), [ESSWCHK.md](docs/ESSWCHK.md),
  [ESS_EXTENDED.md](docs/ESS_EXTENDED.md), [MPU401.md](docs/MPU401.md),
  [SB16_FRONT.md](docs/SB16_FRONT.md), [RE_NOTES.md](docs/RE_NOTES.md) and
  [STYLE.md](docs/STYLE.md). `REGISTERS.md` and the `REG_*.md` pages are
  generated, and `docs/datasheet/` has the ES1869, ES938 and ES1868 data
  sheets.

## Environment

On Claude Code on the web,
[`.claude/hooks/session-start.sh`](.claude/hooks/session-start.sh) installs
everything: nasm (2.16.01, which rebuilds `driver/` byte for byte, where
2.16.03 doesn't), unicorn, numpy, flake8, clang-format, Open Watcom v2 in
`/opt/open-watcom`, 32-bit Wine, Xvfb, xdotool and ImageMagick. It makes
`/run/user/<uid>` when there is none, without which Ubuntu's Wine 9.0 aborts
with "free(): invalid pointer" as it starts. It exports
`OW2=/opt/open-watcom` and `ESSREG_WINE=1`, so every test runs, and it logs
to `/tmp/essreg-setup.log`. Elsewhere, install the same by hand, following
the hook.

## Commands

```
# every test (about 6 minutes), or one class
python3 tests/run_tests.py
python3 -m unittest tests.test_esfmdrv.SustainTest

# the MIDI suite, each song whole (about 4 minutes)
ESSREG_MIDI_FULL=1 python3 -m unittest tests.test_midisuite

# the drivers, then ESS's drivers rebuilt byte for byte
python3 tools/build_esfm.py            # build/ESFM.DRV
python3 tools/build_vxd.py             # build/ES1869.VXD
python3 tools/build_es1869drv.py       # build/ES1869.DRV
python3 tools/build_esssb16.py         # build/esssb16.com
python3 tools/build_esfm.py --stock --verify
python3 tools/build_vxd.py --stock --verify
python3 tools/build_es1869drv.py --stock --verify

# the DOS and Win16 programs, into out/ow2/
tools/ow2build.sh $OW2

# generated files
python3 tools/regdoc.py                # the register docs, from esscat.tbl
python3 tools/gmcheck.py               # build/GMCHECK.MID
python3 tools/ess3dico.py              # the tray icons, src/win/ess3d*.ico
python3 tools/uitips.py                # the panel's help into docs/ESS3D.md
python3 tools/ess3dman.py              # build/ESS3D.HLP and src/lnx/ess3d.1
python3 tools/uipattern.py             # the cards' print, then uifont.py
python3 tools/uifont.py                # src/ui/fontdat.c and artdat.c

# a 4-channel file for dual playback
python3 tools/dualwav.py same in.wav out.wav

# a recorded sb16test or essprobe run against its report
python3 tools/sb16rec.py SB16TEST.TXT run.wav
python3 tools/essprec.py ESSPROBE.TXT run.wav

# essprobe's window, src/essp0.h, from src/essp0.asm
python3 tools/build_essp0.py

# HDPMI32i's fix, from the release's file (--check FILE tells them apart)
python3 tools/hdpmifix.py HDPMI32i.EXE third_party/hdpmi32i/HDPMI32i.EXE

# style
flake8                                 # Python lint, clean
clang-format --dry-run FILE.c          # C style (.clang-format wants CRLF)
python3 tools/mdfmt.py                 # markdown wrapped for Notepad
tools/guard.py [REV]                   # only comments changed since REV

# screenshots under Wine, and a second program on the same desktop
tools/wineshot.sh start out/ow2 essctl.exe /sim
tools/wineshot.sh run ess3d.exe /sim tray
```

## Rules

* **Byte-identical stock builds.** `build_esfm.py`, `build_vxd.py` and
  `build_es1869drv.py` with `--stock --verify` must stay identical to
  `driver/`. Driver changes go under `%if ESFM_FIX` (ESFM.DRV), under
  `%if ES1869_FIX` (ES1869.DRV) or into the extension (`ESSREG_EXT`, the
  VxD).
* **SYSTEM.INI settings.** Every change to ESS's drivers has a key in the
  driver's section (`[ES1869.VXD]`, `[ES1869.DRV]` or `[ESFM.DRV]`), which
  the driver reads once when it starts, and `0` gives back what ESS's driver
  does there. The exceptions: `Audio2Oversampling`, `Audio2Filter` and
  `Audio1Filter`, where `1` is ESS's setting of a DAC stage and the default
  `0` turns the stage off, and ESFM.DRV's `Bank=` and `Opl3Bank=`, file
  names, read at every open of their device. A new change gets a key with
  its default, a row in section 6 of
  [DRIVER_CONFIG.md](docs/DRIVER_CONFIG.md#6-the-rebuilt-drivers-systemini-settings),
  and tests of both values (`tests/test_vxdini.py`,
  `tests/test_es1869drv.py`, `tests/test_a1play.py`, `SettingsTest` in
  `tests/test_esfmdrv.py`), including the comparison with ESS's driver with
  every key at 0.
* **ES1869.DRV changes.** ESS's code keeps its addresses, as in the VxD: a
  changed instruction keeps its length, and new code goes after ESS's. ESS
  copies its interrupt handler to a fixed block and patches it by offset, so
  moving code would break it. Each changed instruction goes in `HOOKS` in
  `tests/test_es1869drv.py`, which compares ESS's segments byte for byte and
  relocation for relocation.
* **The Audio 1 player** (ES1869.DRV):
  * DSP commands are sent at task time only. ESS's driver never sends one at
    interrupt time, where its bytes would mix with a task's, so the
    interrupt code only moves data and reads the DMA position.
  * The player takes Audio 1 the way ESS's wave input does (`DEV_A1_USER` 1,
    and the DSP through `vxd_acquire`), so each of the two refuses the other
    with `MMSYSERR_ALLOCATED`.
  * Its state goes after ESS's 132h bytes of the device structure (`A1_*` in
    `fix.inc`), and its block starts like ESS's wave instance, so that ESS's
    callback and WOM_DONE code (1:0010, 1:0048) serve it.
  * ESS's routines that it calls clobber AX, BX, CX, DX and ES, so keep what
    is needed across them. `tests/test_a1play.py` compares what the DMA
    takes with what the program wrote.
  * Its start holds the channel masked over B8h bit 0 and unmasks it once
    the start settled (`a1_settle`), as the fronts do; `tests/drvemu.py`
    loses the start's first byte otherwise (`RACE_POLLS`). Dual playback
    starts Audio 2 with one write of 78h as Audio 1's channel is unmasked.
  * On a 16-bit channel the chip takes a word's low byte a DMA cycle, as
    `tests/drvemu.py` models it, so Audio 2's ring in dual playback is one
    of words there, a byte of the sound in each (`a1_a2_words`). A write
    while the DMA runs fills the room the ring has and returns (`a1_topup`).
* **VxD extension hooks.** ESS's code changes only under `%if ESSREG_EXT`,
  with instructions of the same length and never an added one, so ESS's code
  keeps its addresses. `EssCodeTest` (`tests/test_vxdext.py`) checks this,
  and a new hook goes in its `HOOKS` list. The extension's per-device state
  goes after ESS's E9h bytes of the ADI, and a VM's state after ESS's 2Eh
  bytes of its node (`essext.inc`). `tests/test_vxddos.py` runs the DOS box
  paths in the emulator.
* **esssb16.com.** The resident part ends at `resident_end`, makes no DOS
  call, and reaches the chip and the DMA controllers only through `chip_in`
  and `chip_out`, which go through HDPMI32i's untrapped I/O while its
  handler runs and keep AH, which callers use for a register number. The
  shims run the front on its own stack. EMM386 searches the dispatch table
  (`emm_table`) at every trapped access and calls the handlers at ring 0,
  through selectors as long as the resident part, so both stay resident.
  HDPMI's first CS after the DPMI switch is a 16-bit selector whatever the
  client, so that code is 16-bit, with the 32-bit registers a 32-bit client
  passes, and HDPMI's data take the paragraphs after the resident part, over
  the routines between `host_area` and `host_code_end`, which run only
  before the switch. A change to the Sound Blaster 16's translation goes
  into the VxD's front, the TSR and the reference (`tests/sbfsm.py`,
  [SB16_FRONT.md](docs/SB16_FRONT.md)) alike, and all three answer as the
  model in `tests/sb16.py` does ([SB16.md](docs/SB16.md)). The reference
  reaches the chip as the TSR does, access for access, and the VxD's front
  sends the chip the reference's operations (`tests/test_sbfsm.py`), with
  the chip's registers written only where they change. A 16-bit playback
  plays on Audio 2 where it has an 8-bit channel of its own (`dma2` in the
  TSR, `EX_S16_A2` in the VxD), and everything else on Audio 1. Under
  EMM386, where Audio 2's channel is the game's 16-bit one (`pace_ch`),
  Audio 2 runs on it muted for an auto-initialized 16-bit playback, so that
  the count the game reads moves (`pace`, `both.pace`); the VxD's channel is
  virtual and needs none. Audio 1's start holds the channel that plays
  masked over B8h bit 0, and unmasks it after the polls that let the start
  settle (`settle`, `ESSREG_S16_Settle`), because the chip loses the start's
  first byte when it comes right after the start's first DMA request
  (`RACE_US` in `tests/esschip.py`). Test it with a scene in
  `tests/sbscenes.py` (`@dual` for two transfers at once), which
  `tests/test_sb16conf.py` plays on the model and on both fronts, or a check
  in `tests/test_sb16front.py`. The installer moves the resident part, with
  its PSP, into a block of upper memory of its own (`umb_take`), registers
  the traps for it there, and frees the block DOS loaded it into, so what it
  sets of the resident part after `umb_take` reaches the block only through
  `umb_sync`; under HDPMI32i the block's PSP is DOS's current one at the
  switch, and the handler gets selectors of the block. Its int 2Fh hook
  (`int2f`) only notes Windows' start and end, and the front takes the chip
  back at its next access (`afresh`): outside a handler, the TSR's own
  accesses of its ports would come back to it. Under EMM386 a 16-bit channel
  that reads masked in the 8237 at the command waits (`V_PEND`): its int 08h
  hook (`int08`) only reads Audio_Base+Dh while one waits, which EMM386
  traps (`emm_bell`), and the front carries the channel over once it reads
  unmasked (`pend_check`), there and after every trapped access. The
  resident part has no fixed limit, and `tools/build_esssb16.py` reports its
  size; the file needs no LH, and `tests/test_esssb16.py` checks that
  `build/esssb16.com` is current.
* **ESSCHECK.BAT** runs on MS-DOS 7's COMMAND.COM: CR LF, no command of
  Windows NT's, labels that differ in their first eight characters, and the
  programs' own options and case names, each line within 127 characters once
  its variables are in. `tests/test_esscheck.py` checks that, and its way
  through each case on a model of COMMAND.COM (from esswchk with `/W`, at
  the prompt, with `G`) to the StartUp batch it writes for esswchk and to
  WIN, so a change to an option or a case it uses goes into it too. Only the
  games ask anything.
* **sb16test.** Its checks (`src/sb16t.c`) reach the card only through
  `struct sbt_hal`: `src/sb16test.c` on the machine, and
  `tests/test_sb16test.py` on the model and on both fronts. The handler's
  path (`sbt_irq` and the hooks) may run on another program's stack and in
  the middle of the checks' arithmetic, so it takes no address of a local,
  has no varargs and does no floating point. Every check passes on the
  model, and one is KNOWN on a front only for a difference that SB16.md
  lists (`KNOWN` in the test). The test runs `build/sb16test.exe` in the
  emulator too, so copy it from `out/ow2/` after a change. Every listening
  tone is `HZ` (441 Hz) in a buffer of whole cycles. The recorded run's
  lines (`record_one`) are what `tools/sb16rec.py` reads, so a change to
  them goes into both, and `tests/test_sb16rec.py` analyzes recordings made
  from the model's and a front's output.
* **essprobe.** Its cases (`src/essp.c`) reach the card only through
  `struct esp_hal`, with the same rules for the handler's path as
  sb16test's. Each case starts and ends with the chip's reset, and whatever
  else it changes (the mixer, PnP, Config_Base+7, the VGA DAC) goes to the
  restore list before the change. It uses only the DMA channels the card is
  configured for (PnP 74h and 75h), never another device's: the machine has
  other devices on the rest, so no case moves a channel. It refuses in a
  Windows DOS box and with esssb16 resident. The window (`src/essp0.asm`)
  passes every access unless armed, belongs to DOS while its trap is in, and
  is removed at the end; rebuild `src/essp0.h` after changing it. A new case
  goes in the table with its spec and what the recording should hold, which
  `tools/essprec.py` measures, and runs in `tests/test_essprobe.py`. A case
  that can stop the machine goes in an opt-in group (`ESP_G_OPTIN`, as
  typef), which runs only when named and asks first, and writes its `START`
  line before the risk, so that `/K` can go on after it. Of the PCI bridge,
  typef changes only Type F of the register that names its case's channel
  (`esp_hal.bridge_set`, `piix4.c`'s rule), with the old setting on the
  restore list (`ESP_K_TYPEF`) first; `TYPEF.BAT` runs the group with `/K`,
  so that a run after a power cycle goes on. It is built in the medium
  model, with its own objects of the shared modules (`essprobe.mk1`).
* **Committed binaries.** After changing their sources, rebuild
  `build/ESFM.DRV` (with `build/ESFMOPL3.DRV`), `build/ES1869.VXD`,
  `build/ES1869.DRV` or `build/esssb16.com`, and copy the changed programs
  from `out/ow2/` to `build/`, `essprobe.exe`, `esswchk.exe`, `esfmcfg.dll`
  (as `ESFMCFG.DLL`), `ess3ddd.dll` and `ess3dtk.dll` (as `ESS3DDD.DLL` and
  `ESS3DTK.DLL`) among them. `test_build_is_current` checks `ESFM.DRV` and
  `ES1869.DRV`, `test_opl3_driver_is_current` `ESFMOPL3.DRV`, and
  `test_banks_folder` that `build/BANKS` holds `esfm_patch_banks` under the
  names essinst installs.
* **ESFM_FIX code:**
  * A label at a relocation site is a `..@` name, so that it doesn't end
    NASM's local label scope.
  * Never free a global block while a segment register holds its selector,
    because protected mode faults when the selector is loaded again.
    `tests/esfmemu.py` checks this.
  * The fixed code runs at interrupt time, so KERNEL and DOS calls happen
    only at open and enable.
  * State that the fixed driver keeps for each device goes after ESS's
    fields (`DEV_GM_*` and `DEV_FIX_SIZE` in `esfmdev.inc`).
  * Watch the short jumps in ESS's code. Code added between a `jmp short`
    and its target can put the target out of range, and adding it right
    after the target's label keeps the distance.
  * Every long message goes back to its program: refused with its flags as
    they were, or with MOM_DONE, also when a close drops it or ESS's code
    refuses it. A program waits for its buffers.
  * DOS calls ask for their errors back (INT 21h 716Ch and 6C00h with BX bit
    13), so that no critical error box appears at open.
  * `fix_count` counts each device's session at `modMessage`'s one return
    (`.ret` in `esfmfix.asm`, `fix_dev` in the status block), which esswchk
    reads while a song plays to its end, so every answer leaves through it.
    `SessionTest` in `tests/test_esfmdrv.py` checks the counts.
  * The OPL3 device (`esfmopl.asm`) has the chip from its open while
    `OPL_HAS` is set in `DEV_OPL_READY`: it opens into an OPL3's reset state
    (`opl_claim`), its program may write the chip itself, and its General
    MIDI sets the chip up only at the first MIDI message (`OPL_ENGINE`).
    `fm_write` drops ESS's writes meanwhile, and after the close while its
    notes fade (`OPL_TAIL`, `fix_fm_guard`), and `chip_reset` clears the
    flags first. The close keys every voice off with its release and leaves
    the chip in OPL3 mode until the next `chip_reset` (`opl_tails`,
    `Opl3Release`), silencing only a voice whose release would never end and
    the program's own notes, and a suspend keys off every channel and the
    rhythm, the program's notes too. `Opl3Test` in `tests/test_esfmdrv.py`
    tests it on the emulator's OPL3 mode.
  * Windows 95 and 98 list a card's MIDI drivers, not their devices, so the
    OPL3 device reaches the MIDI list of the Multimedia control panel
    through `ESFMOPL3.DRV` (`esfmopl3.asm`), which essinst adds to the
    card's MIDI drivers (`src/win/midireg.c`) with `Opl3Device=2`. As the
    card starts, ES1869.VXD tells MMDEVLDR that the driver is there, as
    ESS's code does of ESFM.DRV (`ESSREG_FM_Presence`, `Opl3Driver`), and
    function 040E says so. With 2, ESFM.DRV counts only device 0 if
    ESFMOPL3.DRV is loaded at the card's first count or 040E answers 1, and
    keeps device 1 for the session otherwise (`opl_drv_latch`), and
    ESFMOPL3.DRV, whose count is 1 only when ESFM.DRV's is 1, passes every
    message of its one device on to ESFM.DRV's modMessage as device 1's; it
    answers the devnode's messages (`DRVM_*`) itself, and looks ESFM.DRV up
    at task time only. So the device is there once whatever order Windows
    loads the two in. A change to device 1's number or name goes into both
    drivers, the VxD's `midi\esfmopl3.drv`, `midireg.c` and esswchk's
    `opl.list`, and `Opl3DriverTest` runs the two drivers together in the
    emulator.
  * The OPL3 device reads its instruments through GS (`fix_opl3_sel` and
    `fix_opl3_off`), which `fix_process` loads around `opl_route`: the
    built-in lump in CS, or the `Opl3Bank=` file's block, wired and
    page-locked. `fix_opl3_check` changes the bank only while no device is
    open, and frees the old block with no segment register holding it.
  * The Settings button's `DRV_QUERYCONFIGURE` and `DRV_CONFIGURE` reach
    `fix_config` (`esfmcfg.asm`) through ESS's `DRV_ENABLE` code in segment
    3 (`jt_drvmsg` and its far call), which answers 1 for DX:AX = 0, so that
    segment 3 keeps its length, which esfmpat needs. `ESFMCFG.DLL` is loaded
    for the box only, at task time, and the box only writes the keys, which
    the devices read at their next open. `ConfigureTest` and
    `Opl3DriverTest` test both drivers' answers, and `test_bank_box` in
    `tests/test_wine.py` the box.
  * What a device plays is in `tests/midiref.py` too: a change to its notes,
    its levels or what it leaves out (`MpcSongs` in `esfmmpc.asm`, checked
    at the top of `short_msg` and of `opl_message`) goes into the reference,
    and `tests/test_midisuite.py` passes on both devices. The OPL3 device's
    carrier level is GM's curve of the velocity, controllers 7 and 11, the
    master volume (`DEV_GM_MASTER`) and `Opl3Headroom` (`fix_opl3_att`),
    summed so that no byte overflows (`opl_level`).
* **The status block** (`esfmfixd.asm`, found by `ESFMFIX`) is read by
  essctl at fixed offsets (`src/win/esfmlive.c`). A change to its layout
  bumps `fix_version`, and the next version is 10.
* **ES1869.DRV's status** (`es_status` in `src/es1869/fixdata.asm`, found by
  `ESDRVFIX`, the player's block and the FM recording device's) is read by
  essctl (`src/wavestat.c` and `src/win/wavelive.c`). A change to its layout
  bumps its version word, and the next version is 3.
* **Spatializer registers.** A new one goes in `src/esscat.tbl` as an
  `fx.3d.*` field on `PG_EFFECTS`, and essctl and `ess3d reg` pick it up
  from there (`ess3d_regs()` in `src/ess3d.c`, which leaves read-only fields
  out), up to `ESS3D_MAX_REGS`. Its value at Windows start goes in
  `driver_regs`, for `ess3d defaults`. What its value does goes in
  `cat_unit()` (`src/esscat.c`), with an `FMT_3D_*` format, so that essctl
  and the panel show it next to the slider. 5Eh, the effect's live gain, is
  read-only (`fx.3d.gain`); the panel reads it every 100 ms or so.
* **What the Spatializer does** comes from the measurements first
  ([S3DMEASURE.md](docs/S3DMEASURE.md)), then Desper's patent, and the data
  sheets and the drivers outside this repository last, since they cover only
  part of the processor ([SPATIALIZER.md](docs/SPATIALIZER.md)). Name a
  control or a register for what the measurements show it does. 50h bit 1 is
  the effect *monitor*: the band-pass takes the M and the program's own S
  drops, so the S out is the effect's output alone. Call it the monitor in
  the panel, the commands, the catalog (`fx.3d.monitor`), the measurement
  and the docs, never a source or a mono setting; `mono` and `model` are
  only old names that `ess3d` and old profiles (`fx.3d.mono`, `old_keys` in
  `src/esscat.c`) still take, and the ALSA control keeps the driver's name,
  "3D Control - Mono Switch".
* **The output stream** (`src/s3dstrm.c`, the panel's STREAM). A back end
  reads it only while the panel shows and STREAM is on, or AUTO runs: 5Ch
  with bit 5 set and bit 6 (the hold, which also freezes the limit's input)
  clear, then a read of 5Ch and four of 5Eh a sample, and 5Ch put back after
  each burst: in one call where the driver has one (ES1869.VXD's 0410, which
  paces each sample on 5Ch bit 7, the processor's clock, and snd-es1869's
  `ES1869_IOCTL_S3D_BURST`, sent to celeronix-d0 as a patch), else each
  register through the driver (winio's bracket in Windows, only where
  `winio_can_poll()`, the hwdep in Linux, paced on 5Ch bit 7 by
  `stream_burst` itself), so that other readers of 5Eh, the tray's included,
  find the gain counter. The port latches nothing: a word comes from the
  conversion current as it is read, so keep the reads of a sample together.
  The kernels' C versions say what they give, and the MMX ones give it bit
  for bit: `tests/test_s3dmmx.py` runs `src/win/s3dmmx.asm` in a 16-bit
  emulator and GCC's intrinsics against the C, and `t_s3dstrm` the meters. A
  kernel's sums stay exact in 32 bits for `S3DS_MAX` samples, and the asm
  keeps BP, SI, DI, DS and the 32-bit registers' upper halves and ends with
  EMMS. The simulated output (`panel_sim`) is the same in every build, so
  that a shot of `/sim` or `--sim` matches the host's.
* **AUTO** (`src/s3dauto.c`, the panel's AUTO and TARGET). It moves 52h
  alone from frame to frame, sets 50h bit 0 and 54h to 5Ah only as it
  starts, stops, follows TARGET or trims the limit's levels, and never
  touches 50h's enable, reset or monitor bits. Its writes leave it as
  `struct s3da_write`, and each frame takes the registers as read back from
  the chip, so that a value it didn't write is the user's: a new 52h is the
  new ceiling, a limit's register changed leaves the limit to the user. A
  back end runs it while `panel_auto()`, the panel shown or not, writes what
  the panel had waiting before it reads back, and writes AUTO's changes at
  once (quietly in Windows: no log line for each). On a card it keeps the
  user's setting in a marker before AUTO's first write (`ESS3DA.RST`,
  `ess3d.auto`), or stops AUTO, deletes the marker once the setting is back,
  puts the setting back at the next start, and gives it back at the close,
  at Windows' end (WM_ENDSESSION) and on SIGTERM; a shot of a card never
  runs it. Its servo divides by the model's slope and predicts the boost its
  pools don't hold yet, both from `s3dm_gains`, the one floating-point call,
  so that a `/sim` shot with AUTO matches the host's. `t_s3dauto` runs it in
  a loop with `src/s3dsim.c`, and `t_s3dui` on the panel's simulated output,
  which follows the model's boost.
* **The 3-D panel** (`src/ui`). It has no floating point, no system call and
  no timer: it draws what `panel_dirty()` names in bands, with at most 64
  colors, each exact in RGB565, so that Windows' 8-bit DIB and the Linux
  displays show the same pixels. An input only changes the panel's
  registers. Once no more input waits (Windows: no mouse or key message for
  the panel, and at the latest at the next tick; Linux: the pass that took
  all the waiting input), the back end writes the ones `panel_changed()`
  names, a slider's register alone, as a whole byte, and read back once
  (`ess3d_set_level`, `ess3d_set_byte`: 58h holds both rates) and 50h's
  switches through `ess3d_run`, and calls `panel_model()`, so that the chip
  and the graphs follow a drag or the wheel and a slow machine leaves out
  steps of them, never of the input. The model works out only the parts
  whose registers changed (`gr_need`), and only the graphs that show them
  are drawn again. Drawing works the model out only for a band that shows
  it, a graph or the peak's readouts, and then marks the rest of what shows
  the parts it worked out, so a back end draws until `panel_dirty()` says 0.
  The controls sit in rows that the arrow keys follow, and the three graphs
  (frequency, the limit's levels, the limit over time) show at once. The
  signal-flow diagram (`w_flow`) draws the effect as measured, every block
  where SPATIALIZER.md's "How the processor works" puts it: both matrices
  take both inputs, *Level* is the gain after the band-pass, and the limit
  is the loop that moves that gain from the side out and the mid as the
  converter (*A/D*) samples the output, never a stage of the sound. Each
  control's help is its text in `layout.c`, and each block of the diagram
  has its own in `lay_flow_tips` (its box in `widget.c`, `WF_*`), saying
  what the part does and shows, its curves, lit areas and lit blocks
  included. `tools/uitips.py` writes them into the manual
  ([ESS3D.md](docs/ESS3D.md#the-parts-of-the-panel)), and
  `tools/ess3dman.py` into the help file and the man page, a topic each,
  numbered `LAY_TOPIC_CTL` plus the control or `LAY_TOPIC_BLOCK` plus the
  block; `tests/test_docs.py` checks all three, so run both tools after
  changing a help or the manual. The help comes by itself only while *Tips*
  is ticked, which the back end keeps (`PANEL_PREFS`: `ESS3D.INI` on
  Windows, `ess3d.conf` on Linux), and F1 shows it either way; F1 again
  answers `PANEL_MANUAL`, which Windows opens with WinHelp at the part's
  topic (`panel_topic`). Text on a printed card goes through `w_text` or
  `W_PRINT`, which keep a margin of the face around it. The graphs' traces
  are antialiased on a green ramp and only ever brighten what is under them
  (`lit` in `graph.c`, reading back with `gfx_get`), so anything under a
  trace is drawn before it. On Windows, `ess3dpw.c` keeps the drawn panel in
  memory, a band a block, draws what `panel_dirty()` names into it at once,
  hidden or not, and only copies it in WM_PAINT; the tray draws it whole as
  it starts (`pw_prepare`). `tests/host/t_s3dui.c` checks banded against
  whole drawing, every pixel's color, every text's fit, every help bubble
  within the panel, the diagram's blocks, *Tips*, the keys' grid and the
  input; regenerate `src/ui/fontdat.c` and `artdat.c` after changing a glyph
  or the print.
* **Ranged settings** (levels, and signed and raw values) are a text field
  with a slider on its right, in steps of one, in essctl and in its bit
  editor, and a readout with a slider on its right in the 3-D panel. The
  mouse wheel moves the slider under the pointer one step a notch, so a
  window with sliders gets its messages through `wheel_get` (or
  `wheel_dialog` for a modal one): a 16-bit WM_MOUSEWHEEL loses the turn,
  which USER32's PeekMessageA keeps.
* **The VxD API from essctl.** Of ESS's functions, essctl calls only the
  *info* functions, and 0002 and 0003 as
  [VXD_API.md](docs/VXD_API.md#ownership-and-port-trapping) describes. It
  never calls 0006, 0007, 0009, 000B, 0200 or 0201, because they register
  callbacks into the caller's code.
* **Windows 98 robustness** (essctl, ess3d, esfmrec, esswchk and the DOS
  programs):
  * Show no message box where nobody may be looking, such as from the tray,
    a hotkey, a recording or a timer, because it waits behind a full-screen
    game. Log the problem instead, or use ess3d's box.
  * Write a file as `NAME.$$$`, check it, then rename it over the old one
    (profiles, `esfmpat`). A screenshot (`ess3d /shot=`) goes straight to
    its own name, a plain bitmap, since nothing depends on it. `_commit`
    what has to survive a crash (logs, esfmrec's WAV header), and check
    `close` and the number of bytes written, for a full disk.
  * A program that leaves the chip changed while it runs first writes what
    to put back (esfmrec's `ESFMREC.RST`, ess3d's `ESS3DA.RST`), and deletes
    that file once the chip is back.
  * Waits and long jobs let Windows run, with a timer or `Yield` between
    steps, and never a busy loop that holds the Win16Mutex. A nested message
    loop puts WM_QUIT back with `PostQuitMessage`.
  * Check what can fail (`SetTimer`, `CreateDialog`, `GlobalAlloc`,
    `SetMessageQueue`) and log it.
  * A 16-bit program's queue holds 8 messages and drops the rest. Ask for
    more with `SetMessageQueue`, and never count on one message per event:
    esfmrec takes every finished block when one message comes.
  * Put text into a fixed buffer with `_bprintf` or `_vbprintf`, and a path
    with `%.Ns`.
  * Inside a `winio_begin`/`winio_end` bracket, only access registers: no
    file I/O, message box or yield. Read and parse files first
    (`prof_parse`, then `prof_apply`).
  * Turn interrupts off only around a few port accesses, about 0.5 ms at
    most, because ES1869.DRV's interrupt code has to run. Once the DSP has a
    command's first byte, send the rest (`esshw.c`).
  * DOS programs link with a 4 KB stack (`op STACK=4096`), and their big
    buffers are static.
* **Text** follows [docs/STYLE.md](docs/STYLE.md): documentation in
  complete, plain sentences, terse lowercase comments, the file header on
  new files, no em dashes and no "we". Every markdown file stays readable in
  Windows 98's Notepad: run `python3 tools/mdfmt.py` after editing one, and
  `tests/test_docs.py` checks it.
* **Git.** Keep the configured git user. Commit messages start with `feat:`,
  `fix:`, `docs:`, `refactor:` or `chore:`. Don't commit drivers or listings
  other than those in `driver/`.
