#!/bin/sh
# Lab: GPU cost of the engine's named passes (mod command "skippass", perf.cpp; needs vrlab_pix.txt in the game folder).
# Uncapped (pace 0, fps 300), standing still. Per pass: base fps, pass skipped, fps, a screenshot, pass back on.
# Lines: SKIPCOST <name text> <occurrence> | base <fps> test <fps> | <ms saved> | shot <file>
# usage: skip_cost.sh <tag> "<name text>|<occurrence, 0 = every time>" ...
L="py -3.12 C:/VRLab/tools/lab.py RaymanRetoldVR"
TAG=$1; shift
OUT=C:/VRLab/evidence/RaymanRetoldVR/$(date +%Y-%m-%d)/skipcost_$TAG.txt
mkdir -p "$(dirname "$OUT")"
fpsnow() { sleep 8.5; $L tail 40 | grep " TICK " | tail -2 | sed 's/.*= \([0-9.]*\) fps.*/\1/' | awk '{s+=$1} END {printf "%.2f", s/NR}'; }
$L cmd "pace 0;fps 300" >/dev/null
for t in "$@"; do
  nm=${t%%|*}; n=${t#*|}
  b=$(fpsnow)
  $L cmd "skippass $nm $n" >/dev/null
  x=$(fpsnow)
  sh=$($L shot "skip_${TAG}_$(echo "$nm" | tr -c 'A-Za-z0-9_\n' '_')_$n" 2>/dev/null | tail -1)
  $L cmd "skippass off" >/dev/null
  [ "$($L running)" = "yes" ] || { echo "SKIPCOST $nm $n | GAME STOPPED" | tee -a "$OUT"; exit 1; }
  echo "SKIPCOST $nm $n | base $b test $x | $(awk -v b=$b -v x=$x 'BEGIN{printf "%.2f ms", 1000/b-1000/x}') | shot $sh" | tee -a "$OUT"
done
sleep 3; $L tail 200 | grep "CMD skippass" | tail -3 >> "$OUT"
echo "SKIPCOST done" | tee -a "$OUT"
