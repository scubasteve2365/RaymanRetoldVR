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
    # 2026-12-10: a launch while SteamVR (AppID 250820) still runs from the last session sits in Steam's
    # "ShowInterstitials" prompt with no dialog shown, and goes on the moment SteamVR exits. Close it first
    # (lab.py steamvr_off only closes it when no game runs and no other game holds RigB).
    if "vrserver.exe" in subprocess.run(["tasklist"], capture_output=True, text=True).stdout:
        print("LAUNCH SteamVR still running from an earlier session: closing it first")
        subprocess.run([sys.executable, LAB, "RaymanRetoldVR", "steamvr_off"])
        if "vrserver.exe" in subprocess.run(["tasklist"], capture_output=True, text=True).stdout:
            print("LAUNCH REFUSED: SteamVR is still running (another game may hold RigB); Steam would stall on its prompt.")
            return 1
    rc = subprocess.run([sys.executable, LAB, "RaymanRetoldVR", "launch"]).returncode
    if rc != 0:
        # Ubisoft Connect sometimes stops its own start ("Cannot switch modes after logging in") and the game exits at once.
        # A second try has worked every time so far (RE_NOTES "Probe 2"). Only one retry: each try may count for Denuvo.
        print("LAUNCH no game window: trying once more (Ubisoft Connect start race)")
        rc = subprocess.run([sys.executable, LAB, "RaymanRetoldVR", "launch"]).returncode
    return rc


if __name__ == "__main__":
    sys.exit(main())
