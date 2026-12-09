#!/bin/sh
# Lab: Rebuilt Stereo snapshot while Rayman runs; prints stereo_check and sharpness (Laplacian variance) of each eye.
L="py -3.12 C:/VRLab/tools/lab.py RaymanRetoldVR"; G="E:/SteamLibrary/steamapps/common/Rayman Legends Retold/vrlab_snaps"
D=C:/VRLab/evidence/RaymanRetoldVR/$(date +%Y-%m-%d); t=$1; x=$2; shift 2
for c in "$@"; do $L cmd "$c" >/dev/null; done; sleep 1
$L pad "ls:$x,0:3000" >/dev/null 2>&1 & sleep 2; $L cmd snapshot >/dev/null; wait; sleep 3
f=$(ls -t "$G" | grep _left.jpg | head -1); b=${f%_left.jpg}; mv "$G"/${b}_left.jpg $D/${t}_left.jpg; mv "$G"/${b}_right.jpg $D/${t}_right.jpg
py -3.12 C:/VRLab/games/RaymanRetoldVR/tools/stereo_check.py $D/${t}_left.jpg $D/${t}_right.jpg | head -1 | cut -c1-110
py -3.12 -c "
import numpy as np; from PIL import Image
for s in ('left','right'):
  a=np.asarray(Image.open('$D/${t}_'+s+'.jpg').convert('L'),float)
  l=a[1:-1,1:-1]*4-a[:-2,1:-1]-a[2:,1:-1]-a[1:-1,:-2]-a[1:-1,2:]; print('  sharp',s,round(l.var(),1))"
