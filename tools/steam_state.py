"""Steam state check for Rayman Legends Retold VR on RigB.

Run before every `lab.py RaymanRetoldVR launch` and keep its output with the launch log.
The game is excluded from Steam Family sharing, so RigB runs it on Steve's own Steam
account in Steam offline mode (Steve, 2026-12-03). All three must hold:

  1. steam.exe is running
  2. the signed-in account is Steve's (not the VR Lab account)
  3. Online state is logged only. Steve, 2026-12-03 19:39 UTC: "Im leaving Steam Online, I couldnt' get
     offline to work right with this title." So online is allowed; never launch while he plays it on RigA,
     and if Steam shows "logged in on another computer", click Cancel and stop.

Exit code 0 = all pass, 1 = a check failed (do not launch), 2 = could not read state.
This script only reads files and the process list. It never changes Steam.
"""
import datetime
import os
import re
import subprocess
import sys

STEAM = r"C:\Program Files (x86)\Steam"
STEVE_STEAMID64 = "76561198202688108"   # account scubasteve2365, userdata 242422380
VRLAB_STEAMID64 = "76561198607354244"   # VR Lab account, userdata 647088516


def parse_vdf(text):
    """Tiny VDF parser: nested dicts of strings."""
    tokens = re.findall(r'"((?:[^"\\]|\\.)*)"|([{}])', text)
    root, stack, key = {}, [], None
    cur = root
    for s, brace in tokens:
        if brace == "{":
            new = {}
            cur[key] = new
            stack.append(cur)
            cur, key = new, None
        elif brace == "}":
            cur = stack.pop() if stack else root
        elif key is None:
            key = s
        else:
            cur[key] = s
            key = None
    return root


def steam_start_time():
    """Start time of steam.exe as a naive local datetime, or None if not running."""
    ps = ("$p = Get-Process steam -ErrorAction SilentlyContinue | Select-Object -First 1; "
          "if ($p) { $p.StartTime.ToString('yyyy-MM-dd HH:mm:ss') }")
    out = subprocess.run(["powershell", "-NoProfile", "-Command", ps],
                         capture_output=True, text=True, timeout=30).stdout.strip()
    if not out:
        return None
    return datetime.datetime.strptime(out, "%Y-%m-%d %H:%M:%S")


def autologin_user():
    try:
        out = subprocess.run(["reg", "query", r"HKCU\Software\Valve\Steam", "/v", "AutoLoginUser"],
                             capture_output=True, text=True, timeout=15).stdout
        m = re.search(r"AutoLoginUser\s+REG_SZ\s+(\S+)", out)
        return m.group(1) if m else None
    except Exception:
        return None


def main():
    ok = True
    lines = []
    now = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    lines.append(f"STEAMSTATE time {now}")

    start = steam_start_time()
    if start is None:
        lines.append("STEAMSTATE FAIL steam.exe is not running")
        ok = False
    else:
        lines.append(f"STEAMSTATE ok   steam.exe running since {start}")

    try:
        users = parse_vdf(open(os.path.join(STEAM, "config", "loginusers.vdf"), encoding="utf-8").read())["users"]
    except Exception as e:
        print("\n".join(lines + [f"STEAMSTATE ERROR cannot read loginusers.vdf: {e}"]))
        return 2

    auto = autologin_user()
    recent = [sid for sid, u in users.items() if u.get("MostRecent") == "1"]
    if recent:
        sid, how = recent[0], "MostRecent"
    else:
        match = [sid for sid, u in users.items() if auto and u.get("AccountName", "").lower() == auto.lower()]
        sid, how = (match[0], "AutoLoginUser") if match else (next(iter(users)), "only entry")
    u = users[sid]
    lines.append(f"STEAMSTATE info account {u.get('AccountName')} ({sid}) picked by {how}; "
                 f"{len(users)} account(s) in loginusers.vdf; AutoLoginUser {auto}")
    if sid == STEVE_STEAMID64:
        lines.append("STEAMSTATE ok   signed in to Steve's account")
    elif sid == VRLAB_STEAMID64:
        lines.append("STEAMSTATE FAIL signed in to the VR Lab account: this game will not start")
        ok = False
    else:
        lines.append(f"STEAMSTATE FAIL unknown account {sid}")
        ok = False

    # Steve 2026-12-09: Steam must be Online before every Rayman launch.
    if u.get("WantsOfflineMode") == "1":
        lines.append("STEAMSTATE FAIL WantsOfflineMode 1: Steam is in offline mode, Steve wants it Online for Rayman launches")
        ok = False
    else:
        lines.append(f"STEAMSTATE ok   WantsOfflineMode {u.get('WantsOfflineMode')} (online mode)")

    # connection_log: any "Logged On" since steam.exe started means it is online now.
    try:
        log = open(os.path.join(STEAM, "logs", "connection_log.txt"), encoding="utf-8", errors="replace").read().splitlines()
        last_on = None
        last_line = ""
        for ln in log:
            m = re.match(r"\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)\]", ln)
            if not m:
                continue
            t = datetime.datetime.strptime(m.group(1), "%Y-%m-%d %H:%M:%S")
            last_line = ln
            if "[Logged On" in ln and (start is None or t >= start):
                last_on = ln
        lines.append(f"STEAMSTATE info connection_log last line: {last_line[:160]}")
        # The state now is the tag of the last state line ([Logged On, ...], [Connecting, ...], [Logged Off, ...]).
        # 2026-12-06: a "logged in on another computer" sign-in box left Steam at [Connecting] while an earlier
        # [Logged On] still passed; online mode now needs the last state to be Logged On.
        state = ""
        for ln in log:
            m2 = re.match(r"\[[^\]]+\] \[([A-Za-z ]+),", ln)
            if m2:
                state = m2.group(1)
        lines.append(f"STEAMSTATE info connection state now: {state or 'unknown'}")
        if state != "Logged On":
            lines.append("STEAMSTATE FAIL Steam is not Online (last connection state is not Logged On: sign-in box? 'logged in on another computer'?)")
            ok = False
        else:
            lines.append("STEAMSTATE ok   Steam is Online (Logged On)")
            if last_on:
                lines.append(f"STEAMSTATE info logged on since it started: {last_on[:160]}")
        # A launch stuck in Steam ("Launching..." box, STOP shown, no game) blocks the next launch.
        try:
            con = open(os.path.join(STEAM, "logs", "console_log.txt"), encoding="utf-8", errors="replace").read().splitlines()
            la = [ln for ln in con if "AppID 4084710" in ln and "LaunchApp" in ln]
            if la and "waiting for user response" in la[-1]:
                running = "RaymanLegendsRetold" in subprocess.run(["tasklist"], capture_output=True, text=True).stdout
                import ctypes
                titles = []
                cb = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)(
                    lambda h, l: (titles.append(ctypes.create_unicode_buffer(64)) or ctypes.windll.user32.GetWindowTextW(h, titles[-1], 64) or True))
                ctypes.windll.user32.EnumWindows(cb, 0)
                launching = any(t.value == "Launching..." for t in titles)
                if not running and launching:
                    lines.append("STEAMSTATE FAIL Steam is stuck on an earlier launch: " + la[-1][:140])
                    ok = False
        except Exception as e:
            lines.append(f"STEAMSTATE info cannot read console_log.txt: {e}")
    except Exception as e:
        lines.append(f"STEAMSTATE FAIL cannot read connection_log.txt: {e}")
        ok = False

    lines.append("STEAMSTATE RESULT " + ("PASS: launch allowed" if ok else "FAIL: do not launch, tell Steve"))
    print("\n".join(lines))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
