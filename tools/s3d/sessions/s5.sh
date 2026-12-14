#!/bin/sh
# s3d session 5: the limit's attack and release from the audio, ten values
# of 58h in groups that share (n + 1)(h + 1), with a watch of 5Eh
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
. /dev/shm/s3d/s2common.sh
R=$HOME/s3d/s3drun-s5
start s5
c0 name='PCM Playback Volume' 15,15
X="-w 5E@1 -w 50-5F@100"
for v in 148 73 241 31 51 240 15 119 63 243; do
  c0 iface=CARD,name='3D Control - Limit Rise Speed' $((v >> 4))
  c0 iface=CARD,name='3D Control - Limit Fall Speed' $((v & 15))
  d3 on 63 off on; sleep 4; take ar-$v ar hw:ES1869,0 ar.sched
done
lim_defaults
cat takes.txt
