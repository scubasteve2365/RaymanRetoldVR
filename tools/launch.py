"""Launch Rayman Legends Retold on RigB, only after the Steam state check passes.

    py -3.12 C:\\VRLab\\games\\RaymanRetoldVR\\tools\\launch.py

Runs tools\\steam_state.py, appends its output to C:\\VRLab\\evidence\\RaymanRetoldVR\\steam_state.log,
and runs `lab.py RaymanRetoldVR launch` only if every check passed. Exit code: lab.py's, or 1 when refused.
"""
import datetime
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LAB = r"C:\VRLab\tools\lab.py"
LOG = r"C:\VRLab\evidence\RaymanRetoldVR\steam_state.log"


def main():
    r = subprocess.run([sys.executable, os.path.join(HERE, "steam_state.py")], capture_output=True, text=True)
    os.makedirs(os.path.dirname(LOG), exist_ok=True)
    with open(LOG, "a", encoding="utf-8") as f:
        f.write(f"--- launch request {datetime.datetime.now():%Y-%m-%d %H:%M:%S}\n{r.stdout}")
    print(r.stdout.strip())
    if r.returncode != 0:
        print("LAUNCH REFUSED: Steam state check failed. Do no-game work and tell Steve.")
        return 1
    return subprocess.run([sys.executable, LAB, "RaymanRetoldVR", "launch"]).returncode


if __name__ == "__main__":
    sys.exit(main())
