#!/bin/sh
# s3d session 1b: a first look at the effect, Audio 2 (stereo) and the Mic jack (mono)
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
D=/dev/shm/s3d
cd $D || exit 1
[ -e before.state ] || exit 1
restore() { alsactl -f $D/before.state restore; }
trap restore EXIT
trap 'exit 1' INT TERM
{ date; cat /proc/cmdline; grep -m1 MHz /proc/cpuinfo; } > meta-first.txt
c0() { amixer -q -c 0 cset "$@"; }
c0c() { amixer -q -c 0 cset iface=CARD,"$@"; }
c1() { amixer -q -c 1 cset "$@"; }
c1 name='Master Playback Volume' 215,215
c1 name='Capture Source' Mic
c1 name='Mic Capture Volume' 1
c0 name='3D Control - Switch' off
c0 name='3D Control - Level' 63
c0c name='3D Control - Limit Switch' off
c0c name='3D Control - Mono Switch' off
c0 name='Master Playback Volume' 55,55
c0 name='Mic Boost (+26dB)' off
c0 name='Audio 2 Output Rate' 1x
c0 name='Audio 2 Rate Correction' Off
c0 name='Audio 2 Treble Correction Playback Switch' off
for n in PCM FM Aux Line Mic CD Mono; do c0 name="$n Playback Volume" 0,0; done
c0 name='PCM Playback Volume',index=1 0,0
take() {  # NAME PLAYDEV SIGNAL SECONDS
  arecord -q -D hw:VXPocket,0 -f S24_3LE -c 2 -r 48000 -d "$4" "$D/$1.wav" &
  r=$!
  sleep 0.5
  aplay -q -D "$2" "$D/$3"
  wait $r
  amixer -c 0 contents > "$D/$1.mix"
}
# Audio 2, stereo
c0 name='PCM Playback Volume' 15,15
take a2-sep hw:ES1869,0 separation-48k.wav 6
take a2-lr-off hw:ES1869,0 sweep-lr-48k.wav 14
c0 name='3D Control - Switch' on
take a2-lr-on hw:ES1869,0 sweep-lr-48k.wav 14
take a2-lr-on2 hw:ES1869,0 sweep-lr-48k.wav 14
c0 name='3D Control - Switch' off
c0 name='PCM Playback Volume' 0,0
# the Mic jack, mono
c1 name='Master Playback Volume' 175,175
c0 name='Mic Playback Volume' 15,15
take mic-off hw:VXPocket,0 sweep-48k.wav 13
c0 name='3D Control - Switch' on
take mic-on hw:VXPocket,0 sweep-48k.wav 13
c0c name='3D Control - Mono Switch' on
take mic-mono hw:VXPocket,0 sweep-48k.wav 13
ls -l $D/*.wav | wc -l
