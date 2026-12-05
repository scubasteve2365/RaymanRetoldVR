#!/bin/sh
# Lab: from a fresh launch to gameplay on lab save slot 2 (RigB). Uses A on the title, the main menu's Start and the slot
# screen (slot 2 is preselected), then Y/B for the intro's slap prompt. Never press X or S on the slot screen (delete).
L="py -3.12 C:/VRLab/tools/lab.py RaymanRetoldVR"
st() { $L tail 400 | grep "STATE gameplay" | tail -1; }
$L wait >/dev/null 2>&1; $L cmd "fakehz 72" >/dev/null
for i in $(seq 1 15); do $L pad "a:150 wait:2500" >/dev/null 2>&1; case "$(st)" in *"state 12 "*) break;; esac; done
sleep 2; $L pad "a:150 wait:3000" >/dev/null 2>&1      # title: press any key
$L pad "a:150 wait:3500" >/dev/null 2>&1                # main menu: Start -> slot screen (or straight to loading)
case "$(st)" in *"state 12 "*) $L pad "a:150 wait:3000" >/dev/null 2>&1;; esac   # slot screen: select slot 2
for i in $(seq 1 40); do case "$(st)" in *"state 19 "*|*"state 1 "*) break;; esac; sleep 3; done
for i in $(seq 1 70); do s=$(st); case "$s" in *"state 0 "*) echo "PLAY $s"; exit 0;; esac
  [ $i -gt 6 ] && $L pad "y:100 wait:300 y:100 wait:300 b:100 wait:300 b:100" >/dev/null 2>&1; sleep 4; done
echo "NOT IN PLAY: $(st)"; exit 1
