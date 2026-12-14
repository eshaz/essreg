#!/bin/sh
# s3d session 3a: AutoSpace held and let go, with a watch of every mixer register
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
. /dev/shm/s3d/s2common.sh
start s3a
c0 name='PCM Playback Volume' 15,15
echo 1 | sudo tee $P/regs_write > /dev/null
X="-w 50-5F@2 -w 00-FF@100"
d3 on 63 off off; take probe-off probe hw:ES1869,0 probe.sched
d3 on 63 off on; take probe-lim probe hw:ES1869,0 probe.sched
d3 on 63 on on; take probe-monolim probe hw:ES1869,0 probe.sched
echo 0 | sudo tee $P/regs_write > /dev/null
cat takes.txt
