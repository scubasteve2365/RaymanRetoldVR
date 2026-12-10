# Rayman Legends Retold VR: handoff

Updated 2026-12-10 11:50. **Build 24 going to RigA: Rebuilt Stereo and alternate eye no longer stretched up/down.** sha256 1969335a64d23ad85bebd583bb0c42a093261d1f1d6d69db2bf40e55b0e33aed. RE_NOTES "Engine stereo vs plain mono": native stereo draws our camera correctly under head turn and tilt (about 3 %); plain mono ignores the up/down view and draws it at the eye picture's own shape (4208/3652 = 1.152), so the headset was told a view 13 % taller than drawn. Build 24 tells the headset the drawn view in mono (lab `monovfix 0` turns it off). Not run in game on RigB: the smoke test launch failed at 11:31 and 11:43 on a Ubisoft Connect sign-in error (NotAuthorized, 401), which only Steve can fix. Native's "not locked" feel is still open: next suspects pose timing and DLSS history on head motion.

Previous: 2026-12-10 07:15. **Build 23 going to RigA: "Motion timing" test row (Performance tab, second row): Game's (default) / Even.** sha256 19625f863fee9e20535dd2e0ca5ba8c3a937c0eb56fbe6e6acb4e21dc4b21f4a. At 72 Hz the game blends between its 60 Hz ticks with a biased factor (RE_NOTES "Frame pacing at 72 Hz"): uneven every 6th frame. Even = lab tickfix 1, verified live on RigB (blend 1.000, 0.832, 0.665, 0.502, 0.331, 0.164 every cycle). The game camera ignores the blend (same move per frame in every mode); what uses it (Rayman, enemies, world) is not verified, so Steve's A/B decides. Launch fix: launch.py closes a leftover SteamVR first (it held Steam's ShowInterstitials prompt). steam_state.py requires Steam Online (Steve 2026-12-09). Steve to check: run and jump with each setting, does the hitch or desync change.

Previous: 2026-12-09 21:55. **Build 22 on RigA: mod menu rows scroll (Performance rows were cut off).** sha256 041bea600b0eba7676ae0aa354739c10da7130a854e53fdde576ffe3945c7378. Findings on build 21 feedback in RE_NOTES "Steve's build 21 run": native has about 2.5 ms slack on RigA (7 % reprojected), Rebuilt depth equals Native, logic at 72 makes Rayman 9 % slower (not kept). Lab tickhz probe off by default.

Previous: 2026-12-08 23:05. **Build 21 on RigA (deployed 23:00), waiting on Steve: Rebuilt Stereo as a comparison option.** version.dll sha256 1b875aa3423a18247817ffa4f872387ac119b71385793d5b8059ae678dcf072b, buildid 26941194 on both rigs. Performance tab first row "Stereo": Native (default) / Rebuilt Stereo (the game draws one eye a tick, the other eye is rebuilt from depth for the same tick; all 12 steps of standards REBUILT_STEREO.md done, RE_NOTES "Rebuilt Stereo step 1" to "steps 4 to 9"). RigB 4208x3652 uncapped: native 61 fps, Rebuilt Stereo 95 fps. Running, rebuilt eye vs real eye 28.8 dB (a one-tick-old picture 19.9). Gate not passed: Rebuilt Stereo is for comparison only. Steve to check: speed and look of both rows in the treehouse and a level, edges of near things, one eye looking different. Launch note: after every `lab.py stop` run tools/ubi_clean.sh (leftover Ubisoft launcher blocks the next launch and can stick Steam on a "Game already running" box). Evidence 0.001 GB.

Updated 2026-12-08 06:40. **Build 16 on RigA, waiting on Steve: works on the patched game (buildid 26941194) and the old one.** sha256 6804566531556540a2c5cf467449e56b0ac85d3df23130db24ecc7ff1d3113d9. The game updated 2026-12-07; build 15 lost DLSS per eye, the state reader and the HUD hooks on it. Build 16 maps every fixed address per version (RE_NOTES 'Port to 26941194'). RigB treehouse, Balanced, uncapped: 3760x3264 68 fps, 3000 wide 90, 2600 wide 104; RigB would not hold 72 at Steve's eye size either (corrects the 12-07 table). Next: GPU capture of the full-eye-size passes. Evidence 0.01 GB.

Previous: 2026-12-06 20:45. **Build 15 on RigA, waiting on Steve: logs every graphics setting (SETALL)** so his settings can be matched on RigB. sha256 2c7772505650d5ce03b852422f97a91b76bc3091007adf082d7adac41a0e6914. Biased = the game's dynamic mode (use Fixed). Asked Steve for photos of his Graphics/Advanced pages and 30 s standing in the hub. Evidence 0.015 GB.

Previous: 2026-12-06 20:00. **Build 14 on RigA, waiting on Steve: DLSS no longer switches off.** version.dll sha256 1edc2ace942cf03d0aeda424a965ef1353cd08558d22edf80711f6ead8537991. Steve's build 13 run: DLSS went off in Dynamic upscaler mode and stayed off (the game caches a false answer until settings change); with DLSS on, 63 to 66 fps, frames 14.5 ms vs 13.9. Build 14: a false answer is asked again every 30 calls; Dynamic mode holds DLSS's optimal scale; `DLSSFALSE` logs why. RigB: cost follows the eye size (3760 wide 74 fps, 2600 wide 115 fps uncapped), not the game's render scale or UI. Steve to check: DLSS stays on in Dynamic and Fixed, fps at lower SteamVR resolution. Open: shadow squares, a menu row for DLSS per eye. Evidence 0.015 GB.

Previous: 2026-12-06 18:05. **Build 13 on RigA (deployed), waiting on Steve: DLSS in both eyes.** version.dll sha256 3ea2792ad3dccc2961cd86129deb94561343984eb9862429c2d56e4243bc8021. The game's DLSS setting did nothing in VR (once-a-frame guard failed the second eye and switched DLSS off). Now each eye gets DLSS with its own history (RE_NOTES 'Build 13'). RigB: 57 fps vs 37 at full size, stereo dy 0. Lab: `dlsseyes 0` turns it off. Steve to check: sharpness, fps, ghosting or one eye different, steadiness; keep the game's DLSS on (Balanced or Quality). Open: shadow squares (not on RigB yet), a menu row for DLSS per eye. Evidence 0.01 GB.

Updated 2026-12-06 14:45. **Build 12 on RigA (deployed), waiting on Steve.** version.dll sha256 a907a975f00aa0da44605a2503aa8fb4ae981e035bcc2f5512bfab83501a5246. Changes: Camera turns Locked by default (ini key CameraTurnLocked12), Resolution 100% by default (Resolution12), captures to the dated evidence folder. RigB findings (RE_NOTES 'Build 12 dev lab run'): the game is GPU-bound in VR (CPU floor 7.9 ms a frame at a tiny render size); pose pairing 6 of 6 under full load; shadow squares not reproduced on RigB. Steve to check: world steadiness with Locked, where the shadow squares show, fps at his SteamVR resolution (100% will not hold 72 on RigA until DLSS per eye). Evidence: 0.01 GB (keep 9.5 MB). Next: DLSS per eye.

Updated 2026-12-06 14:15. **Build 12 in progress on RigB, build 11 still on RigA.** Build 12 so far: Resolution back to 100% by default (Steve: people set resolution in SteamVR or VDXR first; ini key Resolution12), mod captures go to evidence\RaymanRetoldVR\<date>. Evidence first pass (RULES.md "Cleaning up evidence"): 10761 MB to 14 MB, 636 files deleted, 10 proofs kept in keep\ (9.5 MB), logged in evidence\CLEANUP_LOG.md. Evidence now 0.01 GB. Lab run blocked at 13:50: RigB Steam showed "This account logged in on another computer" (Steve playing on RigA), so no launch; Steam left as is. Next on RigB: shadow squares, CPU ceiling test at a tiny render scale, pose pairing under load, then DLSS per eye.

Updated 2026-12-06 12:50. **Build 11 on RigA, waiting on Steve** (RE_NOTES "Build 11"): the game runs no upscaler in VR (DLSS gets zero calls with stereo on), so eyes were drawn at 59% and blown up with no smoothing. Build 11 draws them at full size, Resolution row (default 70%) sets the cost; level depth of field off. version.dll sha256 42c6192361ece0f94f82bab2db313c3ae81a10184d3929921fe8678575c1b192. Next: DLSS per eye.

Updated 2026-12-05 15:50. **Build 8 going to RigA: fixes for the world jitter and the mod's slowdown** (RE_NOTES "Build 8"): each picture sent with the pose it was drawn with, locked head pose, own GPU queue for the headset, game frames paced on xrWaitFrame, 3D world default with all UI on the panel. Steve to check: world steady when turning the head, fpsVR reprojection (build 7 was 30%, app CPU 18.8 ms). RigB's compositor runs only 48/s, so pacing can only be judged on RigA. Lab commands if it is worse: `pace 0`, `pair 0 0`.

Updated 2026-12-05 13:15. **Build 7 on RigA (deployed 2026-12-05), waiting on Steve: the game's HUD on its own panel fixed in the room** while you play in the 3D world (General tab "Game HUD in 3D": Panel default / Hidden / In your view; View tab "HUD size"). version.dll sha256 `27ad63ac1a9e2903...`, mod commit e628fc2. How: the left eye's UI target (found between the menus and HUD drawers) is swapped for our own texture, the right eye draws no UI, both eyes show no HUD, the panel sits where the screen is (RE_NOTES "HUD on its own panel"). RigB: panel layer costs 0.3 to 2 fps (69.7 to 71.8 with it, 72.00 without) in SteamVR's compositor; the redirect itself is free. Not seen in a headset yet: RigB shows no quads. Build 6 notes follow.

Updated 2026-12-05. Phase: **build 6 on RigA since 2026-12-05 09:46 (deployed), waiting on Steve.** version.dll sha256 `7eb6ed53f701a98a...`. Game picture Auto by default: 3D world in play, the game's menus, pause, loading screens and videos on the room-fixed screen, chosen from the game's own state (HOOK_MAP 8). In the 3D world the game's HUD is hidden (General tab row "Game HUD in 3D": Hidden / Shown, Shown follows the head). xrEndFrame on the XR worker. Mod cost: about 0.1 ms CPU, 0.7 ms GPU per frame. Tested on RigB in play: Auto 3D, no HUD, pause on the screen, 72.00 fps speed 1.0000. Open: Steve wants the in-play HUD on a room-fixed panel in 3D; the game draws its UI straight onto each eye (RenderUIEarly), no separate UI picture found (RE_NOTES 'Build 6, UI probes'); next options put to Steve. Screen mode with depth (Ori style) after that. Build 5: `828938708a0b6bab...`.

**Goal change (Steve, 2026-12-04, after build 1 in his headset): no diorama stage.** He wants the full 3D world shown around him, as in the UEVR profiles for the Little Nightmares games (a side-scroller shown as a full rendered world, not a window). Full 3D view (`camvr 1`, eyes from the headset on the projection layer) is now the default; stage mode stays only as a lab command. Build 1 also showed the mod menu behind the stage (only its bottom edge visible): fixed by the projection layer (menu is the last layer) and, in stage mode, by opening the menu in front of the stage.


## Build 20 on RigA (2026-12-08 16:36, deployed)

version.dll sha256 ef2b494a056e15b5 (includes the perf thread's lab probes, inert unless commanded). New mod menu tab
"Performance": Ray traced lighting, DLSS output size, DLSS model, Shadows, Fog, Reflection probes, Water. Each applies
live and Game's restores the game's own value (RE_NOTES "Build 20: Performance tab tested on RigB" has the ms table).
Steve to test: try rows one at a time in the first level and say which to keep. Also: Camera turns is "With the game" in
his ini; the lab default is Locked.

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
## Performance pass (2026-12-08, lab build 19p, sha256 c20f199472b9afa70ee8f4c34fdbe0da2d0563a6f50c92698dac8eab7a897966, RigB only)

- Full numbers: RE_NOTES.md "Performance pass". No single wasteful pass found. At Steve's eye size on the 4090: DLSS for both eyes 3.0 ms, everything the engine draws about 8 ms, ray traced lighting 3 ms more.
- New lab tools: `set <value> <key>` and `setlist` (the game's own settings path, works live), `slskip`, `dlsspreset`, `rtlight`, `dlssforce -1`, GPU pass names in PIX (`vrlab_pix.txt`), engine options by `vrlab_opts.txt`, `tools\set_cost.sh`, `tools\pix_markers.py`. All inert without a lab command or lab file.
- Candidate menu rows for the build thread, with what they save on RigB: DLSS output size (the game's "Post Effects Render Resolution Scale", 0.875 now; 0.5 saves 1.8 ms), DLSS model J -> F 0.76 ms, shadows Medium -> Off 1.0 ms, reflection probes off 0.7 ms, fog off 0.5 ms, water lowest 0.4 ms. All together with scale 0.75 and shadows Low: 91.5 -> 121 fps (ray tracing off), 71.5 -> 88.5 (on). Needs Steve's eyes for the picture cost.
- RigB's game folder holds build 19p (build 19 plus the probes). RigA still has build 19.

## Pass skip test (run 2026-12-08, results in RE_NOTES.md "Pass skip test": no pass worth skipping or sharing beyond the settings rows; method kept below)

Goal: a table of ms saved per named engine pass, so Steve only judges the ones worth it. Lab only, needs `vrlab_pix.txt` in the game folder (arms the marker probe; remove it after).

How to skip a named pass (all in `mod\src\perf.cpp` and `hud.cpp`):
1. `MarkerHook(ctx, isEnd, id, r9)` already sees every pass begin and end with its name (`MarkName(id)`) and the command list being recorded (`CtxList(ctx)`). Keep the engine call (`g_markOrig`) exactly as now, so its depth counter stays right.
2. Add a skip list (name substrings, set by a command such as `skippass <text>` and `skippass off`). On a begin whose name matches, put the list pointer in a small "skipping" set together with a nesting count; count nested begins and ends; remove it at the matching end. Guard the set with a mutex or keep it per thread (several threads record lists).
3. In the command list hooks, drop the call when its list is in the set: `HookDraw` and `HookDrawIdx` exist in hud.cpp (vtable slots 12 and 13). Add the same for Dispatch (slot 14) and ExecuteIndirect (slot 59); most post passes are dispatches. Drop only draws and dispatches, never barriers, clears or state calls, so resource states stay valid.
4. Count per frame how many times each name begins (`passcount` command, log once). A name seen once per frame is already shared between the eyes, twice means per eye. This answers which passes repeat.

How to measure: as `tools\set_cost.sh` does. `clientsize 3760 3264;pace 0;fps 300`, treehouse, standing still. Per pass: wait 8.5 s, average the last two TICK fps, `skippass <name>`, wait 8.5 s, read again, `skippass off`. ms saved = 1000/base - 1000/test. Run one script at a time. Take a `shot` for each skipped pass and look at it: a skipped pass leaves its target stale, so some will break the picture, which is expected and rules that pass out. Base is about 91 fps with ray tracing off.

Passes to try first (names from `docs\markers_26941194.txt`, replay ms for both eyes): `Gfx_PostEffectTransform::TransformAndBlendUI` 0.24, `SSS2` 0.15, `Gfx_ParticleManager::CreateGpuParticleCollisionDepthAndNormals` 0.09, `Gfx_ParticleManager::RenderParticleLightVolume` 0.14, `Gfx_Scattering::UpdateScatteringVolume` 0.61 and `TraceDistantScattering` 0.18 (compare with the fog setting, 0.52), `Gfx_WaterManager::UpdateWaterWaves_2` 0.22, `Gfx_ViewHelper::ComputeResolvedShadows` 0.20, `Gfx_GBufferFinalizer::ModifyGBuffer` 0.21, `Gfx_PostEffectDownsamples::StableDownsampleMulti` 0.09, `Gfx_ViewHelper::RenderPostEffects` 0.17 (bloom, glare, depth of field live here), `SB::OnPostFXTag` 0.08. Do not skip `Gfx_PostEffectTAA::Render` (DLSS sits there), the depth pass, G-buffer or `ToneMapAndComposite`.

Shareable work (once for both eyes) to check with `passcount`: water waves, particle light volume, shadow maps, scattering volume. If one runs twice, skipping it for the second eye only (the mod knows which eye is being drawn) is the test: saving and a screenshot of both eyes.

After the run: put results in RE_NOTES.md, delete captures, remove `vrlab_pix.txt`, `steamvr_off` before each relaunch.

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

## Build 17 (lab only, 2026-12-08, sha256 b06042a3ae00f524b07be7e0c9414d0827f9be3528121ecda55b42b1d1ffc47f)
PIX GPU capture support for RigB (needs `vrlab_pix.txt` in the game folder, which is removed after use). Not handed off; RigA stays on build 16. GPU capture result: RE_NOTES "GPU capture at Steve's eye size".

## Build 18 (2026-12-08, sha256 bde6c40b0f8b3e01613cba7528ceb272ba5ba300e5a2bb6116fa0efbd1f43ea9)
Build 17 plus a View tab row "Ray traced lighting" (Off by default, Steve's call to weigh in the headset). Off: about 86 fps on RigB at 3760x3264 instead of 72, flatter picture.
