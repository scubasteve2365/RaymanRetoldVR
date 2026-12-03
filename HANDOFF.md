# Rayman Legends Retold VR: handoff

Updated 2026-12-03. Phase: **feasibility evening** (before build 1). Nothing has been handed to RigA yet.

## Where things stand

- Game on RigB: `E:\SteamLibrary\steamapps\common\Rayman Legends Retold`, exe `RaymanLegendsRetold_steam.exe` 1.1.0.0, buildid 26720422, sha256 `b06e8be0...a2472d`. RigA path and buildid: not recorded yet.
- Signature check: 63 of 63 match exactly once (2026-12-03).
- Steam on RigB: Steve's account but **online**; launches blocked by `tools\steam_state.py` until Steve sets offline mode, and turns off Ubisoft cloud save sync and Steam Cloud for the game.
- Saves: Ubisoft Connect folder (RE_NOTES "Saves and settings"), backed up to `C:\VRLab\backups\RaymanRetoldVR\saves_2026-12-03_1435\`.
- Probe 1 (`mod\`, `build\version.dll`) built, not run.

## How to launch on RigB

1. `py -3.12 C:\VRLab\games\RaymanRetoldVR\tools\launch.py` (runs the Steam check, logs it to `C:\VRLab\evidence\RaymanRetoldVR\steam_state.log`, then `lab.py RaymanRetoldVR launch`).
2. Build: `C:\VRLab\games\RaymanRetoldVR\mod\build.bat`, then `lab.py RaymanRetoldVR deploy`.

## Saves

- RigB folder: `C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher\savegames\7dba4ac9-5dc5-4793-82ef-dba02957f990\5731\`. Progress is `saveslot_0.save`; settings are `usersettings.save` and `usersettingsLocal.save` (leave RigB's own when copying); `cloudid.save` is Ubisoft cloud bookkeeping (leave RigB's own).
- The folder is named by Ubisoft account id, not Steam id, so with the same Ubisoft account on both rigs nothing is renamed. RigA's folder: same path expected, **not verified**.
- Steve's copy command on RigA (PowerShell), not run yet:
  `robocopy "C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher\savegames\7dba4ac9-5dc5-4793-82ef-dba02957f990\5731" "\\STEVE-OFFICE\VRDrop\_saves\RaymanRetoldVR\2026-12-03" saveslot_*.save`
- Install on RigB: game closed, back up the RigB folder to `C:\VRLab\backups\RaymanRetoldVR\saves_<date>_<time>\`, copy `saveslot_*.save` in. Ubisoft cloud sync must be off on RigB first. Loading his save on RigB: not proven yet.

## Phase 1 item table (first pass from the brief, section 6)

| Phase 1 item | Status | Why |
|---|---|---|
| Native stereo solved | Applies | Engine has its own Stereo3D path (HOOK_MAP); first test in the feasibility evening |
| DLSS in both eyes (only if the gate needs it) | Applies, likely needed | Streamline in the folder; `Gfx_DLSS::UpscaleInternal` takes the view |
| VSync off, frame limits off, mod's own cap | **Needs Steve** if the tick result says so | 60 cap is two globals written at init (HOOK_MAP section 4); tick is fixed 1/60 with accumulator and interpolation |
| Six VR-unfriendly effects off | Applies | AO, SSR, motion blur, chromatic aberration, bloom are engine settings; film grain not registered. Menu not seen yet |
| Ray-traced reflections | **Needs Steve** | Recommend off on RigB |
| RigB starting settings (about Medium, DLSS Balanced) | Applies | |
| Game speed holds at 72 Hz | Applies, **hard** | Measured by probe 1's TICK line |
| Panel layer by runtime (Auto only) | Applies | |
| Logging, render size check, non-blocking submit, CPU hygiene | Applies | |
| Menu open/close (both sticks 0.5 s, keyboard key) | Applies | Game's key bindings not read yet |
| Menu recenter, explanation area, resolution, menu placement | Applies | |
| HUD mode and placement | **Needs Steve** | Recommend HUD on the stage (diorama) |
| Stage distance, size, Depth rows | **Needs Steve** | Recommend in Phase 1 |
| Xbox pad plus keyboard key | Applies | |
| RigB virtual display above 60 Hz | Applies | |
| Offline only | **Needs Steve** | Recommend no firewall block at first |

## LESSONS_LEARNED.md entries checked (2026-12-03)

Not yet: nothing runs. To check before build 1: HDR option, DualSense (Phase 2), late-loaded DLL hooks (XInput1_4.dll ships in the game folder), game VSync or cap turned back on mid-session (the game re-requests its 60 limit every frame from the globals), headset slower than reported.
