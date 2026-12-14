# ess3d

ess3d controls the 3-D effect of the ESS ES1869 sound chip, the stereo
enhancement that ESS calls the Spatializer. It runs in Windows 98 and in
Linux, and it offers every control the chip has: the switch and the level
that ESS documents, and the limit and the monitor, which this project found
by measuring the chip.

The effect widens a stereo recording by strengthening what differs between
its two channels. Instruments panned toward either speaker seem to come from
beyond it, while voices and instruments in the middle keep their place.

* Switch the effect and set its level from the command line, or from a key.
* Follow the effect from the taskbar, where the tray icon shows whether the
  effect is heard and changes color as the limit holds it back.
* Adjust every setting on one panel, which draws the signal path as it was
  measured and graphs what each setting does while you move it, the same in
  Windows 98 and in Linux.
* Let ess3d steer the width from the effect's own output, as the
  Spatializer's automatic mode did.
* Measure what each setting does to the sound, without a microphone.

This manual is also ess3d's Windows help file, `ESS3D.HLP`, which the tray
icon and the panel open, and its man page in Linux.

---

* [How the effect works](#how-the-effect-works)
* [Installing](#installing)
* [The tray icon](#the-tray-icon)
* [The 3-D panel](#the-3-d-panel)
* [The command line](#the-command-line)
* [Assigning commands to keys](#assigning-commands-to-keys)
* [Measuring the effect](#measuring-the-effect)
* [Running ess3d in Linux](#running-ess3d-in-linux)
* [Files](#files)
* [Troubleshooting](#troubleshooting)

---

## How the effect works

A stereo signal can be described as two parts: the mid, which is what both
channels share, and the side, which is how they differ. The effect forms the
mid and the side from the left and right channels, adds to the side a copy
of the side that a band-pass filter near 450 Hz has shaped, and then forms
left and right again from the mid and the enlarged side. Because only the
side is processed, a sound in the center keeps its place and its level, and
only the width of the stereo image grows.

LEVEL sets how much of the filtered copy is added. The limit keeps a wide
passage from overwhelming the middle. It compares the widened side with the
mid, lowers the copy's gain while the side is too strong, and raises it
again once the passage is over, each at a rate of its own. MONITOR lets you
listen to the effect by itself. With MONITOR on, the filter takes the mid
instead of the side, and the program's own side falls away, so that what you
hear is what the effect adds.

ESS's data sheet describes only the switch and the level. ESS's drivers set
the other registers to fixed values, so everything this manual says about
them was established by measurement. [SPATIALIZER.md](SPATIALIZER.md)
explains how the processor works, and [S3DMEASURE.md](S3DMEASURE.md) how it
was measured.

## Installing

### Installing in Windows 98

ess3d runs in Windows 95 and 98, with ESS's driver or with the rebuilt
`ES1869.VXD` of this project.

1. Copy `ESS3D.EXE`, `ESS3D.HLP`, `ESS3DDD.DLL` and `ESS3DTK.DLL` from the
   `build` folder to a folder of their own, such as `C:\ESSREG`. Keep the
   four together, because ess3d opens its help file and the panel's two
   helpers from its own folder.
2. To have the tray icon at every start of Windows, create a shortcut with
   the command line `C:\ESSREG\ESS3D.EXE tray` in the Start menu's
   *Programs* > *StartUp* folder.

The rebuilt driver lets ess3d read the effect's live gain, which the tray
icon's colors and the panel's REDUCTION display, and it lets the icon follow
the 3-D settings of the Windows mixer. With ESS's driver, ess3d can't reach
the card while a DOS program holds the sound device, and it says so instead
of changing anything. Before you copy a newer `ESS3D.EXE` over the old one,
close the tray icon, as [Troubleshooting](#troubleshooting) explains.

### Installing in Linux

ess3d needs the snd-es1869 driver, and X11 for its window.

1. Build it with `make -C src/lnx`, or with `make -C src/lnx NO_X11=1` for a
   build without X11, which draws on the console's framebuffer alone.
2. Install ess3d and its man page in `/usr/local` with
   `sudo make -C src/lnx install`. This also puts the panel in the desktop's
   menu, as *ES1869 3-D* among the sound programs, with its icon, and
   `sudo make -C src/lnx uninstall` takes it all out again.

## The tray icon

`ess3d tray` places an icon in the taskbar's notification area, next to the
clock. The icon is a small cube, drawn in the colors of Windows 98's bevels:
its top and its front take the color that reports the state of the effect,
its right side is always the gray of the bevel's shadow, and its tooltip
gives the full setting.

| Color        | What it means                                  |
|--------------|------------------------------------------------|
| Silver       | The effect is off, or held in reset.           |
| Green        | The effect is on, and heard.                   |
| Yellow-green | The limit holds the effect down by up to 2 dB. |
| Yellow       | The limit holds it down by up to 4 dB.         |
| Amber        | The limit holds it down by up to 7 dB.         |
| Orange       | The limit holds it down by up to 11 dB.        |
| Red          | The limit holds it down by more than 11 dB.    |

The top is white while the effect is off, and a paler shade of the front
otherwise.

The limit's colors need the rebuilt `ES1869.VXD`, through which ess3d reads
the live gain four times a second while the limit is on.

A left click on the icon opens the 3-D panel, and a second click closes it.
A right click opens the icon's menu:
* *Open panel* opens the panel.
* *Help* opens this manual.
* *Close tray icon* removes the icon and ends ess3d's tray.

A second `ess3d tray` opens or closes the panel of the icon that is already
there, so the same command serves on a key as well. The icon follows ess3d's
commands and essctl's 3-D settings at once. With the rebuilt driver it also
reads the setting every 3 seconds, so that it follows the Windows mixer too.

The tray icon needs Windows 95 or later, because ess3d is a 16-bit program
and reaches the notification area through Windows 95's 32-bit shell.

## The 3-D panel

The panel holds every setting of the effect in a window of 240 by 480
pixels, which ess3d draws itself, so that it looks the same in Windows 98 as
in Linux. Its parts follow the sound through the effect, from the top:
* The signal-flow diagram, which shows the path of the sound through the
  effect as it was measured. The block of the control under the pointer
  lights up.
* The effect bar, with the power button, MONITOR and DEFAULTS.
* The FREQ graph of what the effect does at each frequency, with PEAK, GAIN
  and DELAY below it.
* LEVEL.
* The limit, with its switch, REDUCTION, the LIMIT and TIME graphs, its
  three levels and its two rates.
* The output, read from the chip, with its switch STREAM, the SCOPE
  goniometer, the LEVELS of left and right, CORR, PEAK and WIDTH, and AUTO,
  which steers LEVEL from it, with its state and TARGET.
* The status strip, with TIPS.

The diagram draws the effect as it was measured: the matrix that forms the
mid and the side from left and right, the band-pass that takes the side (or
the mid, with MONITOR), its gain, which LEVEL sets and the limit's loop
moves, the sum, the matrix that forms left and right again, and the
converter that samples the output for the limit and for STREAM. The graphs
show the structure fitted to every measurement of the Armada's card, on a
green phosphor screen, and they follow the sliders as you move them. The
readouts of LEVEL and of the live gain follow the attenuator's eight
measured sections, so a step is 0.75 dB on average but not everywhere. Every
change goes to the chip at once, and the panel then shows the setting as the
chip returned it.

### Working the panel

Each slider has its readout to its left. Click or drag to set it, or turn
the mouse wheel over it, which moves it one step a notch, up as the wheel
turns away from you. The panel answers the keyboard as well:

| Key          | What it does                                   |
|--------------|------------------------------------------------|
| Arrow keys   | Move through the panel's rows, and along a row |
| Left, Right  | On a slider, step it                           |
| PgUp, PgDn   | Move the slider by an eighth of its range      |
| Home, End    | Move the slider to its ends                    |
| Space, Enter | Press the button, or tick the box              |
| F1           | Show the help of the part that has the focus   |
| F1 again     | Open this manual at that part, in Windows      |
| Esc          | Close the panel                                |

The panel also closes when you click somewhere else, or click the tray icon
again.

With TIPS ticked, the help of the part under the pointer appears once the
pointer rests on it. Each block of the diagram has help of its own, with
what it does and its measured values. ess3d keeps TIPS as you leave it, in
`ESS3D.INI` in the Windows folder, or in `~/.config/ess3d.conf` in Linux.

### Setting up the effect

1. Press DEFAULTS for ESS's setting: the effect on, LEVEL at the top and the
   limit off.
2. Play music you know well, with voices and instruments placed across the
   stereo image.
3. Turn MONITOR on, so that you hear only what the effect adds. Move LEVEL
   until the added sound is as strong as you like, then turn MONITOR off
   again.
4. If wide passages now overwhelm the middle, turn the limit on. Lower FALL
   LEVEL until the limit holds them back, which REDUCTION shows, and set
   RISE LEVEL a little below it.
5. Set how fast the limit pulls the width down with FALL RATE, and with RISE
   RATE's ratio how many times more slowly the width returns, as [The
   limit's fall and rise](#the-limits-fall-and-rise) explains. A slow return
   keeps the stereo image steady.
6. Raise FIXED LEVEL to keep more width in quiet passages.

### The limit's fall and rise

The limit moves the effect's gain as a compressor does. FALL RATE is the
speed at which it pulls the gain down once the side out grows too strong, a
compressor's attack, and RISE RATE the speed at which the gain returns once
the side has fallen back, its release. Both move the gain in straight
slopes, measured in dB a second, and the rise begins as soon as the side
drops, without any hold time.

RISE RATE doesn't set a speed of its own. It sets how many times slower the
rise is than the fall, from 1 to 16 times, because the chip derives the
rise's clock by dividing the fall's once more, and its second readout shows
that ratio, from 1:1 to 1:16. Its first readout, under FALL RATE's, shows
the speed that the two give together in dB a second, and it follows either
slider: moving FALL RATE changes both speeds while the ratio stays.
Recordings of the chip's output confirm this: settings that differ in both
halves but give the same rise speed do rise alike.

RISE RATE's speed is only that of the rise after a fall. Every other rise
runs at FALL RATE's speed: the effect fading in after a reset, and the gain
coming back after a write of LEVEL, which ends the slow rise, even when it
writes the value LEVEL already has. AUTO writes LEVEL as it steers, so while
it moves the effect, the gain comes back at FALL RATE's speed.

ESS's setting and three others, as the readouts show them:
* ESS's 94h: FALL RATE at 51.7 dB a second and RISE RATE at 1:10, a rise of
  5.17 dB a second. The limit pulls the effect down 10 dB in 0.2 s and
  brings it back in 1.9 s.
* 49h: half that fall, 25.8 dB a second, at 1:5, which comes to the same
  rise of 5.17 dB a second.
* F0h: the fastest fall, 258 dB a second, at 1:16, for a rise of 16.2 dB a
  second. A fall this fast overshoots by about 1.3 dB, because the limit's
  detector reacts a few milliseconds late.
* 0Fh: the slowest fall, 16.2 dB a second, at 1:1, for a rise just as fast.

`ess3d reg 58 94` sets both at once: the fall in the low digit, and in the
high one the ratio's second number less 1.

### Watching the output

The last section of the panel shows what the processor puts out. The ES1869
samples the 3-D processor's left and right output on the effect's own 22 kHz
clock, for the limit's level detectors, and mixer register 5Eh reads those
samples back while 5Ch bit 5 is set. ess3d reads a burst of them up to 25
times a second while the panel shows. It sets the bit for the burst alone
and clears it after, so the sound never changes, and other programs still
find the effect's gain at 5Eh. STREAM switches the reading off, and ess3d
keeps the switch as you leave it, beside TIPS.

SCOPE is a goniometer, the stereo meter of broadcast and mastering desks.
The mid points up and the side across, so a mono program stands as an
upright line, a wide one spreads into a broad figure, and channels opposed
in phase lay it on its side. Watch it as you move LEVEL: the figure widens
as the effect lifts the side. The trace glows and fades over 0.4 s, and its
gain follows the level, up to 24 dB, which its corner shows.

LEVELS shows each channel's VU level, averaged over 0.3 s, with its peak
held for 1.5 s. The scale is the processor's own: 0 dB is its full scale,
where its output clips, and the top 6 dB light orange as a warning. Where a
full-scale input from the DAC lands on it depends on the mixer's settings, a
few dB below the top. Because the effect adds to the side, the output can
come nearer the clip than the input alone would bring it. CORR shows how
alike left and right are, from +1 for mono through 0 to -1, and WIDTH gives
the side's level against the mid's.

The samples come from the chip's own converter, so they show the processor's
work before the master volume and the line out. They are not studio grade.
The converter runs at 22 kHz and adds noise about 16 dB under the signal,
and each word comes from the sample current as it is read, so a pair whose
left and right words fall either side of a new sample mixes two moments.
Program with much treble then shows as a little haze around the figure and
reads a little wider than it is, while bass and voices draw true.

ess3d works out the meters and draws the figure with the processor's MMX
instructions where it has them, as the Celeron in the Armada does, which MMX
in the scope's corner shows; elsewhere it does the same work without them.

The rebuilt `ES1869.VXD`, from version 1.32, reads each burst itself, one
sample at each tick of the processor's clock, so the samples follow one
another as the processor made them and the scope draws the waveform whole. A
burst of 64 takes it about 3 ms, where a burst read a register at a time
takes 7 ms for twice the samples, scattered. In Windows, `ESS3DTK.DLL` paces
the panel from the multimedia timer, about 20 times a second on the Armada,
where Windows' own timers manage 12. With `DirectDraw=1` in the `[ess3d]`
section of `ESS3D.INI`, `ESS3DDD.DLL` puts the scope on the screen through
DirectDraw, so that the display card copies it. It is off by default,
because on the Armada's display a DirectDraw frame takes 1.9 ms, most of it
in locking the card's memory, where Windows' own graphics copy the scope in
0.7 ms; another card may do better. Without the helpers, ess3d draws and
paces itself through Windows alone, about 12 times a second with the rebuilt
driver and 9 without it. In Linux, the panel reads through the driver's
register hwdep, where writing 5Ch takes the driver's `regs_write` parameter
and root, as for any register without a control, and the status strip says
so when they are missing. In X11 it hands the server its frames through
shared memory where the server allows it.

### Steering the width automatically

AUTO lets ess3d set LEVEL for you, as the Spatializer's own chips did in
their automatic mode. Spatializer's patent for the effect, US 5,412,731,
describes a control loop that holds the side and the mid of the output in a
fixed proportion, so that a narrow recording is widened and a wide one is
left as it is. The ES1869 kept only the fast part of that loop, the limit.
With AUTO on, ess3d supplies the slow part: it reads the processor's output
as STREAM does, measures the side against the mid between 689 Hz and 2.8
kHz, where the effect works, and moves LEVEL until that proportion sits at
TARGET.

The LEVEL you set becomes the ceiling under which AUTO steers. While AUTO
runs, the LEVEL slider and its readout show that ceiling, and the graphs and
the diagram show the level that AUTO has chosen. The readout beside the
switch says what AUTO is doing, and for STEER and HOLD how far the width is
from TARGET:

| State   | What AUTO is doing                                          |
|---------|-------------------------------------------------------------|
| STEER   | Moving the level toward TARGET                              |
| HOLD    | Within 1 dB of TARGET, or as far as the level can go        |
| GATE    | The program is mono, or nearly, and the effect is taken off |
| CLIP    | The output neared its clip, side first: the level backs off |
| LOUD    | The mid alone nears the clip: lower the input instead       |
| LIMIT   | The chip's limit holds the gain, and the level won't rise   |
| QUIET   | Silence: everything holds                                   |
| WAIT    | The first second after a start, or after a switch moved     |
| PAUSED  | The effect is off or in reset, or MONITOR is on             |
| NO PACE | The output can't be read on the processor's clock           |
| OFF     | AUTO is off                                                 |

AUTO narrows the image within about a second and widens it over about four,
at most 8 dB a second of the effect's boost down and 2 dB up, and it holds
anywhere within 1 dB of TARGET, so the image doesn't breathe with the music.
A recording that is already as wide as TARGET needs no effect, and AUTO
holds the level at 00h for it. When the program's own side falls 20 dB under
its mid, AUTO stops widening at once, and if it stays there for 1.5 seconds,
as in a mono recording or a voice alone, the gate closes and takes the
effect off, since widening mono only colors it; once the side rises above
-15 dB for 0.3 seconds, the level returns at the widening speed. In silence
AUTO holds everything and resumes from what it measured last. When the
output comes within 1 dB of its clip with the side ahead of the mid, AUTO
takes 1.5 dB off the level, holds that for 3 seconds and returns it at 1 dB
a second. When the mid alone is that loud, a smaller effect can't help, and
AUTO says LOUD.

As it starts, AUTO switches the limit on for the sudden peaks that a measure
over a second can't catch. It sets RISE LEVEL and FALL LEVEL 3 and 4 dB over
TARGET, FIXED LEVEL to 00h, so that the limit weighs the side against the
mid alone, and the rates to ESS's. If the limit then holds the gain more
than a third of the time, AUTO raises both levels a dB at a time, up to 7 dB
over TARGET, and lowers them again while it holds less than a tenth of the
time. The chip's levels reach about 9 dB over the mid, so above a TARGET of
+5 dB the limit stays at its highest.

AUTO takes every change it didn't make as yours. A LEVEL set in the panel,
in the Windows mixer or in alsamixer becomes the new ceiling, a change to
the limit's switch, levels or rates leaves the limit to you from then on,
and MONITOR or the effect switched off pause AUTO. In Windows, `ess3d up`,
`ess3d level 40` and the other level commands move the ceiling through the
tray while AUTO runs, and the setting box shows the ceiling. Switched off,
AUTO gives LEVEL and the limit back as you had them.

TARGET is measured in the effect's band, where the bass doesn't count.
WIDTH, below the scope, reads the whole band, which mono bass pulls lower,
so the two seldom agree.

AUTO runs as long as ess3d does, the tray in Windows or the panel in Linux,
whether the panel shows or not: hidden, it reads a burst ten times a second
and weighs two seconds of them. ess3d keeps AUTO and TARGET as you leave
them, beside TIPS. AUTO needs the output read on the processor's clock: in
Windows the rebuilt `ES1869.VXD` from version 1.32, and in Linux the
driver's burst call, or the register hwdep with the driver's `regs_write`
and root, through which ess3d paces the reads itself. While AUTO has the
chip changed, ess3d keeps your setting in `ESS3DA.RST` next to `ESS3D.EXE`,
or in `~/.config/ess3d.auto`, and gives it back as it ends, also when
Windows shuts down. If ess3d is ended by force, the next ess3d puts the
setting back.

To set it up:
1. Set the effect up as [Setting up the effect](#setting-up-the-effect)
   describes, with LEVEL at the most width you would ever want, and MONITOR
   off.
2. Switch AUTO on, and play music.
3. Choose TARGET by ear. At 0 dB, the default, side and mid come out alike
   in the effect's band, the round figure on the scope that the patent aims
   for; lower settles the sound nearer the speakers, and higher spreads it.
4. Watch the state: HOLD most of the time, STEER as the music changes, and
   GATE on mono program.

### The parts of the panel

Each part of the panel has help of its own, which appears in a bubble as
[Working the panel](#working-the-panel) describes. The texts follow in the
panel's order from the top, with the blocks of the diagram beneath it.

* *SIGNAL FLOW*: Traces the sound through the effect as it was measured.
  Left and right become the mid and the side, a band-passed copy of the side
  is added back at a gain that LEVEL sets and the limit moves, and the mid
  and the new side become left and right again. Rest the pointer on a block
  to learn what it does. The block of the control under the pointer lights
  up, and a dim block is out of use, as LIMIT is while the limit is off. In
  bypass the whole path dims, and the orange line carries the sound around
  it untouched. Its blocks, in the order the signal meets them:
  * *M/S MATRIX*: Forms the mid and the side from left and right: M = (L +
    R) / 2, what the two speakers share, and S = (L - R) / 2, how they
    differ. Each takes both inputs, and the minus marks the one subtracted.
    Only the side is processed, and the mid goes on to the L/R matrix
    untouched. The right input comes in 0.35 dB louder than the left, which
    gives even mono a little side, 34 dB under the mid.
  * *MONITOR*: Chooses what the band-pass takes, as MONITOR sets it (50h bit
    1): the side, or the mid with MONITOR on. The input not taken is dotted.
    With the mid, the side out is 0.14 M - 0.74 g B(M), the effect's output
    alone, to listen to while setting the effect up, and the mid out is 0.86
    M - 0.27 g B(M), changed by up to 1.3 dB, and by up to 5.7 dB near 500
    Hz with the limit on. The limit then sees the processed mid and acts
    differently.
  * *SIDE*: Carries the program's own side to the sum, which keeps the
    stereo of the recording as it came. MONITOR cuts it, and it shows
    dotted. The program's side then falls away, all but the little mid that
    the louder right input makes of it, which the band-pass boosts to 20 to
    28 dB under the side near its peak.
  * *BAND-PASS*: This filter is fixed in the chip and continuous. Its two
    real poles lie at 333 and 600 Hz, as a fit of every measurement of the
    Armada's card found them, so it peaks at 447 Hz and passes little bass
    or treble. Its phase, 0.35 ms of delay at the peak, and a lag of 5 us
    are all the delay the effect has: there is no delay line. It is the
    high-pass of Desper's patent with a second pole, and FREQ, PEAK and
    DELAY show it.
  * *LEVEL*: This is the gain of the band-passed copy, an attenuator of
    eight sections that a counter's bits switch, 0.1875 dB a step on
    average, which the chip reads back at 5Eh. Without the limit, the
    counter goes to 4 times LEVEL (52h), the copy +16.7 dB at its peak at
    the top, at 1378 steps a second on the effect's 22049.5 Hz clock, so a
    change glides at 258 dB a second. The limit below moves it down and up.
  * *LIMIT*: This loop moves the gain while the limit is on (50h bit 0). It
    compares the side out with the mid as the A/D samples them, both through
    high-passes near 420 and 460 Hz with envelopes of a few ms, so that
    voices drive it and bass hardly does. Above FALL LEVEL it lowers the
    gain at FALL RATE, below RISE LEVEL it raises it at RISE RATE, and in
    between it holds. While the limit is off, the loop is dim, and the gain
    stays at LEVEL.
  * *SUM*: Adds the band-passed copy to the side: S out = S + g B(S), with g
    the gain and B the band-pass, which follows the measured response within
    0.4 dB from 20 Hz to 16 kHz. With MONITOR on, the processed mid is all
    that remains. Near full scale the output clips softly, its negative
    swing first.
  * *L/R MATRIX*: Forms left and right again from the mid and the side out:
    L = M + S out and R = M - S out. Each output takes both, so what the
    speakers share keeps its place, within 0.05 dB, and only the difference
    between them grows.
  * *A/D*: Samples the effect's output, left and right, 22049.5 times a
    second on the effect's own clock. The limit compares the side out with
    the mid that it forms from these samples, which is why it is drawn on
    them, and 5Eh reads the same samples for STREAM while 5Ch bit 5 is set,
    each word as the converter has it at that moment. 5Ch bit 6 holds them,
    and the limit's input with them.
* *EFFECT*: Switches the 3-D effect on and off (50h bits 3 and 2). Switching
  it on resets the effect, which then fades in over about 0.2 s. While it is
  off, the sound passes through untouched.
* *MONITOR*: Switches the effect monitor (50h bit 1), which feeds the
  band-pass with the mid, L+R, and drops the program's own side by 20 to 28
  dB, so that the side out carries the effect's output alone. Listen with it
  on to hear what LEVEL, the band-pass and the limit do to the sound, and
  tune them. With it off, they act on the program's side again. While it is
  on, the limit sees the processed mid, so it holds the gain differently.
* The *FREQ* graph: Plots what the effect does at each frequency, from a
  model of the chip as measured: the side out against the side in (S>S), or
  against the mid with MONITOR on (M>S), from 50 Hz to 12.8 kHz, at the gain
  the limit holds. The lit area lies between the curve and 0 dB, the level
  that came in. With the limit on, the dashed curve shows the FULL gain, as
  it would be without the limit. The triangle marks the band-pass's peak,
  which PEAK, GAIN and DELAY read out.
* *PEAK*: Shows the frequency at which the band-pass peaks. The filter
  itself is fixed in the chip, and LEVEL sets only how much of it is added.
* *GAIN*: Shows the side channel's gain at the peak, with LEVEL as set,
  before the limit acts.
* *DELAY*: Shows how late the band-passed side emerges at the peak, its
  group delay.
* *LEVEL*: Sets how much of the band-passed side is added to the side (52h,
  the data sheet's 3-D level), from +16.7 dB at the top down in steps of
  0.75 dB on average, as the attenuator's eight sections give them. A change
  glides at 258 dB a second, so it hardly clicks.
* *LIMIT*: Switches the limit (50h bit 0, ESS's 3D Limit), which holds the
  side out under a level set against the mid by lowering the band-passed
  side's gain, and raises the gain again when the side drops. ACTIVE lights
  while it holds the gain down.
* *REDUCTION*: Shows how far the limit holds the gain under LEVEL at this
  moment, as the chip reports it (5Eh, in steps of 0.1875 dB), on a lit bar
  24 dB across. ACTIVE lights while it is above 0.
* The *LIMIT* graph: Plots the limit's levels from the measured model: the
  levels of the side out, against the mid, at which the limit acts, for mid
  levels from -60 to 0 dBFS. Above the FALL line the gain falls, below the
  RISE line it rises, and in the lit band between them it holds. FIXED LEVEL
  lifts both lines where the mid is quiet.
* The *TIME* graph: Plots the limit over time from the measured model: the
  side out against the mid over 4 s, when the program's side drops by 12 dB
  at 1 s, the dashed line. The lit area is the side out. With the limit on,
  the gain first falls (FALL) until the side out is under FALL LEVEL, and
  rises again after the drop (RISE), at the rates set below.
* *FALL LEVEL*: The gain falls while the side out is above this level, which
  is set against the mid (56h).
* *RISE LEVEL*: The gain rises while the side out is below this level, which
  is set against the mid (54h).
* *FIXED LEVEL*: Adds a fixed level, in dBFS, to both of the limit's levels,
  so that quiet passages keep more width (5Ah). At none, the levels follow
  the mid alone.
* *FALL RATE*: Sets how fast the limit lowers the gain while the side out is
  over FALL LEVEL: 258.4 dB a second over n + 1, for n in 58h bits 3 to 0,
  fastest at the left. With the limit on, the effect also fades in at this
  speed after a reset, and RISE RATE is a ratio of it.
* *RISE RATE*: Sets how fast the limit raises the gain again after a fall,
  once the side out is under RISE LEVEL, as a ratio of the fall from 1:1 to
  1:16: the chip derives it from the fall's clock, dividing that by 58h bits
  7 to 4 plus 1. Its readouts show the rise in dB a second, which FALL RATE
  moves too, and the ratio.
* *DEFAULTS*: Puts back ESS's settings: LEVEL at the top, MONITOR off, LIMIT
  off, and the limit's levels and rates as ESS's drivers set them.
* *TIPS*: Shows what a part of the panel does when the pointer rests on it,
  as this bubble does. With TIPS off the help stays hidden, but F1 still
  shows it for the part that has the focus, and in Windows F1 again opens
  the manual there. ess3d remembers the setting.
* *STREAM*: Reads what the processor puts out, as the chip itself sees it:
  mixer register 5Eh, with 5Ch bit 5 set, gives left and right after the
  effect and the limit, before the master volume, on the effect's own 22 kHz
  clock. While the panel shows, ess3d reads a burst of them up to 25 times a
  second and puts 5Ch back after each, so the sound never changes. Switch it
  off to leave the chip alone. ess3d remembers the setting.
* *SCOPE*: Draws the output as a goniometer: the mid points up and the side
  across, with left on the upper left diagonal and right on the upper right
  one. A mono program draws an upright line, a wide one a broad figure, and
  a figure lying on its side has its channels opposed in phase. The trace
  glows and fades over 0.4 s. Its gain follows the level, up to 24 dB, shown
  at the lower right, and MMX at the lower left says the MMX code draws it.
* *LEVELS*: Shows left's and right's levels against the processor's own full
  scale, where its output clips, so that 0 dB is the end of its room and the
  top 6 dB light orange. Each bar is the VU level, an average over 0.3 s,
  and its bright mark the peak, which holds for 1.5 s and then falls at 20
  dB a second. The effect raises the side, so a channel can come nearer the
  clip than the input alone would bring it.
* *CORR*: Shows the correlation of left and right: +1 for mono, 0 for
  unrelated channels and -1 for channels opposed in phase. The effect lowers
  it as it widens the side, and a reading under 0 warns that a mono listener
  loses part of the program.
* *OUT PEAK*: Shows the louder channel's held peak, in dB against the
  processor's own full scale, where its output clips.
* *WIDTH*: Shows the side's level against the mid's, in dB: far under 0 for
  mono, near 0 for unrelated channels, and over 0 where the side outweighs
  the mid. LEVEL and the limit move it.
* *AUTO*: Steers LEVEL by itself, as the Spatializer's own AutoSpace does:
  ess3d measures the output's side against its mid from 689 Hz to 2.8 kHz
  over the last second and moves the effect toward TARGET, under the LEVEL
  you set, which becomes its ceiling. It narrows quickly and widens slowly,
  holds within 1 dB of the target, takes the effect away from mono program,
  rests in silence, backs off near the clip, and switches the limit on a few
  dB over the target for sudden peaks. It runs as long as ess3d does, shown
  or not. Off, LEVEL and the limit come back as they were.
* *STATE*: Shows what AUTO does: STEER while it moves the effect, HOLD
  within 1 dB of the target or where LEVEL can go no further, GATE while
  mono program has the effect taken away, CLIP while it backs off from the
  clip, LOUD when the mid itself nears the clip and the input wants turning
  down, LIMIT while the chip's limit holds the gain, QUIET in silence, WAIT
  for a second after a change, PAUSED while the effect is off or the monitor
  on, and NO PACE when the driver can't read the output on the processor's
  clock.
* *TARGET*: Sets the width AUTO steers toward, from -12 to +12 dB in steps
  of 1 dB: the side's level against the mid's from 689 Hz to 2.8 kHz, where
  the effect works. At 0 dB, the default, side and mid come out alike there,
  the round figure that the patent's AutoSpace aims for; lower keeps the
  sound nearer the speakers, higher spreads it. WIDTH reads the whole band,
  which mono bass pulls lower. The limit follows TARGET, a few dB over it.

## The command line

```
ess3d [options] command [command...]
```

ess3d runs its commands in order, so `ess3d on level 40` switches the effect
on and then sets the level. It shows the new setting for a moment and exits,
which suits a shortcut's key, or keyboard software that runs a command. In
Linux, ess3d without a command opens the panel.

### Commands

| Command                     | What it does                             |
|-----------------------------|------------------------------------------|
| `on`                        | Switch the effect on, and out of reset   |
| `off`                       | Switch the effect off, bypassing it      |
| `toggle`                    | Off if on, on if off or held in reset    |
| `level N`                   | Set the level, 0 to 63, or `N%` of 63    |
| `level +N`, `level -N`      | Step it up or down, stopping at 0 and 63 |
| `up [N]`, `down [N]`        | The same, 4 steps if N is left out       |
| `reset`                     | Reset the effect, keeping its setting    |
| `hold`                      | Hold the effect in reset                 |
| `limit` on, off or toggle   | The limit (mixer 50h bit 0)              |
| `monitor` on, off or toggle | The monitor (mixer 50h bit 1)            |
| `reg XX YY`                 | Set register XX (54 to 5A) to YY, in hex |
| `defaults`                  | Restore ESS's setting                    |
| `show`                      | Show the setting, and change nothing     |
| `tray`                      | Start the tray icon, or open its panel   |
| `exit`                      | Close the tray icon                      |
| `measure [plan]`            | Measure what each setting does           |

`hold` keeps the effect in reset until `on` or `reset` releases it.
`defaults` restores what ESS's driver sets when Windows starts: the effect
on, level 63, the limit off, and 54h to 5Ah at 8Fh, 95h, 94h and 80h. The
limit and monitor bits don't appear in ESS's data sheet, and `monitor` also
answers to its old names, `mono` and `model`. `measure` runs alone on the
command line, and its plan is `quick`, `limit`, `window`, `chirp` or one of
the registers 54, 56, 58 and 5A, as [Measuring the
effect](#measuring-the-effect) describes.

### Options

| Option                  | What it does                               |
|-------------------------|--------------------------------------------|
| `/q`                    | Show no box and no message box             |
| `/t=1500`               | Keep the box up for this many milliseconds |
| `/log=file`             | Append each result to a file, problems too |
| `/out=file`             | Write the measurement's report to a file   |
| `/shot=file.bmp`        | Draw the panel into a BMP file, and end    |
| `/sim`                  | Use a simulated chip instead of the card   |
| `/base=220`, `/cfg=800` | Use these ports if detection fails         |
| `/novxd`                | Reach the chip directly, without the VxD   |

With `/q`, problems go to `ESS3D.LOG` next to `ESS3D.EXE`, or to the `/log=`
file. The measurement's report goes to `ESS3D.TXT` unless `/out=` names
another file. `/base=` and `/cfg=` give the card's Audio_Base and
Config_Base in hex. ess3d reaches the card in the same ways as essctl:
through the register interface of the rebuilt `ES1869.VXD`, directly with
ESS's driver, or from a simulated chip with `/sim`. Together with `/sim`,
`/shot=` draws the panel without the card.

In Linux the options are `--x11` and `--fb`, which choose the panel's
display, `--scale N`, which draws the panel N times as large, `--card NAME`,
for an ALSA card with another name than `ES1869`, `--sim`,
`--shot FILE.bmp`, and `--auto`, which runs AUTO without the panel until it
is interrupted, at the TARGET that `ess3d.conf` keeps, and prints its state
as it changes.

### The setting box

In Windows, ess3d shows the new setting for 1.5 seconds in a small box at
the bottom of the screen. The box stays on top of everything else, yet never
takes the focus from the game or program in front. If the key is pressed
again while the box is up, the same box shows the newer setting, and a click
closes it. Full-screen DirectX games draw over the box, so it may not appear
there, but the setting changes all the same.

A bad command shows a message box with the usage, unless `/q` is given.
Other problems, such as a missing ES1869, appear in the box for 3 seconds
and go to the log, so that no message box waits unseen behind a full-screen
game, and pressing the key again doesn't pile them up.

### Exit codes

| Code | Meaning                                           |
|------|---------------------------------------------------|
| 0    | The command worked.                               |
| 1    | The chip returned other values than were written. |
| 2    | The command failed.                               |
| 3    | The command line was bad.                         |

### Examples

```
ess3d toggle
ess3d up 8
ess3d on level 50%
ess3d limit toggle
ess3d reg 54 A0
```

## Assigning commands to keys

In Windows 98, a desktop shortcut can run an ess3d command from a key:
1. Right-click the desktop and choose *New* > *Shortcut*. Enter the command
   line `C:\ESSREG\ESS3D.EXE toggle`, and name the shortcut `3-D toggle`.
2. Right-click the shortcut and choose *Properties*, then click in *Shortcut
   key* and press a key. Windows combines it with Ctrl+Alt.
3. Make one shortcut for each command, for example `ess3d up` and
   `ess3d down` on two more keys, and `ess3d tray` for the panel.

Windows honors shortcut keys only for shortcuts on the desktop or in the
Start menu. Keyboard software whose keys run programs takes the same command
lines.

The 3-D controls of the Windows mixer write the same registers as ess3d, and
the last write wins. ESS's driver names them *Spatializer Enable* and *3D
Effect*. The mixer doesn't see ess3d's changes, so its controls keep their
own values, and ESS's driver writes its own 3-D setting back each time it is
enabled, which happens when Windows starts and when it resumes from standby.

## Measuring the effect

`ess3d measure` finds out what each setting does to the sound, without a
microphone. It plays test tones on the Audio 2 wave device and records them
on Audio 1 from record source 7, which is the effect's own output before the
master volume, so the speakers play the tones only faintly. The measurement
needs ESS's wave devices, so close any program that plays or records first.

For each setting, ess3d measures how much of a tone in both channels (M) and
of a tone in opposite phase (S) comes out as M and as S, and in which phase,
at 11 frequencies from 100 Hz to 10 kHz. Further runs find the level at
which the limit holds the effect, where panned sounds come out, and how fast
the limit moves, in dB a second. Glides from 50 Hz to 12.8 kHz give the
response and its phase in detail, and step runs show how the limit moves.
The report ends with every property of the effect that the runs reveal.

| Command          | What it runs                                      |
|------------------|---------------------------------------------------|
| `measure`        | The full plan, about 8 minutes                    |
| `measure quick`  | A shorter plan, about 2 minutes                   |
| `measure limit`  | Each bit of 54h to 5Ah, limit on, about 8 minutes |
| `measure window` | The limit's two levels, about 4 minutes           |
| `measure chirp`  | The band-pass, with gliding tones, about 1 minute |
| `measure 58`     | One register, from 00h to FFh                     |

A window shows the progress, and the report goes to `ESS3D.TXT` next to
`ESS3D.EXE`, or to the `/out=` file. ess3d puts the mixer back at the end,
and if the measurement is ended by force, the next ess3d puts it back.
[S3DMEASURE.md](S3DMEASURE.md#measuring-on-the-card) explains the report.

On the first card that this project measured, the band-pass has a zero at 0
Hz and poles near 380 and 540 Hz, and a fit of every measurement of the
Armada's card puts them at 333 and 600 Hz, so it peaks near 450 Hz either
way. 52h sets its gain in steps of 0.75 dB on average, through the eight
sections of an attenuator. The monitor makes the stereo image from the mono
sum. With the limit on, 54h and 56h each set a level of the side out, the
register's value over 91 times the mid, plus a fixed part that 5Ah sets. The
limit lowers the gain while the side out is above both levels and raises it
while the side out is below 54h's, and 58h sets how fast it lowers the gain
and how much more slowly it raises it again. With the limit off, 54h to 5Ah
do nothing.

## Running ess3d in Linux

Without commands, ess3d opens the panel, in an X11 window when `DISPLAY` is
set and on the console's framebuffer otherwise (`--x11`, `--fb`,
`--scale N`). It sets the effect through the driver's ALSA controls, so
other mixers follow its changes, and it reads the live gain through the
driver's register hwdep. STREAM and AUTO read the processor's output through
the driver's burst call where the driver has it, which needs no privileges,
and otherwise through the register hwdep, which takes the driver's
`regs_write` parameter and root. With commands, it runs them as in Windows
(`ess3d on level 40`). `man ess3d` shows this manual.

## Files

| File                   | What it holds                           |
|------------------------|-----------------------------------------|
| `ESS3D.HLP`            | This manual, next to `ESS3D.EXE`        |
| `ESS3DDD.DLL`          | DirectDraw's helper, by `ESS3D.EXE`     |
| `ESS3DTK.DLL`          | The panel's tick, next to `ESS3D.EXE`   |
| `ESS3D.INI`            | The panel's switches, in Windows        |
| `ESS3DA.RST`           | Your setting, while AUTO changes it     |
| `~/.config/ess3d.conf` | The panel's switches, in Linux          |
| `~/.config/ess3d.auto` | Your setting while AUTO runs, in Linux  |
| `ESS3D.LOG`            | Problems with `/q`, next to `ESS3D.EXE` |
| `ESS3D.TXT`            | The measurement's report                |

## Troubleshooting

### Messages

> No ES1869 answered at 220h: use /base=, or /sim to try ess3d without the
> card

ess3d didn't find the chip at its usual ports. If the card was set up by
hand, give its Audio_Base and Config_Base in hex with `/base=` and `/cfg=`,
as Windows' Device Manager shows them, or try ess3d on a simulated chip with
`/sim`.

> ess3d could not reach the ES1869: the audio device is in use by another
> program

With ESS's driver, ess3d can't reach the card while a DOS program holds the
sound device. Close the DOS program, or install the rebuilt `ES1869.VXD`,
which has no such limit.

> Replaced: start ess3d tray again

The panel's status strip says this when `ESS3D.EXE` was replaced while the
tray icon ran. Windows starts every ess3d from the copy that is already
loaded, and not from the new file, so a second `ess3d tray` would still open
the old panel. Close the icon with *Close tray icon* or `ess3d exit` before
you copy a new `ESS3D.EXE` over the old one, and start it again afterwards.

> AUTO: can't write ESS3DA.RST

Before AUTO changes the chip, ess3d keeps your setting in `ESS3DA.RST` next
to `ESS3D.EXE`, so that it can be put back if ess3d is ended by force. When
the file can't be written, on a full disk or in a folder that can't be
written to, AUTO switches itself off and leaves the chip alone. In Linux the
file is `~/.config/ess3d.auto`.

> ess3d: hw:ES1869: no 3-D controls (not snd-es1869?)

In Linux, the ALSA card named `ES1869` has no 3-D controls, because another
driver runs it. Load snd-es1869, or name another card with `--card NAME`.

### Other problems

> AUTO says NO PACE.

AUTO measures only samples read on the processor's clock. In Windows that
takes the rebuilt `ES1869.VXD` from version 1.32. In Linux, without the
driver's burst call, ess3d paces the reads itself, and a busy machine can
make it miss the clock now and then, which shows as a moment of NO PACE.

> The tray icon stays green while the limit holds the effect down.

The limit's colors need the rebuilt `ES1869.VXD`, through which ess3d reads
the live gain.

> The 3-D setting changes back after Windows starts or resumes.

ESS's driver writes its own 3-D setting back when Windows starts and when it
resumes from standby. Run `ess3d defaults`, or a command of your own, from
the StartUp folder.
