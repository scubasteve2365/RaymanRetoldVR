#!/bin/sh
# Lab: after `lab.py RaymanRetoldVR stop`, close the Ubisoft starter left behind so upc.exe exits too.
# Without this, the next launch waits on the old process (Steam AppError_16) and the launch after that sticks on a
# "Game already running" dialog that only a person at RigB can close (RE_NOTES "Launch blocked on RigB Steam").
tasklist | grep -qi RaymanLegendsRetold && { echo "game still running, not touching Ubisoft"; exit 1; }
taskkill //F //IM UbisoftGameLauncher.exe >/dev/null 2>&1
for i in $(seq 1 20); do tasklist | grep -qi -E "upc.exe|UplayWebCore" || { echo "ubisoft closed"; exit 0; }; sleep 2; done
echo "upc still running"; exit 1
