#!/bin/sh
# Lab: rbscore while Rayman runs. Usage: sh tools/rb_runscore.sh <name> <x direction -1|1> [settings command...]
L="py -3.12 C:/VRLab/tools/lab.py RaymanRetoldVR"
G="E:/SteamLibrary/steamapps/common/Rayman Legends Retold"
D=C:/VRLab/evidence/RaymanRetoldVR/$(date +%Y-%m-%d)
n=$1; x=$2; shift 2
for c in "$@"; do $L cmd "$c" >/dev/null; done
sleep 1
$L pad "ls:$x,0:3500" >/dev/null 2>&1 &
sleep 2; $L cmd "rbscore $n" >/dev/null; wait; sleep 2
mv "$G"/${n}_*.bmp $D/ 2>/dev/null
py -3.12 C:/VRLab/games/RaymanRetoldVR/tools/rb_score.py $D/${n}_rebuilt.bmp $D/${n}_real.bmp $D/${n}_held.bmp
