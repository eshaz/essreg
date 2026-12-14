# Measuring the 3-D effect

This page describes how `ess3d measure` measures the ES1869's 3-D effect on
the card under Windows 98, what that card showed, and what a second card,
the Armada's, showed under Linux through a VX Pocket.
[SPATIALIZER.md](SPATIALIZER.md) says what the effect is and how its
processor works.

## Measuring on the card

`ess3d measure` plays tones on the Audio 2 wave device and records them on
Audio 1 from record source 7, which is the effect's output before the master
volume (DS p.59), with the record level at 0 dB and the filters of both DACs
on. Run 0 has the effect off, and every other run is given in dB relative to
it, so the DAC, the mixer and the ADC drop out of the values. The last run
has the effect off again, which shows whether the path moved during the
measurement. While it measures, ess3d mutes the mixer's other inputs and
sets the master volume to its lowest step, where the speakers play the tones
only faintly, and it puts both back at the end. Close the programs that play
or record before you start, and end any DOS game with sound.

Each sweep run has a line for each path, with a value for each of 11
frequencies from 100 Hz to 10 kHz:
* **M>M** is a tone that is the same in both channels (M) coming out as M.
* **S>S** is a tone in opposite phase in the two channels (S) coming out as
  S. This is where the effect widens the image.
* **M>S** is S coming out of an M tone, relative to run 0's M>M. The
  monitor's output shows here.
* **S>M** is M coming out of an S tone, relative to run 0's S>S.

Under them come the phases, in degrees. *S>S deg* is the phase that the
effect adds to S against M, measured from the S tone's S and the M tone's M
at the same frequency, so the time at which the recording starts drops out.
A part of the effect whose sign flips turns it by about 180 degrees where
that part is bigger than the sound that passes straight through. *M>S deg*
and *S>M deg* give the phase of a cross path against the direct path of the
same tone.

A dot is a value under the noise floor, and the M>S and S>M lines are left
out where every value is. On the card, the right channel is 0.2 dB higher
than the left between the DAC and the effect, which puts M>S and S>M at
about -38 dB in every run, and the boost raises M>S with it. The summary
leaves out cross paths under -15 dB for that reason.

`ess3d measure` without a plan measures every property of the effect that
this way of measuring shows, in about 8 minutes, and its report ends with a
*properties* section that gives each of them. Its runs:
1. *off*, tones with the effect off, the reference of the tone, ratio, band
   and step runs, and *chirp off*, a glide with the effect off, the
   reference of the glides (chirp runs, below).
2. Glides with ESS's setting, *ess* (50h 0Ch, 52h 3Fh and 54h-5Ah 8Fh, 95h,
   94h and 80h), with 52h at 30h, 20h and 00h, with 50h at 08h, which sets
   bit 3 without bit 2, and with 54h-5Ah all at 00h and all at FFh with the
   limit off.
3. Glides with the monitor (50h bit 1), alone, with 52h at 20h and with
   54h-5Ah at FFh, and the monitor without and with the limit in tones,
   *monitor tones* and *monitor+limit*.
4. *ratio limit*: 400 Hz in M and 1 kHz in S, with the S from -24 to +6 dB
   relative to the M, which shows the level that the limit holds. The
   *boost* line gives the boost's own gain, 0 dB where the limit leaves it
   as it is.
5. *band* and *band L 58=00*: S at each of the 11 frequencies over 400 Hz in
   M, without the limit and with a fast one, which shows the limit's level
   at each frequency.
6. *step* and *step limit*: the 1 kHz S tone steps from -12 to 0 dB relative
   to the M at 0 ms and back after 2 s. The lines give the boost's own gain
   every 20 ms for 500 ms and then every 100 ms, to 1.8 s after the step up
   and 3 s after the step down, with *off* for a boost under -50 dB. The
   other step runs have the limit on: 52h at 30h, the runs of the window
   plan (below), which give the levels and the rise level, 58h at ten values
   from 00h to FFh, and *L floor*, whose levels the S alone is over, so that
   the boost falls as far as the limit lets it.
7. *off again*, a glide.

The glides other than *chirp off*, *ess* and *monitor* get a line for each
third of an octave in the report. The report is bigger than Notepad can
open, so the *Open report* button opens it in WordPad.

`ess3d measure limit` has each bit of 54h-5Ah flipped from ESS's value, and
each of them at 00h and FFh, in step runs with the limit on, with the ratio
runs and the vector runs, in about 8 minutes. It also clears the sign bits
of 54h, 56h and 58h two at a time, puts 54h and 56h at 00h and at 7Fh
together, repeats the step with every tone 12 dB lower (*L -12 dB*), which
shows whether the level is a ratio to the M or a fixed level, and has a band
run with a fast limit, which shows the level at each frequency. Its report
is bigger than Notepad can open, so the *Open report* button opens it in
WordPad.

`ess3d measure window` tests the two levels in about 4 minutes, with step
runs that have the limit on:
* ESS's values with every tone 6, 12 and 18 dB lower (*L -6 dB* to *L -18
  dB*), which shows the fixed part.
* 5Ah at 00h, 40h and 7Fh, and at 00h with every tone 12 dB lower, and 54h
  at FFh with 5Ah at 00h.
* 54h at AFh, and 54h and 56h at 80h, each at two levels of the M.
* 54h and 56h both at AAh, and each alone at AAh with the other at 80h,
  which hold the same level, since the higher one counts.
* The runs named W3, W6 and W18, which step the S back to 3, 6 or 18 dB
  under the M instead of 12. With ESS's values, and with 54h's level over
  56h's, the boost rises back to where it was held. With 56h's level well
  over 54h's, it stays where it was, unless the S drops under 54h's level,
  and then it rises to that, which shows the rise level.
* *L M 160 Hz* and *L M 2.5 kHz*, with the M tone at another frequency than
  400 Hz, which show whether the limit compares the S with the M as it is or
  through a filter.
* 54h and 56h at 7Fh and 00h, at 00h and 7Fh, and at 3Fh each.

