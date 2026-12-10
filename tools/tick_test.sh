#!/bin/sh
# Lab: camera trace while Rayman runs right 3 s, with logic step set by `tickhz <n>` (0 = game's own). Prints camtrace summary.
L="py -3.12 C:/VRLab/tools/lab.py RaymanRetoldVR"; D=C:/VRLab/evidence/RaymanRetoldVR/$(date +%Y-%m-%d); t=$1; hz=$2; x=${3:-1}
$L cmd "tickhz $hz" >/dev/null; sleep 2
$L pad "ls:$x,0:3500" >/dev/null 2>&1 & sleep 1.2; $L cmd "camtrace 150" >/dev/null; wait; sleep 1
$L tail 400 | grep CAMTRACE | tail -150 > $D/$t.txt
py -3.12 C:/VRLab/games/RaymanRetoldVR/tools/camtrace.py $D/$t.txt | tail -6
