#!/bin/sh
# s3d session 1: which ES1869 input carries the side line-in jack, and how
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
D=/dev/shm/s3d
cd $D || exit 1
[ -e before.state ] || alsactl -f $D/before.state store || exit 1
restore() { alsactl -f $D/before.state restore; }
trap restore EXIT
trap 'exit 1' INT TERM
{ date; cat /proc/cmdline; grep -m1 MHz /proc/cpuinfo; } > meta-jack.txt
c0() { amixer -q -c 0 cset "$@"; }
c1() { amixer -q -c 1 cset "$@"; }
c1 name='Master Playback Volume' 215,215
c1 name='Capture Source' Mic
c1 name='Mic Capture Volume' 1
c0 name='3D Control - Switch' off
c0 name='Master Playback Volume' 55,55
c0 name='Mic Boost (+26dB)' off
for n in PCM FM Aux Line Mic CD Mono; do c0 name="$n Playback Volume" 0,0; done
c0 name='PCM Playback Volume',index=1 0,0
take() {  # NAME SIGNAL SECONDS
  arecord -q -D hw:VXPocket,0 -f S24_3LE -c 2 -r 48000 -d "$3" "$D/$1.wav" &
  r=$!
  sleep 0.5
  aplay -q -D hw:VXPocket,0 "$D/$2"
  wait $r
}
for IN in Aux Line Mic CD; do
  c0 name="$IN Playback Volume" 15,15
  take "jack-$IN-sep" separation-48k.wav 6
  take "jack-$IN-pol" polarity-48k.wav 7
  c0 name="$IN Playback Volume" 0,0
done
take jack-none-sep separation-48k.wav 6
ls -l $D
