# The 3-D effect (Spatializer)

This page describes what the ES1869's 3-D effect is, where its registers
come from, what the undocumented ones do, how its processor works and why it
has no delay line. [S3DMEASURE.md](S3DMEASURE.md) describes how
`ess3d measure` and the Linux tools measured it on two cards, and what each
showed.

## In short

The ES1869 has the processor of ESS's ES938 chip built in as its 3-D effect,
which is Spatializer 3-D stereo from Desper Products. The data sheet
documents three controls. Mixer register 50h bit 3 turns the effect on, 50h
bit 2 releases it from reset, and 52h sets its level.

Six more are undocumented: 50h bits 1 and 0, and the registers 54h, 56h, 58h
and 5Ah. ESS's Windows 95 and NT drivers and Linux write 8Fh, 95h, 94h and
80h to 54h-5Ah. ESS's Windows 95 and NT drivers also set 50h bit 0 from a
setting called *3D Limit*, and NetBSD calls 50h bit 1 *MONO*.

`ess3d measure` measured them on a card ([What one card
showed](S3DMEASURE.md#what-one-card-showed)):
* The effect adds to the S, the difference of the two channels, a band-pass
  copy of it, up to about +17 dB at 450 Hz, and leaves the M, their sum, as
  it is. The band-pass has a zero at 0 Hz and two poles near 380 and 540 Hz.
  52h sets this boost in steps of 0.75 dB and leaves its shape as it is.
* 50h bit 1, the effect monitor, makes the S from the M through about the
  same band-pass and drops the program's own S, so the side out is the
  effect's output alone: with it on you hear what the level, the band-pass
  and the limit do, and can set them up by ear. It changes the M too, by up
  to 1.3 dB.
* 50h bit 0, the limit, holds the S out under a level, 5.5 dB over the M
  with ESS's values and an M at -24 dBFS. It moves the boost down and up at
  fixed rates in dB a second, 51.7 down and 5.17 up with ESS's values, so it
  follows the program over a few seconds. It follows the S out and the M
  through high-passes near 450 Hz, so it hardly acts on bass, and allows
  less S where the M is mostly bass.
* With the limit off, 54h-5Ah change nothing. With it on, they are its
  settings. 54h and 56h each set a level of the S out: the register's value,
  00h to FFh, over 91 times the M, plus a fixed part that 5Ah sets. The
  boost falls while the S out is over both levels, and rises while it is
  under 54h's. The fixed part lets quiet sound keep more width: with ESS's
  values, an M under about -49 dBFS gets the full boost. The low four bits
  of 58h set how fast the boost falls, and its high four bits how much
  slower it rises.

A second card, the Armada's, measured through a VX Pocket, showed more ([How
the processor works](#how-the-processor-works)):
* Mixer register 5Eh reads the effect's gain back live: an 8-bit counter in
  steps of 0.1875 dB, whose full value is 4 times 52h. It steps on a clock
  of 22.05 kHz that 5Ch bit 7 shows, at most 1378 steps a second, so a
  change of 52h glides at 258 dB a second, and every rate of the limit is
  that one divided by 58h.
* Every write acts at once. A reset, or turning the effect on, starts the
  gain from 0 and fades the effect in, over 183 ms without the limit.
* With music, the middle (bass, drums, vocal) never changes; the limit's two
  levels decide when the wide instruments get the boost, and with both low
  it follows the vocal, the M above 450 Hz.
* With 5Ch bit 5 set, 5Eh reads the processor's output itself instead of the
  counter: its left and right as the limit's own converter samples them,
  22049.5 times a second, which ess3d's panel shows on a goniometer and
  meters and which its AUTO steers from.
* A fit of every measurement of this card puts the band-pass's poles at 333
  and 600 Hz, in a continuous filter that lags its input by 5 us, and finds
  the attenuator made of eight sections, flat in frequency, that the
  counter's bits switch. Nothing in the path holds the sound longer, so the
  effect has no delay line, and no echo or reverberation of its own ([No
  delay line](#no-delay-line)).

essctl, `ess3d` and the tray panel can set every one of these registers.
essctl and the panel show each value with what it does, from the card's
measurements: 52h as the boost's peak in dB, 54h and 56h as the limit's rise
and fall levels against the M, the two halves of 58h as its rise and fall
speeds in dB a second, and 5Ah as its fixed level in dBFS. The fixed level
is in dBFS of the tones that ess3d plays, with the mixer as it measures.
`ess3d`, the panel, the catalog and the measurement call 50h bit 1 the
*monitor*, for what the measurements show it does; NetBSD calls it MONO, the
Solo-1's data sheet describes a mode for a mono input, and earlier versions
of ess3d called it *mono* and *model*, which its commands still take. They
keep ESS's name for bit 0, the *limit*. The measurements are the authority
here, then Desper's patent, and the data sheets and the drivers outside this
repository last, since they cover only part of the processor.

## Where it comes from

The ES1869 data sheet describes the effect as follows ([DS
p.25](datasheet)): "The ES1869 incorporates an embedded Spatializer VBX
stereo audio processor provided by Desper Products, Inc., a subsidiary of
Spatializer Audio Laboratories, Inc. It is positioned between the output of
the playback mixer and the master volume controls and it produces a wider
perceived stereo effect." The same page goes on: "The 3-D effect is enabled
by register 50h bit 3. The amount of effect is controlled by directly
programming 3-D Level register 52h." In register 50h, bit 3 enables the
effect, bit 2 releases it from reset, and bits 7:4, 1 and 0 are "Reserved.
Always write 0." (DS p.62). Pin 42, CAP3D, is a "Bypass capacitor to analog
ground for 3-D effects" (DS p.6), and record source 7 of mixer register 1Ch
records the output of the 3-D effect, before the master volume (DS p.59).

The ES1868 has no 3-D effect, and its data sheet (72 pages) has no mixer
registers between 4Eh and 64h.

The ES938 is ESS's separate "3-D Audio Effects Processor" for cards of the
ES1868 era, and it also has bass and treble controls (ES938 data sheet
SAM0054-090497, 1997). The host programs it with MIDI System Exclusive
messages sent out of the MPU-401 port, in the form `F0 00 00 7B
7F <register> <data> [<register> <data> ...] F7`. 00 00 7Bh is ESS's MIDI
ID, and the command 7Fh writes registers while 7Eh reads them.

ESS's drivers show that the ES1869 and ES1879 have the ES938's 3-D processor
built in. The Windows 95 setting that turns on the ES1869's own 3-D effect
is called *Enable ES938* ([DRIVER_CONFIG.md](DRIVER_CONFIG.md)), and ESS's
NT 4.0 driver marks `3D-Limit` and `SpatializerEnable` as "1869 1879" in its
CONFIG.INI. Linux, too, gives the Spatializer to the ES1869 and ES1879 only,
and its Solo-1 driver (ES1938, ES1946, ES1969) writes the same four
registers.

## The ES938's registers

Each item gives a register's number and its name in the data sheet, its
reset value in parentheses where the data sheet gives one, and then its
bits.

* **Register 0, Miscellaneous Control** (reset value 49h). Bit 6 is 1. Bits
  5:4 set the tone input level to 0, -3, -6 or -9 dB. Bits 3:2 are the noise
  gate, which "must be NG0=0, NG1=1", and bits 1:0 "must be" 01b.
* **Register 1, Tone Control** (reset value 33h). Bits 6:4 set the treble
  and bits 2:0 the bass, from -9 to +12 dB in 3 dB steps.
* **Registers 2, 3 and 4, Reserved (Write 0).**
* **Register 5, Spatializer Effect Limit/Mode.** Bits 6:1 are SPC5-SPC0, the
  space control, and bit 0 is R. The data sheet gives the values "00h: no
  effect, 47h: minimum effect level, 5Bh: medium effect level, 67h: maximum
  effect level".
* **Register 6, Spatializer Processor Enable** (reset value 00h). Bits 1:0
  are 02h for disabled and 03h for enabled.
* **Register 7, Power Control** (reset value 0Eh). Bit 2 enables pull-ups
  when powered down. Bit 1 is the output enable, with 0 for bypass. Bit 0
  powers down.

The ES938's SPEN pin "enables spatialization effect at current limit level
(limit level is set to maximum by reset)", so the ES938 calls the amount of
effect its *limit*. Its pins INT1 and INT2 take 4.7 uF capacitors, and FO
and FI connect through an external network of resistors and capacitors. The
ES1869 has a single pin for the 3-D effect, CAP3D.

## The same controls on the ES1869

ESS's NT 4.0 driver (AUDDRIVE.SYS, 1997) drives both chips from the same
code. For each control, it either sends the ES938 a SysEx message or writes
the ES1869's register. Each item names a control and says what the driver
writes to the ES938 and then to the ES1869.

* **3-D on and off.** The driver sets the ES938's register 6 to 03h or 02h,
  and the ES1869's 50h to 0Ch or 04h, keeping bit 0.
* **3-D level**, where h is the slider's high byte. The driver sets the
  ES938's register 5 to (h OR 2) / 2, so SPC5-SPC0 come from h and R is
  always 1. It sets the ES1869's 52h to h / 4.
* **At start, with SpatializerEnable.** The driver sets the ES938's register
  0 to 49h, registers 2, 3 and 4 to 00h, and register 7 to 0Eh. It sets the
  ES1869's 54h to 8Fh, 56h to 95h, 58h to 94h and 5Ah to 80h.
* **At start.** The driver sets the ES1869's 50h to 3D-Limit (1 or 0), so
  3-D is off and held in reset.
* **Treble and bass.** The driver sets the ES938's register 1, and nothing
  on the ES1869, because the ES1869 has no tone control.

The ES1869's 52h bits 5:0 are therefore the ES938's SPC5-SPC0, and 50h bits
3:2 do the job of the ES938's register 6 bits 1:0.

At start, the driver gives the ES938's registers 0, 2, 3, 4 and 7 their
reset values, which are fixed settings such as the noise gate bits that
"must be" set one way. It writes the ES1869's 54h-5Ah at the same place in
the same code, so these registers are most likely fixed settings of the same
kind for the built-in processor.

## What each driver writes

Each item names a driver and says what it writes to 50h, to 52h and to
54h-5Ah.

* **ES1869.DRV 4.04, Windows 95** (3:48AC), only with *Enable ES938*. It
  writes 00h to 50h, then 0Ch, then bit 0 from *3D Limit*. It writes 3Fh to
  52h, then the mixer's 3-D level, and 8Fh, 95h, 94h and 80h to 54h-5Ah.
* **AUDDRIVE.SYS, NT 4.0.** It writes 3D-Limit alone to 50h, then 0Ch or
  04h, keeping bit 0, and the 3-D level to 52h. With SpatializerEnable, it
  writes 8Fh, 95h, 94h and 80h to 54h-5Ah.
* **ESS.SYS, Windows 98 WDM** (`InitSpatializer`). It writes 0Ch to 50h and
  the 3-D level to 52h, and it never writes 54h-5Ah.
* **Linux es18xx.c and es1938.c.** To turn the effect on, they write 08h and
  then 0Ch to 50h, and to turn it off, 00h and then 04h (a reset pulse each
  time). They write the 3-D level to 52h, and 8Fh, 95h, 94h and 80h to
  54h-5Ah, to "Set spatializer parameters to recommended values".
* **NetBSD ess.c.** For 50h, it names 04h RESET, 08h ENABLE and 02h MONO,
  and clears MONO with ENABLE. It writes the 3-D level to 52h and never
  writes 54h-5Ah. NetBSD's Solo-1 driver, eso.c, has the same two controls.
* **ESS's Solo-1 WDM driver** (ES1969.SYS, as a reconstruction from its
  binary shows it). Its header calls 50h the "Spatializer enable and mode
  control" register. It writes 00h and then 04h to 50h and the level to 52h
  at start, and 0Ch or 04h for its *3D Effect Enable* switch. It never
  writes 54h-5Ah.
* **Linux esssolo1.c (OSS, Solo-1).** It writes the level to 52h, and 08h or
  00h to 50h, which leaves bit 2 clear, so the effect stays in reset. It
  never writes 54h-5Ah.

ESS's ES1869 drivers for Windows 3.1 (ES1869WN.DRV 4.17.07), NT 4.0 and
Windows 95, in `driver/es1869f`, give the Windows mixer only two of these
controls: *Spatial Enable* and *Spatial Effect*, which Windows 95's driver
calls *3D Effect Enable* and *3D Effect*, that is 50h bit 3 and 52h. Their
OS/2 drivers add *ES938 Controls* (`OS2/INSTALL/ES938.EXE`), a panel for an
ES938 beside the chip, with a *Tone Controls* group of Bass and Treble
sliders and a *Spatializer* group of Off, Min, Mid and Max, the four
settings of the ES938's register 5. ess3d's tray panel follows its layout.

ESS's drivers and Linux write the same four values, and Linux calls them
"recommended values", which suggests that they come from ESS's own
programming notes. A search of drivers, data sheets and patents in 2026
found no source that names 54h-5Ah or 50h bit 0, or says what they do, so
the measurement below is the only evidence. Under ESS's Windows 98 driver,
54h-5Ah keep whatever values the chip powers up with.

## How ESS's drivers program an ES938

ESS's Windows 95 drivers for the ES1868 family program an ES938 beside the
chip: ES1868.DRV 4.03.09 (March 1996) and 4.05.02, with ESSMPU.DRV, whose
code was disassembled for this page (4.05.02's rebuild is byte-identical).
The same code is in their ES688, ES1688, ES1788, ES1878 and ES1888 drivers.
Each item says what the code does.

* **The transport.** Each register goes in a System Exclusive message of its
  own, `F0 00 00 7B 7F rr vv F7`, out of ESSMPU.DRV's MIDI output, and the
  driver never reads a register back. The two drivers find each other
  through a broker in ES1868.VXD, and only when the MPU-401 shares the audio
  interrupt, so on a card whose MPU-401 has an interrupt of its own the
  ES938 is never written.
* **The start.** Once ESSMPU.DRV links, the driver writes register 0 = 49h,
  1 = the tone (33h by default), 2, 3 and 4 = 00h, 5 = the effect level, 6 =
  on or off and 7 = 0Eh. After a resume it sends registers 1, 5 and 6 again.
  Registers 0, 2-4 and 7 keep their reset values and are never written
  again, and turning the effect off writes only register 6.
* **Treble and bass** set register 1 from the mixer's 16-bit values,
  `((treble >> 9) AND 70h) OR ((bass >> 13) AND 7)`: 3 dB steps from -9 to
  +12 dB, 0 dB at the default 7FFFh.
* **The effect level** sets register 5 to `(v >> 10) OR 41h`, 41h to 7Fh in
  32 steps, so SPC5 and R are always 1. The default BFFFh gives 6Fh, above
  the data sheet's "maximum effect level" of 67h. Version 4.03.09 has no
  level control and writes 7Fh.
* **On and off** set register 6 to 03h (01h in 4.03.09) or 00h, where the
  data sheet gives 02h for disabled.
* **Nothing else.** No code sets 50h bit 1, an automatic level, a limit, the
  tone input level or the power-down bit, and the ES938's data sheet names
  no mono mode, AutoSpace or limiter: its "limit" is the effect level. 50h
  bits 1 and 0 and 54h-5Ah therefore exist on the ES1869 only.

If 52h bits 5:0 are SPC5-SPC0, register 5's value X corresponds to 52h = X
/ 2. The data sheet's minimum, medium and maximum, 47h, 5Bh and 67h, are
then 52h = 23h, 2Dh and 33h, and the ES1868 driver's default is 37h.
ES1869.DRV writes 52h = v >> 10, over the whole range 00h-3Fh.

## The Spatializer processor

Desper Products' patent US 5,412,731 (1995) describes the processor that the
ES938 and the ES1869 license. It adds a processed difference signal, left
minus right, back to each channel. The difference signal first goes through
a high-pass filter of "about 18 decibels per octave and a cutoff frequency
of about 300 hertz".

The patent names "Two operating modes: 1-Space) In which the ratio is
constant... 2-AutoSpace) In which the ratio is electrically varied... the
enhancement is held at a constant average regardless of program material."
In AutoSpace, a voltage-controlled amplifier sets the level of the
difference signal. The rectified sum and difference signals drive it through
"filters 132 and 134 which have adjustable rise and fall ballistics".

A comparator turns the enhancement off for mono material, "to avoid
excessive increase in stereo noise", and for that "a threshold ratio is
established between the sum and difference information". The difference
energy is meant never to exceed the sum energy, so the result stays mono
compatible.

A 1996 review of Spatializer's home theater processor in Stereo Review,
found through a search engine, describes a *Double Detect and Protect*
circuit that turns the effect down when the level and the stereo difference
are both high. That circuit is a limiter of the effect.

## No delay line

Desper's patents put a delay in the difference signal's path, and older
patents of the same family a bucket-brigade delay line, so whether the
ES1869 hides a delay network, perhaps with a modulated clock and feedback
for a reverberation, needed an answer. The documents and the measurements
both say that it doesn't.

* US 5,412,731 has one delay in each embodiment's path: "digital delay 96"
  in FIG. 5, set by hand with a knob that "is called 'the dimension
  control'", with no length, clock or modulation given and no line feeding
  it back. Its claims let the 300 Hz high-pass itself be the "delay means",
  and its continuation, US 5,896,456, claims a "frequency-dependent delay
  means ... to produce a phase-shifted signal".
* Joel Cohen's US 4,308,423 (1981) and US 4,355,203 (1982), which ESS's
  ES938 data sheet marks beside Desper's patent, clock a bucket-brigade line
  by hand to delay the difference signal by 0.1 to 1 ms and cancel the
  crosstalk between the speakers, and US 4,355,203 adds a compressor before
  the line and an expander after it. Every line feeds forward. Cohen's US
  4,283,600, which US 5,412,731 cites, builds a concert hall from
  bucket-brigade delays, and in it recirculation "is scrupulously avoided".
* Desper's later filings shrink the delay until a filter replaces it. WO
  94/16538 (1993) makes the delay optional, and its single-chip version has
  only a band-pass and that band-pass's phase delay. WO 98/54927 (1998)
  draws the circuit of the licensed chips: a subtractor, a 500 Hz band-pass
  of internal resistors and external capacitors that "also introduces a
  delay", a VCA, an adder and two RMS detectors, with no delay line and no
  clock. The ES1869's measured block has the same structure, with a second
  pole on the band-pass and a counter in place of the VCA's control voltage.
* The only modulated delay in the family, in US 6,307,941 (Spatializer's
  N-2-2), is a crosstalk-cancelling delay of a DSP algorithm, which ESS
  licensed in 1997, but the ES1869's measured path holds no delay of that
  size.

ESS's data sheets call the 3-D processor an analog subsystem and give the
ES1869 one 0.047 uF capacitor for it (CAP3D) and no memory for audio, and
the ES938's pins match Matsushita's analog AN7395 of the time function for
function. The measurements agree with them. The effect's added response lies
in its first 5 ms, and from there to 600 ms the response stays 60 to 85 dB
down, at the noise. Its group delay of 0.35 ms at 450 Hz is the band-pass's
phase delay, and with the limit off 54h to 5Ah change nothing at any value.
The chip's one clock, its one feedback loop and its one hysteresis all
belong to the limit ([How the processor works](#how-the-processor-works)),
and the processor fed its own output again through the card's converters
rings like an oscillator instead of echoing ([Feedback through the
converters](S3DMEASURE.md#feedback-through-the-converters)). Whether the
band-pass is a continuous-time filter or a switched-capacitor one clocked at
a few hundred kilohertz is still open: the fit's lag of 5 us and the lack of
a zero in the treble fit both, and rule out a path sampled at the 22 kHz
clock.

## What the undocumented bits and registers do

No document describes these bits and registers. Each item gives the evidence
for one of them, what one card showed ([What one card
showed](S3DMEASURE.md#what-one-card-showed)), and what is still open.

* **50h bit 3 without bit 2.** The data sheet's bit 3 turns the effect on
  and bit 2 releases it from reset, and Linux's esssolo1.c writes 08h, which
  leaves the effect on but in reset. On the card, 08h adds 0.4 dB to the S
  up to about 250 Hz, less above, and none over 1.5 kHz, as about 5 percent
  of the S through a low-pass near 550 Hz would. The M and the phases stay
  as they are. This is too little to hear, so in reset the effect is as good
  as off.
* **50h bit 1, the monitor.** NetBSD names it MONO, and ESS's drivers never
  set it. The data sheet of the Solo-1 (ES1938), which has the same
  processor, says that its Spatializer "also has a mode that generates a
  stereo effect given a mono input", and the ES1946's data sheet calls 50h
  the "3-D Enable and Mode" register. Desper's patent has no such mode: its
  processed signal always comes from the difference, and for mono material
  it turns the enhancement off. On the card, the bit makes the S out of the
  M, through nearly the same band-pass as the boost and about 3 dB lower,
  and drops the program's own S to between -24 and -44 dB. It also changes
  the M by up to 1.3 dB, and the phase of its S against the M runs the other
  way from the boost's ([The chirp plan](S3DMEASURE.md#the-chirp-plan)). So
  the side out is the effect's output alone, made from the mid, in place of
  the program's stereo: the effect's monitor, where the level, the band-pass
  and the limit can be heard on their own and set up, and none of 54h-5Ah
  changes it without the limit. With the limit on as well, the limit holds
  this S down too, and the M around 400 Hz drops by up to 9 dB with it, so
  in this mode part of the M also comes through the processed path. The
  limit then sees the processed mid instead of the processed side, so it
  acts differently than with the monitor off, while the level, the band-pass
  and the rates are the same.
* **50h bit 0, the limit.** It holds ESS's *3D Limit* setting, which is 0 by
  default and applies to the ES1869 and ES1879 only. The ES938 calls the
  amount of effect its *limit*, in register 5 and at its SPEN pin. On the
  card, the bit holds the S out under a level, 5.5 dB over the M with ESS's
  values and an M at -24 dBFS, so a program that is already wide gets less
  boost, and one that is wider still gets none. With S and no M, it turns
  the boost off. Most of the level is a ratio to the M, which is what the
  AutoSpace mode of Desper's patent does: it holds the enhancement at a
  constant ratio to the program. The rest is a fixed level, so quiet sound
  keeps more width than loud. The limit follows the S through a high-pass,
  so it hardly acts on bass: with a fast limit it holds the S at +5.3 to
  +5.6 dB from 1 to 2.5 kHz, at +6.6 dB at 630 Hz, +8.4 at 400 Hz and +11.2
  at 250 Hz, and not at all at 160 Hz and under. It takes the M through a
  high-pass too, near 460 Hz: with the M at 160 Hz instead of 400 Hz, it
  holds the S out 5.1 dB lower, and with the M at 2.5 kHz 3.1 dB higher
  ([The full plan](S3DMEASURE.md#the-full-plan)).
* **58h, the limit's speed.** AutoSpace follows the program through filters
  with "adjustable rise and fall ballistics". On the card, the limit moves
  the boost in a straight line in dB, down while the S is over the level and
  up once it is under, from the moment the S crosses it. Bits 3:0 of 58h, n,
  set the fall, 257.5 / (n + 1) dB a second, and bits 7:4, h, make the rise
  h + 1 times slower. With ESS's 94h, n is 4 and h is 9: the boost falls at
  51.5 dB a second and rises at 5.15, so after a wide passage the effect
  takes about 3 seconds to come back from 14 dB down. With 58h at 00h both
  are 257.5 dB a second, and at FFh 16 and 1. All 14 values of 58h that the
  card was measured with fit these to within 2 percent.
* **54h and 56h, the limit's two levels.** The drivers that write them
  always write 8Fh and 95h, at the place where the ES938 gets its fixed
  settings. On the card, with the limit off, neither changes the effect at
  any frequency, with any bit flipped or at either end, so they don't shape
  its filters. With the limit on, each sets a level of the S out: the
  register's value over 91.2 times the M in, plus 5Ah's fixed part. The
  value is a plain number from 00h to FFh, so 80h puts the level 1.40 times
  the M, +2.9 dB, and FFh +8.9 dB. The boost falls while the S out is over
  both levels, and rises while it is under 54h's, which the rise takes about
  0.5 dB higher. So the boost settles at the higher of the two levels, and
  where 56h's is the higher by more than that, a passage whose S drops to
  between the two leaves the boost where it is. With ESS's values and an M
  at -24 dBFS, 54h's level is +5.2 dB over the M and 56h's +5.5, and the
  boost settles at +5.5. With only two numbers, 91.2 and 5Ah's step, the
  model matches all 134 runs of the card's four measurements to within 0.25
  dB, and 0.07 dB on average:

  | 54h | 56h | 5Ah | M, dBFS | Held, dB over the M | Model |
  |-----|-----|-----|---------|---------------------|-------|
  | 8Fh | 95h | 80h | -24     | +5.5                | +5.5  |
  | 8Fh | 95h | 80h | -36     | +8.4                | +8.3  |
  | 8Fh | 95h | 80h | -42     | +11.1               | +11.0 |
  | 8Fh | 95h | 00h | -24     | +4.1                | +4.3  |
  | 8Fh | 95h | 00h | -36     | +4.2                | +4.3  |
  | 8Fh | 95h | FFh | -24     | +6.4                | +6.5  |
  | FFh | 95h | 00h | -24     | +9.0                | +8.9  |
  | FFh | 95h | 80h | -24     | +9.8                | +9.6  |
  | 80h | 80h | 80h | -24     | +4.4                | +4.3  |
  | 80h | 80h | 80h | -36     | +7.5                | +7.5  |
  | AAh | 80h | 80h | -24     | +6.5                | +6.5  |
  | 9Eh | AAh | 80h | -24     | +6.4                | +6.5  |
  | 0Fh | 15h | 80h | -24     | -6.6                | -6.5  |
  | 3Fh | 3Fh | 80h | -24     | -0.6                | -0.6  |

* **5Ah, the fixed part.** It adds the same fixed level to both levels, in
  proportion to its value: none at 00h, where the levels are ratios to the M
  alone, and about -36.5 dBFS of the tones that ess3d plays at 80h. With
  ESS's values, the fixed part adds 1.2 dB to the level with an M at -24
  dBFS and 4.0 dB at -36, and under about -49 dBFS the boost keeps its full
  gain even at 0 dB S/M.
* **Bit 7.** Bit 7 of 54h and 56h is only the top bit of the value, though
  clearing it looked like a mode. Clearing it in 8Fh leaves 0Fh, a level 20
  dB lower. With 54h's clear alone, 54h's level drops to 8 dB under the M,
  so once the limit has held a passage, the boost rises again only after the
  S out drops under that, and a step 12 dB down left it down. With both
  clear, at 0Fh and 15h, the limit holds the S out at -6.6 dB against the M,
  and with both at 00h, 5Ah's fixed part alone is the level, -12.4 dB, which
  turns the boost off even at -12 dB S/M. Bit 7 of 58h is part of its rise.
* **54h, 56h and 58h as one vector.** As signed numbers with bit 7 for plus,
  or as the byte minus 80h, ESS's values are +15, +21 and +20, and 5Ah's 80h
  is 0. The registers aren't signed, though, and don't act as one vector.
  With the limit off, nothing changes whatever the vector. With it on, 54h
  and 56h are two levels of which the higher counts, and 58h is two rates.

## How the processor works

This section puts the patents, the ES938's drivers and the measurements of
two cards together into one picture of the ES1869's processor. Each item
says whether it was measured or is a hypothesis. "One card" is the card of
[What one card showed](S3DMEASURE.md#what-one-card-showed), measured through
record source 7 under Windows 98, and "the Armada's card" the ES1869 of a
Compaq Armada 1500c, measured under Linux through a VX Pocket from its line
output ([The Armada's card](S3DMEASURE.md#the-armadas-card)).

* **The matrix** (measured). The processor works on M = (L + R) / 2 and S =
  (L - R) / 2 and puts L = M + S and R = M - S back together. In stereo it
  leaves the M as it is, within 0.05 dB on both cards.
* **The band-pass** (measured). A copy of the S goes through a band-pass
  with a zero at 0 Hz and two real poles. A fit of all the Armada's takes,
  131 segments that it leaves at their noise floor, puts the poles at 333
  and 600 Hz (Q 0.48), with no zero in the treble, as a continuous filter
  has, and the copy's peak 16.7 dB over the S at 447 Hz with 52h at 3Fh.
  Earlier fits of fewer takes put the poles near 380 and 540 Hz on one card
  and at 368 and 551 Hz on the Armada's, with the same centre, and between
  takes the Q moves by 0.7 percent while the centre and the peak stay.
  Besides the band-pass's own phase, the copy lags the S by 5.3 us. The copy
  is added to the S: the S out is S + g B(S), which the Armada's card
  follows to within 0.4 dB from 20 Hz to 16 kHz. This is the high-pass of
  Desper's patent, with a second pole that keeps the copy out of the treble.
* **The gain** (measured). g is an attenuator that an 8-bit counter sets,
  which mixer register 5Eh reads back (also at 5Fh, DEh and DFh). Its eight
  sections, one for each bit of the counter, take off 0.186, 0.386, 0.756,
  1.518, 3.029, 6.004, 11.969 and 24.672 dB, the same at every frequency, so
  a step of the counter is 0.1875 dB on average but not everywhere: the step
  from 7Fh to 80h is 0.90 dB. The counter's full value is 4 times 52h, so
  each step of 52h is 0.75 dB on average, and at 52h = 3Fh the copy is +16.6
  to +16.8 dB at its peak. The step of 52h from 20h to 1Fh is 1.3 to 1.4 dB,
  because the top section is 0.67 dB larger than the others' sum. The
  counter at 0 leaves the copy about 48 dB under its full gain, about 0.25
  dB of boost at the peak, so the effect is never quite off while it runs.
  5Eh can't be written. Each section adds its own DC offset to the S as it
  switches, which makes the clicks of a fast change, the largest at the step
  from 7Fh to 80h.
* **The clock** (measured). Mixer register 5Ch bit 7 (also 5Dh) toggles at
  22049.5 Hz, half of the 44.1 kHz family's clock, and the counter steps on
  every 16th period of it, 1378.1 times a second at most, which is 258.4 dB
  a second. Every rate of the effect is that one divided. The clock isn't
  locked to the DAC's: on the Armada the DAC ran 254 ppm off the ratio of
  48000 to 22050.
* **Without the limit** (measured). The counter moves to 4 times 52h at
  1378.1 steps a second, up or down, so a change of 52h glides: one step of
  52h takes 2.9 ms, 6 dB about 23 ms and the whole range 183 ms. Every write
  acts at once; nothing needs a reset.
* **The reset** (measured). 50h bit 2 low puts the counter to 0 at once,
  from a pulse of 15 us, and so does the effect off, 50h bit 3 clear, which
  lets the program through at once. Turning the effect on then fades it in
  from 0: in 183 ms without the limit, at the fall rate with it (0.92 s with
  ESS's 94h).
* **The limit** (measured). With 50h bit 0 set, two comparators watch the S
  out against two levels, each 54h's or 56h's value over 91.2 times the M,
  plus 5Ah's fixed part. The counter falls while the S out is over both
  levels, at 1378.1 / (n + 1) steps a second where n is 58h bits 3:0, and
  rises while it is under 54h's level made 0.5 dB higher, h + 1 times slower
  where h is 58h bits 7:4. All ten values of 58h measured on the Armada's
  card fit these to within 0.5 percent. Between the two levels the counter
  holds. The comparators work on the processor's output as its own converter
  samples it at the clock's rate, the words that 5Eh reads with 5Ch bit 5
  set, because holding those words with 5Ch bit 6 holds the limit's input
  too. The S out and the M reach the comparators through high-passes near
  420 and 460 Hz and envelopes of a few milliseconds, so the bass hardly
  moves the limit, and a short drum hit is over before the slow rise can
  follow it.
* **The limit's speeds, an attack and a release** (measured). 58h sets the
  limit's two speeds as a compressor sets its attack and release, except
  that the release is no speed of its own. The counter's clock, 22049.5 Hz
  over 16, allows at most 1378.1 steps a second. The fall, the attack,
  divides those by n + 1, and the rise, the release, divides the fall's
  steps again by h + 1, so the counter rises once in every (n + 1)(h + 1) of
  the clock's ticks: 258.4 / (n + 1) dB a second down, and 258.4 / ((n + 1)
  (h + 1)) dB a second up. The high bits therefore set a ratio, a release 1
  to 16 times slower than the attack, and the low bits move both speeds
  together. From 94h to 9Ch, n goes from 4 to 12, the fall slows from 51.7
  to 19.9 dB a second and the rise from 5.17 to 1.99, while their ratio
  stays 10 to 1. Settings with the same (n + 1)(h + 1) rise at the same
  speed whatever they fall at: 94h and 49h both rise at 5.17 dB a second,
  though one falls at 51.7 and the other at 25.8. Both ramps are straight
  lines in dB. The release starts with the first step after the S out drops
  under the rise level, with no hold time, and the attack 5 to 10 ms after
  it rises over the fall level, because the envelopes that the comparators
  see are late. That lateness makes a fast attack overshoot: at n = 0 the
  counter falls 1.3 dB under the level it then holds, and creeps back up at
  the release. After a reset with the limit on, the effect fades in at the
  attack, never at the release. A lowered 52h glides down at the full speed
  even with the limit on, and a write of 52h, even of the value it holds, or
  a reset ends a release, so that the gain then rises at the attack's speed.
  A new 52h starts on the attack's clock, its first step 1 to n + 2 ticks
  after the write. Session 5 measured all of this through the VX Pocket and
  the counter at once ([The attack and the
  release](S3DMEASURE.md#the-attack-and-the-release)).
* **The monitor** (measured). 50h bit 1 feeds the band-pass with the M
  instead of the S and drops the program's own S, so the S out is the
  processed M alone, +14.3 dB near 500 Hz with 52h = 3Fh. What the takes
  measured of the program's S, 20 to 28 dB under it near the band, is the
  little M that the louder right channel makes of it, boosted by the
  band-pass: the fit keeps only 0.00009 of the S itself. The fit gives M' =
  0.859 M - 0.272 gB(M) and S' = 0.142 M - 0.735 gB(M), with B the same
  band-pass and no all-pass besides, so the band's part goes to the right
  inverted and the rest to the left. Without the limit this is a fixed
  filter, the same over time and over 18 dB of level. With the limit, its
  gain follows the M's level, and the M around 500 Hz drops with it, by up
  to 5.7 dB, so in this mode the processed path reaches the M too.
* **The channels** (measured). The right channel reaches the processor 0.35
  dB louder than the left and leaves it 0.07 dB quieter, so even mono gives
  the effect a little S, 34 dB under the M.
* **The output port** (measured). 5Ch selects what 5Eh reads. With bit 5
  clear it reads the counter, and with bit 5 set the processor's output,
  left and right, inverted, as the converter that feeds the limit samples
  them: each read gives the conversion current at that moment, and the L and
  R words of a sample are 12 to 16 us apart. Bit 6 holds the words and the
  limit's input with them, and bits 4:0 keep what is written but change
  nothing seen ([The output port](S3DMEASURE.md#the-output-port)).
* **The registers** (measured). 50h keeps bits 3:0 and 52h bits 5:0, whose
  others read 0, and 54h to 5Ah keep all eight. An odd register reads as the
  even one under it, and D0h to DFh as 50h to 5Fh. What reads back depends
  only on the last value written, and no value unlocks anything more.
* **The clip** (measured). The processor's output clips softly and
  asymmetrically, its negative swing first, before the master volume: an S
  at 450 Hz with 52h = 3Fh comes within 1 dB of the clip from about -18 dBFS
  at the input.
* **Hypotheses.** The attenuator is most likely a resistor ladder switched
  by the counter, whose top section carries the largest error and the
  largest offset. CAP3D, the ES1869's only pin for the effect, is most
  likely the band-pass's capacitor or the processed path's coupling
  capacitor, since the detectors and the gain run on the clock and need
  none.

## Steering from the output

Desper's patent has two loops around the processor. A fast one keeps the
difference signal from running away, and control circuit 118 steers the
space control slowly, so that the output's difference and sum keep a set
proportion, the round figure of a Lissajous display. The ES1869 has only the
fast one, the limit, whose levels compare the S out with the M within
milliseconds and which never raises the gain over 52h.

ess3d's AUTO adds the slow loop on the host, from the output that 5Eh reads
(`src/s3dstrm.h`). Every frame, a burst read on the processor's clock gives
blocks of 64 samples, whose bins 344 Hz apart give the S out and the M. AUTO
pools a second of the band from 689 Hz to 2.8 kHz, where the band-pass
works, and steers 52h toward TARGET under the user's LEVEL. It divides by
the model's slope of the band's boost at each step of 52h, from under 0.1 dB
a step at the bottom to 0.7 dB at the top, so that its loop runs as fast at
every level, and it adds the boost of the steps that its pools don't hold
yet, so that their lag doesn't make it overshoot. It sets the limit 3 and 4
dB over TARGET with 5Ah at 00h, a pure ratio as in the patent, so the chip
protects within milliseconds while the host steers over seconds.

AUTO also has what neither the patent's chip nor the ES1869 has: a gate on
the program's own width, the S out divided by the model's gain, which takes
the effect from mono program, and a watch on the port's clip. The 12 to 16
us between the port's L and R words make mono read about 23 dB under the M
over the whole band, but 30 dB under it at 689 Hz and 1 kHz, so the gate
decides there. [ESS3D.md](ESS3D.md#steering-the-width-automatically)
describes AUTO for the user, and `src/s3dauto.h` its constants.

## Sources

* The ES1869 data sheet, SAM0023-122898, in [docs/datasheet](datasheet).
* The ES938 data sheet, SAM0054-090497, and the ES1868 data sheet, in
  [docs/datasheet](datasheet).
* The Solo-1 (ES1938) data sheet, SAM0090-012398, and the ES1946 data sheet,
  SAM0219-051998, quoted as a search engine's index shows them. They aren't
  in the repository.
* ESS's drivers: `driver/ES1869.DRV` 4.04, and the ES1868 driver sets for
  Windows 95, 98 and NT 4.0, which aren't in the repository (see
  [RE_NOTES.md](RE_NOTES.md)).
* Linux's `sound/isa/es18xx.c`, `sound/pci/es1938.c` and
  `sound/oss/esssolo1.c`, and NetBSD's `sys/dev/isa/ess.c`, `essreg.h` and
  `sys/dev/pci/eso.c`.
* The reconstruction of ESS's ES1969.SYS at github.com/leecher1337/es1969,
  which is decompiled rather than ESS's own source.
* US patent 5,412,731, Stephen W. Desper, "Automatic stereophonic
  manipulation system and apparatus for image enhancement" (1995), and US
  5,896,456, which has the same description.
