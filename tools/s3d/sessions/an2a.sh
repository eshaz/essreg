#!/bin/sh
# analyze session 2a's takes in $1, with tools/s3dvec.py's vectors in $2
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
W=$(cd "$(dirname "$0")/../../.." && pwd)
V=$(cd "${2:?usage: an2a.sh TAKES VECTORS}" && pwd) || exit 1
F="python3 $W/tools/s3dfit.py"
D=$1
cd "$D" || exit 1
for t in cal-off-1 cal-off-2 cal-on-1 cal-on-2; do
  $F take $V/cal.wav $t.wav -o $t.npz > an-$t.txt 2>&1 &
done
for t in ladder-63 ladder-32 ladder-0 ladder-off; do
  $F take $V/ladder.wav $t.wav -o $t.npz > an-$t.txt 2>&1 &
done
wait
$F take $V/r1.wav r1-a.wav -o r1-a.npz > an-r1-a.txt 2>&1 &
$F actions $V/r1.wav r1-a.wav r1-a.log > act-r1-a.txt 2>&1 &
$F ratio cal-on-1.npz cal-off-1.npz > ratio-on1-off1.txt 2>&1
$F ratio cal-on-2.npz cal-off-2.npz > ratio-on2-off2.txt 2>&1
$F ratio cal-off-2.npz cal-off-1.npz > ratio-off2-off1.txt 2>&1
$F ratio cal-on-2.npz cal-on-1.npz > ratio-on2-on1.txt 2>&1
wait
