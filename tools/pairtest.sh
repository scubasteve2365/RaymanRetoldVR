#!/bin/sh
# Lab: does each submitted picture carry the pose it was drawn with? Alternating +-20 deg test yaw each game frame,
# grab eye pictures, compare each with steady +20 / -20 references, and read the sign the submit sent with it.
# usage: pairtest.sh <tag> <n>
L="py -3.12 C:/VRLab/tools/lab.py RaymanRetoldVR"; T=$1; N=${2:-6}
$L cmd "posetest 20 1 0" >/dev/null; sleep 0.8; $L cmd "grabeyes ${T}A" >/dev/null; sleep 1.5
$L cmd "posetest 20 2 0" >/dev/null; sleep 0.8; $L cmd "grabeyes ${T}B" >/dev/null; sleep 1.5
$L cmd "clearlog" >/dev/null 2>&1
for i in $(seq 1 $N); do $L cmd "posetest 20 3 30" >/dev/null; sleep 0.15; $L cmd "grabeyes ${T}C$i" >/dev/null; sleep 1.5; done
$L cmd "posetest 0 0 0" >/dev/null; sleep 0.5
$L tail 600 | grep "POSETEST pair\|grab both eyes\|GRAB big copy" > C:/VRLab/evidence/RaymanRetoldVR/$(date +%Y-%m-%d)/${T}_log.txt
