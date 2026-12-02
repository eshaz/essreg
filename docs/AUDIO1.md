# Audio 1: the ES1869's second DAC

This page describes what the ES1869's first audio channel can do, what ESS's
drivers use it for, and how `build/ES1869.DRV` plays sound through it.

Page numbers (DS p.NN) refer to the ES1869 data sheet in `docs/datasheet/`.
Addresses such as `6:2D75` are segment and offset in `ES1869.DRV`, written
as in [DRIVER_CONFIG.md](DRIVER_CONFIG.md). Registers go by the names of the
catalog that essctl shows ([REGISTERS.md](REGISTERS.md)).

## Two channels, three converters

The ES1869 has two DMA audio channels (DS p.19-20, Figure 10).

Audio 1 drives the CODEC, a stereo ADC and a stereo DAC that share one
sample clock (controller register A1h) and one filter (A2h). The CODEC works
in one direction at a time, which controller register B8h bit 3 selects, and
its FIFO holds 256 bytes. The DAC reaches the mixer at the Audio 1 play
volume, mixer register 14h, from the moment DSP command D1h switches it on
until D3h switches it off.

Audio 2 is a second stereo DAC with its own clock (mixer register 70h), its
own filter (72h), a 64-byte FIFO and the play volume 7Ch.

Both DACs play into the same mixer. When mixer register 71h bit 1 is clear,
Audio 2 runs from Audio 1's clock and filter.

## What ESS's drivers do with it

ESS's `ES1869.DRV` records on Audio 1 and plays on Audio 2. Wave input takes
Audio 1 as its "user 2" (`wid_acquire`, 4:00E0) and wave output takes Audio
2 (`wod_acquire`, 4:0054), so nothing ever plays through the Audio 1 DAC.
Each time Audio 2 starts, the driver even switches the Audio 1 DAC off with
D3h (6:2D75).

Parts of the driver are nevertheless prepared for playback on Audio 1,
although nothing uses them:
* The interrupt handler, which is the `ISR_Stub` of the DDK sample
  ([RE_NOTES.md](RE_NOTES.md)), dispatches an Audio 1 interrupt to
  `isr_srv_table[(user - 1) & 3]`. The table (7:00AE) holds `isr_record` for
  users 1 and 2, and `isr_play`, the Audio 2 routine, for users 3 and 4.
  ESS's code only ever uses user 2, so the slot for user 1 is free. The
  slots for users 3 and 4 are not, because Audio 2's dispatch starts at
  offset 8 of the same table.
* At enable, 3:49DB stores a playback DMA mode for Audio 1 in the device
  structure: 58h plus the channel number, for single transfers,
  auto-initialize and memory to device. It sits next to the recording mode
  54h, and only the recording mode is ever used.
* The rate routine at 6:1FF4, which sets A1h and A2h for Audio 1, has a
  table for playback. With its flag at 0, it takes the filter clock from
  that second table (DGROUP 4Eh) instead of the recording table (60h). ESS's
  code only calls it for recording.

The driver also lets one kind of recording give way to playback. It keeps a
"voice" wave input client apart from the others (device structure +78h),
stops it when wave output opens (6:0470), and starts it again when wave
output closes (6:0566).

### Telegaming

Audio 1's playback path was built around the data sheet's telegaming mode
(DS p.19-20). In that design, a modem or speakerphone DSP connects to the
ES1869's serial port through the SE, DCLK, DX, DR, FSX and FSR pins. While
the serial port is enabled, by mixer register 48h bit 7 or by the SE pin,
the Audio 1 CODEC works for that DSP, with its ADC and DAC connected through
the serializer. Telegaming mode (48h bit 1) then sends Audio 1's DMA stream,
which carries a game's Sound Blaster sound, to the Audio 2 DAC at the Audio
1 volume (14h). The game stays audible while the modem has the CODEC.

