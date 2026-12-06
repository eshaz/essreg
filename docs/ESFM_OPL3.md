# ESFM.DRV's OPL3 device

`build/ESFM.DRV` has a second MIDI output device, *OPL3 FM Synthesis*, which
gives a program the ES1869's OPL3 compatibility mode. ESS's own device,
*ESFM Synthesis*, plays on the chip's ESFM native mode, with ESS's patch
bank. The OPL3 device does two things:
* It plays General MIDI on the chip's OPL3 mode, as a driver writes an OPL3,
  with the instruments of the Freedoom project, so a MIDI song sounds as it
  does on an OPL3 card, such as a Sound Blaster 16 with Doom's music driver.
* The program that opens it has the chip as a real OPL3: its own reads and
  writes of the FM ports reach the chip, so it can program its instruments,
  the rhythm and the timers itself
  ([below](#a-program-that-writes-the-chip-itself)).

The code is [`src/esfm/esfmopl.asm`](../src/esfm/esfmopl.asm), assembled
into the fixed driver only. `Opl3Device=0` under `[ESFM.DRV]` in
`SYSTEM.INI` turns the device off, and the driver then has ESS's one device
([DRIVER_CONFIG.md](DRIVER_CONFIG.md#63-esfmdrv)). essinst adds the device
to the MIDI list of the Multimedia control panel
([below](#the-multimedia-control-panel)).

## The two devices

Programs see two MIDI output devices for each ES1869, named after FM_Base:
* Device 0, *ESFM Synthesis (388)*, is ESS's synthesizer.
* Device 1, *OPL3 FM Synthesis (388)*, is the OPL3 device. Its capabilities
  are device 0's: an FM synthesizer with 18 voices on 16 channels, with a
  volume of its own.

The two devices share the chip, so one of them is open at a time. A program
that opens one while the other is open gets `MMSYSERR_ALLOCATED`, as a
second program that opens device 0 does with ESS's driver. A MIDI player
that offers a list of devices shows both, and Windows' MIDI mapper plays on
the device that the Multimedia control panel names.

ESS's code opens and closes the OPL3 device as it does device 0, so
ES1869.VXD gives the FM to Windows the same way, a DOS box takes it back the
same way, and the mixer's MIDI volume (`MODM_SETVOLUME`) works for both.

## How the device takes the chip

When the OPL3 device opens, the chip leaves native mode, which a write to
FM_Base+0 does, and it is as an OPL3 after a reset, the way ES1869.VXD
leaves it for a program that takes FM with a port access:
* register 105h to 0: OPL2 mode, as an OPL3 starts;
* 104h to 0: two operators on each of the 18 channels;
* 01h and 08h to 0;
* BDh to 0: no rhythm mode;
* 04h to 60h: both timers masked;
* every key off, and every operator at its lowest level.

The device writes nothing more until a MIDI message comes. The first one
sets the OPL3 up for General MIDI:
* register 105h to 1: OPL3 mode, for the sides of each channel;
* 01h to 20h: the waveforms on;
* 08h to 40h: note select;
* BDh to 0: no rhythm mode, and the shallow vibrato;
* 04h to 60h: both timers masked;
* every key off, and every operator at its lowest level.

When the device closes, its notes fade out as they would with the device
open ([The close](#the-close)), and the next open of either device has ESS's
chip reset, which brings native mode back for device 0.

While the OPL3 device is open, and while its notes fade after the close,
ESS's code writes nothing to the chip: `fm_write` drops ESS's register
writes for that ES1869, so that a native write can't land in the OPL3's
registers. A power suspend keys off every voice, the program's notes and the
rhythm too, and lets the pedals up. After the resume, ESS's chip reset
leaves the chip in native mode, and the device's next message sets the OPL3
up again. A program that writes the chip itself sets its instruments again
then, as after any loss of power.

essctl's *ESFM* page reads the driver's voices from the chip's native
registers. While the OPL3 device is open, it says so instead and reads
nothing from the chip, since the chip's native voices are idle then and a
read in native mode would change what the device's program wrote.

## The close

A MIDI player closes the device when its song ends, often while the last
notes still ring. So the close keys every voice off with its release, also
the notes that the sustain pedal holds, lets every pedal up and turns the
rhythm off, and leaves the levels, the envelopes and the pitches as they
are: each note fades as its instrument's release rate says, as it would with
the device open. The chip stays in OPL3 mode with the notes fading until the
next open of either device, whose chip reset cuts what is left; a power
suspend and resume leave a closed device alone. ES1869.DRV keeps the music
DAC on FM at the close (`FMKeepsDAC`), so the fade is heard
([DRIVER_CONFIG.md](DRIVER_CONFIG.md#62-es1869drv)).

Two kinds of voice are silenced at once instead:
* a voice of the bank whose sound would never end once keyed off: its
  carrier, or in additive mode its modulator when that is heard, has release
  rate 0. Freedoom's bank has none that is heard, but a bank file
  (`Opl3Bank=`) may;
* a note that the device's program wrote to the chip itself, on a voice that
  the device never gave an instrument, since its key off from the device's
  table would also change its pitch.

With `Opl3Release=0` the close silences every note at once and ESS's chip
reset brings native mode back right away, as before the key
([DRIVER_CONFIG.md](DRIVER_CONFIG.md#63-esfmdrv)).

## A program that writes the chip itself

A program that has the OPL3 device open has the chip as a real OPL3, as
software written for an AdLib, a Sound Blaster or an OPL3 card expects it:
* Windows owns FM while the device is open, because ESS's open asks
  ES1869.VXD for it. The VxD traps none of the FM ports for the owner, so a
  Windows program's `in` and `out` instructions reach the chip directly:
  Audio_Base+0h to +3h (both banks), +8h and +9h (the first bank), and the
  AdLib ports 388h to 38Bh.
* The program finds the chip as an OPL3 after a reset, in OPL2 mode, and
  sets it up as it likes: the OPL3 mode, four-operator voices, rhythm, the
  waveforms, its own instruments.
* Its reads of the status port return the chip's status, so an AdLib or OPL3
  detection with the timers works.
* The device writes nothing of its own until a MIDI message comes, ESS's
  code nothing at all, and essctl reads nothing from the chip. Device 0
  stays closed to other programs, and a DOS box gets the VxD's virtual FM
  chip meanwhile.

The program can send MIDI to the device too, but the first message sets the
chip up for General MIDI, which keys off what the program played and takes
the voices for its notes.

A program can also write the FM ports without opening a device. ES1869.VXD
then gives Windows FM at its first access, in the same state. But a DOS
program that wants FM takes it away again (`DosTakesFM`), and so does a
program that opens ESS's device 0, whose open resets the chip to native
mode. With the OPL3 device open, neither can.

## What it plays

The instruments are the `GENMIDI` lump of Freedoom 0.13.0, in the format of
the DMX sound library that Doom plays its music with
([third_party/genmidi](../third_party/genmidi/README.md)):
* the 128 General MIDI programs;
* the drums of notes 35 to 81 on channel 10, each with its own fixed note.

On the laptop these instruments sound very good on the chip's OPL3 mode, so
they stay the device's own bank.

Another lump of that format, such as an `.OP2` file, plays instead when
`Opl3Bank=` under `[ESFM.DRV]` in `SYSTEM.INI` names it. The device reads
the file when a program opens it, if the file's date or time changed, as the
ESFM device reads `Bank=`, and the Settings button of the Multimedia control
panel chooses it
([ESFM_BANK.md](ESFM_BANK.md#choosing-a-bank-in-the-multimedia-control-panel)).

The device plays them as DMX does in Chocolate Doom, for which they were
made:
* An instrument of two voices takes two of the chip's 18 voices, the second
  with the instrument's fine tuning.
* A note gets a voice that is off, first one that holds the same instrument,
  then the one off the longest. With every voice on, the second voice of an
  instrument goes first, then the note on the longest.
* The carrier's level follows General MIDI's curve, 40 log10 of the velocity
  and of controllers 7 and 11, in the chip's steps of 0.75 dB, with the
  master volume and `Opl3Headroom` below that ([below](#the-level)). The
  modulator keeps the instrument's level, and in additive mode, where it
  sounds as well, it is never louder than the carrier.
* The pitch is tuned to the chip's FM clock, 49,612.5 Hz, the 23.814 MHz
  master over 480 as measured on the laptop
  ([AUDIO1.md](AUDIO1.md#the-fm-recording-device)), with the instrument's
  base note offset, and notes beyond the chip's range fold in by octaves.

The device handles:
* note on and off, programs and pitch bend;
* controller 1 (the chip's vibrato), 6 and 38 with RPN 0 (the bend range in
  semitones and cents), 7, 10, 11, 64, 120, 121 and 123 to 127;
* running status, in short messages and across long messages, and around
  real-time bytes;
* long messages: a GM, GM2, GS or XG reset sets every channel back, and the
  master volume (`F0 7F dd 04 01 ll mm F7`) turns every note down, those
  that sound too, on the ESFM device's curve
  ([ESFM_GM.md](ESFM_GM.md#master-volume));
* a song that holds two arrangements, as the MIDI files of Windows 3.0 and
  the classics of Windows 98 do, plays its extended one only, with
  `MpcSongs` ([ESFM_GM.md](ESFM_GM.md#songs-with-two-arrangements)).

A program change lets the channel's sustain pedal up, as on the ESFM device,
with `PedalRelease` ([DRIVER_CONFIG.md](DRIVER_CONFIG.md#63-esfmdrv)). A
pedal that is still down when a channel gets another instrument is left over
from an earlier part of the song, and an FM note that the pedal holds
doesn't fade, so without this it would sound until the song ends. With
`PedalRelease=0` the pedal stays down, as the MIDI specification has it.

Pan has three positions, as on an OPL3: left from 0 to 47, both from 48 to
80, and right from 81 to 127. The chip plays an OPL3's left (bit 4 of
register C0h) on its right output, so with `TrueSides`, the default, the
device swaps the two bits, as device 0 does, and a channel panned left
sounds on the left. With `TrueSides=0` it sounds on the right.

A message that comes while the driver is busy, such as one sent at interrupt
time, waits in the driver's queue as device 0's do (`QueueWhileBusy`).

## The level

The chip adds up its 18 voices into the 16 bits of its FM output, the music
DAC's input. A voice of two operators at the chip's full level, as DMX plays
a note at full velocity and full volume, reaches an eighth of that range, so
a chord of a few loud voices fills it. Past the top the sum clips, and the
notes of [ESFMu](https://github.com/Kagamiin/ESFMu), an emulator of the ESFM
made from tests of real chips, put the ES1869 among the ESS chips whose sum
overflows there instead.

`Opl3Headroom` under `[ESFM.DRV]` lowers every note by that many decibels,
in the chip's steps of 0.75 dB, 6 dB by default. On the laptop the device
played esswchk's note, program 0 at velocity 100, at -28.9 dB in the FM's
digital recording, where the ESFM device played it at -32.3 dB (`opl.pan0`
and `fm.pan0` of [ESSWCHK.md](ESSWCHK.md)), so the device plays a little
under the ESFM device's level by default. An emulation of the chip's output
with ESFMu, of every message the driver writes, gives the peaks of the 20
songs of [third_party/windows_midi](../third_party/windows_midi/README.md)
and `GROOVE.MID` without the headroom between -10.9 and +2.2 dBFS, the
loudest being Windows 98's *Fur Elise* with both of its arrangements, and
with the default 6 dB and `MpcSongs` at most -4.5 dBFS. ESFMu played
esswchk's note 1.9 dB louder than the laptop did. `Opl3Headroom=0` gives the
level the device had before the key.

The master volume turns every note down on the ESFM device's curve,
`fix_master_curve`, and a GM, GS or XG reset or `MODM_RESET` puts it back.

## The Multimedia control panel

Windows 95 and 98 list the MIDI output devices in the MIDI tab of the
Multimedia control panel, where the *Single instrument* setting chooses the
device that the MIDI mapper plays on. The list comes from the registry, with
one key for each MIDI driver of a card under:

```
HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\MediaResources\midi
```

A key is named after its driver and the number of the card's install in the
MEDIA class, such as `esfm.drv<0018>` for the card in
`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\MEDIA\0018`. Its
values name the driver (`Driver`), the names that the list shows
(`FriendlyName`, such as *MIDI for Internal ESFM Synthesis*, and
`Description`), whether the card is there (`Active`), and the card's device
node and software key (`DevNode` and `SoftwareKey`). An earlier install of
the card leaves its key behind with `Active` 0. The MIDI mapper keeps the
device it plays on by the device's own name, such as *ESFM Synthesis (220)*
(`CurrentInstrument` under
`HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Multimedia\MIDIMap`).

The entries come from the card's MIDI drivers, the keys under the software
key's `Drivers\midi`, which ESS's INF writes for `esfm.drv` and
`essmpu.drv`, each with its `Driver` and `Description`. Windows loads those
drivers for the card at every start, with the card's devnode in their
messages, and keeps their entries active with the devnode of that start;
ESS's VxD tells Windows' multimedia loader (MMDEVLDR) whether each of them
is there by those names, `midi\esfm.drv` and `midi\essmpu.drv`. An entry
that no driver of a card's key has goes inactive: on the laptop, a copy of
ESS's entry with `Port` 1, which an earlier essinst made, had `Active` 0 and
the devnode of the start before after every restart.

So the OPL3 device has a MIDI driver of its own, `ESFMOPL3.DRV`
([src/esfm/esfmopl3.asm](../src/esfm/esfmopl3.asm)), which essinst adds to
the card's drivers as ESS's INF adds `essmpu.drv`:
* `ESFMOPL3.DRV` goes in the `SYSTEM` folder.
* The card's software key gets `Drivers\midi\esfmopl3.drv`, with ESS's
  values for `esfm.drv`, `Driver` `esfmopl3.drv`, and `Description`
  *Internal OPL3 FM Synthesis*: ESS's with ESFM made OPL3 FM.
* The MIDI list gets `esfmopl3.drv<0018>`, a copy of ESS's entry with that
  driver and those names (*MIDI for Internal OPL3 FM Synthesis*), its empty
  `Instruments` key included. Windows takes it over at the next start.
* `[ESFM.DRV]` of `SYSTEM.INI` gets `Opl3Device=2`.

As the card starts, ES1869.VXD tells Windows' multimedia loader that
`midi\esfmopl3.drv` is there too, right after ESS's code says so of
`midi\esfm.drv`, when the card's software key has that driver (`Opl3Driver`
in [DRIVER_CONFIG.md](DRIVER_CONFIG.md#61-es1869vxd)). On the laptop, before
the VxD did, the entry was inactive (`Active` 0) after the restart, and
`ESFMOPL3.DRV` wasn't loaded when Windows first counted ESFM.DRV's devices.

`ESFMOPL3.DRV` has one device, whose every message it passes on to
ESFM.DRV's `modMessage` as device 1's, with the card's devnode as Windows
gave it, and with `Opl3Device=2` ESFM.DRV counts only its own device, so
that each program sees the OPL3 device once, as before, under the same name.
The driver finds ESFM.DRV by name at the count, the caps and the open, and
the messages that may come at interrupt time only follow that pointer, in
fixed memory. The messages of the devnode's coming and going stay with it,
since ESFM.DRV gets them itself. Without `Opl3Device=2`, it has no device.
ESFM.DRV decides at its first count of the card's devices: device 1 is
`ESFMOPL3.DRV`'s if that driver is loaded then, or if ES1869.VXD answers its
function 040E with 1, which says that the VxD told Windows of the driver, so
that Windows loads it after ESFM.DRV. Otherwise ESFM.DRV keeps device 1 for
the session, and `ESFMOPL3.DRV`, which asks ESFM.DRV's count, has none. So
whatever order Windows loads the two drivers in, the device is there once,
and esswchk's `opl.list` says when ESFM.DRV kept it. Only if Windows left
out a driver that the VxD named would the device be missing for the session,
which esswchk's `env.opl3` lines would show.

essinst adds all of that when the ESFM.DRV in place after its run is a
rebuilt driver with the OPL3 device, `Opl3Device` isn't 0, the MIDI list has
ESS's entry on the card that is there (`Active` 1), and the card's software
key has ESS's `esfm.drv`; otherwise the device stays ESFM.DRV's device 1,
without an entry. Entries and keys of `ESFMOPL3.DRV` for another install of
the card go, as do the copies of ESS's entry with a `Port` above 0 from an
earlier essinst. essinst takes everything out again, with `Opl3Device=1`,
when ESS's driver comes back with `/restore`, and when `Opl3Device=0` turns
the device off. Where the MIDI mapper's `CurrentInstrument`, for the current
user or for new ones, names the OPL3 device by its own name, *OPL3 FM
Synthesis (220)*, or a removed entry by its key or its name, essinst gives
it ESS's device back in the same form. ESSINST.LOG has each step. A run with
the drivers already in place only changes the list, which takes effect at
the next start of Windows.

esswchk's report lists the MIDI list, an entry a line with its `DevNode`
(`env.midi`), the mapper's choice (`env.mapper`) and the card's MIDI drivers
(`env.card`), and `opl.list` checks after a start that Windows kept the
entry: active on the card's devnode, `ESFMOPL3.DRV` loaded, and the OPL3
device once among the MIDI devices. Two `env.opl3` lines give what that
rests on, whatever the verdict: the entry's `Active` and `DevNode`, whether
the card's drivers have `esfmopl3.drv`, the VxD's answer to 040E, whether
`ESFMOPL3.DRV` is loaded and, if it isn't, whether the copy in the `SYSTEM`
folder loads, which of the two drivers counts the OPL3 device, and how many
MIDI devices have its name.

## Checks

* `Opl3Test` in [tests/test_esfmdrv.py](../tests/test_esfmdrv.py) runs the
  driver in the emulator, whose chip has the OPL3 mode
  ([tests/esfmemu.py](../tests/esfmemu.py)): the two devices and their
  names, one open at a time, the chip as an OPL3 after a reset at the open,
  the notes' registers against the bank, levels, pan with and without
  `TrueSides`, the pedal, bend and its range, drums, 18 voices, running
  status, long messages, resets, messages from an interrupt, a suspend and
  resume, and ESS's writes dropped while the device is open and while the
  notes fade after the close, which keeps the levels, envelopes and pitches
  and silences the voices whose sound would never end
  (`test_close_lets_the_notes_release`,
  `test_close_silences_endless_voices`), with `Opl3Release=0` too. A program
  that writes the chip itself keeps every register as it wrote it, and the
  close and a suspend key off its notes and its rhythm. A bank file named by
  `Opl3Bank=` plays from the next open, read again only when its date
  changes, and a missing or broken one leaves the bank that plays.
* `Opl3DriverTest` in [tests/test_esfmdrv.py](../tests/test_esfmdrv.py) runs
  `ESFMOPL3.DRV` next to ESFM.DRV in the emulator: one device with
  `Opl3Device=2` and none without, its caps and notes through ESFM.DRV's
  device 1, the devnode's messages kept, no import at interrupt time, and
  both orders of loading, with the VxD's answer to 040E and without, and the
  Settings button of both drivers (`ConfigureTest` the ESFM device's).
* `test_opl3_driver` in [tests/test_vxdini.py](../tests/test_vxdini.py) runs
  the VxD's call at the card's start in the emulator: Windows hears of both
  drivers when the card's software key has `esfmopl3.drv`, of ESFM.DRV alone
  otherwise and with `Opl3Driver=0`, and 040E answers as the VxD told
  Windows.
* `test_essinst_midi_list` in [tests/test_wine.py](../tests/test_wine.py)
  runs essinst under Wine against a MIDI list and the card's drivers as
  ESS's INF leaves them, and `test_esswchk_opl3_list` esswchk's `opl.list`.
* esswchk's `opl.pan0` and `opl.pan127` play a note on the OPL3 device
  panned left, then right, and record it through the FM recording device
  ([ESSWCHK.md](ESSWCHK.md)).
* `test_headroom` in `Opl3Test` checks `Opl3Headroom`'s steps, and
  `MpcSongsTest` the songs with two arrangements on both devices.
* [tests/test_midisuite.py](../tests/test_midisuite.py) plays 22 songs and
  random streams through both devices and checks every message against a
  reference of General MIDI: no stuck note, every note's level, the songs'
  copies left out, and a new song that starts as on a device that played
  nothing before ([TESTING.md](MIDI_SUITE.md)).

## Limits

* The device uses the OPL3's two-operator voices only, as DMX does: no
  four-operator voices and no rhythm mode.
* A DOS program that writes the FM ports itself doesn't use the device. In a
  DOS box, the VxD's virtual FM chip answers it
  ([DRIVER_CONFIG.md](DRIVER_CONFIG.md#61-es1869vxd)).
* essinst keeps the mapper's single instrument right, but not a custom
  configuration (a MIDI scheme) that names the OPL3 device's entry.

## Sources

* ESS's INF for Windows 95
  ([driver/es1869f/WIN95DRV/OEMSETUP.INF](../driver/es1869f/WIN95DRV/OEMSETUP.INF)),
  whose `Drivers\midi` lines name the card's MIDI drivers, and ESS's VxD,
  which calls `MMDEVLDR_SetDevicePresence` with `midi\esfm.drv` and
  `midi\essmpu.drv` (`src/vxd/pcod.asm`); the service's arguments are in
  `MMDEVLDR.H` of the Windows 95 DDK.
* A post to wine-devel on the registry of Windows' multimedia drivers, with
  the `Drivers` keys of the MEDIA class and their `MediaResources` entries,
  whose name may differ from the driver's file:
  https://www.mail-archive.com/wine-devel@winehq.com/msg04730.html
* The INF of Creative's AudioPCI for Windows NT 4.0, whose
  `MediaResources\MIDI\es1371.dll<0000>` and `<0001>` keys carry `Port` 0
  and 1, as NT 4.0 lists a driver's two devices; Windows 98 didn't keep such
  a second entry on the laptop:
  https://contents.driverguide.com/content.php?id=771613&path=DRIVERS%2FAUDIO%2FSBPCI64D%2FAUDIOPCI.INF
* MIDI Yoke, a Windows 95 and 98 driver with up to 16 MIDI ports, each in
  the Multimedia control panel: http://www.midiox.com/myoke.htm
* Using several MIDI output devices with Windows 95 and 98:
  https://www.pgmusic.com/tutorial_multiple_midi_devices.htm
* Microsoft's article Q138314, General MIDI troubleshooting for Windows 95
  and 98: https://jeffpar.github.io/kbarchive/kb/138/Q138314/
* Wine's MIDI mapper, which reads `CurrentInstrument` and the schemes:
  https://doxygen.reactos.org/da/d55/midimap_8c_source.html
