#!/bin/sh
# s3d session 2b: the multitone on Audio 2, then the side jack (Mic) on the VX alone
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
. /dev/shm/s3d/s2common.sh
start s2b
c0 name='PCM Playback Volume' 15,15
d3 off 63 off off; take tf-off tf hw:ES1869,0
d3 on 63 off off; take tf-on tf hw:ES1869,0
d3 on 63 off on; take tf-lim tf hw:ES1869,0
d3 on 63 on off; take tf-mono tf hw:ES1869,0
d3 off 63 off off; take tfm-off tfm hw:ES1869,0
d3 on 63 off off; take tfm-on tfm hw:ES1869,0
d3 on 63 on off; take tfm-mono tfm hw:ES1869,0
d3 on 63 on on; take tfm-monolim tfm hw:ES1869,0
c0 name='PCM Playback Volume' 0,0
c0 name='Mic Playback Volume' 15,15
c1 name='Master Playback Volume' 175,175
d3 off 63 off off; take mono-off mono hw:VXPocket,0
d3 off 63 off off; take mono-off2 mono hw:VXPocket,0
d3 on 63 off off; take mono-on mono hw:VXPocket,0
d3 on 63 on off; take mono-mono mono hw:VXPocket,0
cat takes.txt
