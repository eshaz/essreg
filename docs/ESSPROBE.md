# essprobe: the ES1869 measured

`build/essprobe.exe` measures the chip itself, without `esssb16` in front of
it, in real DOS. The Sound Blaster 16 front rests on facts that the data
sheet leaves open or gets wrong, and that only the card can tell: what each
reset clears, how Audio 2 behaves on a 16-bit DMA channel, whether both
engines play cleanly at once, when EMM386 gives the 8237 what a program
programmed, and whether the engines disturb the rest of the machine. Each
case of the probe is one combination of settings, and the report says what
it measured. In a recorded run, each case's sound comes after a DTMF marker,
and [`tools/essprec.py`](../tools/essprec.py) measures every sound in the
recording. [ESS_EXTENDED.md](ESS_EXTENDED.md) gives the sources of what the
cases look for.

## What it measures

The cases come in groups. Each line of the report names its case, such as
`a2.t2_0`, and a `spec` line after it gives the case's settings as keys,
such as `t2=0` for Audio 2's single transfers.

* **env**: the machine and the card. DOS, the memory manager and its
  version, the `CONFIG.SYS` lines that load it, the DPMI host, the PCI
  bridges, an Intel PIIX4's Type F registers
  ([ESS_EXTENDED.md](ESS_EXTENDED.md#type-f-dma-on-the-piix4)), the chip's
  identification, its PnP registers and the channels its DMA pins are wired
  to, the mixer and the controller registers as found, and the DMA
  controllers' registers as a program reads them.
* **rst**: what each reset clears. The probe sets known values in Audio 2's
  registers, the levels and the controller registers, then resets the chip
  with Audio_Base+6 = 3, then with 1, empties the FIFO with 2, and resets
  the mixer, and reads everything back.
* **a1**: Audio 1 alone, as native drivers start it: 16-bit stereo at 44100
  Hz by default, then each format, rates from 8000 to 48000 Hz on both
  clocks and in the new A1h mode, a single block, single and demand
  transfers (B9h, and the 8237's demand mode), the FIFO kept or filled
  first, the pauses through B2h, B8h and D0h, the DMA unmasked after the
  start, each side alone, and the interrupt off or never acknowledged.
* **a2**: Audio 2 alone, on the card's channel, with the same variations,
  its transfer types (78h bits 7 and 6), the 8237's demand mode with demand
  transfers of 4 bytes as ESS's drivers program it (`a2.dmd`), its slaving
  to Audio 1's clock (71h bit 1), 4x oversampling, its filter, its pauses
  through 78h, and a start in two steps, 78h's DMA before its FIFO's way to
  the DAC (`a2.start2`, `a2.left2`). On a 16-bit channel each byte of the
  sound goes into the low byte of a word, as ESS's drivers do; `a2.packed`
  gives it a game's own 16-bit buffer, and `a2.wide` and `a2.wide_packed`
  set 78h bit 5, which the data sheet reserves and Linux calls 16-bit DMA.
  These three run only where the card has Audio 2 on a 16-bit channel.
* **both**: Audio 1 at 294 Hz and Audio 2 at 882 Hz at once, on their own
  clocks or slaved, in mixed formats and transfer types, and with Audio 2
  muted, as `esssb16`'s pace runs it. Version 2.0 adds the dual start of
  `build/ES1869.DRV`'s player (`both.go1` to `both.go3`): Audio 2's channel
  unmasked, Audio 1 started with its own channel masked, the player's polls
  of Audio_Base+Ch, then with interrupts off Audio 1's channel unmasked and
  78h written once, so that both streams start together.
* **h1**: the DMA controllers behind the memory manager. When the 8237 gets
  what a program programmed while the channel is masked, and when its mask
  gets the program's mask and unmask (`h1.mask1`, `h1.mask5`, read where the
  chipset gives the mask back), what a program reads of a channel that
  moves, whose flip-flop a program's reads and writes toggle, whether a
  buffer across a page goes through EMM386's own buffer, and the case of
  Pinball Fantasies' driver: a channel carried over before its unmask. Under
  EMM386 the buffer across a page is single-cycle, because EMM386 stops the
  machine ("DMA mode not supported") at an auto-initialized transfer that it
  would have to buffer.
* **h4**: what the engines do to the machine. A busy loop's speed, the VGA's
  vertical retrace, the VGA DAC's entries, guard bytes around the DMA
  buffers, and a channel programmed the wrong way round, writing into memory
  while the chip plays.
* **stream**: a game's refills behind the DMA count, as Pinball Fantasies
  mixes: a glide that rises by 400 Hz a second, refilled every 20 ms behind
  the position the count gives, on Audio 1's own channel, on Audio 2's, and
  through a channel carried over as `esssb16` does under EMM386
  (`stream.mirror`), whose count stands still, so that it loops. Version 1.7
  adds the game that unmasks its channel before the command, as DSMI does,
  with Audio 2 on the game's channel, muted, moving its count as `esssb16`'s
  pace does: started after Audio 1 as `esssb16` starts it (`stream.pace`),
  the same after Audio 2's counter (`stream.pacec`), and started with Audio
  1 as in `both.pace` (`stream.pacew`). Pinball World looped with `esssb16`
  on DMA 5 although `both.pace` moved the count, and each case's line gives
  the frames the game mixed: none means a count that stood still.
* **fix**: which start keeps a 16-bit stream in step. In the first runs,
  Audio 1 played every 16-bit stream a byte off, as noise, but when its DMA
  began well after its start (`a1.after` under EMM386), and Audio 2 lost its
  step when its DMA began before its FIFO's way to the DAC or resumed after
  a pause. Each case here plays the tone on the left alone, so that a stream
  a byte off is noise and two bytes off plays on the right: Audio 1's DMA
  unmasked 0 to 2000 us after the start (`late=N`), its registers in the
  order of `build/ES1869.DRV`'s player, which empties the FIFO after the
  format (`order=win`), B7h written once (`b7=once`) or its first write
  without bit 0 (`b7=nl`), at other rates and in 8-bit stereo, where a byte
  off swaps the sides; and Audio 2's pauses through 78h bit 0, bit 1 and
  both (`pause=fd`). Each start is a race, so the cases come two or three
  times. The first fix runs kept every stream in step with the DMA unmasked
  20 us or more after the start, which the fronts now do
  ([ESS_EXTENDED.md](ESS_EXTENDED.md#a-16-bit-stream-a-byte-off)). Version
  1.2 added the pause's end with the channels masked over it and unmasked
  100 us after (`hold`), and a start with Audio 1's DMA requests (B2h bit 6)
  on only 100 or 300 us after B8h bit 0, the channel unmasked (`b2late=N`):
  neither kept the step. Version 1.3 pauses through B7h bit 7, the FIFO's
  way to the DAC, so that the FIFO fills and the DMA stops after whole
  frames (`pause=b7`, `fix.pb7a` to `fix.pb7r22`), which kept it every time.
  Version 1.4 pauses as the fronts now do, B7h bit 7 and then B2h bit 6 off,
  and back on the other way round (`pause=b72`, `fix.pb72a` to
  `fix.pb72r22`). Its first run came back with the sides swapped once in
  six, so version 1.5 has three more of each pause in 16-bit stereo, and one
  that turns the DMA requests off only once +Ch bit 5 says the FIFO is full,
  so that no request is cut short (`pause=b7w`, `fix.pb7wa` to `fix.pb7wf`).
* **lvl**: where the chip clips. Each case plays a full-scale tone on Audio
  1, 16-bit stereo with its DMA unmasked 100 us after the start so that it
  plays in step, at the levels a game's full volume can give the chip: the
  probe's own, 14h at CCh (-3 dB) and the master at 54 (`lvl.base`), Audio 1
  at unity (EEh) with the master at 56 (`lvl.pad`) and at 63 (`lvl.unity`),
  and Audio 1's +1.5 dB (FFh) at 63 and 56 (`lvl.a1top`, `lvl.a1gain`). At
  the master's top 7 levels, 57 to 63, the chip drops the 5.25 dB it
  otherwise has between the playback mixer and the 3-D stage (DS p.59), so a
  full-scale tone above unity may clip there. `esssb16` 1.1 gave a game's
  full volume FFh and the master's 62, and 1.2 gives EEh and 63
  ([SB16_FRONT.md](SB16_FRONT.md)). `m=` sets the master for the case alone,
  and `amp=` the tone's amplitude. Version 1.8 adds the group.
* **mpu**: the MPU-401 where the BIOS put it (LDN 1 64h and 65h), never
  turned on: its setup, how FFh and 3Fh answer, its interrupt with Linux's
  settings and with each mask off, and MIDI out to MIDI in through a
  loopback cable, polled and by interrupt. Without a cable, `mpu.loop` and
  `mpu.loopi` say that nothing came back. [MPU401.md](MPU401.md) explains
  each line. Version 1.9 adds the group.
* **meas**: what the drivers' fixes rest on, measured on the chip. A
  channel's count read 100,000 times while it moves at 176,400 bytes a
  second, once each as a game reads it (`meas.torn1`, `meas.torn2`), which
  reports the torn readings, 256 off when a byte comes between the reads of
  the low and the high byte, and as `esssb16`, the VxD and ES1869.DRV read
  it, until two readings agree within 32 (`meas.agree1`, `meas.agree2`),
  which fails on a torn reading or a step back. Audio 1 at 44100 Hz on the
  793.8 kHz clock against Audio 2 at 48 kHz on the 768 kHz one for 3 seconds
  (`meas.clk768`): their ratio within 50 ppm of 540/496, since both clocks
  come from the 23.814 MHz master, over 30 and over 31, and Audio 2 within
  150 ppm of 48,012.1 Hz by the PIT. The music DAC's samples recorded on
  Audio 1 through mixer 7Fh bit 4, against Audio 2 at 44100 Hz
  (`meas.fmrate`): 540/480, and 49,612.5 Hz. One FM operator in ESFM's
  native mode with register 6 at 10h (`meas.fm4`) and at 20h (`meas.fm5`),
  recorded the same way: on the right and on the left, 20 dB over the other
  side, the sides ESFM.DRV's TrueSides gives a panned channel. And Audio 2's
  tone recorded at 52,920 Hz (A1h F1h) through record source 7
  (`meas.adc52`): 30 dB over the rest, at the ADC's top clean rate. Each
  recording starts as `typef.off.r1_s_b2` does, after its `START` line.
  Version 2.0 adds the group.
* **typef**: every DMA mode with the Intel PIIX4's Type F DMA timing off and
  then on, since under Linux a recording with it on stopped the laptop
  ([ESS_EXTENDED.md](ESS_EXTENDED.md#type-f-dma-on-the-piix4)), and whether
  that holds under DOS has gone back and forth. `typef.found` gives the
  bridge's registers as the BIOS, or the run before, left them. Then each
  transfer runs with Type F off (`typef.off.*`) and again with it on
  (`typef.on.*`) for the channel it uses, 16-bit stereo at 44100 Hz: Audio
  1's playback on its channel (`p1`), Audio 2's on its own, whose 16-bit
  channel takes words (`p2`), and Audio 1's recording, started as ES1869.DRV
  starts one (`r1`); with the 8237 in single, demand or block mode (`s`,
  `d`, `k`) and the chip's request size, B9h for Audio 1 (`b0` to `b2`) or
  78h bits 7:6 for Audio 2 (`t0` to `t3`); and a recording with the channel
  masked at the start for 1 ms or, as Linux had it, for 1.5 s (`r1_d_hold1`,
  `r1_d_linux`). The safest come first: playback, then the recordings in
  single mode, demand mode, and block mode, which no driver uses, last. A
  case sets Type F through the register that names its channel only, as
  `essreg tf` does, puts the old setting on the restore list first, and the
  run puts it back at its end. Where no register names the channel, as after
  Windows, the off cases run and the on cases skip. Each case reports the
  rate the count moved at and the interrupts, and a recording also the bytes
  that came in, how much of the buffer was written and the guard bytes
  around it, with the register's setting. The group runs only when named,
  never in a whole run or in `ESSCHECK.BAT`, and asks first. Version 1.9
  adds the group, and version 2.3 the playback, the modes and the switching
  of Type F. On the Armada 1500c every case passed with Type F off and on
  but the three in block mode, which failed both ways, since one request
  there moves the whole count: the count stands still, and a recording
  writes the whole buffer at once
  ([ESS_EXTENDED.md](ESS_EXTENDED.md#type-f-dma-on-the-piix4)).

Every case uses the DMA channels that the card is configured for, Audio 1's
(PnP 74h) and Audio 2's (75h), since other devices may own the others. An h1
case of channel 5, and the cases that stand for a game's 16-bit channel, use
the card's 16-bit channel, and are skipped where it has none.

Under EMM386 the probe sees the 8237 past EMM386's translation through a
window: a port trap of Audio_Base+Dh, which the chip doesn't decode, through
EMM386's int 2Fh 4A15h. Its handler runs at ring 0, where no port is
trapped, and reads the 8237 for the probe. The probe removes the trap when
it ends, and the report's last line says `window: removed`; a run that
didn't end leaves it to the next run, which removes it first. When EMM386
keeps it, the last line says `window: EMM386 kept its trap of 22Dh until a
restart`, and so does the screen. `/N` runs without the window.

## Safety

* The probe refuses to run in a Windows DOS box, where the VxD has the chip,
  with `esssb16` resident, whose front would answer instead of the chip, and
  without an ES1869 at `BLASTER`'s base.
* Before it changes anything outside the chip's own registers, it writes the
  old values to `ESSPROBE.RST`: the mixer, the audio device's PnP registers,
  the interrupt mask, and the VGA DAC entries it uses. They go back at the
  end; after a run that didn't end, the next start puts them back first.
* Every case starts and ends with the chip's reset, its DMA channels masked.
  The sounds are quiet tones, about 9 dB under full scale, but the level
  tone of a recorded run and the lvl cases play at full scale, the lvl cases
  at the chip's top levels: turn the speakers down for them.
* `esssb16` can load right after a run, since it sets the chip up from the
  power-on state that the probe leaves. Only when EMM386 kept the window's
  trap, restart first, because `esssb16` traps that port too.
* The mpu cases send 77 bytes of MIDI out of the MIDI port, a note on and
  off on channel 16 and a SysEx with the non-commercial ID 7Dh, and change
  card 28h, mixer 64h and Config_Base+7 only for the case.
* The meas cases that record change mixer 7Fh, 36h, 1Ch and the levels of
  the mixer's inputs only for the case, and the FM ones leave ESFM's native
  mode with the note off and every operator silent.
* The typef cases can stop the machine until a power cycle. They run only
  when named, ask before the first, and write each case's `START` line to
  the disk before its transfer starts, so that the report's last line names
  the case that stopped the machine. They change only bit 7 of the bridge's
  register that names the transfer's channel, and the restore list puts it
  back, after a stop too, at the next run.

## Running it

1. Start the machine straight to DOS, with EMM386 as usual, and without
   `esssb16`. Set `BLASTER` with the card's base, such as
   `SET BLASTER=A220 I5 D1 H5 P330 T6`.
2. Run `ESSPROBE /S` for the short run, about a minute, then `ESSPROBE` for
   all 207 cases, about six minutes. Each writes `ESSPROBE.TXT`; `/O:file`
   names another, such as `/O:FULL.TXT`. Esc stops at any time. The report
   is on the disk after every line, so a run that stops the machine keeps
   what it measured until then.
3. Run the full probe once more without EMM386, with its `DEVICE=` line
   taken out of `CONFIG.SYS`, as `ESSPROBE /O:REAL.TXT`. Without a memory
   manager the 8237 gets every access at once, which shows what EMM386
   changes.
4. Send the reports back.

The options:
* `/R`: a recorded run.
* `/L`: with `/R`, the level tone plays 10 seconds and the run goes on by
  itself, with no question, as ESSCHECK runs it (version 2.1).
* `/S`: the short run, the cases marked for it in each group.
* `/A`: the cases without a sound only.
* `/C:names`: only the cases whose names start so, groups or cases,
  comma-separated: `/C:h1,a2.wide`. The typef cases run only by a name at
  least as long as the group's, such as `/C:typef` or `/C:typef.on.r1`.
* `/N`: no window on the 8237 under EMM386.
* `/K`: after a run that stopped the machine, the case whose `START` line
  has no result after it fails, and the cases after it run, added to the
  same report.
* `/O:file`: the report's file, else `ESSPROBE.TXT`.

The exit codes are 1 for a bad option, 2 without an ES1869 at the base, 3 in
a Windows DOS box, 4 with `esssb16` resident, 5 without memory or the
report's file, and 6 when cases failed.

### The typef group

1. Copy `TYPEF.BAT` with the programs to `C:\ESS`, or the folder `ESSDIR`
   names.
2. Start the machine straight in DOS, *Command prompt only* at Windows 98's
   boot menu, with nothing unsaved, so that the BIOS names the card's
   channels in the bridge.
3. Run `TYPEF`, and press Enter at the question. It takes SMARTDRV's
   write-behind off, so that each line reaches the disk, and runs
   `ESSPROBE /C:typef /K /O:TYPEF.TXT`.
4. If the machine stops, power it off and on, let ScanDisk check the disk,
   start in DOS again and run `TYPEF` again: the case that stopped it fails,
   and the cases after it run. Repeat until the report ends with its summary
   line.
5. Send `TYPEF.TXT` back.

## A recorded run

1. Connect the card's line out to a recorder's line in, in stereo, and
   record a WAV file at 44.1 or 48 kHz, 16 or 24-bit.
2. Run `ESSPROBE /R /S`. A full-scale tone plays: set the recorder's level
   just under clipping, start recording, and press Enter (with `/L`, the
   tone plays 10 seconds and the run goes on). The cases follow, each sound
   after its marker, then the end marker. Stop recording after it.
3. Run `ESSPROBE /R /O:FULLREC.TXT` the same way, into a second file.
4. Send each report with its recording.

For the fix group alone, record `ESSPROBE /R /C:fix /O:FIX.TXT` the same
way, with EMM386 as usual, and once more without it as `/O:FIXREAL.TXT`.
`/C:fix.pb72` runs only the fronts' pause, about 25 seconds, and
`/C:fix.pb7` all three kinds through B7h bit 7, about a minute.
`ESSPROBE /C:h1.mask /O:MASK.TXT` runs the two cases of the 8237's mask in a
second, without a sound or a recording. `ESSPROBE /R /C:lvl /O:LVL.TXT`
records the levels alone, about 15 seconds. With the lvl cases in a run, the
level tone plays at the loudest of their levels, 14h at FFh and the master
at 63, so that the recorder takes them without clipping; the other sounds
then come about 20 dB under full scale.

`python3 tools/essprec.py ESSPROBE.TXT run.wav` analyzes a recording: it
finds the markers, fits the report's clock to the recording's, and measures
each case's sound by what it should hold. A steady tone gets its pitch, how
clean it is and the rate it played at; a side, how much louder it is than
the other; both engines, each tone's share of the sound; a muted case, its
level; a pause, the quiet in it; a glide, its steps back, where a loop or
stale data plays, and where it stands; a clean tone (the lvl cases), how
clean it is against 40 dB, which a quarter of a dB of clipping takes away,
and its level over the first's against the gain its spec sets, which a
clipped tone falls short of. The cases that look for what nobody knows yet
get what was heard. At the end, each spec key gets how many of its cases
passed and failed, which shows what a fault depends on.

## The tests

`tests/test_essprobe.py` runs every case on the chip model through the same
code (`src/essp.c`), with EMM386's DMA translation as `tests/emm386dma.py`
has it, and the program itself in the DOS emulator; it makes a recording
from what the model's DACs played and checks that `essprec.py` passes it and
fails it broken ([TESTING.md](TESTING.md)). The typef cases record on the
model with the laptop's PCI bus (`tests/pcicfg.py`), and `/K` resumes a
report in the emulator. The meas cases pass on the model, which holds what
Linux's driver measured, find a torn reading armed at every pause between
readings, and fail on models where a fact doesn't hold: a 768 kHz clock at
768,000 Hz, the music DAC at an OPL3's 49,716 Hz, the FM's sides swapped,
and a record source that brings nothing. Since version 2.0, essprobe is
built in the medium model, each module with a code segment of its own.
