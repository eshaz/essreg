The ES1869 Spatializer's research code
======================================

This folder holds the code that measured the ES1869's 3-D processor, the
Spatializer, on a test laptop, and the emulation that was built from the
measurements. What they found is written up in docs/SPATIALIZER.md and
docs/S3DMEASURE.md. The takes, which are the recordings, the register
watches and the probe logs, are not in the repository, and neither are
the results that the scripts printed from them. The code is kept as the
record of the method and as a starting point for new measurements.

The programs and scripts that run on the laptop reach the card through
the snd-es1869 driver's register hwdep or its ALSA controls, as
tools/s3drun.c and tools/s3dprobe.c do. Register writes need the
driver's regs_write parameter and root.

The oracle has two sides. tools/s3doracle.py and tools/s3dprobe.c are
its query side: the first writes the register queries, and the second
runs them on the machine. s3demu.py and xeig.py in this folder are its
emulation and analysis side: the first emulates the effect, and the
second compares the card's output with the emulation's.

The test vectors come from tools/s3dvec.py, which writes NAME.wav,
NAME.json and NAME.sched into a folder of vectors, VECTORDIR in the
usage lines. tools/s3drun.c plays a vector and records the line out
through a VX Pocket, and its log maps the recording onto the vector's
frames. tools/s3dfit.py aligns a take with its vector.

Sessions 1 to 5 are the first measurements, which the scripts in
sessions/ ran, and session 6 is bbd.py's. The rounds that the Python
scripts name, such as round 13 or round 16, are the oracle's runs on
Linux, which are not the Windows 98 rounds in w98/.

50h bit 1 is the effect's monitor. The scripts call it the mono mode,
which is an older name.


Running the scripts
-------------------

The scripts need numpy and scipy, and the plots need matplotlib. Each
script's docstring gives its usage, and most of them print it when they
are run without arguments. They import tools/s3dfit.py, tools/sigan.py
and tools/recan.py from the folder that S3D_TOOLS names. When S3D_TOOLS
is not set, that folder is the parent of this one, the repository's
tools/. arplot.py reads session 5's takes from the folder given as its
argument, else from the folder that S3D_DATA names, else from the
current folder.


The emulation and the oracle
----------------------------

s3demu.py runs the effect as measured on a test vector with its register
writes. Emu is a port of src/s3dsim.c with the gain counter stepped as
the card steps it, Emu2 is the structure that emufit2.py fitted, and
Emu3, which xeig.py uses by default, is the structure that emufit4.py
fitted. The module also models 5Eh's port and the processor's DC.

dc_table.json holds the processor's S and M DC, in the port's LSBs, at
every value of the gain counter, from round 15's dcport query. s3demu.py
reads it from its own folder and uses a formula when it is missing.

xeig.py analyzes a take against the emulation of the same vector
through the eigenvalues of their cross-spectral matrices. It shows
whether the card's output has a dimension that no linear filter of the
inputs makes, and how much of the emulation's error a better filter
would remove.

hs.py tests whether the effect keeps a state of its own, from register
programs that all end at the same settings, which is stage B of the
oracle. The other scripts use its segment_h(), a segment's 2x2 response
in M and S terms, and import tools/s3dfit.py through it.

orcaudio.py shows what the line out did while the oracle's register
queries ran, with each click and sound put on the probe's step and write
before it.

drift.py is a module that estimates the clock wander inside a take from
its segments' responses, and takes the wander out of them.

segresp.py gives any take's segments as levels.py and drift.py give
round 16's, with each segment's delay taken out, under emufit4.py's
names.


Fits of the emulation
---------------------

emufit.py fits the first emulation's band-pass, peak, lag and monitor
path (s3demu.PARAMS) to the ms take.

emufit2.py fits the effect's structure in L and R terms to the ms take:
the right channel's level and lag before and after the effect, the
band-pass with a pole-zero pair, and the monitor as a matrix of the sum
and its band-pass. Its result is s3demu.PARAMS2.

emufit3.py fits the S path as the attenuated band-pass plus a leak that
the attenuator does not scale, from the ms take at 3Fh, 20h and 00h.

emufit4.py fits the structure to round 16's ls take at every level, on
responses with the clocks' wander taken out. Its result is
s3demu.PARAMS3, which Emu3 runs.

limfit.py fits the limit's constants in s3demu.Emu to the card's gain
counter over attack and release takes, by Nelder-Mead.

arcmp.py compares the emulation's gain counter with the card's under the
ar vector, part by part.


The attenuator and the levels
-----------------------------

levels.py measures the effect's response at every level that the
counter settles on, from the ls take, divided by the attenuator's gain.
It saves the table that levfit.py and levcas.py read.

levfit.py tests whether each level's response is one response scaled by
the attenuator plus a part that the level does not move.

levcas.py fits the attenuator as a cascade of switched sections, bin by
bin, to levels.py's table.

gl.py measures the attenuator at every value of the gain counter, from a
slow release under S noise and the take's 5Eh watch, and fits it as
eight switched sections.

