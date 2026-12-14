#!/bin/sh
# analyze session 2b's takes in $1, with tools/s3dvec.py's vectors in $2
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
W=$(cd "$(dirname "$0")/../../.." && pwd)
V=$(cd "${2:?usage: an2b.sh TAKES VECTORS}" && pwd) || exit 1
F="python3 $W/tools/s3dfit.py"
cd "$1" || exit 1
for t in tf-off tf-on tf-lim tf-mono; do
  $F take $V/tf.wav $t.wav -o $t.npz > an-$t.txt 2>&1 &
done
for t in tfm-off tfm-on tfm-mono tfm-monolim; do
  $F take $V/tfm.wav $t.wav -o $t.npz > an-$t.txt 2>&1 &
done
wait
for t in mono-off mono-off2 mono-on mono-mono; do
  $F take $V/mono.wav $t.wav -o $t.npz > an-$t.txt 2>&1 &
done
wait
$F ratio mono-on.npz mono-off.npz > ratio-mono-on.txt 2>&1
$F ratio mono-mono.npz mono-off.npz > ratio-mono-mono.txt 2>&1
$F ratio mono-off2.npz mono-off.npz > ratio-mono-off2.txt 2>&1
