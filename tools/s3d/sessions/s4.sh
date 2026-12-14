#!/bin/sh
# s3d session 4, part $1: a (references, rise level 32 and 80), b (143, 192,
# 255) or c (52h's steps and the limit's rates); the band under the grid of
# the limit's two levels, with a watch of 5Eh
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
. /dev/shm/s3d/s2common.sh
start s4$1
c0 name='PCM Playback Volume' 15,15
X="-w 5E@2 -w 50-5F@100"
lim() {  # rise level (54h), fall level (56h)
  c0 iface=CARD,name='3D Control - Limit Rise Level' "$1"
  c0 iface=CARD,name='3D Control - Limit Fall Level' "$2"
}
grid() {  # rise levels
  for r in "$@"; do
    for f in 32 80 149 192 255; do
      lim $r $f
      d3 on 63 off on; sleep 3; take band-r$r-f$f band hw:ES1869,0
    done
  done
  lim_defaults
}
case $1 in
a)
  d3 off 63 off off; take band-off band hw:ES1869,0
  d3 on 63 off off; sleep 1; take band-on band hw:ES1869,0
  grid 32 80 ;;
b)
  grid 143 192 255 ;;
c)
  d3 on 63 off off; sleep 1; take lvl lvl hw:ES1869,0 lvl.sched
  for v in 0 3 7 15 16 48 112 240 148 255; do
    c0 iface=CARD,name='3D Control - Limit Rise Speed' $((v >> 4))
    c0 iface=CARD,name='3D Control - Limit Fall Speed' $((v & 15))
    d3 on 63 off on; sleep 4; take rates-$v rates hw:ES1869,0
  done
  lim_defaults ;;
esac
cat takes.txt
