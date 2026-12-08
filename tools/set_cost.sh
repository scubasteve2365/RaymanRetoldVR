#!/bin/sh
# Lab: GPU cost of the game's graphics settings, applied the way its own options screen does (mod command "set",
# perf.cpp). Uncapped (pace 0, fps 300), standing still, both eyes. Each test: baseline fps, the setting changed,
# fps again, the setting put back. The mod reads commands every 2 s and a change can hitch for a second or two,
# so each reading waits 8.5 s and averages the last two 2-second TICK lines.
# Lines: SETCOST <key> | <orig> -> <test> | base <fps> test <fps> | <ms saved>.
# usage: set_cost.sh <tag> "<key>|<test value>|<original value>" ...
L="py -3.12 C:/VRLab/tools/lab.py RaymanRetoldVR"
TAG=$1; shift
OUT=C:/VRLab/evidence/RaymanRetoldVR/$(date +%Y-%m-%d)/setcost_$TAG.txt
mkdir -p "$(dirname "$OUT")"
fpsnow() { sleep 8.5; $L tail 40 | grep " TICK " | tail -2 | sed 's/.*= \([0-9.]*\) fps.*/\1/' | awk '{s+=$1} END {printf "%.2f", s/NR}'; }
$L cmd "pace 0;fps 300" >/dev/null
for t in "$@"; do
  key=${t%%|*}; rest=${t#*|}; tv=${rest%%|*}; ov=${rest#*|}
  b=$(fpsnow)
  $L cmd "set $tv $key" >/dev/null
  x=$(fpsnow)
  $L cmd "set $ov $key" >/dev/null
  [ "$($L running)" = "yes" ] || { echo "SETCOST $key | $ov -> $tv | GAME STOPPED" | tee -a "$OUT"; exit 1; }
  echo "SETCOST $key | $ov -> $tv | base $b test $x | $(awk -v b=$b -v x=$x 'BEGIN{printf "%.2f ms", 1000/b-1000/x}')" | tee -a "$OUT"
done
echo "SETCOST done" | tee -a "$OUT"
