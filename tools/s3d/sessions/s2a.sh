#!/bin/sh
# s3d session 2a: calibration sweeps, the ladder and the r1 writes, on Audio 2
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
. /dev/shm/s3d/s2common.sh
start s2a
c0 name='PCM Playback Volume' 15,15
for i in 1 2; do
  d3 off 63 off off; take cal-off-$i cal hw:ES1869,0
  d3 on 63 off off; take cal-on-$i cal hw:ES1869,0
done
c0 name='Master Playback Volume' 39,39
for lv in 63 32 0; do d3 on $lv off off; take ladder-$lv ladder hw:ES1869,0; done
d3 off 63 off off; take ladder-off ladder hw:ES1869,0
c0 name='Master Playback Volume' 55,55
echo 1 | sudo tee $P/regs_write > /dev/null
d3 on 63 off off; take r1-a r1 hw:ES1869,0 r1.sched
echo 0 | sudo tee $P/regs_write > /dev/null
cat takes.txt