lv.py finds where the effect's paths clip, from a 450 Hz tone stepped up
2 dB at a time on S and on M.

lvltable.py gives 52h's step table from session 4's lvl take, which is
the S path's gain at each value.

dcclicks.py measures the attenuator's clicks at each step of the counter
in a slow release in silence, as the VX Pocket recorded them, and the DC
offsets that cause them.


The limit
---------

ar.py measures session 5's attack and release for each value of 58h,
from the audio and from the 5Eh watch, against two hypotheses for the
release.

arplot.py plots session 5's gain against time, with one panel for each
group of 58h values that share (n + 1)(h + 1).

rates.py gives the counter's fall and rise rates from the 5Eh watch of
session 4's rates takes, against the model.

bandgrid.py shows session 4's band takes across the grid of the limit's
two levels: each part's level and pumping, and 5Eh's mean and range.

drivers.py shows what drives the limit in session 4's band takes, which
is the side parts' level while each centre part plays and while it does
not.

lhc.py follows the gain counter under S bursts with the limit on, live
and under 5Ch bit 6's hold, from the lh take.


The monitor and the M and S paths
---------------------------------

ms.py compares the monitor's path with the effect's own path, from noise
on L and R, and fits their ratio with all-pass sections.

msresp.py gives a first look at the effect's M and S response, the
effect on over off, from the impulse responses that tools/sigan.py
wrote.

monoresp.py and monoresp2.py give a first look at the monitor on the Mic
path from tools/sigan.py's impulse responses of each channel.
monoresp2.py aligns the second channel in time with the opposite sign.


5Eh's port and 5Ch's modes
--------------------------

m1.py shows what 5Eh reads in 5Ch's mode 01 while tones and noise play
at known levels, step by step.

m1deep.py examines the mode 01 readings of chosen steps: each value's
share, the times between changes, and the tone fitted to them.

msync.py splits the mode 01 readings by the 22 kHz clock's state (5Ch
bit 7) and fits each step's tone to them.

seq.py reads 5Eh as a sequence in mode 01, with examples of each kind of
trial and the values' spread by their position.

port.py finds which reads and writes move the pointer of 5Eh's data
port, which word is which channel, and when the words take new samples.

cmdset.py shows what each value of 5Ch puts on 5Eh's stream while steady
tones play on L, on R, as S and as M.

hold.py tests 5Ch bit 6's hold: whether the port's two words stay put,
and whether its snapshot is new.

tap.py measures the processor's own response from 5Eh's port, read as a
tap on its output, by an FIR fitted from the vector's L and R to each
word, and shows it next to the VX Pocket's.

tapls.py gives round 16's port stream as the processor's 2x2 response at
every level in bands, without the line out and the VX Pocket.

tapls2.py compares round 16's port stream with Emu3, segment by segment,
for the attenuator's gain at every level from the processor's own
output.

tapls3.py gives round 16's port stream as each segment's response in
bands at the port's 22049.5 Hz conversion instants, for levcas.py.

dcport.py measures the processor's DC at every value of the gain counter
through 5Eh's port, and fits it through the attenuator's sections.
dc_table.json holds the means that it read in round 15.

clipport.py measures the S path's clip from the processor's output, read
through 5Eh's port while a 450 Hz S tone steps up, against the
emulation's linear output.


The early sessions' analysis
----------------------------

fine.py tracks the r1 vector's S tones around chosen register writes, by
least squares in short sliding windows.

slide.py gives a multitone take's S and M bins in windows of one period,
every few frames, around the start of its body.

lagscan.py measures the lag of a recording against its vector in chunks,
to find dropped or added frames.

watch.py lists the registers that the -w watch of tools/s3drun.c saw
change in a take, against the vector's time and the tones' levels.

watch2.py follows 5Eh and 5Ch bit 7 over a probe take, in windows,
against the S tone's gain and the probe's steps.

simtake.py makes a simulated take of a vector, with the effect as a
band-pass, a clock offset, a delay and noise, to test the analysis.

bbd.py tests in session 6 whether the effect holds a delay line or a
reverb, from bursts, clicks and steady noise through S, M, L and R. Its
--synth option makes fake takes to check the methods.


The feedback loop
-----------------

s3dloop.c plays a program on Audio 2, records the processor's output on
Audio 1 (capture source 7), and adds the recording back into what it
plays a delay later at a gain, so that each echo passes through the
effect once more. It builds with ALSA's library, as in
gcc -o s3dloop s3dloop.c -lasound -lm.

loopan.py reads s3dloop's takes: the echoes after each burst, their M
and S levels, and how the S grows against the M from echo to echo.

sessions/s3dl.sh runs s3dloop from /var/tmp/s3dl with the effect off and
on, and restores the mixer.


c/
--

regburst.c reads mixer registers as fast as the register hwdep allows
and logs each change with its time. It opens /dev/snd/hwC0D2 and builds
with gcc alone.

simshot.c draws the panel on the host as ess3d.exe /sim /shot= draws it,
into the same 8-bit BMP.

