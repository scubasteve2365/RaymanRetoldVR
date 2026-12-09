#!/bin/sh
# Lab: rebuilt minus held dB over 4 runs (right, left, right, left). Usage: sh tools/rb_sweep.sh <tag> [settings...]
t=$1; shift; s=0; i=0
for x in 1 -1 1 -1; do i=$((i+1))
  o=$(sh C:/VRLab/games/RaymanRetoldVR/tools/rb_runscore.sh ${t}$i $x "$@")
  rb=$(echo "$o" | sed -n 's/rebuilt vs real: \([0-9.]*\).*/\1/p'); hd=$(echo "$o" | sed -n 's/held  vs real: \([0-9.]*\).*/\1/p')
  echo "  run $i: rebuilt $rb held $hd"; rm -f C:/VRLab/evidence/RaymanRetoldVR/$(date +%Y-%m-%d)/${t}${i}_*.bmp
done