ESS's Windows driver implements only the volume: at enable and resume it
writes the registry value "Telegaming Vol" to 14h (6:1FE8). Neither driver
reads the INF's "Telegaming" value, and nothing writes 48h bit 7 or bit 1.
On a card without a serial DSP, the Audio 1 DAC is therefore free whenever
nothing is recording.

## The Windows side

The Windows 95 DDK describes how a wave driver serves programs
(`DESGUIDE\MMEDIA.DOC`, "Opening and Closing Devices", and the MSSNDSYS
sample). A driver answers `WODM_GETNUMDEVS` with the number of its devices
for each devnode, and every later message carries a device number. There are
two ways to serve more than one program: a second device ID "for routing to
different playback hardware", with its own name in `WAVEOUTCAPS`, or a
single device that accepts several `WODM_OPEN`s. When the hardware is busy,
`WODM_OPEN` returns `MMSYSERR_ALLOCATED`, and the program or the wave mapper
tries another device.

ESS's `wodMessage` (6:18E4) answers only for device 0 and returns
`MMSYSERR_BADDEVICEID` for any other, and it answers `WODM_GETNUMDEVS` with
1 for an enabled devnode. DirectSound doesn't go through `wodMessage` at
all. `ES1869.VXD` plays it on Audio 2, and it can't take the chip while a
wave device holds the DSP (o1:125C checks the VxD's owner).

## The Audio 1 player in build/ES1869.DRV

`build/ES1869.DRV` plays a second wave output stream through the Audio 1 DAC
while Audio 2 plays the first. Two keys in the `[ES1869.DRV]` section of
`SYSTEM.INI` control it, and both are on by default
([DRIVER_CONFIG.md](DRIVER_CONFIG.md#62-es1869drv)):
* `Audio1Device=1` adds a second device, "ESS AudioDrive Audio 1 (220)", and
  names ESS's device 0 after its DAC, "ESS AudioDrive Audio 2 (220)" instead
  of "ESS AudioDrive Playback (220)". Programs choose the second device like
  any other wave device, and the Multimedia control panel lists both.
  Windows keeps the preferred playback device by its name, so `essinst.exe`
  gives the preferred device the new name when it installs the driver, and
  ESS's name back with `/restore`. Windows also finds the mixer of a wave
  device by the device's name, for the Volume Control and the volume control
  on the taskbar. ESS's mixer takes the name of device 0 for its Wave line
  when the driver starts, so the driver gives it the new name there as well
  (`es_mix_wod_caps`). The mixer has no line for device 1, so Windows finds
  no mixer for it, and the Wave slider sets the volume of the Audio 2 DAC
  (mixer 7Ch). A program sets the volume of device 1 with its own volume
  control, and essctl with *Audio 1 (wave) volume* (mixer 14h).
* `SharedWaveOut=1` lets device 0 share. A program that opens device 0 while
  another program is playing there gets Audio 1 instead of
  `MMSYSERR_ALLOCATED`. Programs that go through the wave mapper get the
  same result from `Audio1Device` alone, because the mapper tries device 1
  when device 0 is busy.

### Who gets Audio 1

Audio 1 either records or plays, never both, and whichever starts first
keeps it. The player takes the channel the way ESS's wave input does
(`wid_acquire`). It can't while `ES1869.VXD` has given the chip to
DirectSound or a DOS program, or while Audio 1 is recording, and once it has
the channel, it holds the DSP through the VxD (function 0002), as ESS's
devices do.

While the player is playing, a program that tries to record gets
`MMSYSERR_ALLOCATED`, in the same way that ESS's wave input refuses a second
recording. While a recording runs, the player refuses to open. A voice
recording is the exception: it gives way to the player as it does to wave
output, and it resumes when the player closes unless wave output is still
playing. Sound Recorder and other full-duplex programs still record on Audio
1 and play on Audio 2, as long as nothing is playing on device 1.

essctl's *Device information* page shows who has each channel, for example
"Audio 1: records" or "Audio 2: dual playback", along with the settings the
driver read. It takes both from the driver's data segment.

### How it plays

The player's code is in [`src/es1869/a1wave.asm`](../src/es1869/a1wave.asm),
which handles the wave messages and sets up the chip at task time, and
[`src/es1869/a1play.asm`](../src/es1869/a1play.asm), which runs at interrupt
time from fixed code.

When a program opens the device, the player accepts the formats that ESS's
device 0 accepts: PCM with 8 or 16 bits, mono or stereo, at 4000 to 49000
Hz. It then puts the chip in extended mode with command C6h. It leaves out
the reset that the data sheet calls for first, because that reset would stop
Audio 2 as well. The sample rate and filter clock are set through ESS's rate
routine (6:1FF4) with its playback table, and the player then writes A8h,
B9h (as ESS's recording sets it), B6h and B7h, B1h and B2h, and mixer
register 71h bit 2, and sends DSP command D1h.

The DMA plays a ring of two blocks in the Audio 1 DMA buffer, in
auto-initialize mode, and the chip interrupts once per block. At each start
and restart the channel stays masked over B8h bit 0 and is unmasked once the
start settled, after 64 reads of Audio_Base+Ch and two sample periods, as
the fronts do, because the chip loses a byte that comes right after the
start's first DMA request, and the whole sound then plays a byte off
([ESS_EXTENDED.md](ESS_EXTENDED.md#a-16-bit-stream-a-byte-off)). A block is
as long as ESS's recording block, 1/16 s, and never more than half the
buffer. ESS's interrupt handler calls the player through the slot for user 1
in `isr_srv_table`, since the player is Audio 1's user 1. The player reads
the DMA position (VxD function 0004), returns the headers that the DMA has
played past with `WOM_DONE`, and copies queued data into the free part of
the ring. A buffer that a program writes while the device is playing goes
into the ring at once, as ESS's write does for Audio 2 (6:2FC1), in pieces
of 2 KB with interrupts off, as far as the ring has room, and the interrupts
copy the rest. Earlier builds went on with what the DMA freed meanwhile, a
few frames a pass at 44.1 kHz, so that `waveOutWrite` came back only once
the whole buffer was in the ring, and a pause the program called next came
that late (esswchk's `p.restart` on the laptop).

The player reads the DMA's count until two readings agree within 32 bytes,
four times at most, and keeps the last (`a1_count`), with ESS's VxD as with
the rebuilt one. A byte that comes between the reads of the count's low and
high byte leaves a reading 256 short, as Linux's driver measured on a fast
channel. Read once, such a reading at an interrupt, followed a moment later
by the program's next write, looked like a wrap of the ring, and the player
then wrote a ring's worth over data that hadn't played.

When the program runs out of data, the player writes silence and lets the
DMA run on. Stopping the DMA would take DSP commands, and ESS's driver never
sends those at interrupt time. New data then goes in 1/128 s ahead of the
DMA, and the position that the program reads doesn't count the silence.
`WODM_GETPOS` reports the position in bytes, or in samples for any other
time format, as ESS's device 0 does. It counts what the DMA has taken, so a
buffer comes back once it has been played rather than once it has been
copied. The chip takes its bytes up to a FIFO, 256 bytes, before the DAC
plays them, so the last buffer queued comes back only once the DMA is 256
bytes past its end, and a program that closes the device at its last
`WOM_DONE` cuts nothing. Without the wait, the close cut up to 32 ms at 8
kHz, as Linux's driver measured. ESS's own player waits as well: it stops at
the interrupt that ends the block holding the data's end (1:1782). A buffer
that another follows comes back once the DMA has taken its end, so a program
that streams gets it back as soon as before.

The player supports loops (`WHDR_BEGINLOOP`, `WHDR_ENDLOOP` and `dwLoops`)
and `WODM_BREAKLOOP`, as well as pause (B8h bit 0), restart and reset.
`waveOutSetVolume` on device 1 sets mixer register 14h, the Audio 1 play
volume, with 4 bits for each side. ESS's driver writes "Telegaming Vol" to
the same register at enable and resume, and Windows' mixer doesn't show it.

While the device is open, the D3h that ESS's code sends at every Audio 2
start goes through `a1_d3_gate`, which leaves it out, so the Audio 1 DAC
stays on. When the program closes the device, the player stops the DMA,
sends D3h and releases the DSP. Mixer register 71h bit 2 stays as
`Audio1Filter` says.

The player also handles the driver's power events. On an APM resume, ESS's
resume path (3:4D1B) calls the player after ESS's wave input, and the player
sets the chip up again and plays on, without what the ring held. At the last
disable, the player's DMA stops together with ESS's recording (3:4E20),
before ESS frees its interrupt handler.

### Limits

* Audio 1 has to be on an 8-bit DMA channel (0, 1 or 3), and the VxD must
  not be in its no-DMA mode. Otherwise `WODM_GETNUMDEVS` stays at 1. For
  dual playback, Audio 2 may use any channel, including the 16-bit channel
  5, because the player programs it as ESS's playback does. On a 16-bit
  channel the 8237 moves a word a cycle and the chip takes its low byte
  ([ESS_EXTENDED.md](ESS_EXTENDED.md)), so Audio 2's ring there is one of
  words, a byte of the sound in each, as ESS's playback copies it (1:1B82),
  and it takes up to half of Audio 2's buffer. Earlier builds wrote the
  bytes as they were, and Audio 2 played every other one, noise, as the
  laptop's DMA 5 did in esswchk's `p.dual44` sounds.
* The CODEC's switched-capacitor filter is bypassed by default (71h bit 2),
  as the Audio 2 DAC's filter is ([The filter of the Audio 1
  CODEC](#the-filter-of-the-audio-1-codec)).
* DirectSound can't start while the player holds the DSP, which is also true
  of ESS's wave output.
* The player sends DSP commands at task time only; its interrupt code moves
  data and reads the DMA position. `waveOutPause`, `waveOutRestart` and
  `waveOutReset` send DSP commands, so a program that calls one of them from
  its WOM_DONE callback, which the multimedia API forbids, sends them at
  interrupt time, where their bytes can mix with a command that a task is
  sending. ESS's wave output has the same exposure.

## Dual playback

With `DualPlayback=1`, the default, device 1 also accepts a 4-channel
stream. Channels 1 and 2 play on the Audio 1 DAC and channels 3 and 4 on the
Audio 2 DAC, and both DACs run from Audio 1's clock.

To get one clock, the player takes Audio 2 as well, as its user 2, and
clears mixer register 71h bit 1, which makes the Audio 2 DAC run at Audio
1's sample rate and filter clock (DS p.64). Both DACs then convert each
frame at the same tick, but not from the same frame: with the same start,
Linux's driver measured them 1 to 6 frames apart at 44.1 kHz on the laptop
and -15 to +15 at 22,050 Hz, different at each start, so `dualwav.py`'s
delays below hold for one start only. The player turns 4x oversampling off
and sets Audio 2's filter the same way as Audio 1's (`Audio1Filter`). When
the device closes, it sets 71h bit 1 again, and Audio 2 returns to its own
rate.

The two DMAs play rings of the same size and start together. Audio 1 starts
(B8h bit 0) with its channel masked, and once the start settled, with
interrupts off, its channel is unmasked and Audio 2 starts with one write of
78h, its DMA and its FIFO to the DAC at once, as Linux's dual start does.
Audio 1's interrupt refills both rings. A pause stops both DMAs, and a
restart starts both again from where Audio 1's DMA stopped, with the same
start sequence. The frames that the two FIFOs held at the pause, up to 256
bytes in Audio 1's, are not played, and the restart sets the DACs apart
afresh, as any start does.

A program writes the stream to device 1 as 4-channel PCM with 8 or 16 bits,
at 4000 to 49000 Hz. Programs that use the wave mapper, such as Media
Player, get device 1 for such a stream when it is the preferred playback
device (Control Panel > *Multimedia*), and usually also when the first
device is preferred, because the first device refuses 4 channels. Dual
playback is refused while Audio 2 is playing, for wave output or
DirectSound, and while Audio 1 is recording. While it runs, both channels
are busy.

`tools/dualwav.py` makes 4-channel files from a WAV file, or from a tone, a
sweep or noise that it generates.

### What two DACs can do together

The mixer adds the outputs of the two DACs, each after its own volume (14h
and 7Ch). It can neither multiply the signals nor shift their frequencies,
so everything a pair of signals can do comes down to their sum. Each item
below gives a `dualwav.py` mode and, in parentheses, what Audio 1 and Audio
2 play in it, followed by the sum and what the mode is worth hearing for.

* **`same`** (Audio 1 plays x, Audio 2 plays x). The sum is 2x, 6 dB up,
  while the noise of the two DACs adds up to 3 dB more. The mode is worth
  hearing for 3 dB less DAC noise, once both volumes are 6 dB lower.
* **`invert`** (Audio 1 plays x, Audio 2 plays -x). The sum is only what
  differs between the two DACs: level, DC offset, filter and timing. The
  mode is worth hearing for the null test, which you use to line the DACs up
  with `--delay2` and `--gain2` until the tone is quietest.
* **`split`** (Audio 1 plays x + d, Audio 2 plays x - d). The sum is 2x,
  with d (a 2 Hz triangle wave) cancelled. The mode is worth hearing because
  each DAC plays different codes, so their code-by-code errors don't add up
  alike.
* **`half`** (Audio 1 plays x, Audio 2 plays x half a sample later). The sum
  is x through a two-tap filter that falls to zero at half the sample rate.
  The mode is worth hearing for a gentle treble roll-off, as a digital
  filter would give.
* **`hilbert`** (Audio 1 plays x, Audio 2 plays x shifted by 90 degrees).
  The sum is x's spectrum 3 dB up, with every frequency shifted by 45
  degrees. You hear the same sound, since the sum is an all-pass filter. A
  90-degree pair gives a frequency shift only with multipliers, which the
  mixer doesn't have.

Because the two DACs share one clock, their outputs change at the same
instants, so the images above half the sample rate can't cancel each other.
Cancelling them would take a second DAC that changes half a sample period
later, and the chip has no such clock. A pair of signals half a sample apart
filters the samples instead, as any digital filter would.

The two DACs' paths may differ by a fraction of a sample, and their starts
by whole frames that change at every start: 1 to 6 at 44.1 kHz and up to 15
either way at 22,050 Hz under Linux, and in one run of esswchk on the laptop
the player's right 19 to 38 frames ahead of its left at 44.1 kHz, with a
stream a byte off ([ESSWCHK.md](ESSWCHK.md)). So `invert`, `half` and
`hilbert` cancel or shift as designed only for a start that happens to match
the delays. To find the delays of one start, play an `invert` file of a tone
and delay whichever DAC is ahead with `--delay1` or `--delay2`, in steps of
0.25 frame, then adjust `--gain2` in steps of 0.1 dB, keeping the values
that make the tone quietest. A recording of the output
([AUDIO_PIPELINE.md](AUDIO_PIPELINE.md#measuring-the-dac-on-the-card))
measures the null more accurately than listening does.

## The filter of the Audio 1 CODEC

The Audio 1 CODEC has one switched-capacitor filter for both directions.
While the CODEC plays, the filter smooths the DAC's steps on their way to
the mixer (DS p.15). While it records, the filter sits in the ADC's input
path (DS p.25), where it keeps what lies above half the sample rate out of
the recording. Mixer register 71h bit 2 bypasses the filter in either
direction (DS p.64).

ESS's drivers never set bit 2, so the filter is always in use. With
`Audio1Filter=0`, the default, the rebuilt drivers keep it bypassed at all
times, for playback and for recording, as they keep the Audio 2 DAC's filter
bypassed and its 4x oversampling off:
* `build/ES1869.DRV` sets bit 2 with the Audio 2 mode wherever it writes
  71h: right after the mixer reset of every start and resume, at every wave
  output open and playback start, and when the Audio 1 player starts and
  ends dual playback. ESS's recording only changes bit 5 there, so it
  records with the filter bypassed too.
* The extended `ES1869.VXD` sets bit 2 wherever ESS's code writes 71h: when
  a VM takes the DSP, for Windows and for DOS programs alike, and at the
  start of DirectSound's playback. When a DOS program starts a DMA transfer
  on Audio 1's channel, in either direction, the VxD sets bit 2 again in
  case the program reset the mixer.

Without the filter, a recording keeps what lies above half the sample rate,
which then folds back into the audible range. A source with little content
up there, or a high sample rate, keeps that small. `Audio1Filter=1` leaves
the filter in use in all of these places, for playback and recording, as
ESS's drivers do.

## The FM recording device

With `FMRecordDevice=1`, the default, `build/ES1869.DRV` has a second
recording device, "ESS AudioDrive FM Digital (220)", next to ESS's "ESS
AudioDrive Record (220)". It records the FM synthesizer as the chip makes
it, the way esfmrec does. Mixer register 7Fh bit 4 sends the music DAC's
samples to Audio 1's DMA in place of the ADC's, at the music DAC's own rate,
whatever rate Audio 1 is programmed for (DS p.65). The data sheet gives that
rate as 14.31818 MHz / 288 = 49,716 Hz. On the laptop it is the chip's
23.814 MHz master over 480, 49,612.5 Hz: essprobe measured it to 0.1 Hz in
DOS against Audio 1's 44,100 Hz, the master over 540 (`meas.fmrate`), and
esswchk finds the same rate in ESFM's native mode and in the OPL3 mode. In
Windows it reads about 49,605 Hz, because Windows 98's millisecond is 1,193
counts of the PIT, not 1,193.18, and runs 153 ppm fast. The Linux driver's
test, which fits an FM note recorded through the ADC on Audio 1's clock,
finds the same rate once its sign is right. The Linux report's 49,819.5 Hz
had the sign backwards. The data sheet's 49,716 Hz is the master over 479,
one step from either. So a file that says 49,716 Hz plays 3.6 cents sharp,
and one that says 49,820 Hz, as earlier builds wrote, 7.2 cents sharp and
0.4 % short. Nothing analog is involved, so the volume settings don't change
what is recorded.

The device therefore accepts a single format, 16-bit stereo PCM at 49,613
Hz, or at 49,716 or 49,820 Hz as earlier builds did, and its capabilities
list no standard format. A program that lets you type in the sample rate can
record from it, but one that offers only the standard rates can't, because
the device refuses them.

Under the new device, the driver opens ESS's recording device 0 at 48,000
Hz, with copies of the program's WAVEOPENDESC and format that give that
rate, and passes every later message on to ESS's code. The two recording
devices share Audio 1, so each refuses the other while it records, and the
Audio 1 player refuses to open during either recording. While the FM device
records, the driver does three more things:
* Before ESS's code starts the DMA, it sets mixer register 7Fh bit 4 and
  clears bit 0, so that the music DAC is FM's and the first samples are
  already the FM's. When the recording stops, it puts both bits back as they
  were. If a MIDI program opened or closed the FM driver in the meantime,
  bit 0 follows what ESS's driver would have set.
* ESS's driver gives the music DAC to I2S when the device is enabled
  (3:4BDD), when a MIDI program closes the FM driver (5:206D) and when the
  MPU-401 notification lets it go (3:4FD8). The writes go through
  `es_fm_dac`, which keeps the DAC on FM until the recording stops, while
  ESS's code does the rest of its work there as before. With `FMKeepsDAC`
  the DAC stays FM's there anyway unless I2S data came in
  ([DRIVER_CONFIG.md](DRIVER_CONFIG.md#62-es1869drv)).
* It turns ESS's DC drift removal off (bit 0 of the device's flags at 2Ah),
  because it would subtract the first block's average from every sample, and
  it puts the setting back when the device closes.

A DOS program takes the DSP, and so Audio 1, with its first Sound Blaster
access, and keeps it until it ends. So before ESS's open, the device asks
the extended ES1869.VXD to take the DSP from such a program (function 040D,
`RecordTakesDSP`), and the program goes on with a silent virtual Sound
Blaster while its FM music records
([VXD_INTERNALS.md](VXD_INTERNALS.md#a-recording-takes-the-dsp)). ESS's VxD
doesn't have the function, and ESS's open then refuses with
`MMSYSERR_ALLOCATED`, as before.

An APM resume resets the mixer, so the driver sets 7Fh again once ESS's
recording has resumed, and the last disable puts 7Fh back as the recording
found it. The code is in
[`src/es1869/fmwave.asm`](../src/es1869/fmwave.asm), which handles the
wave-in messages, and [`src/es1869/fmdac.asm`](../src/es1869/fmdac.asm),
which handles 7Fh. With `FMRecordDevice=0`, the device is gone, and the
driver answers every wave-in message as ESS's driver does.

essctl's *Device information* page says "Audio 1: records the FM digitally"
while the device records.

## Programming the Audio 1 DAC

The list gives the data sheet's steps for playing sound on Audio 1 (DS
p.48-49), and shows where drivers that have been tested in the field differ
from them. For each step, the item says what the data sheet calls for, then
what Linux's `es18xx` driver (playback2) does, and then what
`build/ES1869.DRV` does.

* **Reset.** The data sheet calls for Audio_Base+6 = 3, which also zeroes
  7Ch (p.51). Linux resets only the FIFO (+6 = 2, then 0).
  `build/ES1869.DRV` also resets only the FIFO, because a full reset would
  silence Audio 2.
* **Direction.** The data sheet calls for B8h bit 3 = 0 (DAC) and bit 2 = 1
  (auto-initialize). Linux writes B8h = 05h at the start. `build/ES1869.DRV`
  sets B8h bits 3:0 to 0100b, then bit 0, and like Linux unmasks the DMA
  channel only after the start settled.
* **Channels.** The data sheet calls for A8h bits 1:0 = 10 for mono or 01
  for stereo. Linux does the same. `build/ES1869.DRV` does the same with a
  read-modify-write.
* **Transfers.** The data sheet calls for B9h = 00 for single transfers, or
  01 or 11 for demand transfers. Linux writes B9h = 2, once at
  initialization. `build/ES1869.DRV` sets B9h as ESS's recording does, to
  02h unless "Single Mode DMA" is set.
* **Rate and filter.** The data sheet calls for writing A1h and A2h. Linux
  does the same. `build/ES1869.DRV` uses ESS's rate routine (6:1FF4) with
  its playback filter table.
* **Format.** The data sheet's Table 16 calls for B6h = 80h and B7h bit 5
  clear for signed samples. Linux uses B6h = 00h and B7h bit 5 set for
  signed samples. `build/ES1869.DRV` does as Linux does, which matches ESS's
  recording (B7h bit 5 set for 16-bit).
* **Interrupt and DRQ.** The data sheet calls for setting bits 6 and 4 of
  B1h and B2h. Linux writes 50h to them at initialization.
  `build/ES1869.DRV` ORs them with 50h, as ESS's recording does.
* **Mixer input.** The data sheet calls for D1h 100 ms after the start and
  D3h 25 ms after the stop. Linux sends D1h once at initialization.
  `build/ES1869.DRV` sends D1h at the open and D3h at the close.
* **Stop.** The data sheet calls for clearing B8h bit 0. Linux writes B8h =
  00h. `build/ES1869.DRV` clears B8h bits 3:0, masks the channel and resets
  the FIFO.

The signed and unsigned columns of the data sheet's Table 16 are the wrong
way round. Windows' 8-bit samples are unsigned and its 16-bit samples are
signed, so 8-bit playback takes B6h = 80h and B7h = 51h, then D0h (mono) or
98h (stereo), and 16-bit playback takes B6h = 00h and B7h = 71h, then F4h
(mono) or BCh (stereo).