modeltime.c times the graphs' model on the host.

span.c prints the span of the model's frequencies.

tiplines.c counts the lines of the help texts at a bubble's width in the
panel's small font.

drawtime.c times the panel's drawing on the host.

viewshot.c draws the panel in a given setting and graph view to a BMP.

simshot.c, modeltime.c, span.c and tiplines.c build on the host from the
repository's root with gcc -std=gnu99 -DESS_HOST -I src -I src/ui, the
sources that tests/run_tests.py builds t_s3dui from, and -lm. simshot.c
also needs src/ess3d.c, src/essio.c, src/esshw.c and src/simhw.c.
drawtime.c and viewshot.c were written against a draft of the panel from
before its first commit, which had one graph with views (LAY_MODEL_Y in
layout.h and view in struct panel), so they no longer build against
src/ui.


sessions/
---------

The session scripts ran on the laptop from /dev/shm/s3d, with the
vectors and the programs in place. They set up the mixer through amixer
and restore it from alsactl's state when they end, and from session 2
on they run s3drun as root through sudo.

jack.sh and first.sh ran session 1. jack.sh finds which ES1869 input
carries the side line-in jack, and first.sh takes a first look at the
effect on Audio 2 and on the Mic jack.

s2common.sh holds what the later sessions share: the mixer's setup, the
effect's switches through the ALSA controls, and a take through s3drun.

s2a.sh and s2b.sh ran session 2. s2a.sh takes the calibration sweeps,
the ladder and the timed writes on Audio 2, and s2b.sh takes the
multitone on Audio 2 and the side jack.

s3a.sh ran session 3, which held the limit and let it go, with a watch
of every mixer register.

s4.sh ran session 4 in three parts. The first two took the band under
the grid of the limit's two levels, and the third took 52h's steps and
the limit's rates, all with a watch of 5Eh.

s5.sh ran session 5, the limit's attack and release for ten values of
58h in groups that share (n + 1)(h + 1).

an2a.sh and an2b.sh analyze session 2's takes on the host with
tools/s3dfit.py. Each one takes the folder of the takes and the folder
of the vectors, as in an2a.sh TAKES VECTORS.


w98/
----

The Windows 98 rounds tried ess3d.exe on the test laptop. Each round's
folder was copied to C:\ESS3DT with that round's build of ess3d.exe and
its helpers, and ESS3DT.BAT went into the StartUp folder, so that
Windows ran RUN.BAT at its next start. RUN.BAT deletes ESS3DT.BAT first,
so that it runs once, and then takes its steps, notes them in STEPS.TXT
while ess3d logs to LOG.TXT, and restarts the machine, which then boots
Linux again. From round 8 on, RESTART.VBS asks for the restart again
every two minutes, up to five times. Only the batches are kept here: the
programs, the WAV files that the rounds played, and the logs and
screenshots that they left are not in the repository. round1 is the
round before round 2, and its batch names no number.

round1 took screenshots of the new panel, made exact round trips through
the commands, and showed the new tray's panel.

round2 closed the installed tray first, because every ess3d starts from
a running copy, and left the new tray's panel open to try by hand.

round3 repeated round 2 and checked each screenshot.

round4 repeated round 3 with the command's new name for the monitor,
monitor toggle.

round5 took the screenshots with Tips as the panel starts, with
ESS3D.INI set aside, and left the diagram's blocks to try by hand.

round6 ran unattended, as the later rounds did. A second ess3d tray
opened and closed the tray's panel three times, and the log timed each.

round7 repeated round 6 with changes from outside while the panel
showed.

round8 waited on no command with /W, numbered each step in STEPS.TXT,
and logged the tray icon's colors over WIDE.WAV, a tone that widens in
steps.

round9 opened ESS3D.HLP in Windows' own WinHelp, also at a topic by its
number, took the /sim screenshot and tried the tray.

round10 tried the panel's STREAM card, the processor's output read from
5Eh, over PROG.WAV. Its build ran nothing, because it had a second data
segment.

round11 repeated round 10 with a working build, after it started ess3d
with a wrong argument to see that it runs and writes ESS3D.LOG.

round12 measured the panel's cost with the STREAM card, over the music
and in quiet.

round13 tried ES1869.VXD 1.32, whose function 0410 reads a burst of the
processor's output, and the DirectDraw scope of ESS3DDD.DLL, with and
without the helper.

round14 tried both helpers, ESS3DDD.DLL and ESS3DTK.DLL (the 16-bit
tick of 40 ms), with each left out in turn.

round15 drew DirectDraw's scope from a surface in system memory, with
VxD 1.32 keeping another caller's 5Ch bits.

round16 drew the scope from a surface in video memory, locked without
the Win16 lock (DDLOCK_NOSYSLOCK).

round17 ran AUTO, the automatic 3-D control, from AUTO.INI (Auto=1 and
Target=0) over PROG60.WAV and MONO20.WAV, and checked that ess3d exit
gives the setting back. AUTO.INI is the ESS3D.INI that the round
installs.
