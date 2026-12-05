# Rayman Legends Retold VR: handoff

Updated 2026-12-04. Phase: **build 5 on RigA since 2026-12-04 about 22:00, waiting on Steve.** Build 5: version.dll sha256 `828938708a0b6bab...` (same code as the lab-tested build 5 dev `2408e2988de1fc3e...`, only the build name differs). Fixes Steve's build 4 report: (1) the world bent and swam with head movement: the engine's sideways projection offset is depth-dependent (RE_NOTES 'Build 5 findings'), so eyes are now drawn with equal left/right halves and turned inward for the 2 m HUD convergence; checked by script: turned views match pure-rotation geometry (match 0.967 vs noise 0.953), stereo dy 0 without the turn; (2) glued and oversized menus and videos: menu General tab, first row Game picture = Screen (default) puts the game's picture on a room-fixed screen 2.3 m wide at 2.5 m, 3D world for play; Auto needs a menu/video flag (Fable question). Effects off at VR start (chromatic aberration, bloom, motion blur, AO). RigB gameplay: 72.00 fps, game speed 1.0000, Screen toggles in gameplay and pause stable. Next: his report, riga_logs, riga_fpsvr, then the HUD panel and Auto.

**Goal change (Steve, 2026-12-04, after build 1 in his headset): no diorama stage.** He wants the full 3D world shown around him, as in the UEVR profiles for the Little Nightmares games (a side-scroller shown as a full rendered world, not a window). Full 3D view (`camvr 1`, eyes from the headset on the projection layer) is now the default; stage mode stays only as a lab command. Build 1 also showed the mod menu behind the stage (only its bottom edge visible): fixed by the projection layer (menu is the last layer) and, in stage mode, by opening the menu in front of the stage.

## Where things stand

- Game on RigB: `E:\SteamLibrary\steamapps\common\Rayman Legends Retold`, exe `RaymanLegendsRetold_steam.exe` 1.1.0.0, buildid 26720422, sha256 `b06e8be0...a2472d`. RigA path and buildid: not recorded yet.
- Signature check: 63 of 63 match exactly once (2026-12-03).
- Steam on RigB: Steve's account, **online** (Steve 2026-12-03, offline did not work with this game). Launch through Steam Play (`lab.json` launch steam). `tools\steam_state.py` checks Steam runs on his account; online is logged only. Never launch while he plays it on RigA. Ubisoft cloud save sync was still on at the probe 1 run: asked Steve.
- Saves: Ubisoft Connect folder (RE_NOTES "Saves and settings"), backed up to `C:\VRLab\backups\RaymanRetoldVR\saves_2026-12-03_1435\`. Lab slot is `saveslot_1.save` (slot 2); Steve's `saveslot_0.save` untouched.
- Probe 1 run 2026-12-03 (RE_NOTES "Probe 1 run"): 60 cap lifted by writing the two limit globals, game speed 1.000 at 72 and uncapped. Engine Stereo3D mode 2 gives two eyes in one frame at 72 fps, but gameplay picture is streaked (packing pass, not verified which). Zero-difference control not valid yet.
- Steve answered cap/tick, stereo route and cloud sync (2026-12-03). Items 4 to 7 (RT reflections off, HUD on stage, stage rows in build 1, DLSS per eye after measuring) go ahead on the recommendation unless he says otherwise.
- Probe 2 (2026-12-03, RE_NOTES "Probe 2"): the squeezed modes streak; Stereo3D mode 4 renders both eyes full size with DLSS, post and HUD, and the engine copies each finished eye out (SaveStereoTex). Grabbed both eyes of one gameplay frame: zero-difference passes, dy 0, eye distance moves them. Two eyes cost 415 to 265 fps uncapped, hold 72 at speed 1.000.
- First VR runs (2026-12-03 18:52 to 19:36, RE_NOTES "First VR runs"): OpenXR on the game's own queue, both eyes from the engine every frame, 72.00 fps at game speed 1.000 in gameplay through SteamVR (null headset). Last good build: groundwork D, version.dll sha256 `555bca94d217ba9e...`, openxr_loader.dll `b0d0eed4e2b6aeb3...`. Not handed to RigA.
- Stage mode (`camvr 2`, Ori VR's diorama): a window onto the play plane, shown as a 1.85 m stage at 1.0 m. Checked by script: zero-difference control passes, the play plane stays put, background and foreground move the right way for sideways, up and lean. The game keeps a 16:9 picture whatever the window size, so a full headset view per eye is not possible through the game's view; the stage fits that.
- Fixed: the game steps logic every frame (1.2x at 72) and pauses play when its window loses focus; VR now keeps the focus byte set.
- Lab: after `stop` with VR open, run `lab.py RaymanRetoldVR steamvr_off` before launching again, or Steam says "Game already running".
- Open: divergence risk for far scenery at Depth 1 (needs Depth and pop-out rows); periodic 20 to 29 ms frame spikes every few seconds (not traced); frame number not stamped in the eye images yet.
- Groundwork E (sha256 `2d61df9e2b025d8c...`, last good build): VR starts by itself with the stage on, verified on RigB 19:52.
- **Build 1** (2026-12-04, version.dll sha256 `fbac44773fda4743...`, openxr_loader.dll `b0d0eed4e2b6aeb3...`): native stereo stage plus the basic mod menu. Menu opens with both sticks held 0.5 s or Insert; tabs General (Recenter, Resolution, Reset, Close), Stage (distance, size, Depth), Mod Menu (distance, size, height); settings in `RaymanRetoldVR.ini` in the game folder. The game reads pads through Windows.Gaming.Input (not XInput): the menu blocks it there and in raw input while open. Present: the game already asks sync interval 0, the mod forces 0 in VR anyway. RigB lab run (title, intro cinematic, prologue at fakehz 72): 72.00 fps in 53 of 80 two-second windows, 71.5 to 72.0 in the rest, speed 0.994 to 1.004, one 28.9 ms and one 18.5 ms frame in about 3 minutes. Log `C:\VRLab\evidence\RaymanRetoldVR\2026-12-04\2026-12-04_build1_lab.log`. Saves untouched.
- Not verified on RigB (its Headset Window shows no quads): the menu and stage quads as seen in a headset, menu on top of the stage, comfort and scale.
- Next: Steve's headset test of build 1 (the performance gate). Then `riga_logs` and `riga_fpsvr`.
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
| VSync off, frame limits off, mod's own cap | Decided (Steve 2026-12-03) | Mod writes the limit globals to the OpenXR runtime's display rate (72, 90, whatever the headset reports; Steve 2026-12-03), game keeps its fixed 1/60 tick with blending, unless the blending looks obviously blurry in the headset. Measured speed 1.000 at 72 |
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
| Offline only | Moot | Steam stays online (Steve 2026-12-03); online features never used |
| Ubisoft cloud save sync on RigB | Decided (Steve 2026-12-03) | Left on: he has no active playthrough of this game |
| Stereo route | Decided (Steve 2026-12-03) | Fix the engine's built-in Stereo3D path first; own second view only if that stalls |

## LESSONS_LEARNED.md entries checked (2026-12-03)

Not yet: nothing runs. To check before build 1: HDR option, DualSense (Phase 2), late-loaded DLL hooks (XInput1_4.dll ships in the game folder), game VSync or cap turned back on mid-session (the game re-requests its 60 limit every frame from the globals), headset slower than reported.
