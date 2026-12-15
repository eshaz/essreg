# s3d session 2: what both halves share
#
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
D=/dev/shm/s3d
R=$HOME/s3d/s3drun
P=/sys/module/snd_es1869/parameters
cd $D || exit 1
c0() { amixer -q -c 0 cset "$@" || echo "amixer failed: $*" >&2; }
c1() { amixer -q -c 1 cset "$@" || echo "amixer failed: $*" >&2; }
d3() {  # SWITCH LEVEL MONO LIMIT, set while off, so that on resets the effect
  c0 name='3D Control - Switch' off
  c0 name='3D Control - Level' "$2"
  c0 iface=CARD,name='3D Control - Mono Switch' "$3"
  c0 iface=CARD,name='3D Control - Limit Switch' "$4"
  c0 name='3D Control - Switch' "$1"
}
lim_defaults() {
  c0 iface=CARD,name='3D Control - Limit Rise Level' 143
  c0 iface=CARD,name='3D Control - Limit Fall Level' 149
  c0 iface=CARD,name='3D Control - Limit Rise Speed' 9
  c0 iface=CARD,name='3D Control - Limit Fall Speed' 4
  c0 iface=CARD,name='3D Control - Limit Fixed Level' 128
}
take() {  # NAME VECTOR PLAYDEV [SCHEDULE]
  s=""
  [ -n "$4" ] && s="-s $D/$4"
  sudo nice -n -10 "$R" -p "$3" -c hw:VXPocket,0 -i "$D/$2.wav" -o "$D/$1.wav" -l "$D/$1.log" $s $X
  echo "$1 $?" >> "$D/takes.txt"
  amixer -c 0 contents > "$D/$1.mix"
}
setup() {
  c1 name='Master Playback Volume' 215,215
  c1 name='Capture Source' Mic
  c1 name='Mic Capture Volume' 1
  c0 name='Master Playback Volume' 55,55
  c0 name='Mic Boost (+26dB)' off
  c0 name='Audio 2 Output Rate' 1x
  c0 name='Audio 2 Rate Correction' Off
  c0 name='Audio 2 Treble Correction Playback Switch' off
  for n in PCM FM Aux Line Mic CD Mono; do c0 name="$n Playback Volume" 0,0; done
  c0 name='PCM Playback Volume',index=1 0,0
  lim_defaults
}
start() {  # TAG
  alsactl -f "$D/before-$1.state" store || exit 1
  RW0=$(cat $P/regs_write)
  # expanded now: at exit $1 is the script's, not start's
  trap "echo $RW0 | sudo tee $P/regs_write > /dev/null; alsactl -f $D/before-$1.state restore && echo mixer restored from before-$1.state || echo MIXER NOT RESTORED >&2" EXIT
  trap 'exit 1' INT TERM
  { date; cat /proc/cmdline; grep -m1 MHz /proc/cpuinfo; uname -v; } > "$D/meta-$1.txt"
  setup
}
