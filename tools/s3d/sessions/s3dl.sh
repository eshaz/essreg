#!/bin/sh
# s3dloop on the ES1869: the processor's output recorded (Capture Source
# 7) and fed back a delay later, with the effect off and on
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
D=/var/tmp/s3dl
cd $D || exit 1
alsactl -f $D/before.state store || exit 1
trap "alsactl -f $D/before.state restore && echo mixer restored" EXIT
trap 'exit 1' INT TERM
c0() { amixer -q -c ES1869 cset "$@" || echo "amixer failed: $*" >&2; }
{ date; uname -v; } > meta.txt
amixer -c ES1869 cget name='Capture Source' > source.txt 2>&1
c0 name='Capture Source' 7
c0 name='Capture Switch' on
c0 name='Record Monitor' off
c0 name='Master Playback Volume' 40,40
c0 name='PCM Playback Volume' 15,15
c0 iface=CARD,name='3D Control - Limit Switch' off
c0 name='3D Control - Level' 63
for v in Capture; do amixer -c ES1869 cget name="$v Volume" >> source.txt 2>&1; done
amixer -c ES1869 contents > mix.txt
c0 name='3D Control - Switch' off
./s3dloop -d hw:ES1869,0 -i prog.wav -o take-off.wav -D 150 -g -12 > run-off.txt 2>&1
c0 name='3D Control - Switch' on
sleep 0.5
./s3dloop -d hw:ES1869,0 -i prog.wav -o take-on.wav -D 150 -g -12 > run-on.txt 2>&1
cat run-off.txt run-on.txt
