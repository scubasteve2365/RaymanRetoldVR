#!/bin/sh
# Lab: GPU cost of hidden engine settings. Uncapped (pace 0, fps 300), standing still, both eyes.
# Each test: baseline fps, then the setting changed (poke every frame), then put back. Lines: SETCOST <name> base <fps> test <fps>.
# usage: settings_cost.sh "<name> <rva> <type> <test value> <original value>" ...
L="py -3.12 C:/VRLab/tools/lab.py RaymanRetoldVR"
fpsnow() { sleep 4.3; $L tail 40 | grep " TICK " | tail -2 | sed 's/.*= \([0-9.]*\) fps.*/\1/' | awk '{s+=$1} END {printf "%.2f", s/NR}'; }
$L cmd "pace 0" >/dev/null; $L cmd "fps 300" >/dev/null
for t in "$@"; do
  set -- $t
  b=$(fpsnow)
  $L cmd "poke $2 $3 $4" >/dev/null
  x=$(fpsnow)
  $L cmd "poke $2 $3 $5" >/dev/null; sleep 0.3; $L cmd "unpoke all" >/dev/null
  echo "SETCOST $1 base $b test $x" | tee -a C:/VRLab/evidence/RaymanRetoldVR/$(date +%Y-%m-%d)/setcost.txt
done