`ess3d measure chirp` measures the boost's filters in about a minute. Each
of its runs plays a tone that glides from 50 Hz to 12.8 kHz, first in M and
then in S, and reads it in 96 twelfths of an octave as a sweep run reads its
11 tones, with the same paths and phases. The runs are the effect off, ESS's
setting, 52h at 30h, the monitor, and the effect off again. Within each
twelfth of an octave the glide rises in a straight line, and each twelfth is
a window, read against the glide's own phase. The start of the recording is
known only to the millisecond, which would cost the top of the glide about 2
dB, so the M glide's tone from 200 to 820 Hz gives how late the glide comes,
and the later windows are placed again by it. The response and its phase in
this detail show the order of each filter, which settled that the boost's
high-pass is of the first order, not of 18 dB an octave as in the patent
([The chirp plan](#the-chirp-plan)).

`ess3d measure quick` runs each kind once or twice in about 2 minutes, with
*pan* and *pan limit*: 1 kHz panned in five steps from the left (0 degrees)
to the right (90 degrees). *out deg* is where it comes out, from the parts
of the two channels in phase with the stronger one, so a value under 0 or
over 90 degrees is past a speaker, where the far channel plays in opposite
phase, and *level* is its level against run 0. `ess3d measure 58` runs 58h
from 00h to FFh in steps of 10h with the limit on.
`ess3d measure quick /sim` shows what a report looks like without the card,
from an effect in `src/s3dsim.c` that follows this card's measurement and is
made up in between.

The summary at the end gives each run's biggest change from the run it
varies, and lines that answer the questions of the readings above:
* The *monitor* line gives how much the registers change M>S with the
  monitor on, which is 0 dB if its path is fixed.
* The *ratio limit* line gives the S out against the M where the limit holds
  the boost.
* The *pan* lines give where each place comes out, with the limit off and
  on.
* The *limit* table gives, for each step run, how fast the boost falls after
  the step up, in dB a second, its gain at 0 dB S/M and at -12 dB S/M, the S
  out it holds against the M (*held*), how long it waits after the step down
  before it rises (*hold*), how fast it rises then, its gain at the end, and
  the S out where it stopped rising (*rose to*). That is the lower of the
  two levels, or `<` the S out where it didn't rise at all, or `>` the S out
  where it rose to its full gain or was still rising. The rates come from a
  straight line through the windows on the way. The *fall*, *rise* and
  *held* lines name the runs at both ends of each, which shows the register
  that sets it.
* The *levels* table takes the runs that have the same registers with the M
  at different levels, and fits their held S out to K M + D: K in dB over
  the M, and D in dBFS, with a dash for a part that moves the level by less
  than 0.25 dB.
* The *fit* line fits the S out held in every step run with the M at 400 Hz
  to the model above, the higher of 54h and 56h over n times the M plus a
  fixed part in proportion to 5Ah, and gives n, the fixed part at 5Ah 80h,
  and how close the model comes to the runs. The *rise level* line gives
  where the boost stopped rising short of the level it was held at, against
  54h's level of the fit.
* The *filters* section fits the boost of each chirp run with the effect on,
  B = S>S - 1, or M>S with the monitor on, with a filter of poles and zeros
  in s = j f, at eight orders from no zero and one pole to four of each.
  Each line gives the error of one order, in the dB and degrees of S>S or
  M>S, with a radian counted as 8.69 dB, and the chosen order is the lowest
  within 20 percent of the best. The last line gives the boost's peak and
  the zeros and poles of the chosen fit, in Hz: a real one as its corner
  frequency, and a pair as its frequency and Q. Roots over 50 kHz only shape
  the top of the band, so they are only counted. A real zero in the right
  half, far over the band, turns the phase as a lag would, and the line
  gives that lag. The *band-pass with a lag* line fits K s e^(-sT) / (s^2 +
  c1 s + c0), the shape of the card's boost, and gives its poles, their
  center and Q, its peak and its lag. The effect of /sim, a first-order
  high-pass at 380 Hz and a low-pass at 540 Hz that lag by 4.2 us, gives a
  center of 449 Hz and a lag of 4.6 us, as near as a band-pass in s comes to
  its digital filters.
* The *properties* section, last, gives each property of the effect from the
  runs that show it. The full plan has every one, and the other plans give
  what their runs show:
  * *path*: how much lower or higher the right channel is than the left
    between the DAC and the ADC, from M>S of *chirp off* from 100 Hz to 1
    kHz, how much later it comes, from the phase of M>S over 1 kHz, and how
    far the path moved by *off again*.
  * *on*: the path that 50h at 08h changes most, by how much and where, and
    how far M>M moves with the boost on.
  * *boost*: the band-pass with a lag of ESS's setting.
  * *52h*: dB a step, from the boost's peak at each level over -20 dB, how
    far its center and Q move, and its peak at the lowest level.
  * *limit off* and the second *monitor* line: the most that these registers
    at other values move a path.
  * *monitor*: the peak of M>S against the boost's, M>M and S>S at their
    lowest and highest, and dB a step of 52h.
  * *monitor and limit*: how far the limit holds M>S and M>M down with the
    monitor on.
  * *levels*, *which* and *rise level*: the model of the levels, as in the
    *fit* line, whether the higher of 54h's and 56h's level holds, and the
    rise level.
  * *fall* and *rise*: the speeds as a / (n + 1) and b / (n + 1) / (h + 1)
    dB a second, n and h the low and high four bits of 58h, from every step
    run with the limit on, how far the runs are from them at the median and
    at most, and the median time after each step before the boost moves.
  * *detector*: the high-pass through which the limit follows the S out,
    fitted to the S held at each tone of the band run with a fast limit, and
    how far the S held moves with the M at another frequency. 5Ah's fixed
    part of the level, from the *levels* line, doesn't follow the M, so the
    line also gives the part that does, *the M's part*, and the first-order
    high-pass that fits it.
  * *floor*: the least gain the limit left in a step run.
  * *ratio* and *52h and the limit*: the S out held against S/M, and with
    52h lower.

Every run with the limit off also checks that each of its tones gives the
same amplitude and phase in both halves of its window. A window whose halves
differ means that the recording or the playback skipped there. In a step
run, the limit moves the S out by at most 5.2 dB in 20 ms, so a window that
jumps further from the one before means that the step came early or late,
after a skip. In a chirp run, a window counts the same way when its tone
turns more than the window before it explains, or its halves differ by 10
percent. ess3d measures such a run again, logs it in `ESS3D.LOG`, and if it
skips again, the report says from which window on its values may be off. One
run of the card's second measurement and one of its third had such a skip,
before these checks existed.

The same steps are in [TESTING.md](TESTING.md#h-ess3d), step 8, along with
two that need no measurement:
1. Read the power-on values. Boot to DOS without Windows and run
   `essreg r=boot.txt`, which lists 50h-5Ah. Neither ESSDC.EXE nor any other
   ESS DOS program writes these registers, so the values are the chip's own
   reset values. If they are 8Fh, 95h, 94h and 80h, ESS's drivers only put
   the defaults back.
2. Find out which bits exist. In essctl's *Expert mode*, write FFh and then
   00h to each of 54h-5Ah, on the *Raw registers* page or with
   `ess3d reg 54 FF`, and read each value back. Bits that stay 0 don't
   exist.
3. Listen. Play music with a wide stereo image, and a mono voice. Try
   `ess3d monitor toggle` and `ess3d limit toggle` with the 3-D level high,
   then try each register from 00h to FFh with `ess3d reg` or the tray
   panel's sliders, and note what changes. `ess3d defaults` puts ESS's
   values back.
4. Measure with `ess3d measure`, and keep the report. `ess3d measure limit`,
   `window` and `chirp` repeat parts of it in more detail.

## What one card showed

The card is an ES1869 under Windows 98 with the rebuilt drivers. It was
measured eight times: with the full plan of an earlier version of ess3d,
with the limit plan and the full plan of the next, with the limit plan once
more, with runs added for bit 7, the M's level and the band with a fast
limit, with the window plan, with the chirp plan, and twice with the full
plan that gives every property.

### The first measurement

In the earlier version, each run changed one register with the limit off,
and the step runs stepped the S from -12 to +6 dB against the M. That
version set the mixer about 0.75 s into each run, so the first windows of
each run had 3.6 dB more level, and about 85 ms of sound went missing around
the 250 Hz tone. The values below leave those windows out. ess3d now sets
the mixer a few ms into each run, before the tones, and the later
measurements confirm these values.

**The boost.** With ESS's setting, S>S rises from +10.9 dB at 100 Hz to
+17.9 dB at 400 Hz and falls to +0.5 dB at 10 kHz, and its phase goes from
+50 degrees to -54. Taken apart, the boost added to the S is a band-pass of
about 6 dB per octave on each side, +16.7 dB at its peak and turning from
+65 degrees at 100 Hz to -104 at 10 kHz. These 11 tones put its corners near
200 Hz and 1 kHz, and the chirp plan later put them at about 380 and 540 Hz.
M>M stays at 0 dB, so the M passes as it is.

**52h, the level.** The boost grows by 6 dB for every 8 steps of 52h, 0.75
dB a step: at 400 Hz it is -24.5 dB at 08h, -12.7 at 18h, -0.4 at 28h, +11.4
at 38h and +16.7 at 3Fh. At 00h it is under -30 dB, so S>S is +0.2 dB.

**50h bit 1, the monitor.** M>S becomes +6.6 dB at 100 Hz, +13.9 at 400 Hz
and -4.5 at 10 kHz, which is the boost's own shape about 2.8 dB lower, and
S>S falls to between -24 and -44 dB, so the S out is the effect's output
alone. With the monitor on, none of 54h-5Ah at 00h or FFh changes M>S.

**With the limit off.** Every bit of 54h-5Ah flipped from ESS's value, each
register at 00h and FFh, and the five vector runs leave every path within
0.1 dB of ESS's setting.

**The pan runs.** With the effect at ESS's setting, a tone panned fully left
comes out at -36 degrees, past the left speaker, and fully right at 127
degrees, about 12.7 dB louder, while the middle stays. The channel imbalance
of the path puts a centered tone about 4 degrees off, since the boost raises
the S that the imbalance makes by about 16 dB. With the limit on, the sides
come out at -26 and 113 degrees.

### The limit, bit by bit

The limit plan stepped the S from -12 to 0 dB against the M and back, with
each bit of 54h-5Ah flipped from ESS's value. Every run in it worked, and it
decoded most of the limit:

**The ratio runs.** S>S at 1 kHz stays at +15.7 dB from S/M -24 to -12 dB,
then falls to +11.4, +5.5 and +0.2 dB at -6, 0 and +6 dB: the limit holds
the S out at +5.4 to +5.5 dB against the M, and turns the boost off once the
input's S alone is over that.

**58h.** The boost's gain falls and rises in straight lines in dB, from the
moment the S crosses the level, with no hold before the rise. The rates fit
257.5 / (n + 1) dB a second down and h + 1 times slower up, with n and h the
low and high four bits of 58h:

| 58h       | Fall, dB/s | Formula | Rise, dB/s | Formula |
|-----------|------------|---------|------------|---------|
| 00h       | 257.5      | 257.5   | 255        | 257.5   |
| 90h       | 257.5      | 257.5   | 25.8       | 25.8    |
| 14h       | 51.6       | 51.5    | 25.7       | 25.8    |
| 84h       | 51.6       | 51.5    | 5.72       | 5.72    |
| 94h (ESS) | 51.5       | 51.5    | 5.14       | 5.15    |
| B4h       | 51.5       | 51.5    | 4.29       | 4.29    |
| D4h       | 51.5       | 51.5    | 3.67       | 3.68    |
| 95h       | 43.0       | 42.9    | 4.28       | 4.29    |
| 96h       | 36.8       | 36.8    | 3.66       | 3.68    |
| 9Ch       | 19.8       | 19.8    | 1.96       | 1.98    |
| FFh       | 16.1       | 16.1    | 0.98       | 1.01    |

**54h, 56h and 5Ah.** Setting bit 6, 5 or 4 of 54h raised the held level by
2.7, 1.3 and 0.6 dB. Setting bit 6 or 5 of 56h raised it by 2.8 and 1.4 dB,
and clearing its bit 4, which ESS's value has set, lowered it by 0.2 dB.
Their low bits and 5Ah's moved it by tenths of a dB. This looked like the
two registers adding, until the later measurements showed that the higher
level counts, and that each register is a plain value ([the table
above](SPATIALIZER.md#what-the-undocumented-bits-and-registers-do)).

**The sign bits.** With 54h bit 7 cleared, the boost fell as with ESS's
value and never rose again. With 56h bit 7 cleared, nothing changed. With
58h bit 7 cleared, the rise was 5 times faster, as its formula says. With
all three cleared (*vec neg*), the limit held the S at about -7 dB against
the M, 12 dB lower, and the boost rose again after the step down, from about
-47 dB, which looks like the least gain the limit leaves.

**The band runs.** With the limit on and 58h at 00h, so that the limit gets
to its level at each tone, the S comes out at +11.2 dB against the M at 250
Hz, +8.3 at 400 Hz, +6.6 at 630 Hz and +5.3 to +5.9 from 1 to 4 kHz. At 160
Hz and under the boost isn't limited at all. The limit follows the S through
a high-pass near 400 Hz.

**The monitor with the limit.** With both bits on, the limit holds the S
that the monitor makes from the M down, by up to 13 dB at 400 Hz, and the M
around 400 Hz drops by up to 9 dB with it.

### The second full plan

The full plan of the current version confirmed the first measurement, with
the 250 Hz tone and the pan levels now clean. One run, 52h at 38h, had a
skip from the 1 kHz S tone on: its values there were up to 4.5 dB low with
the phases scrambled, while the next runs were normal. ess3d now checks each
window's halves for such skips and measures the run again.

### The third limit plan

The limit plan again gave the same values to within 0.2 dB, run for run, and
58h's rates fit their formula as before. The runs added to it answer the
open questions:

**The level and the M.** With every tone 12 dB lower, the limit held the S
out at +8.3 dB against the M instead of +5.5, so the S out fell by only 9.2
dB. A level of 1.643 M plus a fixed 0.240 of the M at -24 dBFS fits both.

**54h and 56h don't add.** *vec x2*, with 54h at 9Eh and 56h at AAh, held
+6.4 dB in both limit plans, where adding 30 and 42, as the earlier formula
did, gives +6.8, and the higher of the two alone gives +6.5. With 5Ah at
00h, the limit held the S at +4.2 dB.

**Bit 7.** Clearing bit 7 of 54h and 56h together held the S at -6.6 dB
against the M, as with all three cleared, while clearing 58h's along with
either one changed only the rise. With both bits clear, 54h and 56h at 7Fh
held the S at +4.3 dB, and at 00h the boost was off even at -12 dB S/M. This
looked like a mode at first, but the window plan showed that bit 7 is the
top bit of a plain value.

**The rise.** In run 32, 58h at 90h, the fall of 257.5 dB a second overshot
to +5.0 dB, under 54h's level of +5.2, and the boost rose back to +5.5 dB,
56h's level. In *vec neg* it rose from off and stopped at -7.3 dB, 0.5 dB
over 54h's level of -7.9 there and under 56h's of -6.5. A rise that compares
with 54h's level made about 0.5 dB higher fits both. The overshoot also
shows that the limit's detector is about 4 ms late.

**The band with a fast limit.** With 58h at 00h, the S out held at +11.2 dB
at 250 Hz, +8.4 at 400 Hz, +6.6 at 630 Hz and +5.3 to +5.6 from 1 to 2.5
kHz, while 100 Hz, 160 Hz and 4 kHz, where the boost alone gives +5.9,
weren't limited at all. The limit follows the S through a first-order
high-pass near 400 Hz, and a little less of it over 2.5 kHz.

**A skip.** In run 40 the step down came about 85 ms late, so its first four
windows read the boost 2.4 dB over its full gain. ess3d now checks the step
runs for such jumps and measures the run again.

### The window plan

The window plan tested the model that the third measurement suggested, in
which 5Ah scaled a fixed part made of 54h's and 56h's bits 6:0, and bit 7
was a sign. Part of that model failed, and the plain one took its place:

**5Ah alone sets the fixed part.** The *levels* table gave the same fixed
part, -36.2 to -36.5 dBFS, with 54h and 56h at 8Fh and 95h, at AFh and 95h,
and at 80h and 80h, whose bits 6:0 are all 0, and none with 5Ah at 00h. With
both at 80h, the held S out rose from +4.4 dB against the M to +7.5 dB with
the tones 12 dB lower, while with 5Ah at 00h it stayed at +4.1 and +4.2 dB.

**54h and 56h are plain values.** The part that follows the M came out +2.9
dB at 80h, +4.3 dB at 95h and +5.7 dB at AFh, the value over 91.2 each time.
54h at FFh with 5Ah at 00h held +9.0 dB, where the value alone gives +8.9,
and the earlier model +4.3. The earlier model missed the window plan by up
to 4.7 dB, and the plain one by 0.17 dB.

**The higher level counts.** 54h at AAh with 56h at 80h, 56h at AAh with 54h
at 80h, and both at AAh held +6.4 to +6.5 dB.

**The window.** With ESS's values, with the two swapped, and with 54h at FFh
over 56h at 8Fh, the boost rose back to where it was held after the S
stepped back 3 dB. With 56h at FFh over 54h at 8Fh, the limit held the S out
at +9.7 dB, and after the step back the S out of +6.7 dB stayed over 54h's
level of +5.2 dB, so the boost stayed where it was for the whole 3 seconds.
With 54h at 00h, the boost didn't rise after the step down at all.

**The levels at 3Fh.** 54h and 56h at 3Fh held the S out at -0.6 dB against
the M, as the plain model gives.

**Two skips.** `ESS3D.LOG` shows two step runs whose S jumped further
between two windows than the limit can move it, which ess3d measured again.

The plan now also has the M tone at 160 Hz and 2.5 kHz, and two runs that
step the S back far enough to show the rise level.

### The chirp plan

The chirp plan read the effect in 96 twelfths of an octave from 51 Hz to
12.4 kHz. Its *off again* run came within 0.1 dB of *off* at every
frequency.

**The boost.** With ESS's setting, S>S rises from +6.2 dB at 51 Hz to +18.0
dB at 412 to 462 Hz and falls to -0.4 dB at 12.4 kHz, and its phase goes
from +49 degrees through 0 at about 450 Hz to -55 at 2.6 to 3.3 kHz and back
to -32. The fit takes the boost B = S>S - 1 as a band-pass with a zero at 0
Hz and two real poles, at 376 and 542 Hz with ESS's setting and at 384 and
533 Hz with 52h at 30h. That is a first-order high-pass and a first-order
low-pass, both near 450 Hz, with a Q of 0.49 for the pair. A double pole at
453 Hz, a Q of 0.5, fits nearly as well, so the two poles may be one. Under
the poles the boost rises at 6 dB an octave, not at the 18 dB of the
patent's high-pass.

**A lag.** Both fits also have a zero in the right half, at 37 and 38 kHz,
which turns the phase in the band as a lag of about 4 us would. Fitted with
a lag of its own, the band-pass with two poles comes within 0.1 dB rms of
both runs with a lag of 4 to 5 us. It is the reason that S>S falls under 0
dB at the top: B turns past -90 degrees there, against the S that passes
straight through.

**52h.** With 52h at 30h, 15 steps under 3Fh, the peak of B is +5.6 dB
against +16.8, 0.75 dB a step, and the poles stay where they are: 52h only
scales the boost.

**The monitor.** M>S has the boost's shape, its peak +14.0 dB at 412 to 490
Hz, 2.8 dB under the boost's, and S>S falls to between -24 and -45 dB. M>M
moves as well, from -1.3 dB at 51 Hz to +1.1 dB at 440 Hz and -1.0 dB over 4
kHz, and the phase of M>S against M>M goes from -66 degrees at 51 Hz through
0 at 450 Hz to +59 at 4 kHz, the other way from the boost's own. So the
monitor adds some of the boosted M to the M as well. One reading, with the M
out at -0.80 M + 0.29 B(M) and the S out at 0.74 B(M), comes within 0.9 dB
and 14 degrees, so it is close but not exact. The fit for this run is of M>S
over M>M, and its poles aren't the boost's.

**The path.** M>S and S>M of the runs with the effect off are -38 dB under 1
kHz and rise by about 6 dB an octave to -21.6 dB at 12.4 kHz, with their
phase turning toward +90 degrees: between the DAC and the effect, or the
effect and the ADC, one channel comes about 2 us after the other.

**Skips.** ess3d counted 31 windows of the monitor run as skipped and
measured it again, because its M has a delay of its own that changes with
the frequency, so the glide's timing didn't fit its top windows. A window is
now compared with the one before it.

### The full plan

The full plan that gives every property took about 8 minutes. Its
*properties* section agrees with the earlier measurements, and adds three
findings: the M reaches the limit through a high-pass, 50h at 08h adds a
little bass to the S, and the monitor's M>S falls faster with 52h than the
boost.

**The path.** The right channel comes 0.22 dB over the left and 2.1 us after
it, and the path moved 0.02 dB over the 8 minutes. The pan runs put a
centered tone at 49 degrees, a little to the right, which fits: the boost
raises the S that the louder right channel makes.

**The boost.** The band-pass with a lag has two real poles, at 368 and 551
Hz, a Q of 0.49 at 451 Hz, +16.8 dB at its peak and a lag of 5.2 us, within
0.07 dB rms. 52h moves it 0.75 dB a step all the way down, so at 00h its
peak is -30.7 dB, and its center and Q stay where they are.

**50h at 08h.** It changes S>S by +0.4 dB from 51 to 260 Hz, +0.2 dB at 520
to 650 Hz and nothing over 1.5 kHz, and leaves the other paths and the
phases within a degree ([What the undocumented bits and registers
do](SPATIALIZER.md#what-the-undocumented-bits-and-registers-do)).

**The monitor.** M>S peaks at +13.9 dB at 462 Hz, 2.8 dB under the boost's
peak, as before. 52h moves it 0.88 dB a step against the boost's 0.75, so
with 52h at 20h, M>S is about 4 dB lower than the boost's steps give.
54h-5Ah at FFh moved S>S by 0.4 dB, which is the noise of an S that the
monitor leaves 24 to 45 dB down. With the limit on, M>S is held down by up
to 13.2 dB and M>M by up to 9.0 dB.

**The levels.** The higher of 54h's and 56h's value over 91.2 times the M,
plus 5Ah times 0.00192 of an M at -24 dBFS, fits 35 runs to within 0.19 dB.
The higher level holds to within 0.09 dB, and the boost rises under 54h's
level made 0.5 dB higher.

**The speeds.** The fall is 256.0 / (n + 1) dB a second and the rise the
fall over h + 1, 0.6 and 1.0 percent off at the median of 37 runs. Two runs
were further off. In *L M 160 Hz*, the S out ends only 0.4 dB over the S
alone, so a little boost hardly moves it, and the limit hunts around its
level for the last part of the fall, which read 40 dB a second instead of
51.5. ess3d now leaves the windows within 1.5 dB of where the S out ends out
of the fall. In *W18*, the boost rose by about a dB before it stopped, too
little for its rise of 4.1 dB a second to be exact.

**The detector.** The limit follows the S out through a high-pass at 438 Hz,
within 0.29 dB at 6 tones. With the M at 160 Hz instead of 400 Hz, it held
the S out 5.08 dB lower, and with the M at 2.5 kHz 3.05 dB higher. 5Ah's
fixed part is 13 percent of this level and doesn't follow the M, so the part
that does moved by -6.2 and +3.4 dB, which a first-order high-pass at about
460 Hz gives to within 0.2 dB. So the limit takes the M through about the
same high-pass as the S, and a program whose M is mostly bass gets a lower
level, and less width.

**The floor and the ratio.** The boost's gain went down to -47.5 dB and no
lower. From S/M -24 to +6 dB, the limit held the S out at +5.4 to +5.5 dB
over the M, and with 52h at 30h at +5.5 dB.

**The second run.** The full plan run again with the fixes above agreed to
within 0.2 dB, 1 Hz and 2 percent: poles at 368 and 552 Hz, +16.8 dB, a lag
of 5.2 us, 52h 0.75 dB a step down to -30.8 dB at 00h, the levels as the
value over 91.1 times the M plus -36.2 dBFS at 5Ah 80h, and the floor at
-47.6 dB. The fall of every run now came within 2.4 percent of 258.0 / (n
+ 1) dB a second, *L M 160 Hz* included. With 5Ah's part taken out, the M
  reached the limit through a high-pass at 464 Hz, within 0.25 dB, and the
  monitor's runs with 54h-5Ah at other values moved no path by more than
  0.02 dB. 50h at 08h added 0.44 dB to S>S at 55 Hz, and no run noted a
  skip.

**Skips.** ess3d noted a skip from the first window of the S glide in two
runs with the monitor on. The monitor leaves that S 24 to 45 dB down, too
weak for the glide's timing to be checked, so ess3d now leaves a glide out
of the check where its path is more than 14 dB under the same path with the
effect off.

## The Armada's card

This card was measured under Linux with the snd-es1869 driver: Audio 2 plays
a test vector, the line output goes to a VX Pocket, which records it, and a
VX Pocket channel plays into the side jack (the Mic input) for the
measurements of the monitor. `tools/s3drun.c` plays and records together,
writes the registers at given frames of the vector and reads mixer registers
while it plays (`-w`); `tools/s3dvec.py` makes the vectors and
`tools/s3dfit.py` analyses the takes. Each take is mapped onto the vector's
frames through markers in the M, which the effect leaves alone; Audio 2 ran
244.7 ppm fast of the VX Pocket. Repeated takes agree to 0.01 dB.

* **The boost.** With 52h = 3Fh the S out is +17.92 dB at 450 Hz against the
  effect off, +10.86 dB at 100 Hz, +9.16 dB at 2.5 kHz, +2.74 dB at 6.3 kHz
  and -1.28 dB at 16 kHz, and the M changes by less than 0.04 dB.
* **The headroom.** At 52h = 3Fh, an S at 450 Hz clips from about -18 dBFS
  at the input: the boosted S runs out of room at about the level of a full
  DAC.
* **52h's steps.** One take ran 52h from 3Fh down to 00h, 0.5 s each:

  | 52h | Copy at its peak | S>S at 445 Hz |
  |-----|------------------|---------------|
  | 3Fh | +16.6 dB         | +17.96 dB     |
  | 30h | +5.4 dB          | +9.23 dB      |
  | 20h | -6.6 dB          | +3.38 dB      |
  | 1Fh | -7.9 dB          | +3.00 dB      |
  | 10h | -19.2 dB         | +0.89 dB      |
  | 00h | -30.9 dB         | +0.23 dB      |

* **The timed writes.** Writes of 52h during steady tones change the effect
  without a reset and glide as above; the monitor bit acts within
  milliseconds; 54h-5Ah change nothing with the limit off; a reset by the
  driver's switch, by its sysfs parameter or by 1 ms of 50h bit 2 low drops
  the effect and fades it back in over 186 to 193 ms.
* **The limit's rates**, from 5Eh while an S tone stepped 24 dB over the
  level and back, in steps a second:

  | 58h | Fall   | 1378.1 / (n + 1) | Rise  | Fall / (h + 1) |
  |-----|--------|------------------|-------|----------------|
  | 03h | 344.5  | 344.5            | 343.8 | 344.5          |
  | 0Fh | 86.1   | 86.1             | 86.1  | 86.1           |
  | 10h | 1371.9 | 1378.1           | 692.4 | 689.1          |
  | 70h | 1381.9 | 1378.1           | 172.3 | 172.3          |
  | 94h | 275.6  | 275.6            | 27.55 | 27.56          |
  | FFh | 86.2   | 86.1             | 5.38  | 5.38           |

  Session 5 measured the speeds from the sound as well, and tested how the
  two halves of 58h work together ([The attack and the
  release](#the-attack-and-the-release)).

* **The limit with music.** A vector of music-like parts, each on
  frequencies of its own (bass, kick and snare in the middle, a vocal in
  phrases, guitars hard left and right, wide keys and hi-hats), shows what
  the limit's two levels do to each part. The middle parts never change, by
  more than 0.05 dB in any setting. Without the limit the guitars come out
  9.4 dB louder and the keys 11.9 dB. With it, the levels only matter once
  both are low: with 54h at 8Fh or more nothing is held for this mix, while
  54h and 56h at 20h take the guitars down to +2.7 dB and make them follow
  the music by 1.2 to 1.8 dB. They follow the vocal: with it singing the
  guitars are 1.4 to 2.5 dB louder than without it, while the kick moves
  them 0.2 to 0.4 dB and the snare not at all. With 54h well under 56h the
  boost holds lower, at +6.2 dB with 20h and 50h against +7.3 dB with 50h
  and 50h. Moving the two levels therefore brings the wide instruments
  forward or back, and in time with the vocal.

  | 54h \ 56h | 20h     | 50h     | 95h     | C0h     | FFh     |
  |-----------|---------|---------|---------|---------|---------|
  | 20h       | +2.7 dB | +6.2 dB | +8.5 dB | +9.2 dB | +9.4 dB |
  | 50h       | +7.2 dB | +7.3 dB | +9.1 dB | +9.4 dB | +9.4 dB |
  | 8Fh       | +9.3 dB | +9.3 dB | +9.3 dB | +9.4 dB | +9.4 dB |

* **The monitor** through the side jack, a mono input, and through Audio 2
  with L = R: the S out is the processed M, +13.9 dB at 450 Hz (jack) and
  +14.3 dB at 492 Hz (Audio 2), constant over 12 s of an M that steps over
  18 dB, and with the limit it falls by up to 2.7 dB on the loud steps and
  comes back at 4 to 5 dB a second.

### The registers, probed

`tools/s3dprobe.c` runs lists of register reads and writes through the
driver's register hwdep, back to back, and logs each answer with its time,
and `tools/s3doracle.py` writes those lists and checks the answers against a
model of the registers and of the gain counter. Every value went into each
of the effect's registers in turn, with all of them read back after each
write, and random sequences of writes followed.
* 50h keeps bits 3:0 and 52h bits 5:0, whose other bits read 0, and 54h,
  56h, 58h and 5Ah keep all eight. An odd register reads as the even one
  under it, and D0h to DFh as 50h to 5Fh, so the address's bits 0 and 7
  don't count.
* What reads back depends only on the last value written. No value written
  anywhere opens bits elsewhere, in 15,360 and 10,608 probes.
* 5Ch keeps bits 6:0 as written, and bit 7 is the clock. Bit 5 selects what
  5Eh reads and bit 6 holds it ([The output port](#the-output-port)), and
  bits 4:0 change nothing seen, in the sound or in the port.
* Writes to 5Eh and 5Fh change nothing.
* In silence, with 54h and 56h at 00h, the counter falls once 5Ah is at 08h
  or lower, and not from 10h up, so the S path's own noise at full gain lies
  between those two fixed levels.

### The output port

With 5Ch bit 5 set, 5Eh reads the processor's own output, left and right as
its converter samples them for the limit's detectors. A read of 5Ch starts
the port's cycle, and four reads of 5Eh then give L's low and high byte and
R's. A word is offset binary and the output inverted, with an offset of its
own on each channel, from about 0 to 180 LSB on L and -600 to -1200 on R,
which moves with the gain counter. Reads of 50h-5Ah don't move the cycle,
and writes of 5Ch don't change the sound. Bit 6 holds the port, and the
limit's input with it, and while it holds, the port takes writes and reads
them back, but neither the sound nor the limit sees them: the port is a test
tap, not a way back into the processor.

* **The conversions.** A word holds the output from the last conversion of a
  grid at the effect's own clock, 22049.5 Hz. No other rate fits the words
  read against the vector's samples, neither 44.1 kHz nor the DAC's.
* **Nothing latches.** A word comes from the conversion current as it is
  read, not as 5Ch was. With mono noise playing, the words of reads 9 us
  apart correlate at +0.42, and with 36 us more between L and R at +0.09,
  where the same conversion would give +1. A cycle whose reads fall either
  side of a conversion mixes two moments, so the reads of a sample belong
  together, as quickly as the access allows.
* **The words' errors.** Under a signal, a clean word carries a white error
  16 to 22 dB under it, and a cycle stretched past about 45 us, by an
  interrupt, tears about one word in twenty. In silence the low byte moves
  by about 9 LSB.
* **The level.** The port's full scale is where the processor's output clips
  (S out at -18 dBFS at 450 Hz with 52h at 3Fh). A full-scale input from the
  DAC came to 0.53 to 0.63 of it with the measurements' mixer settings, and
  to about 1.09 with everyday settings, so what the DAC's scale is on the
  port depends on the mixer, and the panel's meters keep the port's own.
* **The attenuator through the port.** The port's words, regressed on the
  vector at the conversions' instants, give the attenuator's steps within
  0.3 to 1 dB of the VX's from 63 Hz to 1.3 kHz down to 25 dB under full
  gain. Above that, the port's timing, known to a few microseconds a
  segment, swamps the attenuated effect.

### The attack and the release

The limit's fall and rise act like a compressor's attack and release, and
the rates above suggest that the release is the attack divided by h + 1, not
a speed of its own. Session 5 tested this through the VX Pocket, with values
of 58h chosen in groups that share (n + 1)(h + 1). If the release is a ratio
of the attack, each group rises at one speed, whatever it falls at. If the
high bits set a speed of their own, the rises of a group would differ by up
to 16 times.

The vector `ar` of `tools/s3dvec.py` holds an M of 400 Hz at -30 dBFS under
an S of 1 kHz that is quiet, at -54 dBFS, for 1 s, loud, at -30 dBFS, for
1.5 s, and quiet again for 5 s. The effect then goes off for a loud second,
the bypass, and comes back on for 3.5 s of quiet S, which shows the fade-in
after the reset that switching it on makes. The gain comes from the S out
alone. With z the tone's tracked complex amplitude, the bypass is the S path
without the effect's copy, the point where the gain is 0, so that

```
g / g_full = (z - z_bypass) / (z_full - z_bypass)
```

where z_full is the S out at full gain in the first quiet second, and the
quiet parts scale z_bypass by their 24 dB. 5Eh was read every millisecond at
the same time. Each ramp was fitted with a straight line in dB, and the
table gives the counter's speeds in dB a second, against the attack 258.4 /
(n + 1) and against the release as the ratio and as a speed of its own,
258.4 / ((n + 1)(h + 1)) and 258.4 / (h + 1):

| 58h | n   | h   | Fall   | Attack | Rise  | Ratio | Own    | Fade-in |
|-----|-----|-----|--------|--------|-------|-------|--------|---------|
| 0Fh | 15  | 0   | 16.15  | 16.15  | 16.14 | 16.15 | 258.39 | 16.15   |
| 33h | 3   | 3   | 64.62  | 64.60  | 16.14 | 16.15 | 64.60  | 64.60   |
| F0h | 0   | 15  | 258.14 | 258.39 | 16.14 | 16.15 | 16.15  | 258.59  |
| 1Fh | 15  | 1   | 16.13  | 16.15  | 8.08  | 8.07  | 129.20 | 16.15   |
| F1h | 1   | 15  | 129.24 | 129.20 | 8.08  | 8.07  | 16.15  | 129.19  |
| 49h | 9   | 4   | 25.83  | 25.84  | 5.17  | 5.17  | 51.68  | 25.84   |
| 94h | 4   | 9   | 51.61  | 51.68  | 5.17  | 5.17  | 25.84  | 51.67   |
| 3Fh | 15  | 3   | 16.16  | 16.15  | 4.03  | 4.04  | 64.60  | 16.15   |
| 77h | 7   | 7   | 32.18  | 32.30  | 4.04  | 4.04  | 32.30  | 32.30   |
| F3h | 3   | 15  | 64.83  | 64.60  | 4.04  | 4.04  | 16.15  | 64.60   |

Each group rises at one speed, the one the ratio predicts, within 0.2
percent, while its falls differ by up to 16 times. 0Fh, 33h and F0h all rise
at 16.14 dB a second, though they fall at 16.15, 64.6 and 258, where a
release of its own would have risen at 258, 64.6 and 16.15. The sound agrees
with the counter within 1 percent for the falls and the fade-ins, and within
0.6 percent for the rises, so these are the speeds of what the listener
hears, and not only of the register.
* The ramps are straight lines in dB. The fits leave 0.01 to 0.03 dB RMS on
  the falls, about 0.08 dB on the rises, which ride on a quieter S, and up
  to 0.19 dB on the fade-ins.
* The gain is one real number: the phase of g stays within 0.2 degrees, as
  the copy is the S's band-passed copy times the counter's gain.
* After the reset with the limit on, the effect fades in at the attack in
  every take, never at the release.
* The attack starts 5 to 10 ms after the S rises over the fall level, about
  the lateness of the comparators' envelopes. The release starts with the
  first step after the S drops under the rise level, within one step's time
  (12 to 46 ms for these values), so there is no hold time before it.
* A fast attack overshoots, because the comparators see the S late. At F0h
  the counter fell 7 steps, 1.3 dB, under the level it then held, at 94h 2
  steps, and at the others 1, and each time crept back up at the release.
* The level that the limit holds doesn't depend on 58h. It was 13.5 to 13.7
  dB under full gain in every take, by the sound and by the counter alike.
* A lowered 52h glides down at the full speed of 1378.1 steps a second, with
  the limit on as well as off.
* After a fall the limit rises at the release. A write of 52h, even of the
  value it holds, or a reset ends the release, and the gain then rises at
  the attack's speed until the limit falls again. Writes of 54h or 50h with
  the values they hold don't.
* A new 52h starts on the attack's clock: its first step comes 1 to n + 2
  ticks after the write, spread evenly over them (n = 0, 3, 4 and 15 tried),
  and then a step every tick.
* The reset acts at once: a pulse of 15 us on 50h bit 2 puts the counter
  to 0.
* Replayed on the card, the writes of ESS's Windows 95 and NT drivers fade
  the effect in at the attack, with the limit on, in 916 ms with 94h, and
  Linux's in 187 ms at the counter's full speed. The values that ESS's
  drivers write to an ES938's registers 0 and 2 to 4, written to 54h-5Ah,
  stall the gain near 70 to 97 of the counter, about 30 dB under its full
  gain, even in silence.

### The structure, fitted

A take of noise ran 52h from 3Fh down to 00h a second a step, in the normal
mode, in the monitor's and with the effect off, 131 segments in all, while
the port was read. The clocks of the DAC and of the VX Pocket wander by
about 0.5 ppm within a take, which moves a segment by up to 12 us against an
alignment on two markers, so each segment's own delay comes out first
(`tools/s3d/drift.py`, from the M). One structure then fits every segment to
the takes' noise floor in every band from 100 Hz to 15.5 kHz, 50 to 55 dB
under the signal in a cross-spectral eigen analysis of the inputs, the
card's output and the emulation's (`tools/s3d/xeig.py`, with the emulation
in `tools/s3d/s3demu.py` and the fit in `tools/s3d/emufit4.py`):
* A continuous band-pass with real poles at 333.3 and 600.4 Hz (Q 0.478) and
  no zero in the treble, whose copy peaks 16.7 dB over the S at 447 Hz with
  52h at 3Fh. Two equal poles fit 20 percent worse.
* A pure lag of 5.26 us on the copy, and no further pole.
* An attenuator of eight sections, the same at every frequency: 0.186,
  0.386, 0.756, 1.518, 3.029, 6.004, 11.969 and 24.672 dB for the counter's
  bits 0 to 7.
* The right channel 0.35 dB louder than the left before the effect, with no
  lag, and 0.07 dB quieter after it.
* In the monitor's mode, M' = 0.859 M - 0.272 gB(M) and S' = 0.142 M - 0.735
  gB(M), with B the same band-pass and no all-pass besides, keeping 0.00009
  of the program's own S. What earlier takes measured of that S, 20 to 28 dB
  under it near the band, is the mid that the louder right channel makes of
  it, boosted by the band-pass.

The panel of ess3d plots this structure. Two things remain open. With 52h at
3Fh the card's effect is 4 percent weaker at 59 Hz and 2.4 percent at 129
Hz, and 1.6 percent stronger at 445 Hz, than one band-pass shape for all
levels allows, the same in two takes. Between takes the band-pass's Q moves
by 0.7 percent while its centre and its peak stay, as if a component
drifted. The earlier fits' zero near 15 kHz, their frequency-dependent
attenuator and their lags of the right channel came from the clocks' wander,
not from the circuit.

### Clocks, delays and the clip

* **The clocks.** Against the CPU's clock on one boot, the effect's clock
  ran at 22049.5 Hz, within 0.2 Hz, the DAC at 48011.1 Hz, 231 ppm fast, and
  the VX Pocket at 47999.4 Hz. The DAC isn't locked to the effect's clock:
  their ratio is 254 ppm off 48000 to 22050, so a tick of the counter spans
  34.8388 frames of the DAC.
* **The delays.** The port puts the processor's output 24 us after the DAC
  frame that made it, so of the 3.3 ms from the DAC to the VX Pocket's
  recording, nearly all is the line out and the VX Pocket's converter.
* **The clip.** The processor's output clips softly and asymmetrically, its
  negative swing first, before the master volume: an S at 450 Hz with 52h at
  3Fh comes within 1 dB of the clip from about -18 dBFS at the input, and
  the output saturates at about 1.6 times the input's full scale. The line
  out and the VX Pocket clip harder, and later.
* **The clicks.** Each section of the attenuator adds its own DC to the S as
  it switches. On the port, the M's DC stays at -202 LSB, while the S's is
  +383 to +387 wherever the counter's bit 7 is set and falls with the
  attenuation of bits 6:0 under it, to +190 at 3Fh and +147 at 00h. The step
  from 7Fh to 80h, +19 LSB, makes the loudest click of a fade.

### Feedback through the converters

The port can't feed the output back into the processor, so a take fed it
back through the card. Audio 1 recorded record source 7, the processor's
output before the master volume, while Audio 2 played the recording again,
44 ms later plus a delay of the host's (`tools/s3d/s3dloop.c`, analysed by
`tools/s3d/loopan.py`). With the effect off, a pass lost 17 dB at a gain of
-12 dB. At 52h = 3Fh one pass turned a burst on the left into side, and the
side then rang at 450 to 470 Hz as a tone 1 Hz wide, growing 1.7 dB a
second, because the effect's boost of about 17 dB at its peak met the loop's
loss: an oscillator, not a reverberation. At lower levels the loop stayed
stable, and each pass came back wider at 400 to 500 Hz by about the effect's
boost there, a little more than the model's:

| 52h | Host gain | S over M a pass | The model's boost |
|-----|-----------|-----------------|-------------------|
| 20h | -3 dB     | +3.9 dB         | +3.3 dB           |
| 28h | -5 dB     | +7.2 dB         | +5.7 dB           |
| 30h | -8.5 dB   | +12.6 dB        | +9.1 dB           |

The loop lost 5.7 dB a pass at 400 to 500 Hz and 4.8 dB over the whole band,
and even a mono burst came back wider, since the louder right channel gives
it a little S. Made into an echo, the loop would need its gain under about
-20 dB at full LEVEL, or the limit on, and the diffusion in the host.
