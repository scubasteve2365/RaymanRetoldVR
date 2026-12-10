# Rayman Legends Retold VR: RE notes

Every finding names the game build it was made on. Static findings from the reversing pass are in `HOOK_MAP.md`.

## The exe and the install on RigB (2026-12-03)

Read on disk on RigB, buildid 26720422, exe sha256 `b06e8be021b15354d59952db392f4087847a4cd03ddc22d463223acff4a2472d`.

| Item | Value | How |
|---|---|---|
| Folder | `E:\SteamLibrary\steamapps\common\Rayman Legends Retold` | appmanifest_4084710.acf |
| Exe | `RaymanLegendsRetold_steam.exe`, 446,763,512 bytes, FileVersion 1.1.0.0 | sigcheck.py, pe_info.py |
| Steam buildid | 26720422, depot 4084711 manifest 5278953566545539371 | appmanifest |
| Signature check | 63 of 63 rows match exactly once, all at their HOOK_MAP addresses | `py -3.12 tools\sigcheck.py`, 2026-12-03 |
| DLLs in the folder | Streamline (sl.interposer, sl.common, sl.dlss, sl.dlss_d, sl.dlss_g, sl.pcl, sl.reflex), NGX (nvngx_dlss, nvngx_dlssd, nvngx_dlssg), FSR (amd_fidelityfx_dx12), XeSS (libxess, libxess_fg, libxell), amd_ags_x64, DirectStorage (dstorage, dstoragecore), dxcompiler, dxil, d3dcompiler_47, XInput1_4.dll (its own copy), steam_api64, Steam64, upc_r2_loader64, VMProtectSDK64, dbghelp, dbgcore, dbdata, folder `D3D12`, folder `steambot` | dir listing |
| Static imports usable for a proxy | VERSION.dll, WINMM.dll, dxgi.dll (only CreateDXGIFactory2), DINPUT8.dll. None is a KnownDLL on RigB | pefile, registry KnownDLLs |
| Proxy chosen | **version.dll** (17 exports, forwarded to System32). Not used by Streamline or the Ubisoft loader. Chain-loads `version_chain.dll` | |

## Saves and settings (2026-12-03)

- **Not in Documents.** Steam's own userdata has no folder for 4084710. The game saves through Ubisoft Connect:
  `C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher\savegames\7dba4ac9-5dc5-4793-82ef-dba02957f990\5731\`
  (`7dba4ac9-...` is Steve's Ubisoft account id, `5731` the game's Ubisoft product id). Files: `saveslot_0.save` (progress), `usersettings.save` (options), `usersettingsLocal.save`, `cloudid.save`. Written 13:39 to 13:42 on RigB during Steve's first launch.
- Format: 8-byte length, a 36-char hex hash, a 4-byte version, then a **zstd** stream (magic `28 B5 2F FD`). Decompresses with Python `zstandard`. Inside: key/value strings.
- `usersettings.save` holds these display keys only: `WindowedMode false`, `Resolution`, `GraphicsQuality`, `VSync false`, `Antialiasing true`, `MotionBlur false`, `ShadowQuality` (values of the enum keys are hashes). The engine graphics settings in HOOK_MAP section 5 (upscaler, AO, SSR, bloom, Stereo3D...) are not in it: where those are stored, and which the game's menu shows, is **not verified** until the game runs. Also `CameraShake false`, and the game's own `CloudSave false`.
- Machine ids: the folder is named by Ubisoft account id, the same on RigA if Steve uses the same Ubisoft account, so no renaming should be needed (**not verified** on RigA). RigA's copy of this folder is outside the game folder and Documents, so the RigA watcher cannot fetch it as it stands.
- Backup: `C:\VRLab\backups\RaymanRetoldVR\saves_2026-12-03_1435\` (all four files, sha256 match the originals).

## Steam and Ubisoft state on RigB (2026-12-03 14:33 local)

- Steam signed in to Steve's account (scubasteve2365, 76561198202688108, the only account in loginusers.vdf, AutoLoginUser). **Online**: `WantsOfflineMode 0`, connection_log `Logged On` at 14:05:29. `tools\steam_state.py` fails, so no launch. Steve asked to set offline mode.
- Ubisoft Connect `settings.yaml`: `syncsavegames: true` (cloud save sync on), `offline: false`. Steve asked to turn sync off.
- Steam Cloud for 4084710: no per-app `cloud` entry in localconfig.vdf, so Steam's default (on) applies; the game keeps no files in Steam userdata. Steve asked to turn it off for the game anyway.

## Probe 1 (version.dll, built 2026-12-03)

`mod\src\main.cpp`. No VR, no rendering. Signatures for the frame call, limit request, 60 write, tick update, stereo mode read and eye setup; globals decoded from their RIP-relative operands and compared with HOOK_MAP. The framework singleton pointer is a static RVA (0x87E70C0) with no signature yet, trusted only when the other signatures sit at their HOOK_MAP addresses: needs a signature before build 1. Frame counting by redirecting the main loop's `call` at exe+2C9AE2F (a call-site patch in `.tls`, not a protected body) to a stub that calls the original. Live commands: `fps`, `focussleep`, `stereo`, `eyedist`, `screensize`, `state`, `stopwrites`.

## Probe 1 run, 2026-12-03 15:31 to 15:40 (buildid 26720422, flat window 1920x1061 on the 60 Hz monitor, Medium*, DLSS Balanced then TAA)

Log kept: `C:\VRLab\evidence\RaymanRetoldVR\2026-12-03\probe1_run1.log`. Screenshots in the same folder.

**Launch.** Started with the exe directly, the game handed over to Ubisoft Connect, which asked for a log-in; Steve logged in. Steve: launch through Steam Play from now on (`lab.json` launch steam). Steam stays online (Steve). Ubisoft cloud save sync was still on in this run. The run made a new lab slot, `saveslot_1.save` (slot 2); Steve's `saveslot_0.save` was not touched (13:40 timestamp unchanged).

**Hooks.** Every probe signature matched once at its HOOK_MAP address. The frame call redirect worked (`HOOK frame call ... in place`, TICK lines every 2 s for the whole run). No crash, Denuvo did not object to the call-site patch in `.tls` this run.

**Decoding notes.**
- LIMIT_REQUEST: the first load is exe+8362234 and the second exe+8362230, the reverse of HOOK_MAP's min/max order. Both are written 60 by the game, so it did not matter here.
- EYE_SETUP_BODY: the second load decodes to exe+5399A9C (value 0.5, likely a constant), not the screen size global 0x848AFD8. The probe's `screensize` command would write the wrong address: not used, and fixed before the next build (take 0x848AFD8 from the SET_STEREO_SCREEN_SIZE callback instead).
- Framework singleton exe+87E70C0: valid (non-null in play, fields as HOOK_MAP says).

**Tick and the 60 cap (measured, flat, game clock = logic steps x 1/60 per real second).**

| Limit written to both globals | fps | logic steps per frame | game speed | interp factor |
|---|---|---|---|---|
| none (game's 60) | 60.00 | 1.000 | 1.000 | 1.0 |
| 72 | 72.00 | 0.833 (24 frames with 0 steps per 144) | 1.000 | 0.41 to 1.0 |
| 1000 (title screen) | 442 | 0.136 | 0.999 | |
| 1000 (gameplay, mono) | 420 | 0.143 | 1.000 | |
| -1 | 60 | 1.000 | 1.000 | (with -1 the app still applies 60: -1 is not "no limit") |

Step mode 2 (fixed 1/60 with accumulator) all run, no mode change seen (title, intro cinematic, first level). Time scale 1.0. Interpolation flag 1, and the factor moves between steps at 72, so the renderer gets a blend value; whether motion looks smooth at 72 is **not verified** (needs eyes or a motion test).

**Engine stereo (Stereo3D global exe+8CFFB64, written live, no restart).**
- Mode 2 (left/right) switched on at once mid-cinematic and in play: one back buffer, left and right halves, each eye squeezed to half width, HUD and menus drawn in both halves. Holds 72 fps. Uncapped in play: mono 420 fps, mode 2 280 fps, mode 4 273 fps (RTX 4090, 1920x1061, TAA).
- Both halves come from one frame of the engine's eye loop, so both eyes are from the same game tick by construction (the probe did not stamp a frame number into the eyes: not needed for a packed frame, but **not verified** by the usual stamp).
- **Picture is broken in gameplay**: heavy vertical streaks in left/right, horizontal streaks in top/bottom (mode 3), with DLSS and with TAA. The cinematic looked clean in mode 2. Mode 4 (red/green) showed a clean full-width picture with no colour split. Reading: the eyes are rendered, but the step that packs them (upscale or final composite) samples the wrong part of the target in play. Not verified which pass.
- Eye distance (exe+848AFD4, default 0.065) changes the separation live: 0.3 visibly wider.
- Zero-difference control: eye distance 0 in mode 2 gave halves that differ in 405k of 802k pixels, only 16k by more than 8 levels (desktop screenshot through the window, which is scaled, plus temporal AA per frame). **Not a valid control yet**: needs the eye images from the game's own targets, not a desktop grab.
- Stereo by script on the 0.065 pair (desktop grab, streaky): dx median -39 px, dy median 0, mean |dy| 2.0 px over 51 tiles. Too few clean tiles to trust.

**Graphics menu (Settings > Graphics, read from screenshots):** Brightness; Monitor; Display mode (Window, 3 choices); Resolution (1920x1061); Quality (Medium*, 4 presets); Vertical sync (Off, 5 choices); Frame Generation (Off, 4 choices); Upscaler type (Temporal Anti-aliasing, FSR, Intel XeSS, NVIDIA DLSS: no Off); Upscaler mode (Fixed, 3 choices); Upscaler quality (Balanced, 6 choices); Advanced: Motion blur (Off), Shadow quality (Medium), Global illumination quality (Medium), Global illumination resolution (Low), Raytraced specular reflections (Off), its resolution (High, greyed), Post effect resolution (90), Post effect upscale method (Lanczos), Reflection probe resolution (512), Spotlight shadow update count (8), Spotlight shadow resolution (512). Display tab: Camera shake (Off) and accessibility. **Not in the menu**: ambient occlusion, SSR, bloom, chromatic aberration, depth of field, film grain, lens distortion, frame rate limit. Of the six VR-unfriendly effects only motion blur has a menu row; the rest go through the engine setting globals (HOOK_MAP section 5). The intro cinematic shows strong depth of field and colour fringing (chromatic aberration likely on).

## Probe 2, 2026-12-03 16:02 to 16:34 (buildid 26720422, flat 1920x1061, Medium*, DLSS Balanced; probes 2, 2b, 2c)

Evidence: `C:\VRLab\evidence\RaymanRetoldVR\2026-12-03\probe2\` (PNG copies of the grabs), logs `probe2_run1.log`, `probe2b_run.log`, `probe2c_run.log` in the same date folder.

**Launch.** Steam Play launches fail about every other time: Ubisoft Connect logs `FATAL DataUser.cpp (195) Cannot switch modes after logging in.` right after `Login Type: ticket, platform: Steam` and the game exits after the mod's EXE line. Launching again works. Seen at 15:57 and 16:23 (and on 2026-11-25 in the same log). The game itself does nothing wrong; it is Ubisoft Connect's start race. Not a reason to stop, but count it: every attempt may cost a Denuvo check.

**Input.** The virtual pad works in menus and play; the pause menu's tab keys (E, RB) did nothing in the in-game Settings this run. Enter does not pick a save slot; pad A does.

**New probe tools (system D3D12 and DXGI vtables only, no game code):**
- `snap <name>`: back buffer copy at Present to `C:\VRLab\evidence\RaymanRetoldVR\snaps\<name>.bmp`.
- `trace <n>`: logs every CopyTextureRegion / CopyResource into a 2D texture 800+ wide for n frames.
- `grabcopy <k> <name>`, `grabeyes <name>`: copy the destination right after the game's copy, in the game's own command list (barrier COPY_DEST to COPY_SOURCE and back).
- `poke/peek <rva> <b|i|f> [value]`: engine globals, writable data only.
- Screen size global fixed: 0x848AFD8 (eye distance + 4), value 1.2 at start.

**What streaks.** Side-by-side (mode 2) and top/bottom (mode 3), the two modes that squeeze each eye into half the target, streak in gameplay (vertical strips about 10 to 20 px wide, each showing the scene shifted: `zoom_cmp.png`). Static scene, so not temporal. Turning off chromatic aberration (0x8455FC8), vignette (0x8CA6B80), bloom (0x8455F90), AO (0x8CFFD12) and sharpening (0x8CA6750) by poke changed nothing (and whether those pokes took effect is not verified). Reading: a tiled screen pass in gameplay computes tile positions from the full width while each eye is half width. The cinematic does not use it. Mode 3 even leaves the bottom eye black. Not fixed: no need, see below.

**What works: mode 4 (red/green).** It renders each eye at full size, through the whole pipeline (DLSS, post, HUD), into the back buffer, and after each eye `Gfx_View::SaveStereoTex` copies the back buffer into a stereo texture (seen by trace: one `CopyResource` per eye, src the swap chain buffer 1920x1061 RGBA8, dst a 1920x1061 RGBA8 texture, flags 0x24; two per frame, the buffers alternate between frames). The composite to red/green comes after; on screen it shows a ghosted full-colour blend. Mode 1 ("On", OS stereo) costs nothing and shows one eye: no second eye without OS stereo.

**Eye pair from one frame (gameplay, mode 4, grabbed between two Presents, `grabeyes`):**

| Check | Result |
|---|---|
| Eye distance 0, eye 0 vs eye 1 | 753k of 2,037k pixels differ, only 955 by more than 8 levels (max 74): same picture apart from noise and TAA. Zero-difference control passes at that tolerance |
| Eye distance 0.065, stereo by script | 103 tiles, dx median -45 px (10..90%: -51..-39), dy median 0, mean abs dy 0.03 px |
| Streak score (vertical/horizontal gradient) | eye 0 1.05, eye 1 1.04, mono 1.05 (streaky side-by-side 0.51) |
| HUD | drawn in both eyes |
| Eye 0 is the left eye | likely (uncrossed disparity has the expected sign); not proven by a marker |

**Cost (RTX 4090, 1920x1061 per eye, DLSS Balanced, limit 1000):** mono 415 fps, mode 4 two full eyes 265 fps, side-by-side 276 fps. With the limit at 72: 72.00 fps, game speed 1.000 in mode 4.

**Not verified yet:** that a frame number written by the mod matches in both eyes (they are copied between the same two Presents, which is the same frame, but no stamp); that the eye camera can take headset poses and projection (EYE_SETUP_BODY is the place); DLSS history per eye (it ran with two eyes and looked clean in a still scene, motion not checked).

## First VR runs, 2026-12-03 18:52 to 19:30 (buildid 26720422, builds "groundwork A/B/C", RigB null headset via SteamVR 2.19.6, fakehz 72)

Evidence: `C:\VRLab\evidence\RaymanRetoldVR\2026-12-03\vr1\` (`vr1_run2.log`, `vr1_g0_sbs.png`, `vr1_g1_sbs.png`, `s_d1_anaglyph.png`, `s_d1_rayman.png`), eye BMPs in `C:\VRLab\evidence\RaymanRetoldVR\snaps\` (`vr1_g*`, `s_d0*`, `s_d1*`, `s_fy*`, `s_fz*`).

**OpenXR on the game's queue works.** Runtime SteamVR/OpenXR 2.19.6, null headset, recommended 4200x3652. Session focused, two swapchains 1920x1061 R8G8B8A8_SRGB. In gameplay with the limit at 72: 72.00 fps, 1 logic step per 1.2 frames, game speed 1.000, every frame produced both eyes (35000+ pairs, 1 frame without both), 144 of 144 frames submitted per 2 s against the null driver's 144 Hz. Periodic frame max 20 to 29 ms about every 2 to 4 s (not traced).

**Eye camera records, gameplay (engine stereo mode 4).** Eye 0 = centre, eye 1 = left (position minus row 0 x eye distance / 2), eye 2 = right; eyes 1 and 2 use the back buffer aspect (1.8096 at 1920x1061), eye 0 uses 1.7778. Projection offset x is -0.0271 for eye 1, +0.0271 for eye 2 (eye distance / screen size / 2). Copy 0 of each frame is eye 1 (left): with parallel cameras, left x minus right x is +3 to +9 px everywhere, as it must be.

**Field of view is horizontal, in radians (1.2695 in this scene).** Checked by rendering a 90 x 90 degree view into the 16:9 target: objects shrank 0.68 across (expected 0.74 if horizontal, 1.31 bigger if vertical) and 0.41 down (expected 0.41 if horizontal). Row 2 of the camera matrix points forward (camera at z -13.04 looking at the z 0 play plane, row 2 z +0.99).

**The game keeps a 16:9 picture.** A 1000x1000 window request gave a 1395x1000 client with a 16:9 picture letterboxed by a patterned border. So eye images cannot take the headset's aspect: a full headset view per eye is not possible through the game's own view. The window size was kept by the game for the next start (restored to 1920x1061 with `winsize`).

**Stage mode (Ori VR's diorama, `camvr 2`).** The window onto the game is the slice of the game's frustum at the play plane (distance d where the view meets world z 0, 13.17 here), shown in the room as the stage quad (default 1.85 m wide at 1.0 m, Ori VR's). Each eye: game camera plus its head offset x (stage slice width / stage width) x Depth, same rotation, off-axis frustum to the slice's corners. Aspect stays the game's, so 16:9 is kept.
- Zero-difference control (Depth 0): both eyes identical, dx 0 and dy 0 on all 57 tiles.
- Depth 1, null headset IPD: median dx 0, Rayman on the plane within -6..+9 px, near leaves +27..+48 (in front), far scenery -12..-22 (behind). Right way round.
- Fake head up 3 cm: Rayman moved 1 px, far ruins moved up 19 to 20 px, near leaves moved down. Window behaviour, right way round. The flipped vertical convention moved everything 40+ px, so the current signs are right.
- Fake head back 30 cm: Rayman 1 px; far scenery moved outward from the centre.
- Not verified: anything in a real headset (scale, comfort), DLSS in motion with the shifted eyes, culling at the edges with a big lean.

**Focus loss makes the game fast and pauses play.** With the game window unfocused (SteamVR starting, or the taskbar focused on purpose) the app's focus byte app+0x64A is 0 and the game steps logic once per frame: 1.2x speed at 72 (144 steps in 144 frames, raw dt exactly 1/72), and gameplay opens the pause menu. Refocused: back to 0.833 steps per frame, speed 1.000. This was the "title screen 1.2x for a minute" seen after the first VR start. Fix in groundwork D (version.dll sha256 555bca94...): write 1 to app+0x64A every frame while VR is on (`focuskeep`, default on). Verified 19:32 to 19:35: VR started without refocusing the game, then the taskbar made foreground (checked: foreground class Shell_TrayWnd): 0.833 steps per frame, speed 1.000 in the cinematic and in gameplay, and no pause menu in gameplay after 8 s unfocused (`vr1
3_unfocused.png`).

**Relaunch after a stop needs SteamVR closed.** After `lab.py stop` with a VR session open, Steam reported "Game already running" on every Play (seen in the SteamVR dashboard), four tries. `lab.py steamvr_off` then launch worked first time.

**Stage mode while walking** (groundwork D, gameplay, Depth 1): 72 fps, speed 1.000 while Rayman ran right for 4 s. Rayman and the mushroom next to him sit on the stage, the far ruins behind it at about -45 px (`vr1
3_walk_anaglyph.png`). At 1920 px over a 1.85 m stage, 65 px is one eye gap: anything past that would make the eyes diverge. This scene stays under it (10th percentile -48 px), but far sky or long views may not. Needs the Depth and a pop-out or far clamp in the menu (Ori VR has Pop-out for the same reason). Not measured in other levels.

**Groundwork E (version.dll sha256 2d61df9e2b025d8c..., 19:52):** VR started by itself 10 s after load ("VR starting by itself", session started 5 s later at the title, head origin and stage placed at start), stage mode on by default, no lab command needed. With `fakehz 72` at the title: 72.00 fps, 0.833 steps per frame, speed 1.000, 144 of 144 frames submitted. Log: `vr1\groundworkE_run.log`. The launch needed the usual one retry.


## Build 1, 2026-12-04 (buildid 26720422, version.dll sha256 fbac44773fda4743...)

**Pad input goes through Windows.Gaming.Input**, not XInput: the XInput1_4 copy in the game folder is hooked but never called. Blocking works by hooking IGamepad::GetCurrentReading (vtable slot 8) and IRawGameController::GetCurrentReading (slot 13) and returning a zeroed reading while the menu is open; keyboard through GetRawInputData. Verified: A presses with the menu open did nothing in the game, B closing the menu did not leak into the game, input came back after closing. Hooks installed by retry every second until the game has made its gamepad objects.

**Menu**: GDI picture 1100x700 on its own R8G8B8A8_SRGB quad swapchain, last layer so on top, uploaded only when it changes. Pictures `2026-12-04\m_b_pair.png`, `m_b_pair2.png`. RigB's Headset Window shows no quads, so the quad itself is not seen here.

**Present**: the game calls Present with sync interval 0 and flags 0 (logged every 2 s). The mod forces 0 while VR is on, so a later game setting cannot tie the frame rate to the monitor.

**Lab run** (title, intro cinematic, prologue, fakehz 72): 80 two-second windows, 53 at 72.00 fps, the rest 71.52 to 72.01; game speed 0.9938 to 1.0038, mostly 0.9999 to 1.0000; frame max about 14.1 ms with one 28.89 ms and one 18.45 ms in about 3 minutes. PresentMon wrote nothing (account not in Performance Log Users), so these are the mod's own TICK lines. Log `2026-12-04\2026-12-04_build1_lab.log`.

**Saves**: pressing through the title started the prologue; `saveslot_0.save` (12-03 13:40) and `saveslot_1.save` (12-03 15:32) unchanged after the run.

## Build 2, full 3D view, 2026-12-04 10:17 to 10:24 (buildid 26720422, version.dll sha256 f902de9f9f3ad144...)

Steve dropped the diorama after build 1 (wants the full world, as in the Little Nightmares UEVR profiles). Full view (`camvr 1`) is the default: each eye from the game camera plus the head pose (rotation and position x World size scale, default 25% = 4 game units per metre), the headset's own off-axis frustum, projection layer posed with the exact pose and tangents each eye was drawn with. The 16:9 eye image is stretched over the headset's field of view (anisotropic pixels), which the 90 x 90 test already showed works.

- Offset signs in the full view were the opposite of the signs measured in stage mode; now both use `g_offSignX/Y` (-1, -1).
- Stereo by script: title dx median 78 px (54..131), dy median 0, mean |dy| 1.55; gameplay standing dx median 15 px (12..33), dy 0.00; walking dx 12 px (6..27), mean |dy| 0.03. dx positive everywhere (parallel cameras), larger on near foliage. Pictures `2026-12-04\b2_play_sbs.png`, snaps `b2_title_*`, `b2_play_*`, `b2_walk_*`.
- Menu: opened with both sticks, RB to the View tab, World size 25 -> 30%, B closed; picture `2026-12-04\b2_menu.png`. On the projection layer the menu quad is the last layer, so on top. Not verified in a headset.
- Gameplay 10:22 to 10:24: 48 two-second windows, 42 at 71.99 to 72.00, rest 71.39 to 71.91; speed 0.9977 to 1.0051; worst frames 27 to 33 ms (the known periodic spikes). Log `2026-12-04\2026-12-04_build2_lab.log`.
- Seen: the HUD and game menus are drawn into each eye's picture, so they stretch to the edges of the headset's view. Pre-rendered cinematics (letterboxed) are flat. TAA or DLSS ghosting on foliage at the image edges in the flat window.
- Steam clash: at 10:16 Steam showed "logged in on another computer already playing fpsVR" (Steve in VR on RigA). Clicked Cancel, game not started; launched at 10:17 after Steve said RigA was free.

## Build 2 on RigA, and build 3, 2026-12-04 (buildid 26720422 on both rigs)

**Steve's build 2 run (RigA log `2026-12-04\riga_20261204_104926_RaymanRetoldVR.log`):** Pimax via SteamVR 2.19.6 ('lighthouse'), recommended 4056x3528 per eye. Game window was his 5120x1440 desktop, so each eye was 5120x1440. SteamVR's predicted frame period went to 36 then 24 Hz (throttled because frames were late), and the mod used that period as the game's limit: 24 fps, 2 steps per frame, game speed 0.80. He saw "cross-eyed" vision and fpsVR CPU and GPU in the red.

**Wide window = pillarboxed picture (RigB 11:19):** a 1920x720 window (2.67:1) gave eye images with a 16:9 picture (1280x720) in the middle and black sides (`2026-12-04\w_wide_0.png`). So at 5120x1440 each eye held a 2560x1440 picture with black sides, and the projection layer stretched the whole 5120 width over the headset's view: picture squeezed into the middle, wrong disparity. This is the likely cause of the cross-eyed view. 1920x1061 (1.81:1) is drawn full width.

**Projection offset signs verified for lopsided frusta (RigB 11:18, gameplay):** `faketan` 1.5 0.5 1 1 against 1 1 1 1 moved the scene right by 476 px in both eyes (expected 0.25 x 1920 = 480); 1 1 1.5 0.5 moved it down by 264 px (expected 0.25 x 1061 = 265). So the off-axis signs are right for headsets with off-centre eye views.

**Build 3 (version.dll sha256 56dfae42cd25f417...):**
- Limit at the headset's own rate: the shortest frame period seen (144 Hz null, logged once as "XR headset rate"), times a whole number if under 59. XRSTAT shows both.
- Eye size from a fixed list (default 1920x1080), window set at VR start whatever the desktop; borderless or full-screen made a normal window. RigB's 1080-high monitor caps the client at 1920x1061 (Windows limits the window to the screen).
- Headset eye tangents and orientations logged once (null: 1 1 1 1, 90 x 90, IPD 64 mm).
- Snapshot: menu button or `snapshot`, both eyes as JPEGs in `<game>\vrlab_snaps` with index.txt; verified 11:19 (`111925_1_left.jpg`, `_right.jpg`).
- Gameplay walk 11:19 to 11:20: 71.69 to 72.00 fps, speed 0.9956 to 1.0014. Log `2026-12-04\2026-12-04_build3_lab.log`.
- Not verified: the window change when the game is in exclusive full screen on RigA.

## Build 4: eyes at the headset's size, apart from the window, 2026-12-04 16:00 to 16:33 (buildid 26720422, version.dll sha256 c98a5dee2289e59b...)

**How the game picks its render size (probes 16:04 to 16:18, title screen, RigB):**
- A bigger back buffer alone (ResizeBuffers forced to 2560x2560) is not enough: the game draws at the window's size in the top-left corner (`2026-12-04\155519_b4_buf.png`).
- WM_SIZE: the game never gets one. Its window procedure handles WM_WINDOWPOSCHANGED (0x47) itself and does not call DefWindowProc for it. A WM_SIZE sent by hand and a rewritten WM_SIZE changed nothing.
- GetClientRect is called only by gameoverlayrenderer64.dll, overlay64.dll and our own DLL; forcing it changed nothing. Rewriting the WINDOWPOS size in WM_WINDOWPOSCHANGED changed nothing.
- **The game calls GetWindowRect from its own code at exe+0x2CA4E4D** (in the MGW_WindowThreadPC code, next to CreateSwapChain at 0x2CA69B0) while handling WM_WINDOWPOSCHANGED, and makes its buffers that size less the frame. Verified live: with GetWindowRect grown by (forced client - real client) for callers inside the exe, a 1920x1000 window gave "ResizeBuffers game asked 2560x2560" and a full 2560x2560 picture (16:18, `2026-12-04\161814_cs2.png`). dxgi.dll calls GetWindowInfo every present; not used for the size.
- The hook is on user32 GetWindowRect (an import, not game code), filtered by return address. Desktop window, Steam overlay and DXGI see the real window.

**The 16:9 shape is kept by the game:** at 2560x2560 and 2560x2400 the picture was 2560x1440 with black bars above and below (eye bbox y 560..2000 and 480..1920), also with the aspect global 0x836224C poked to 1.0 every frame through a resize. Wider than 16:9 up to about 1.81 fills; taller or square never does. So build 4 draws each eye 16:9.

**Build 4 eye size:** W x H = 16:9 with the same pixel count as OpenXR's recommended per-eye size, times the Resolution % (50 to 200, default 100, per side), W a multiple of 16. RigB null headset (4200x3652) gives 5216x2934; RigA Pimax (4056x3528) gives 5040x2835. The desktop window is set to a normal 1920x1080 window (1920x1061 on RigB's screen). Applies at the next launch. Old ini key `EyeSize` is ignored; new key `Resolution`.

**Lab check (gameplay, prologue forest, 16:30):**
- VR session 5216x2934, eye images fill the whole frame (bbox 0,0,5216,2934 both eyes).
- Uncapped at the null's 144 Hz: 80 fps (raw dt 12.4 ms) for two 5216x2934 eyes on RigB. With `fakehz 72`: 72.00 fps, game speed 1.0000, frame max 14.2 ms.
- Stereo by script (`snaps\g12_0.bmp`, `g12_1.bmp`): dy median 0, max |dy| 0; dx median -48 px (HUD convergence at 2 m shifts the zero-disparity plane to 2 m).
- GAMESET on RigB: upscaler quality 2 mode 1, frame gen 0, ray reconstruction 0, reflection probes 0, AO 0, DOF 0, motion blur 0. The upscaler type global 0x8CAE4C0 is not the setting (its bytes change at run time); dropped from the log until found.

## Build 5 findings (2026-12-04, buildid 26720422)

**Screen mode** (game picture on a room-fixed screen, menu Game picture = Screen): the engine eye distance (float 0x848AFD4) is written to 0.0001 so both eyes match. Writing exactly 0 made the game exit within a minute, once with a GPU reset (LiveKernelEvent 141 at 19:28:49): logs `evidence\RaymanRetoldVR\2026-12-04\2026-12-04_b5*_exit*.log`. With 0.0001: 90 s at the title at 72.00 fps, then the intro video and gameplay, no exit.

**No menu or video flag yet.** The pause menu keeps the game ticking (steps 120 per 2 s, timescale 1). The intro video shows identical eyes (dx 0) even with the cameras overridden, and changing the eye views (faketan) leaves it unchanged: it is a video, not the 3D scene. Auto (Screen in menus and videos, 3D world in play) needs a flag from the exe: question for Fable.

**Render target probe** (OMSetRenderTargets, draws, ExecuteIndirect, BeginRenderPass, CreateRenderTargetView): draw counts unreliable, BeginRenderPass unused. Pipeline seen: render 3068x1726 (formats 26/27/29/63), bloom 1141x642, 4564x2567, final eye 5216x2934 format 28. Binding no target for eye-sized RGBA8 OMSet ("uikill") did not remove "Press any key". Two runs with the probe hooks ended in a GPU reset or a silent exit, so they are off (`if (false)` in capture.cpp).

**The game draws exactly the view asked for** (gameplay, left eye, `faketan` then `grabeyes`, zoom found by image match, scratchpad fovscale.py): tangents 1/1/1/1 to 1/1/0.5/0.5 zoomed y 2.00, x 1.00; to 0.5 all round zoomed 2.00 both ways (match 0.87 to 0.94). Field of view (horizontal) and aspect from the record are honoured exactly, also on a 16:9 render size.

**The record's sideways offset is not a frustum shift.** Up/down offset (tangents up 1.5 down 0.5): a clean shift of 0.250 of the height, match 0.98, as expected. Left/right offset (left 1.5 right 0.5): no clean shift (best -0.036 of the width, match 0.76); the far mushroom moved left and Rayman moved right, so near and far move differently, like a stereo separation term. Builds 2 to 4 used that offset for the headset's lopsided eye views (Pimax: left 1.111 right 0.966) and the HUD convergence, which bends the world in depth and makes it swim with head movement: the likely cause of Steve's "world orbiting and bending with my head" (build 4, RigA). Fix (build 5, `symx 1`, default): each eye drawn with equal left and right halves wide enough for the headset's view, turned inward by atan(IPD/2 / HUD distance) about its own up axis, and the runtime is told that turned pose. Cost on the Pimax: the half width goes from 1.111/0.966 to 1.111 plus the turn, about 7 percent more width for the same pixels. Not yet verified live.

**VR-unfriendly effects** written off at VR start (FX log line): motion blur byte 0x8CA69C0, chromatic aberration byte 0x8455FC8, bloom dword 0x8455F90, ambient occlusion byte 0x848AFF9. SSR: global not resolved. Film grain: not an engine setting. Whether writing the globals takes effect without the callbacks: not verified.

**RigA build 4 run** (16:56, Pimax, SteamVR 2.19.6, rec 4056x3528, eyes 5040x2835): about 39 fps, fpsVR GPU 35.3 ms and CPU 27.1 ms average; at the snapshot the frame rate was 24. GAMESET on RigA: upscaler quality 5 (RigB 2), motion blur 1, chromatic aberration 1, bloom 3, vignette 1, vsync 1. Log `evidence\RaymanRetoldVR\2026-12-04\riga_20261204_165604_RaymanRetoldVR.log`, fpsVR `History_1796402931`.

## Build 6 findings (2026-12-05, buildid 26720422, RigB, SteamVR null headset)

**The mod's own cost** (MODCOST lines, 2 s windows; PresentMon has no permission on RigB, so the game frame time from the TICK line is the measure). Log `evidence\RaymanRetoldVR\2026-12-05` session 01:34 to 01:35, first level of the prologue, picture forced to 3D world (`picture 1`).

| Test | Rate | Game frame | xrEndFrame | Mod time on the game thread |
|---|---|---|---|---|
| Uncapped (144 Hz null headset), end frame on the Present thread | 76 fps | 13.16 ms | 6.75 ms (blocks the game) | 6.9 ms |
| Uncapped, end frame on the XR worker (`endworker 1`) | 76 fps | 13.21 ms | 7.04 ms (on the worker) | 0.16 ms |
| Uncapped, eyes not copied to the headset (`eyecopy 0`) | 80 fps | 12.50 ms | none | 0.09 ms |
| 72 Hz (`fakehz 72`), either thread | 72.00 fps, speed 1.0000 | 13.89 ms | 0.42 to 0.49 ms | 0.08 ms |

- xrEndFrame's 6 to 7 ms is SteamVR waiting for the GPU when the GPU is already full. It overlaps the game's own GPU wait: moving it to the worker thread did not change the game frame (title: 11.57 vs 11.60 ms; play: 13.16 vs 13.21 ms). At 72 Hz with headroom it is 0.45 ms. Kept on the worker anyway (default `endworker 1`), it can only help on a CPU-bound PC.
- The eye copy to the headset costs about 0.7 ms of GPU in play (12.50 vs 13.21 ms) and 1.0 ms on the title. CPU side: acquire 0.03, copy record 0.02, release 0.01 ms.
- UpdateAuto (gameplay state read) was 0.29 ms per frame on the title: now read every 6th frame, 0.04 ms.
- Conclusion for Steve's "rough performance": the mod is not the cost. RigA build 5 ran upscaler quality 5 (RigB runs 2, Balanced) at 5040x2835 per eye: the GPU (fpsVR 16.2 ms average) is over the 13.9 ms budget of 72 Hz. Recommend Upscaler quality Balanced (or Performance) first.

**Gameplay states live** (STATE lines): title start-up Loading, title MainMenu (12), Start: Default (0), Loading (1), LoadingSequence (19) for the intro video and the slap prompt, then Default (0) in play, PauseMenu (16) on Start, back to Default. All as HOOK_MAP section 8.

**WebM in play**: Auto stayed on Screen in play because a WebM UI widget uploads frames all the time in Default (the animated Rayman portrait in the HUD is the likely one, not verified). Fix: a playing video counts only outside Default. Diagnostic line `VIDEO WebM frame uploads N, uploader changes M (2 s)` added; not yet seen live.

**UI target probe** (`uitarget 1`, writing slot+0x3466E = 1 from the menu drawer): the slot's eye field reads 1 then 2 per pair (confirms the call-parity eye rule), but the title text stayed in both eyes (`snaps\ut_cmp.png`): the target is chosen before the drawers run, so the write is too late there. Needs the write before Gfx_ViewHelper::RenderUI (0x40C1C90) picks the target, or a hook at the target select 0x4072770. Not pursued for build 6.

**HUD in the 3D world, build 6**: both UI drawers are skipped while the picture is 3D world and the state is a play state (screen 0 in the table), unless the menu row "Game HUD in 3D" is Shown. Menus, pause, loading and videos go to the fixed screen by Auto. Not verified live yet (Steam stopped launching the game at 01:37, see below).

**Launch notes**: the first launch after `steamvr_off` exited right after the EXE line twice (01:13, 01:21): the Ubisoft Connect start race that `tools\launch.py` already retries. Use launch.py. At 01:37 Steam stopped at "LaunchApp waiting for user response to ShowInterstitials" with no window shown, and the Steam window does not open (steam://open/main does nothing). Not restarted by the lab.

### Build 6, UI probes and test (2026-12-05 09:25 to 09:46, buildid 26720422)

- The game draws its UI in `Gfx_ViewHelper::RenderUIEarly` (0x40C1620), not RenderUI: byte 0x845C63E reads 1, so the +0x160 drawers run there with `*(0x8CAA180)+0x2AD0` as their context. RenderUI (hooked at 0x40C1C90) never draws the UI, so the slot+0x3466E flag does nothing. Writing 0x845C63E = 0 (force the late path) made the game exit at once: do not.
- Clear probe (ClearRenderTargetView + CreateRenderTargetView hooks, now only with env RRVR_CLEAR_PROBE): per eye the game clears 3068x1726 targets (formats 42, 28, 62, 61) to 0,0,0,0 and 2608x1467 f49, 5216x2934 f28 (the eye output), 3068x1726 f10 to 0,0,0,1. The 3068x1726 RGBA8 one copied out is a G-buffer (normals), not UI (`snaps\u1.png`). No output-sized target cleared to transparent: no separate UI picture found. The UI looks drawn straight onto the eye output.
- Copying a UAV / simultaneous-access target (5216x2934 f28, flags 0x24) with a RENDER_TARGET barrier crashed the game.
- Per-eye pass data at slot + eye*0x7570 + 0x375C0 (OnDrawUI's "UI Normal" pass) holds floats (view data), not targets.
- Build 6 tested in play on RigB: Auto goes 3D at state Default (09:44:01), no HUD in either eye (`snaps\play1.png`), PauseMenu goes to the fixed screen with the whole menu (`snaps\pause1.png`), back to 3D on resume. 72.00 fps, speed 1.0000, game frame 13.89 ms at fakehz 72.
- RigA this morning (07:26) ran build 5, buildid 26720422 (same as RigB), upscaler quality 1, 72 Hz; 44 TICK windows from 48.9 to 72.0 fps, median 67.8.
- Build 6 handed to RigA 09:46, deployed. version.dll sha256 7eb6ed53f701a98a.

## HUD on its own panel, 2026-12-05 12:00 to 12:40 (buildid 26720422, RigB, SteamVR null headset, fakehz 72)

Found where the UI really goes (hud.cpp probes `hudprobe`, `hudseq`; logs in the game folder's RaymanRetoldVR.log of those runs):
- The two UI drawers (menus OnDrawUI, HUD SB::OnDrawUI) only queue work: no D3D draws or binds happen inside them.
- The game draws nearly everything with ExecuteIndirect: DrawInstanced / DrawIndexedInstanced counts stay 0.
- Per eye, on the render thread, in this order: bind 3068x1726 f63, menus drawer, **bind that eye's own UI target (5216x2934 RGBA8 f28, one per frame in flight)**, HUD drawer, post chain (1141x642 f10 bloom, 2282x1284, 4564x2567 f26, 3068x1726 f10), then a bind of the eye output (5216x2934 f28, the same targets for both eyes) where the UI target is joined onto the picture, then the per-eye copy (SaveStereoTex). The UI target is never cleared with ClearRenderTargetView, which is why the clear probe missed it.
- The per-eye copies' source is the same output target for both eyes (both eyes render into it in turn).

HUD panel (build 7 dev, `hudpanel 1`, menu row Game HUD in 3D = Panel, the default): in a play state with the 3D world shown, the right eye's drawers are skipped, the left eye's drawers run, and the first eye-size RGBA8 bind after the left eye's menus drawer (the left UI target) is swapped for our own texture (OMSetRenderTargets on the system d3d12 vtable, cleared to 0 once per frame on the game's list). Result on RigB in play (12:28, `snaps\hud1.bmp`, `snaps\hudeyes_0.bmp`, `_1.bmp`): our texture holds the HUD alone (Rayman portrait, lum count) on black, both eye pictures have no HUD. 72.00 fps, speed 1.0000, game frame 13.89 ms, frame hook 0.085 ms. capture.cpp copies the texture after the right eye's copy; xr.cpp shows it as a quad at the screen's pose (premultiplied alpha). Not visible on RigB (its Headset Window shows no quads): headset check needed.
- 12:48 to 13:12, more findings: SteamVR refused an RGBA8 UNORM quad swapchain (-26, format unsupported), so the old `uipanel` path never showed anything; the panel now uses the sRGB format (29), the bytes pass through as for the eyes. The UI target's alpha is see-through, not coverage: our texture cleared to alpha 0 stayed 0 everywhere; cleared to 1 (as the game's), it reads 255 in clear areas and down to 135 under the HUD (`snaps\hudalpha2.bmp`). The game joins it as picture * a + UI. The panel pass (hud.cpp HudConvert, on the XR thread's own list) writes alpha = 1 - a, colour as is (sRGB-decoded for the sRGB view), at half size (2608x1467, 2x2 average), straight from the HUD texture drawn last (two HUD textures, one per frame in turn, no extra copy).
- Cost on RigB (fakehz 72, null headset composited at 144 Hz), 2 s TICK windows in play: HUD panel off 72.00 fps; HUD drawn into our texture but no panel layer (`uipanel 0`) 72.00 fps (the redirect itself is free); panel layer on 69.7 to 71.8 fps, xrEndFrame 7.8 ms per submit against 0.45 ms without it. The cost is the quad layer in SteamVR's compositor on an already full GPU, not the game side. Not measured on a real headset.

## Build 8: world orbit, pose pairing, frame pacing (2026-12-05 15:00 to 15:50, buildid 26720422, RigB, SteamVR null headset at displayFrequency 72)

Steve (build 7, RigA): the world jitters and sits in a position that is "not normal", worse than dropped frames; the mod costs performance.
- **Camera maths verified** (scratchpad rotfit.py / pitchfit.py against grabbed eyes): yaw NCC 0.877 at a 0.92 noise floor, Tx 1.05; pitch Ty 1.000; head moves on x, y, z with `fakehead`. Not the cause.
- **Pose pairing, the main cause found.** The game thread sets the eye cameras for frame N+1 before the render thread submits frame N, so the pose sent with a picture could be the next frame's (RigB free-running: 9 of 180 wrong). Fix: a ring of drawn pose pairs keyed by camera sequence; the eye copy notes which pair it copied; the submit sends that pair (`pair <on> <lag>`). `tools\pairtest.sh` alternates +-20 deg test yaw each frame and checks the sent sign against the picture: 6 of 6, 4 of 4 and, on the final binary, 6 of 6 (`snaps\fin_log.txt`).
- **Torn head pose.** `g_headPose` was written on the game thread and read on the render thread without a lock. Now one locked snapshot per camera pair (`g_headLock`).
- **Slowdown reproduced** with RigB's null headset at a real 72 (steamvr.vrsettings displayFrequency 72): game 49 fps with the headset, 72 without. Cause: the OpenXR session used the game's own command queue, so SteamVR's waits stalled the game's GPU work. Fix: the mod's own direct queue, fenced both ways with the game queue (env RRVR_GAME_QUEUE goes back). Game 72.00 fps, GPU 56% to 88% busy, xrEndFrame 0.33 ms.
- **RigA build 7 fpsVR** (Pimax Dream Air 72 Hz, RTX 5090, 14:22 to 14:29, `fpsvr\History_1796480556.json`): 27025 frames, 8006 reprojected (30%), app GPU median 9.5 ms (p90 16.1), app CPU median 18.8 ms (p90 26.9). CPU over the 13.9 ms budget is the time from xrBeginFrame to the picture: the game's frames ran on its own 72 Hz clock, out of phase with the headset.
- **Pacing (build 8):** each game frame starts when the worker's xrWaitFrame returns (`XrPaceWait`, as RiftApartVR does; `pace 0/1`, default 1). XRSTAT now logs pace wait and "begin to picture ready".
- **RigB's compositor runs about 48 frames a second whatever the app does** (vrcompositor.txt: 17990 presents in 373 s, 12776 in 266 s, nearly all marked reprojected even with no app). So with pace on RigB the game runs 48 fps at game speed 1.00 (pace waits 1.58 s of 2 s: idle, not load); pace off 72 fps. RigB cannot judge headset pacing; RigA can. Begin to picture ready on RigB: pace on 5.3 ms, off 6.2 ms.
- SteamVR per-app setting `steam.app.4084710` prediction 0, throttling 0 added on RigB (backup `C:\VRLab\backups\RaymanRetoldVR\steamvr.vrsettings.20261205_1525`); no change on RigB.
- Stereo on the final binary: `snaps\fst_0.bmp`/`fst_1.bmp`, 44 tiles, dy median 0, dx -20 (near) to -76 (far).
- Build 8 defaults to the 3D world (ini key `GamePicture8`, so an old Auto does not carry over). Pause in play: no UI in either eye (`snaps\pz*`).

## Build 8 feedback and build 9 (2026-12-05 17:20 to 17:45, buildid 26720422, RigB RTX 4090, null headset; it ran at 144 Hz after another session reset displayFrequency)

Steve, build 8 run on RigA (16:16 to 16:29, `riga_20261205_165001_RaymanRetoldVR.log`, `fpsvr\History_1796487389.json`): orbit and speed better, screen/HUD/3D split right, world still "weaves and flows", performance still harder than it should be, picture not as crisp as it should be.
- fpsVR build 7 vs 8: reprojected 30% -> 9%, app CPU median 18.8 -> 11.3 ms. fpsVR app GPU (2.8 ms) now only measures the mod's own queue, so it is not the game's GPU time. TICK median 71.99, p10 68.5; XRSTAT begin to picture ready 13.8 ms (the whole period). Steve changed upscaler mode 1 -> 2 and quality 1/4/2/1 during the run; motion blur 0 -> 1 at 16:29 (game menu).
- **Weave** (`camtrace`, `tools\camtrace.py`, `snaps\ct1.txt`): the game camera's movement is interpolated smoothly at 72 with the 60 Hz tick (no stalled frames, 0 steps every 6th frame is covered by interp). But it turns as it follows Rayman: 6 deg in a 5.5 s run (0.035 deg a frame, about 2.6 deg/s), 12.8 deg in 4.6 s in another. In VR the whole world turns around the player. Build 9: View tab "Camera turns" With the game / Locked (`camlock`), locked takes the game camera's rotation at turn-on or recenter and keeps only its position.
- **Stereo cost** (pace 0, fps 300, standing, GPU 97% both): one eye (Stereo3D 0) 144 fps, game frame 6.95 ms; both eyes (mode 4) 70 fps, 14.28 ms. Ratio 2.05: the engine's stereo is two full views and nothing shared, with about 5% overhead (includes the eye copy). A from-scratch second view would also be two full views; only sharing shadows/culling between eyes would save, which this engine does not offer without deep work. Not worth rebuilding.
- **Eyes**: static grab `snaps\sh_*`: laplacian variance 217.5 / 217.6 (equal), no doubled edges from the other eye; running grab `snaps\mv_*`: no ghosting. So no shared upscaler history visible. Stereo dy median 0 throughout.
- **Resolution shape**: the game keeps a 16:9 buffer, the eye view is about 2.16 x 1.75 in tangents, so the picture is drawn wider than tall per degree: at RigA's 4672x2628 per eye, horizontal about 2160 px per unit tangent, vertical about 1500, against the Pimax's asked 3961x3443 (about 1960 / 1970). Vertical is about 24% under, horizontal about 10% over. Grabbed eyes: mean |dI/dx| 2.7 vs |dI/dy| 3.9 per pixel, consistent. This vertical softness is likely part of "not crisp".
- **Effects**: vignette was still on (1) after FX off; build 9 turns it off and writes DOF 0. Sharpening float at exe+0x8CA6750 = 0.4 (game default), live: laplacian variance 239.8 (0), 264.1 (0.4), 319.5 (1.0). Build 9 View tab "Sharpening" (0 to 1.5, default 0.4, `sharpen`). No film grain or lens distortion settings exist (HOOK_MAP 5).
- **Head prediction**: paced, XrLocateEyes used g_frameTime + period, read before the worker's xrBeginFrame sets g_frameTime, so the target time could be one frame off at random. Build 9 uses the latest xrWaitFrame's display time (`predict n` adds periods).
- Build 9 checks on RigB: pairing 6 of 6 (`snaps\b9p_log.txt`), stereo dy 0 (`snaps\b9_*`), camlock and sharpen commands logged.
- **Hidden settings list** (Steve asked 2026-12-05 evening): all 154 engine settings with their globals are in `re\settings_globals.txt` (from the registration functions); the menu shows about 20 (see "Graphics menu" above). Next: measure on/off cost of shading rate (VRS), contact shadows, SSR, RT diffuse/sun shadows/RTXDI/ray reconstruction, volumetric clouds, shadow distance and cascades, detail and LOD tiers, TAA mode on RigB, then menu rows for the ones that help.

## Hidden settings cost, 2026-12-05 19:35 to 19:44 (buildid 26720422, RigB RTX 4090, build 9, both eyes 5216x2934, pace 0, fps 300, standing in the treehouse hub)

`tools\settings_cost.sh` (poke the global every frame, two 2 s TICK windows each, baseline right before), `snaps\setcost.txt`. Current values read first: Raytracing Enabled (0x8460ED0) 1, RT diffuse 0, RT sun shadows 0, ray reconstruction 0, reflection probes 0, contact shadows 0 0 0, volumetric clouds 1/3, shadow distance 300, cascades 4, cloud shadows 1, SSS 1, vegetation 1, object detail 1.0, character detail 1.414, vista distance 900, TAA mode 2, post effect scale 0.875, local exposure 2, RT probe updates 256, shading rate float 1.0.
| Change | base fps | test fps |
|---|---|---|
| Raytracing Enabled 1 -> 0 | 69.21 | 58.08 (slower) |
| Volumetric clouds off | 69.66 | 69.33 |
| Sub-surface scattering off | 69.03 | 69.63 |
| Shadow distance 300 -> 100 | 69.34 | 69.32 |
| Cloud shadows off | 69.20 | 69.37 |
| Vegetation 1 -> 0 | 69.19 | 69.33 |
| Character detail 1.41 -> 1 | 69.39 | 69.35 |
| Object detail 1 -> 0.5 | 69.40 | 69.53 |
| Vista distance 900 -> 300 | 69.45 | 69.38 |
| Post effect scale 0.875 -> 0.7 | 69.19 | 70.00 |
- **Writing local exposure (0x845C5F0) 2 -> 0 crashed the game at once** (19:43:42, no dump). Its callback is plain but other code reads it; never poke it.
- Most writes changed nothing measurable: either not used in this scene, or the global alone does not apply without the (often protected) callback. Not verified which.
- 19:46 relaunch did not start (Ubisoft start race twice); Death Stranding took RigB at 19:48, so the ray tracing picture check and the RT probe update test are not done.
- Reading: "Raytracing Enabled" 0 is most likely the engine's software (compute) tracing fallback for its GI, which is slower than hardware RT on an RTX card; that fits 69 -> 58 fps. Not verified by picture. The ray tracing the game uses is its GI (menu: Global illumination quality and resolution); RT specular is a menu row (Off), RT diffuse, RT sun shadows, ray reconstruction and RT reflection probes read 0 (off).

## Eye shape: where the 16:9 lock is (2026-12-05 23:05 to 23:27, buildid 26720422, RigB, read-only probes)

Steve 23:05: make the game draw something other than 16:9 per eye. RigA asks 3756x3264 per eye (`XR headset ... recommended 3756x3264`, Pimax Dream Air at his SteamVR scale); we draw 4672x2628 (same pixel count, 16:9).
- `clientsize 3600 3120`: eye buffer 3600x3120, picture rows 552..2577 (3600x2025, 16:9) with black bars (`snaps\ar1_0.bmp`). 72.00 fps there.
- `tools\memscan.py` (ReadProcessMemory, read-only): 16/9 floats in the image's writable data only at 0x836224C and 0x8D00BD4. Poking 0x8D00BD4 to 1.1502 every frame plus a resize: still bars (`ar2`).
- `tools\aspect_refs.py`: code that loads 16/9 constants: 0x3A20ADE, 0x3F60351, 0x3F839D0, 0x3FC0615.. (rect function 0x3FC0540 gated by byte 0x836225C, modes from byte [0x8CABC20]+0xE8, 50 px margins: a UI/safe-area rect), 0x4022355 (UI). Poking byte 0x836225C 1 -> 0 every frame: still bars (`ar3`). Read-only constants 16/9 at 0x5A09880, 9/16 at 0x5A09884 (rdata, not touched).
- Viewport probe (`rrvr_vp_probe.txt` in the game folder or env RRVR_VP_PROBE, command `vplog n`, hook on RSSetViewports): no calls logged at all in play, so the scene is drawn without RSSetViewports on hooked lists (compute / ExecuteIndirect, or a wrapped list). The bars are most likely decided where the engine picks its render size from the output size, not by a viewport. Not found. Next step needs a static pass (Fable, Steve's OK) on the render-size computation or the clamp that produced 1.81 as the widest filled aspect.

## Build 10: eyes in the headset's own shape (2026-12-06 08:40 to 10:13, buildid 26720422, RigB RTX 4090, SteamVR null headset 4200x3652 recommended)

The lock is the viewport controller's aspect preset (HOOK_MAP section 9, Fable static pass): `ctrl = *(*(rdx+0x88)+0x138)` at the call GCLIENT_UPDATEVIEW_CALL exe+0x4392C49 (vtable exe+0x6651B68), preset byte at ctrl+0xC (1 = 16:9, 0 = Free Aspect), applied by VIEWPORT_ASPECT_APPLY exe+0x45574C0. Both signatures match once. Hook: call-site patch at +9 of the signature (plain game code, not a protected body).
- Probe: preset 1, vtable ok, same thread as the frame hook. Free Aspect is set on the game's own thread before the view update, then the apply function is called once.
- Zero-difference control at 5216x2934 (already 16:9): preset 1 -> 0 left the camera rect at 0,0,5216,2934; image diff 4.13 against frame-to-frame noise 3.93.
- `freeaspect 1` + `clientsize 3600 3120`: widget and camera rect 0,0,3600,3120, margins 0, picture rows 0..3119 (no bars), stereo dy median 0 (`keep\fa1_sbs.png`).
- Ini `EyeShape=1` (default from build 10): eyes 4208x3652 (the headset's recommended size, width rounded to 16). Both eyes fill 0..3651 rows, 0..4207 columns (`snaps\hs1_0.bmp`, `b10_0.bmp`). Stereo dy median 0, mean |dy| 10.6 px (same tile noise as 16:9 runs), dx median -54. Every frame has both eyes. Game speed 0.996 to 1.003.
- Cost: uncapped in the treehouse hub, 69.3 fps at 4208x3652 against 69.2 at 5216x2934 (build 9, same spot): the same cost for the same pixel count. The gain is where the pixels go: on RigA vertical detail goes from 2628 to 3264 rows (+24%) and horizontal from 4672 to 3756 columns, which is what the headset asks for. Resolution % now scales the headset's own size.
- The camera's stored aspect still reads 1.7778; our eye cameras set their own projection from the headset's angles, and round things look round in the grabs.
- The game lays its UI out on the whole tall rect: HUD counters in the top corners, pause menu at the left, mid-height (`keep\hud_play_s.png`, `hud_pause_s.png`). The HUD panel quad now keeps the 16:9 panel's height when the UI is taller than 16:9, so text keeps its size and the corners move in. Quads cannot be seen on RigB: panel size in the headset not verified.
- `vr off` puts preset 1 back ("ASPECT preset back to 1"): the flat window letterboxes 16:9 again (`keep\093512_vroff.png`). The preset is also put back at DLL unload.
- Lab: `uigrab <name>` now saves the HUD panel texture when the HUD is on its own panel.

## Build 11: no upscaler runs in VR; level depth of field (2026-12-06 11:38 to 12:45, buildid 26720422, RigB RTX 4090, null headset)

Steve 16:21Z: the picture is softer than the resolution, as if the upscale step is missing; bokeh blur at times; blocky shading.
- Steve's RigA snapshots (build 10, `keep\c3_zoom.png` (point-sampled steps), `keep\c2_lr.png` (shadow squares, both eyes)): 3 to 4 px square steps (point-sampled upscale) at upscaler mode 2 quality 1. RigB at quality 2 mode 1 shows 2 px steps too (`keep\q2_zoom.png`).
- His log: mode 0 = upscaler off (full size, 42 to 44 fps), mode 1 = fixed (quality 1: 72 fps, quality 4/5: 43 to 49), mode 2 = dynamic.
- **Streamline probe** (`sl.cpp`, hooks on sl.interposer exports slEvaluateFeature / slSetTagForFrame / slSetConstants, read only): flat, DLSS evaluated once a frame on viewport 8 (depth 1109x624 at 1920x1061; 2475x1393 with `vr off`). **With VR on (Stereo3D mode 4): zero Streamline calls.** Same live with `vr off` / `vr on`.
- `Gfx_DLSS::Upscale` exe+3933BB0 (vtable exe+6062CD8 slot 13; the bytes repeat in 3 places, so it is checked at the vtable address): 1 call a frame flat, 0 in VR. Its only caller is exe+3C0F01B (`call [r10+0x68]`), gated by `cmp qword [rsi+0x33570], 0`: the view's upscaler pointer is null for the eye views. The pointer is set in the view setup at exe+406C8D3.. (copied from `[slot+0x5BA8]`) and created by type at exe+406CA75..; released at exe+406A988. Not followed further yet.
- The eye loop still shrinks the render: exe+406B3A8 calls the view's resolution scaler exe+3955E10 (writes x, y scale to rdx), 0.588 at quality 2. Hook `EYE_RENDER_SCALE_CALL` (sig at exe+406B399, matches once, call-site patch). With scale 1.0 the steps are gone (`keep\rs1_zoom.png`).
- Cost at 4208x3652 per eye, uncapped: scale 0.5 80.8 fps (12.4 ms), 0.588 69.6 (14.4), 0.75 53.2 (18.8), 1.0 36.1 (27.7).
- **Build 11**: scale forced to 1.0 while VR is on (`rscale`, 0 = the game's), the game's upscaler settings no longer change the VR picture. Resolution default 70% (ini key renamed `Resolution11` so every install starts there): RigB eyes 2944x2556, 67.5 fps uncapped, game frame 14.8 ms (old Balanced at 100%: 69.6). Stereo dy median 0. Smooth, no steps (`keep\b11_zoom.png`).
- **Level depth of field**: `Gfx_PostEffectDepthOfField::Render` exe+3BC0F10 (string anchor at exe+3BC1918), returns at once unless byte this+0x571 == 1. Only call exe+3BBFCA7 (sig `DOF_RENDER_CALL` at exe+3BBFC94, matches once). The hook clears the byte before the call. In the hub every DOF render had it on (74603 of 74603): the game's DOF option (0x8CA6899 = 0) does not stop it; it comes from the level (`Env_DepthOfFieldEnabled`, setting ids 0x248..0x24A in the post effect settings 0x3968810). Off vs on: upper picture gradient 7.20 vs 6.21, background trees sharp (`keep\dof_cmp.png`). `dof 1` gives it back.
- Blocky shading (screen tiles in the shade, different place per eye, Steve's snap 2): not reproduced on RigB yet; likely a low-res lighting buffer shown without the upscaler. Check in Steve's build 11 run.
- Next: DLSS per eye (give each eye view its own upscaler, or drive Streamline per eye ourselves as Rift Apart VR does).

**Evidence (2026-12-06, RULES.md "Cleaning up evidence", reference 2.25):** proofs kept in `C:\VRLab\evidence\RaymanRetoldVR\keep\`. Every other capture behind the findings above was deleted after its numbers were written here; older `snaps\...` and dated paths in earlier sections are no longer on disk (the numbers in the text are the record).

## Build 12 dev lab run (2026-12-06 14:22 to 14:40, buildid 26720422, RigB RTX 4090, null headset at 144 Hz, hub, version.dll sha256 2225ce3d0e0e275f...)

- **CPU is not the limit.** Uncapped (`fakehz 0`), standing in the hub, eyes 4208x3652:

| Render scale | fps | game frame (ms) |
|---|---|---|
| 1.0 | 37.3 | 26.8 |
| 0.5 | 82.6 | 12.1 |
| 0.3 | 110.8 | 9.0 |
| 0.15 | 126.4 | 7.9 |

  The CPU floor is about 7.9 ms a frame, well under 13.9 ms. Steve's fpsVR "CPU 13.9 ms" on RigA (build 11) counts the time to the picture, which includes waiting on the GPU. The game is GPU-bound in VR. Game speed 0.995 to 1.004 throughout.
- **Pose pairing under full load** (37 fps, `tools\pairtest.sh pl 6`, scratchpad pairread.py): 6 of 6 pictures sent with the pose they were drawn with. Every pair id sent in order, no repeats.
- **Camera turns Locked** default (ini key `CameraTurnLocked12`): log `CAM rotation locked` at play start.
- **Shadow squares not reproduced on RigB.** Grid-aligned edge test (gradient energy on columns/rows at 4 to 64 px tile phases vs the mean) on 3 full-size eye pairs while walking the hub: 1.00 to 1.03 (no grid). Steve's build 11 snapshot (castle level, 13:13:49) shows none either. Open: where and when Steve sees them. Candidates from the settings list: the screen-tiled shadow/GI passes with temporal history (NRD diffuse denoiser, RT probe GI), which would see the other eye's frame as history.
- steam_state.py now fails when online-mode Steam is not logged on now (a "logged in on another computer" box left it at [Connecting] while an old [Logged On] passed).
- 2026-12-06 14:45 Steve: his build 11 snapshot (13:13:49) was taken while he saw the shadow squares in the headset, and the snapshot has none. The snapshot is the eye picture as handed to SteamVR, so the squares are added downstream (SteamVR motion smoothing / Pimax Smart Smoothing, 10% reprojected in that run, or the Pimax compositor and link compression). CORRECTED same day: Steve has SteamVR motion smoothing off, no Pimax compositor, DisplayPort (no compression). His build 10 snapshot (`keep\c2_lr.png`) did catch the squares, so the snapshot is the final picture and the squares are in the game's rendering, intermittent per frame. Next: burst capture of consecutive frames in shade on RigB, then turn off GI denoiser / RT probes / shadow passes one at a time.

## Build 13: DLSS in both eyes (2026-12-06 15:30 to 18:00, buildid 26720422, RigB RTX 4090, eyes 4208x3652)

Steve: DLSS is the top priority (his DLSS menu setting did nothing in VR).
- **Why DLSS was off in VR.** Each frame a view asks `exe+3933150` (plain code, one caller exe+406C9AA) whether it may use the slot's Gfx_DLSS object (slot id 8 at `[0x8CFFB80]+0x48` list, `slot+0x1C8`, vtable exe+6062CD8). It compares the eye's render size (`blk+0x284..`, blk = view + index*0x7570 + 0x35590) with slDLSSGetOptimalSettings' min/max for the output size (`exe+3BCCD30(blk)+0x264..`), and caches the answer in the DLSS object's cache (`[dlss+0x20]+0x28`). Sizes fit in VR (render 2475x2148, output 3682x3196, DLSS min 1841x1598 max 3682x3196). The answer was false because `Gfx_DLSS::Upscale` (exe+3933BB0 -> exe+3933C10) runs once a frame (`cache+0x250` == frame counter exe+86E09E8 returns 0 at exe+3933C55), so the second eye failed, and a failure writes cache+0x28 = 0 (exe+3933BF5): DLSS off from the next frame. Forcing the check: DLSS in the left eye only (63 fps; right eye point-sampled, `keep\` not kept).
- **Per eye (build 13 default, `dlsseyes 40`; `dlsseyes 0` = off):** the Upscale hook reads the eye (view index +0x4B5E0 reads 1 at the left eye's call, 2 at the right eye's); for the right eye: the guard's last frame is set to frame-1, slot+0x20 (the Streamline viewport id) is 40 during the call, every Streamline call it makes (slSetConstants, slSetTagForFrame, slEvaluateFeature) is sent to viewport 40 (sl.cpp, ViewportHandle type id learned from the game's first call), and slDLSSSetOptions (game's pointer exe+8AA2738, options at cache+0x88) is called for viewport 40 (without it evaluate returns 26, missing constants). Per-eye copies of dlss+0x28 and cache+0x234..0x243.
- **Left eye history reset every frame** (SLSTAT reset 112 of 112 on viewport 8): the game's check at exe+3933F56.. flags a reset for the first eye after the second eye's call (not the rect, not the frame counter: both checked). Fix: the first eye's reset flag takes the second eye's last flag (which follows real resets). After: reset 0, eyes match (`keep\dlss3_crop.png`, horizontal gradient L 5.03 R 5.05; with the per-frame reset 4.61 / 4.64; left only 4.70 / 3.80).
- **Render scale:** while the second eye's DLSS succeeded in the last 0.5 s, the game's own scale is used (0.588 at its Balanced), else full size (build 11 behaviour, e.g. FSR or TAA chosen in the game).
- **Numbers (RigB, uncapped):** full size no upscaler 37.3 fps; DLSS both eyes 57.0 fps, 230 evaluates per 115 frames, 0 failed, game speed 0.999 to 1.008; no upscaler at 0.588 (blocky) 70 fps. Stereo: 163 tiles, dy median 0, dx -30..-78 px.

## Steve's build 13 run on RigA (2026-12-06 18:58 to 19:08, buildid 26720422, Pimax Dream Air 72 Hz, RTX 5090, eyes 3760x3264)

Log `riga_20261206_191053`, fpsVR `History_1796583550` (38055 frames, 15228 reprojected, 40%). fpsVR .bin floats GPU avg, GPU max, CPU avg, CPU max (ms); joined to the log by wall clock (scratchpad fpsjoin.py). Game settings all low, upscaler quality 1; DLSS output 3384x2938, render 1918x1665 per eye (about half width: the game's lowest choice is not Ultra Performance).
| Stretch | fps (TICK) | fpsVR GPU avg | fpsVR CPU avg | SteamVR rate |
|---|---|---|---|---|
| Menus 18:59:10 to :34, 19:07:02 to :18 | 72 | 5 to 6 | 1 | 72 |
| Upscaler mode Dynamic, 19:00:05 to 19:02:48 | 40 to 45 | 7.5 to 10 (max 35) | 1 | 36 |
| DLSS, steady play 19:03:54 to 19:06:58 | 63 to 66 | 13 to 16.5 | 3 to 7 | 72, now and then 36 |
| DLSS, other stretches (19:02:50 to 19:03:50, 19:07:30 on) | 45 to 57 | 8 or 15 alternating | 1 or 5 | flips 72 / 36 |
- **Dynamic mode turns DLSS off:** view check `exe+3933150` true 0 of every call from 19:00:13 to 19:02:44 (DLSSSTAT), no Streamline calls, fallback full size. Back at mode 1 (19:02:48). Cause not seen yet (rects not logged in that run). Build 14: in Dynamic mode in VR the eye scale is held at DLSS's optimal ratio for the asked mode (`dynfix`, default 1), and every false answer logs `DLSSFALSE` with the rects.
- **The spiky fpsVR pattern** is SteamVR's throttling: begin to picture ready 14.2 to 15.3 ms against 13.89 ms, so SteamVR drops to 36 Hz for a few seconds and tries 72 again (XRSTAT "now 36" switches). Pace wait about 1.9 ms per frame in steady play (250 ms per 2 s).
- fpsVR's GPU figure includes the mod queue's fence wait on the game's GPU work, so it is an upper bound, but with CPU at 3 to 7 ms and Steve's 60% SteamVR scale already in, the frame is GPU bound and not pixel bound. Next: GPU breakdown on RigB at his eye size and quality (suspects: per-eye UI target at full size, post chain and DLSS output at full size).

## Build 14 on RigB (2026-12-06 19:31 to 19:54, buildid 26720422, RTX 4090, null headset, eyes forced to Steve's 3760x3264 with `clientsize`)

- **Why DLSS stayed off: the view check caches its answer.** `exe+3933150` only recomputes when the options (mode, output size, quality...) differ from the cache at `[dlss+0x20]+0x100`; otherwise it returns the cached `+0x28` (exe+3933368). One false (a mode switch, a failed eye) then sticks, and with no DLSS the mod draws full size, so nothing changes until the next settings change. Reproduced: `dlsseyes 0` then `dlsseyes 40` on build 14 first cut: true 0 of 91 per 2 s, 45 fps, DLSSFALSE render 3760x3264 output 3760x3264. Fix (build 14): while DLSS per eye is on, every 30th false answer writes -1 to the cached mode so the game asks again. After: `dlsseyes 0` 0 of 85 true, 42.7 fps; `dlsseyes 40` 135 of 135 true, 67.2 fps (recovered).
- **Dynamic mode:** poking 0x8469A08 = 2 alone does not start the game's dynamic scaler (asked scale stays 0.588; the scaler exe+3955E10 reads byte 0x8A81C2C, already 1), so Steve's exact failure is not reproduced. With the poke, build 14 holds the eye at DLSS's optimal ratio for the mode the cache asks for (render 2181x1893 at Balanced), DLSS 136 of 136. First cut used the last mode DLSS was queried about (the game queries all six, last DLAA, so ratio 1.0: full size); fixed to read the cache's mode.
- **Cost follows the eye size** (uncapped, `fps 300`, pace 0, Balanced, hub): eyes 3760x3264 74 fps (13.6 ms), 2600x2258 115 fps, 1880x1632 119 fps. Game render scale (quality 1 vs 2) changed nothing (74.3 / 74.5), UI drawn or skipped nothing (72.8 / 72.2), headset copy off +5 fps (79). So the cost is work at the full eye size (DLSS output and the passes after it), not the 3D render size. This corrects my first reading of Steve's run ("not pixel bound"): his 60% SteamVR scale still gives 3760x3264 per eye (12.3 Mpx), and above about 2600 wide the frame cost climbs steeply.
- Stereo after the fix: 100 tiles, dy median 0, dx -65..-5 px.

## Build 15: every engine setting logged (2026-12-06 20:40, buildid 26720422)

Steve 01:38Z: "Biased" is the dynamic choice: `scaleMode` options are Off 0, Fixed 1, Biased 2, Dynamic (Console) 3 (re\settings_globals.txt), so mode 2 in his build 13 log was Biased. Upscaling Quality options: Ultra Performance 0, Performance 1, Balanced 2, Quality 3, Ultra Quality 4, Native AA 5 (his run: 1, Performance). He does not accept eye size as the reason RigA (5090) is slower than RigB (4090): not a matched test yet (RigB hub, Medium preset, null headset; his run a level, all lowest, Pimax). Build 15 logs all 120 settings with a written global (`SETALL`, dword / float, then changes) from `mod\src\settings_table.inc` (generated from re\settings_globals.txt). RigB's values at 20:40: `notes\rigb_settings_2026-12-06.txt`. Next: diff against his next run, set RigB to his values, compare in the hub.

## Steve's build 15 treehouse run (RigA 2026-12-07 19:15 to 19:18, buildid 26720422)

Log `riga_20261207_191942`, fpsVR `History_1796670960`. Treehouse, standing, 19:17:25 to 19:18:10: about 60 fps, begin to picture ready 15.7 to 16.0 ms, pace wait about 1.8 ms per frame, fpsVR GPU avg 15.6 ms (max 31), CPU avg 5.7. Eyes 3760x3264, quality 1 (Performance), render 1918x1665.
Settings diff against RigB (SETALL, scratchpad setdiff.py): his are lower everywhere (Performance vs Balanced, shader quality, shadow proxies 1, fewer spot shadows, water 0, micro detail 0, smaller projected textures, character detail 1.0 vs 1.41, volumetric clouds 2 vs 3, deformable surface 0, mutex layer detail 0); Raytracing Enabled 1 on both. Nothing heavier on his side.
RigB 2026-12-06 hub, 3760x3264, Balanced, pace 1, fakehz 72: 72.0 held, picture ready 7.6 ms, wait 7.7 ms a frame. So RigA needs about twice the GPU time at lower settings. Open: RigA-only GPU work (NVIDIA App DLSS overrides, SteamVR per-app resolution, overlays). Matched RigB run blocked 2026-12-07 19:32: Steam on RigB could not log on ("Try another CM").

## Port to 26941194 (game patched 2026-12-07, found on RigB 2026-12-08 06:04)

exe size 454618616, sha256 4716c421c7736387c5c8f219ba6d0597d9cc1a1124332b4f82eb323de49227ed, image size 0x1B9A2000. Section names changed (.tls/.trace became .data1/.srdata); re\rl.py now picks code sections by flags. sigcheck: 120 of 120 match once (moved).
- Build 15 on it: DLSS hooks, state reader, HUD hooks, effects off and the TICK reader all off or wrong (fixed RVAs), and my lab `poke 8469A04` wrote a wrong global on the new version (game stopped right after).
- Build 16: `RV()` maps the 26720422 RVAs to this version (table in main.cpp, chosen by image size; unknown version = writes and fixed-address hooks off). Found by: `re\port_pair.py` (old disassembly texts against the new function: view check 394DD60, upscale 394E7C0, output getter 3BE7C20, quality 8490624, mode 8490628, slDLSSGetOptimalSettings ptr 8ACA508, SetOptions ptr 8ACA598, frame counter 8707668, TLS index 8D8D5C0, 8CD1FC0), `re\port_settings.py` (setting callbacks: `re\settings_port_26941194.txt`), sig rip targets (state 8A60410 / 87F24FC / 87F2530, UI target 408BE40, RenderLate 3C3C2B0), function starts from .pdata (RenderUI 40DB370, menus 3FD2840, HUD C79280, video 4149F20), controller vtable 6673208 (constructor lea), framework singleton 880EEC0 (live scan for +0xA8 == 2 and +0xCC == 1/60, one static ref at 24E0A36), state ids old + 0x27E40. Data deltas by region: 836/844..846 +26C00, 8469/848 +26C20, 871 +26C90, 87C/8CA9.. +27E40, 8A3..8CA8 +27E60.
- RigB check (build 16, treehouse): DLSS 2 evaluates a frame, view check true every call, state reader on, aspect Free, FX off, TICK game speed 0.99 to 1.01, stereo dy median 0.
- Poking quality (8490624) does not change the render size: the protected callback applies it, so RigB cannot copy Steve's quality by poke (render stayed 2212x1920).
- Treehouse uncapped, Balanced, RigB 4090: eyes 3760x3264 68.0 fps (14.7 ms), 3000x2604 90.1 (11.1 ms), 2600x2258 103.9 (9.6 ms). **Correction:** my 2026-12-07 table (RigB "frame ready 7.6 ms, held 72") overstated RigB: with the null headset that number is not GPU time. Uncapped RigB needs 14.7 ms at Steve's eye size, so RigB would not hold 72 either. RigA 5090 ~16 ms paced with a real compositor and Performance; expected about 11 ms from the card. Cost scales with eye pixels (output-size passes), so the next step is a GPU capture of what runs at full eye size.

## GPU capture at Steve's eye size (RigB 2026-12-08 06:40, buildid 26941194, build 17 sha256 b06042a3ae00f524)

Build 17 adds lab-only PIX support: the mod loads `C:\VRLab\bin\pix\Microsoft PIX\2603.25\WinPixGpuCapturer.dll` before the device when the game folder holds `vrlab_pix.txt` (lab only, never on RigA), and the command `pixcapture <frames> <name>` writes `C:\VRLab\evidence\RaymanRetoldVR\<name>.wpix`. First cut had `"\v..."` (a vertical tab) in the paths and never loaded; paths now use forward slashes.

Capture: treehouse, both eyes 3760x3264 (`clientsize 3760 3264`), Upscaling Balanced (scene 4.25 M pixels per eye, scale about 0.59), pace 0, fps 300 (live 68 fps, 14.7 ms). 2 frames, 5.3 GB. `pixtool open-capture ... save-event-list --counters=*Duration* --counters=*Start* --counters=*Invocations*`, grouped with `games\RiftApartVR\tools\pix_lists.py`. Only the direct queue is readable (no queue names found for `--queue-name`); no game markers.
- Direct queue: 31.4 ms for 2 frames (15.7 per frame, replay), 176 command lists, the whole pipeline repeats per eye (about 7.8 ms per eye).
- **Passes at full eye size are small**: per eye one list with a 12.27 M dispatch (0.16 ms) and a 12.27 M draw (0.21 ms), plus a 12.27 M draw once per frame (0.1 ms, copy out). About 0.5 ms per eye. Everything else runs at the render size (4.25 M pixels) or lower (1.07 M quarter size, 13-dispatch compute chain, 1.1 to 2.5 ms span per eye).
- **8.2 of the 31.4 ms is the direct queue waiting on other queues** (async compute or copy), up to 1.1 ms per wait, so the frame is bound partly by work on queues pixtool could not show here.
- Per eye, view-independent work also repeats (858-draw list, likely shadows, 0.22 ms per eye). Doing it once for both eyes would save little.
- DLSS's own pass was not identified in the replay (no event at output size with the cost one would expect). Not verified whether PIX replays NGX work.
- **Reading:** cost per eye is the game's normal pipeline at render size; nothing at full eye size explains a slow frame. Cost tracks eye size because the render size is a ratio of it. RigB (4090) needs about 14.7 ms at Balanced; Steve's 5090 at Performance (fewer pixels) should need clearly less, so his 16 ms frames point to something on RigA outside the game's passes (driver DLSS override, SteamVR per-app resolution or motion smoothing). Not verified.

## Flat vs stereo cost (RigB 2026-12-08 08:49, buildid 26941194, build 17, treehouse, Balanced, pace 0, fps 300)

Steve asked whether the cross-queue waits are our cost. Test: one flat view against our two eyes, same output pixels.

| Mode | Output per view | fps | ms per frame |
|---|---|---|---|
| Stereo, two eyes | 3760x3264 (12.27 M) | 70.5 | 14.2 |
| Flat (`vr off`) | 3760x3264 buffer, 16:9 picture 3760x2115 (7.95 M) | 161.8 | 6.2 |
| Flat (`vr off`) | 4672x2628 (12.28 M) | 122.2 | 8.2 |

- Two eyes cost 14.2 ms against 16.4 ms for two flat frames of the same size, so **stereo adds no overhead; the second eye is cheaper than a second flat frame** (shared CPU and per-frame work). The cross-queue waits are the game's own pipeline, also present flat.
- The game itself is heavy: 8.2 ms on a 4090 for one view at about 1.5 times 4K output, Balanced. 72 Hz needs about 6.9 ms per eye.
- `vr off` keeps the swapchain size but draws 16:9 with bars, so a flat test needs a 16:9 client size of equal pixel count.

## Lighting settings cost (RigB 2026-12-08 09:03, buildid 26941194, build 17, treehouse, stereo 3760x3264, Balanced, pace 0, fps 300)

Coordinator asked for GI quality and resolution. The game's Settings screen did not take lab input past the tab bar (vgamepad and scan-code keys: Back works, Down and tab keys did nothing; a new virtual pad per `lab.py pad` call may not be assigned to Player 1 there). So the engine globals were poked instead (`tools\settings_cost.sh`, rva2 addresses).

| Global (26941194 rva) | Change | base fps | test fps |
|---|---|---|---|
| Raytracing Enabled 0x8487AD0 (b) | 1 -> 0 | 72.08 | **85.56** |
| Probe Updates per Frame 0x8487A14 (i) | 256 -> 64 | 74.97 | 72.85 |
| same | 256 -> 16 | 72.54 | 72.71 |
| Diffuse Denoiser Quality 0x84878C4 (i) | 3 -> 1 | 72.67 | 69.38 |
| same | 3 -> 0 | 72.44 | 72.18 |
| Diffuse Quality byte 0x847944E | 1 -> 0 | 72.13 | 72.47 |
| Diffuse Quality byte 0x847944F | 1 -> 0 | 72.40 | 72.41 |
| Specular Denoiser Quality 0x84878C8 (i) | 1 -> 0 | 72.53 | 72.34 |
| Probe Placement 0x84878CD (b) | 1 -> 0 | 72.35 | 55.15 (slower) |

- **Ray tracing off applies live and saves about 2.2 ms per frame (13.9 -> 11.7 ms).** Picture (`evidence\RaymanRetoldVR\keep\rt_cmp.png`, left on, right off): off is brighter and flatter, water reflections and darker shading under the trees are gone. A clear quality loss. This is the opposite of the 2026-12-05 result on 26720422 at 5216x2934 (69 -> 58); not explained, not verified which is right for the menu's own setting.
- The other pokes changed nothing measurable (global alone likely does not apply), except Probe Placement 0, which made it much slower.
- Base this run 72 fps against 70.8 before opening the menus.

## Build 18: Ray traced lighting row (2026-12-08 10:07, buildid 26941194, sha256 bde6c40b0f8b3e01)

Steve 2026-12-08: a mod menu row so he can weigh ray traced lighting himself. View tab "Ray traced lighting" Off/On, default Off, ini `RayTracedLighting`, writes Raytracing Enabled (26941194 rva 0x8487AD0, old 0x8460ED0) every frame while VR is on. RigB check: default Off at launch, peek 0, 86.2 to 86.5 fps at 3760x3264; row to On from the menu (keys), peek 1, ini 1; back to Off.

## Steve's build 18 run and build 19 (2026-12-08)

RigA 12:46 to 12:50 (`riga_20261208_125313_RaymanRetoldVR.log`, fpsVR `History_1796734013`, Pimax Dream Air 72 Hz, RT lighting Off): 72.00 fps in nearly every 2 s window, 602 of 15217 frames reprojected (4%, mostly around pause and video), fpsVR per second about 7 ms app GPU and 8 to 10 ms CPU in play. **His slow frames are gone with RT lighting off on the patched game.** He still sees (1) a twitch in the picture when turning his head and (2) faint transparent vertical edges at about 1/3 and 2/3 (or 20% and 80%) across his view.
- Edges, lead: his HUD panel (ScreenWidth 2.6 x HudSize 0.75, 16:9 height kept on a 1880x1632 UI) is about 1.26 m wide at 1.7 m, about +-20 degrees: its sides fall near the 1/3 and 2/3 marks. RigB cannot show quads. The HUD texture's colour is 0 in empty areas (98% of pixels exactly 0); its alpha was not read (BMP has no alpha).
- Build 19 (sha256 8ee73fc70dbec796): HudConvert writes fully clear (0,0,0,0) where coverage is under 1%, and clamps colour to coverage (premultiplied). Shader compiled live on RigB ("HUD alpha conversion pass ready").
- Twitch: pose pairing re-checked on 26941194, paced at fakehz 72 (`tools\pairtest.sh pt19 6`): every grabbed picture matched the sign sent with it (C1..C4 checked line by line, 6 of 6 by correlation 0.97 vs 0.16). So not pairing. Open leads: DLSS per-eye motion vectors on head turns, or the world against the room-fixed HUD panel. Steve's A/B in the headset: HUD Hidden, and the game's upscaler on TAA.

## Steve's build 19 run (RigA 2026-12-08 13:14 to 13:18, `riga_20261208_131911`, fpsVR `History_1796735691`)

- HUD Hidden: edges stayed, twitch unchanged, so the HUD panel is not the cause of either.
- 72.00 fps 13:15:09 to 13:16:15 (fpsVR app GPU about 6.8 ms). Slower parts: TAA test 13:16:33 to 13:16:57 (43 to 50 fps); mod menu open 13:17:15 to 13:17:39 and after it, with "Camera turns" left on "With the game", 68 fps, fpsVR app GPU 13 to 16 ms, begin to picture ready 11 to 14 ms. His ini now has CameraTurnLocked12=0. DLSS evaluating again at the end (SLSTAT).
- Mod menu open costs a lot: on RigB 86 -> 67 fps with the menu open (build 18 check). Not looked into yet.
- Eye views from his log: no cant, tangents left eye 1.074 / 0.934, up/down 0.870. The view borders sit at about 4% and 96% of the combined view, so the edges at about 20% and 80% are not the eye borders. Seam scan on RigB not done: the 13:30 launch hit Steam's "logged in on another computer already playing fpsVR" dialog (Steve on RigA); Cancel clicked, stopped.
- FABLE_PERF_BRIEF.md written for a Fable performance pass (Steve's suggestion 2026-12-08).

## Performance pass (RigB 2026-12-08 14:09 to 15:32, buildid 26941194, exe sha256 4716c421..., lab build 19p sha256 c20f199472b9afa70ee8f4c34fdbe0da2d0563a6f50c92698dac8eab7a897966)

Question (Steve): why does the game cost more GPU time than its picture suggests. Scene for every number: treehouse hub, standing still, lab slot 2, both eyes 3760x3264, Upscaling DLSS Balanced, pace 0, fps 300, RTX 4090, GPU at 95 to 96 % (GPU bound). Lab probes are in `mod\src\perf.cpp` (only for image size 0x1B9A2000) plus small switches in `main.cpp` and `sl.cpp`. All verified live unless marked static.

**Answer.** No single wasteful pass. The frame is 10.9 ms (91 fps) with ray traced lighting off:

| Part | ms per frame | How measured |
|---|---|---|
| DLSS upscale, both eyes (output 3290x2856 each, preset J) | 3.0 | `slskip 1` (upscale call skipped): 91.4 -> 125.4 fps, twice |
| Everything the engine draws, both eyes | about 8.0 | the rest; PIX replay with all work on one queue sums to 8.6 |
| Ray traced lighting, when on | 3.0 more | 91.5 -> 71.5 fps (mod global off/on) |

The engine part is many small passes, each run once per eye. The largest named ones for both eyes (PIX replay, async compute off): depth prepass 0.79 ms (2118 draws), G-buffer 0.69 (2156 draws), fog volume 0.61 + distant scattering 0.18, tone map and composite at full eye size 0.42, deferred light 0.49, post G-buffer 0.44, water 0.35 + waves 0.22, TAA slot 0.25, UI blend 0.24, resolved shadows 0.20. The "13-dispatch quarter-size chain" of the earlier capture is `Gfx_RenderTargets::ComputeQuarterDepth_Multipurpose` (10 dispatches per frame, small). The work on the async queue is the compute part of the same list (quarter depth, water waves, resolved shadows, fog volume, particle light volume); with it on one queue nothing new or large appears.

**Engine command line options (static + live).** Option objects are 24-byte globals {u32 id, registry*, bool default}; bool getter exe+0x351E70 (plain code, head `56 57 53 48 83 EC 70 48 89 CE 8B 11`). 332 options listed in `docs\options_26941194.txt`. Device caps: caps+0x8E async compute, +0x8F secondary async compute. Lab file `vrlab_opts.txt` in the game folder (one option name per line) makes the getter answer true (log `OPT -name read`). `-noasynchcompute` live: game runs, 84 to 85 fps against 86 to 91 with it on, so async compute is not the problem and turning it off does not help. The `pix` option has no readers.

**GPU markers (live).** The render context's vtable is exe+0x556F968 (not 0x556F640 as first read statically). Slot 0x378 is exe+0x9909B0, the engine's own marker function: `(ctx, isEnd 0/1, u16 id)`, depth at ctx+0x80, records the top levels through exe+0x98A070. Marker names: table at [exe+0x873DCF0]+0x11F8, 2011 buckets x 16 bytes, entry {next, hash@8, id16@0xC, len16@0xE, text@0x10}; 815 names in `docs\markers_26941194.txt`. ctx = *(tls+0x1AC8), tls slot index at exe+0x8D8D5C0; ctx+0x1EE0 (also +0x1EC0..0x1ED8) holds the ID3D12GraphicsCommandList being recorded. The probe swaps the vtable slot (data, not code), sends BeginEvent/EndEvent to the list and calls the original; armed only when `vrlab_pix.txt` exists. About 570 marker pairs per frame. `pixcapture 1 <name>`, then `pixtool save-event-list`, then `tools\pix_markers.py <csv> [depth] [min ms]` gives time per named pass. Replay oddities: one ResourceBarrier and one Dispatch showed 16.7 ms each (one 60 Hz period, a replay stall), left out of the sums; DLSS is not in the replay.

**Settings, the game's own way (live).** Registry M = *(exe+0x8CD6300); maps at M+0x80 + i*24 (0 display, 1 graphics); entry 24 bytes {SSO key, wrapper* +0x10}; wrapper vtables bool exe+0x649BFE8, float exe+0x649C048, enum exe+0x649C0A8; inner property at wrapper+0x28 (bool/float value at +0xA8, enum index +0x168, count +0x118, names +0x110); set through inner vfunc 0x1A0 (bool) / 0x1E0 (float) / exe+0x3E3C370 (enum), then wrapper vfunc 0x38 (the apply callback), on the main thread. Commands: `setlist` (writes evidence\setlist.txt, 155 settings; RigB's values in `docs\settings_26941194_rigb.txt`), `set <value> <key>`. Earlier global pokes mostly did nothing; this path changes the picture and the frame rate at once. All values were put back and checked by diff after each sweep.

Cost sweep, ray traced lighting off, base 86 fps (11.6 ms) in that launch (`tools\set_cost.sh`, 8.5 s per reading):

| Setting (key) | Change | ms saved |
|---|---|---|
| Post Effects Render Resolution Scale | 0.875 -> 0.5 | 1.82 (this is DLSS's output size: 3290x2856 = 0.875 x eye; 1.0 costs 0.67 more) |
| shadow quality2 | Medium -> Off | 0.98 (Medium -> Low 0.21) |
| reflection probes | Raytraced -> Off | 0.73 (LightProbe and Baked cost 11 to 12 ms MORE: never pick them) |
| fog | Medium -> Off | 0.52 |
| water quality | Medium -> Lowest | 0.39 |
| dof2, bloom, max anisotropy, vrs 0 | to lowest | 0.2 to 0.26 each |
| everything else (39 keys: clouds, sss4, spot shadows, particles, vegetation, microdetail, scatter, tessellation, taa, half precision, local exposure, lod tier, glare, vista, parallax, ...) | to lowest | under 0.15, noise |

Upscaler quality (`scaleQuality`): Balanced -> Performance 0.73 ms, -> Quality costs 0.87. Ultra Performance: the game's DLSS check answers false at that size (log DLSSFALSE) and the frame rate jumps to 147, not a usable mode yet. `dlssforce -1` (check forced false) at Balanced: 67.8 fps, slower than DLSS. TAA, FSR3, XeSS in place of DLSS: 74, 67, 66 fps, all slower.

Ray traced lighting on, base 71.6 fps (13.96 ms): `rtdiffuse` Medium -> Off 1.73 ms (-> Very Low 1.35), `rtdiffuseRes` Medium -> Very Low 1.00, `diffuseDenoiser` MSD -> none costs 1.26 more, `rtenabled` setting 0.15 (the mod's global does the real switch), sun shadows, direct denoiser, probe quality, probes per update, BVH quality: under 0.1.

**DLSS model.** The game asks for preset J (10) in every mode, F (6) in Ultra Performance (options at cache+0x88: dlaa +60, quality +64, balanced +68, performance +72, ultra performance +76, ultra quality +80). `dlsspreset n` sends both viewports (8 and the mod's) the game's options with every preset field set to n: E or F (older model) 98.2 fps, saves 0.76 ms; K, L, M same as J. Not verified that viewport 8 keeps the override when the game next sends its own options.

**Combined.** Preset F, fog off, reflection probes off, water lowest, shadows Low, Post scale 0.75: 121.3 fps (8.24 ms) against 91.5 (10.93), 25 % less GPU time. Same with ray traced lighting on: 88.5 fps against 71.5. Picture cost of each not judged (headset question).

Lab notes: after `stop`, run `steamvr_off` before the next launch (already in HANDOFF). Two set_cost runs at once corrupt each other (stopping the background task did not stop its loop).

## Edge scan on RigB (2026-12-08 15:38, buildid 26941194, build 19p, treehouse, eyes 3760x3264 with Steve's tangents via faketan 1.074 0.934 0.870 0.870, sharpen 0.8)

Steve sees faint transparent vertical edges at about 20% and 80% (or 1/3 and 2/3) of his view. Both grabbed eyes, 4 grabs: column-mean steps and horizontal-gradient spikes only at scene edges (tree trunks, 24% and 73%, same in all grabs, follow the content); frame-to-frame change per column has no step near 18% or 82%. **No seam in the eye pictures on RigB.** So it appears only in the headset (compositor, lens, or something that needs head motion, such as DLSS history). Next: Steve takes a mod snapshot (General tab, Take snapshot) while he sees the edge, then `lab.py riga_snaps`.

## Pass skip test (RigB 2026-12-08 15:52 to 16:19, buildid 26941194, lab build 20 + skip probes, sha256 ef2b494a...)

Same scene and settings as "Performance pass" (treehouse, 3760x3264 per eye, Balanced, ray tracing off, pace 0, fps 300), base 91 to 92 fps. Commands (perf.cpp, need `vrlab_pix.txt`): `passcount <frames>` writes evidence\passcount.txt (begins per render frame per marker name; kept as `docs\passcount_26941194.txt`); `skippass <text> [n]` drops the draws, dispatches and ExecuteIndirects of passes whose name holds the text (n: only the n-th time in a frame), `skippass off`. Script `tools\skip_cost.sh` (8.5 s per reading, a screenshot per skip). Render frame counter for 26941194: exe+0x8707668.

**Which passes run per eye (passcount, 59 frames).** The engine is already stereo-aware: names carry `MR_EyeSide`, and there are `Gfx_View::SaveStereoTex` (2 per frame) and `Gfx_View::CreateRedGreenStereo` (1 per frame, costs nothing). Once per frame already: sun shadow cascades (`RenderShadows`, `CSM`), spot shadows, volumetric clouds, GPU particle simulation, water wave and displacement simulation, terrain and virtual texture updates, skinning, static mesh culling, sky compute, histogram. Twice (once per eye): everything drawn from the eye (depth 8 sub-passes, G-buffer, deferred light, water render, transparents, post effects, DLSS) plus scattering volume, distant scattering, particle light volume, sky scattering precompute, resolved shadows, quarter depth, occlusion depth.

**Skip results (ms saved for both eyes, valid runs only).**

| Pass | ms | Picture when skipped |
|---|---|---|
| `Gfx_Scattering::UpdateScatteringVolume` (fog volume) | 0.61 (second eye only 0.12) | fog setting Off gives 0.52 the clean way |
| `Gfx_WaterRenderer::Render` | 0.44 | water setting covers it (0.39) |
| `TransformAndBlendUI` | 0.30 | broken: large black area, needed |
| `RenderWater` 0.25, `RenderTransparentWaterGBuffers` 0.22, `UpdateWaterWaves_2` 0.23 | | water |
| `RenderParticleLightVolume` | 0.23 (second eye only 0.09) | |
| `TraceDistantScattering` | 0.19 (second eye only 0.07) | |
| `ApplyScattering` 0.16, `Gfx_Deferred::Light` 0.14, `ComputeResolvedShadows` 0.14 | | |
| 30 others (SSS2, particle collision, downsample, bloom, CoC, post late, histogram, decals, sky, occlusion, vista and impostor LOD, particle draws, clouds, terrain, quarter depth, GPU culling, UI blur mask, sky precompute second eye, stereo debug passes) | under 0.1 each | |

The three shareable per-eye passes skipped for the second eye only add up to 0.28 ms. Not worth a feature.

**Shadow skips break the game state.** Skipping `RenderShadows` or `RenderSpotShadows` turned the picture white (sun shadows) or removed whole trees (spot shadows), and the state stayed broken after `skippass off` until a relaunch, with fps 100 to 115 because the scene was broken. Their numbers (1.6 to 2.3 ms) are not costs. Shadow cost comes from the setting instead (Medium to Off 0.98 ms). Every skip after the first shadow skip in run a was redone after a relaunch (run c).

Conclusion: skipping or sharing engine passes gives at most about 0.3 to 0.6 ms that the settings rows don't already give, and several passes break the picture. The frame is spread over many small per-eye passes by design; settings, DLSS output size and the DLSS model remain the levers.

## Build 20: Performance tab tested on RigB (2026-12-08, buildid 26941194)

version.dll sha256 ef2b494a056e15b5... (build 20 source plus the perf thread's lab skip probes, inert unless commanded).
Steve's eye size (clientsize 3760 3264), uncapped (fps 300, pace 0), level start on lab slot 2, menu closed while measuring,
fps = mean of the mod's last three 2 s TICK lines. Each row was set with the menu keys, measured, then set back to Game's.

| Row, change | fps | frame ms | ms saved |
|---|---|---|---|
| All Game's (baseline) | 85.4 | 11.71 | - |
| DLSS output size 50% | 99.6 | 10.04 | 1.67 |
| Shadows Off | 95.1 | 10.52 | 1.19 |
| Reflection probes Off | 91.6 | 10.92 | 0.79 |
| Fog Off | 90.2 | 11.09 | 0.62 |
| DLSS model Older (F) | 89.9 | 11.12 | 0.58 |
| Water Lowest | 87.8 | 11.39 | 0.32 |
| Ray traced lighting On | 68.3 | 14.64 | costs 2.93 |

Log proof: each row logs `MENU <row> -> <value>`, the first change logs `PERFROW <key>: game's own value N kept`, and
`SET '<key>' ... -> v (reads back v)`. Back at Game's, SET restores the saved value (0.875, shadows 4, fog 3, reflection
probes 2, water 3), the ini's [GameOriginal] holds the same, and fps returns to 85.3 to 85.6. DLSS model F logs
`DLSSPRESET ... override 6`. Keys sent fast can drop one press (debounce), so the test script waits between keys.
PresentMon wrote nothing this session; the mod's TICK lines were used instead.

## Rebuilt Stereo step 1: one eye per game tick (RigB 2026-12-08 17:00 to 17:56, buildid 26941194, build 21 dev)

Steve asked for Rebuilt Stereo as a comparison option (gate not passed, native stays the default). Step 1 of
standards REBUILT_STEREO.md: the engine draws one eye per tick.

| Finding | How | Status |
|---|---|---|
| Both eyes are drawn in exe+408AE20: view+0x1AF0 = eye (1, 2), slot+0x4B5E0 = eye, then calls A exe+4088DB0 and B exe+408A620 per eye | static disassembly, hooked at the four E8 call sites (signatures in main.cpp, `sE1` / `sE2`) | verified live (draw counts 138 / 138 per 2 s) |
| exe+4085CE9 loop calls the job vfunc [rax+8] per eye: prepare only | skipping there changed no GPU work and hung in alternation | verified live |
| Skipping one eye's A and B hangs the game | the main thread waits on the eye's job counter (exe+3D6CCD0 called from exe+40804BE, wait at rsi+0x58); found with the mod's hang watchdog (thread stacks after 4 s) | verified live |
| Working method: engine mono (Stereo3D global = 0), eye 0's camera set to left or right in turn (AltPickEye), back buffer copied at Present into that eye's texture (MonoCopy), DLSS view 0 mapped to the drawn eye so each eye keeps its own DLSS history (viewport 8 / 40) | lab `alteye 1` | verified live |
| Menus and screen panel keep the engine's stereo mode 4 | `g_panelNow` | code only |
| Speed at 4208x3652 per eye (null headset default): native 71 fps, one eye a tick 121 fps; at 3760x3264 stereo 85 fps vs mono 164.8 fps | TICK lines, pace 0 | measured |
| Pictures: alternate snapshot 17:55:25 fills the eye (no bars), stereo_check dx median -51 px, dy median 0, mean abs dy 9.5 px; native snapshot 17:56:00 dx -48, dy -3, mean abs dy 9.7 | `snapshot` (grabs both eye textures in mono), tools/stereo_check.py | verified |

Eye textures are made at VR start; `clientsize` after that breaks the eye copies (EnsureEyeTex refuses a size change):
picture tests at the default size, `clientsize` only for fps.

## Rebuilt Stereo step 2: depth, motion and cameras from the DLSS inputs (RigB 2026-12-08 18:00, buildid 26941194, build 21 dev)

| Finding | How | Status |
|---|---|---|
| The game tags depth with slSetTagForFrame (one tag a call) and gives motion, input colour, output colour and type 29 as ResourceTag inputs of slEvaluateFeature (types mask 0x2000001b) | sl.cpp reads both; ResourceTag is 64 bytes with the Extent inline at +48 (the old probe read 56 and a pointer) | verified live |
| Depth 2475x2148 R32G8X24_TYPELESS (19), DEPTH flag, state 0xC0 at the DLSS call; motion 2475x2148 R16G16_FLOAT (34), state 0xC0; extent whole texture | log REBUILD per-eye | verified live |
| Copies per eye at each DLSS call (rebuild_cap.cpp, from Wo Long VR's rebuild.inc): 144 left + 144 right per 2 s in native | RBCAP | verified live |
| Streamline constants per eye: cameraViewToClip [[0.969,0,0,0],[0,1,0,0],[0,0,-1e-4,1],[0,0,0.1,0]] (row vectors, reversed Z, near 0.1, far 1200), view = (right, up, +fwd) from cameraPos (left handed), jitter in pixels, mvec scale 0.5 / -0.5, depthInverted 1, cameraMotionIncluded 1 | rbdump + tools/rb_check.py | verified |
| Matrices right: left depth put in the world and seen from the right camera matches the right eye's own depth within 1 % on 89.6 % of texels (median error 0.0002); with the cameras swapped 27.8 %; with view z = -fwd 20 % | tools/rb_check.py on rbn dump 18:00:53 | verified |
| Eye cameras 0.210 game units apart, along the left camera's right axis (right eye on the right) | RBCAP | verified |

## Rebuilt Stereo step 3: both eyes' cameras every tick (RigB 2026-12-08 18:20, buildid 26941194, build 21 dev)

- Verified live (RBCAM line): the other eye's camera predicted by the mod from the drawn eye's camera and the eye pose equals the camera the game gets for that eye on the next tick, difference 0.00000. The mod's camera matrix equals the Streamline constants' camera (rows right, up, fwd, position; fwd is +row2).
- Steps 4, 5 and 9 code (GPU rebuild, motion vector fix) built in rebuild_gpu.cpp and rebuild_mv.inc, not tested live yet.
- Eye textures were made in format 19 (a depth format) because the eye-copy hook caught the mod's own depth copies. Fix built: the mod's copies use CaptureRawCopy, and AfterCopy never takes a depth format as the eye. Not tested live yet.

## Launch blocked on RigB Steam (2026-12-08 18:46 to 19:00)

- A stopped or failed launch leaves UbisoftGameLauncher.exe and upc.exe running, and Steam then says the app is running. Closing them (taskkill, graceful first) cleared it once.
- 18:46:15 launch: Steam's console_log stops at "LaunchApp waiting for user response to ShowInterstitials". 18:50:24 launch: Steam shows "An error occurred while launching this game: Game already running" (seen in a capture of the Steam window, 18:58), and a "Launching..." window stays open. No game, Ubisoft or upc process is running. Mouse clicks on Close from the lab did not register; sending keys to Steam was refused by the session's safety check, so Steve clears it by hand.
- Cause found 20:29: after a good session, `lab.py stop` closes the game but UbisoftGameLauncher.exe and upc.exe stay. The next launch then sits in "WaitingPrevProcess" and fails with AppError_16, and the launch after that sticks on ShowInterstitials (the "Game already running" dialog). A launch straight after a FATAL "Cannot switch modes after logging in" in Ubisoft's launcher_log also fails; one a minute later worked. Closing UbisoftGameLauncher.exe with /F makes upc.exe and UplayWebCore exit within seconds. tools/ubi_clean.sh does that after every stop from now on.

## Rebuilt Stereo steps 4 to 9 measured (RigB 2026-12-08 21:30 to 21:58, buildid 26941194, build 21 dev b)

Scores: lab `rbscore` in native stereo (capture on with `rbcap 1`), tools/rb_sweep.sh: Rayman runs 3.5 s right, left, right, left; at 2 s the right eye is rebuilt from that tick's left eye plus the right eye held from the tick before, and compared with the right eye really drawn that tick. "held" = the plain one-tick-old picture (what alternate eye would show).

| Setting | Rebuilt vs real (mean of 4 runs) | Held vs real |
|---|---|---|
| Standing still, own 1 | 34.6 dB (0.37 % of pixels off by more than 32) | 39.0 dB |
| Running, own 0 (drawn eye only, step 4) | 24.8 dB | 19.9 dB |
| Running, own 1 (held picture first, step 5) | 28.8 dB | 19.9 dB |
| Running, own 3 (plus moving-thing test, steps 6, 7), move 0.0015 / 0.004 / 0.01 | 28.0 / 28.1 / 28.0 dB | 19.9 dB |
| Running, nearer 1.02 / 1.07 / 1.15 / 1.3 / 1.6 | 28.9 / 28.8 / 29.4 / 28.8 / 29.2 dB | |
| Filter 1 vs 3, gap 1 / 2 / 4, jitter sign -1 vs +1, sky 0 vs 2 | all 28.7 to 29.5 dB, inside run-to-run noise | |

- Kept: own 1, nearer 1.15, rest unchanged. own 3 gives nothing in the hub (no moving enemies there); not verified in a level with enemies.
- An earlier set of runs (20:17) gave 19 to 23 dB while running. Those runs had capture state left over from switching alteye modes; with `rbcap 1` set fresh the same build gives 29 dB. Mod pair camera vs Streamline camera: 0.000 difference (rbslcam 1 and 0 score the same).
- Speed, 4208x3652 per eye, uncapped (fakehz 240): native 60.8 fps, one eye a tick 112.8 fps, Rebuilt Stereo 95.0 fps (the rebuild costs about 1.6 ms a frame). Motion vector fix costs about 0.1 ms.
- Motion vector fix (step 9), Rebuilt Stereo while running, sharpness (Laplacian variance) of the drawn eye, best of each snapshot, 3 runs: fix off 428 / 428 / 421, fix sign +1 290 / 279 / 279, fix sign -1 445 / 444 (2 runs), camera part only 305 to 320; native drawn eye 356 to 360. Sign +1 clearly smears; sign -1 kept as default (small gain over off). Not verified by eye in a headset.
- Stereo check of Rebuilt Stereo snapshots: dy median 0, dx median -48 to -54 px (native -48).
- Build 21 (22:55): with Stereo=1 saved in the ini, the setting did nothing at game start (engine went mono before the first native frame, so the eye textures were never made and nothing was rebuilt; RBGPU rebuilt 0). Fix: StereoPoll applies Rebuilt Stereo only once the eye textures exist (checked at settings apply and every TICK). Verified: EYES own eye textures 22:55:24.406, REBUILD mode 2 at 22:55:24.695, RBGPU rebuilt 144 per 2 s in play.
- Pause in Rebuilt Stereo: works, stereo check dx -54 px, dy 0. The paused scene's fade-out can differ a little in brightness between the eyes in a single snapshot (the held picture is one tick old). Not verified in a headset.
- RigA log buildid 26941194 = RigB (22:59).

## Steve's build 21 run and build 22 dev checks (RigA 2026-12-09 17:31 to 17:38, `riga_20261209_175538`, fpsVR `History_1796837494`; RigB 18:44 to 18:50, buildid 26941194)

Steve: Rebuilt Stereo "almost feels mono", Performance rows cut off, jerkiness and instability even at a solid 72.

| Measure (RigA log, 2 s windows at 72 fps) | Native (120) | Rebuilt Stereo (49) |
|---|---|---|
| begin to picture ready, median | 11.33 ms of 13.89 | 5.62 ms |
| windows with a frame over 20 ms | 13 | 1 |
| pace wait per window, median | 0 ms | 561 ms |

- fpsVR: 1943 of 27292 frames reprojected (7.1 %), GPU avg 5.1 ms, app CPU avg 11.6 ms. Native has about 2.5 ms of slack, so spikes get reprojected while the game still counts 72.
- Eye spacing on RigA: 0.064 game units (World size 100 %), views match Streamline (RBCAM 0.000).
- RigB at Steve's settings (World size 100, Screen distance 1.65, faketan 1.084 0.943 0.879 0.879), standing in the treehouse: Native stereo_check dx median -66, 10..90 % -84..-54; Rebuilt -66, -84..-47 and -84..-44; dy 0 in all. Sharpness (Laplacian variance) Native 312 / 311, Rebuilt 300 / 318 and 303 / 317. So Rebuilt's depth is the same as Native's standing still; "feels mono" is not missing parallax. Not explained yet.
- Views: with symX each eye is a symmetric view turned inward; at Steve's tangents the half width is tan(atan(1.084) + atan(0.032 / 1.65)) = 1.124, so 2.247 wide against the headset's 2.027: 10.9 % more pixels across than the lens needs.
- Engine stereo cost (build 8 notes): two full views, 2.05x one view, nothing shared. A view pair made by the mod would cost the same unless shadows or culling were shared.
- Logic tick: writing fw+0xCC per frame did nothing (the scheduler writes 1/60 as an immediate every frame, TICK_STEP_SCHEDULER_2). Build 22 dev hooks the scheduler's call site (TICK_UPDATE_CALLS_SCHEDULER, PatchCall) and, with lab `tickhz 72`, sets one step of 1/72 per frame. Built, not tested: the relaunch at 18:50 stuck on Steam's ShowInterstitials again although the Ubisoft launcher had been closed (ubi_clean 18:49:50 and 18:50:20, game removed 18:49:44).
- Menu: 5 rows at a time with "more above" / "more below"; menusnap m1/m2 on RigB show Stereo..Shadows and DLSS model..Water. Verified.
- Logic at 72 (RigB 2026-12-09 21:41 to 21:50, build 22 dev): the scheduler call-site hook works: `tickhz 72` gives 1 step a frame (hist 0:0 1:144), step 0.013889. Camera at 60 was already smooth (0 stalled frames, interpolated; camera move spread 30 to 40 % in both, from the follow camera). Full-speed run, camera speed over 200 frames (2.8 s): game's 60 tick 5.82 / 5.56 / 5.84 units/s, one 1/72 step a frame 5.09 / 5.34 / 5.07: about 9 % slower, so the game's movement is not step-length independent. Not kept: the camera gains nothing measurable and gameplay speed changes. Probe stays as a lab command (off by default).
- Build 22 (menu scroll) sha256 041bea600b0eba7676ae0aa354739c10da7130a854e53fdde576ffe3945c7378.

### Frame pacing at 72 Hz (RigB 2026-12-09 22:02 to 22:09, build 22 dev, buildid 26941194)

Steve: "feels more like a frame pacing issue or some sort of desync", not missed frames.
- Camera traces (lab `camtrace`, tools/cadence.py, full run, 120 frames each): the game camera's move per frame by position in the 6-frame cycle (frames after the no-step frame) is flat: 98 to 105 % of the mean in both runs at the game's 60 tick. So the camera itself shows no 12 Hz pattern.
- It does zigzag frame to frame (2-frame pattern) when the render thread's frame times alternate about 8 / 20 ms (seen in 3 of 4 runs, game thread raw dt stays 13.89 ms): zigzag 7.1 % and 4.6 % at the 60 tick, 4.0 % at tickhz 72 with alternating times, 2.0 % at tickhz 72 with even times. The move correlates with the render thread's frame time (r 0.42, 0.42, 0.28, -0.01). Not explained yet.
- The blend factor, from the scheduler (0x24DE720 live, base 0x7FF71FDB0000 this run): D8 = clamp(D8 + dt/step + 0.05 - steps, 0, 1), DC = 1 - D8 (constant 0.05 at rva 53BD144, 1/60 at 53D2FF0). At 60 fps it sits at 1 (no blend). At 72 the +0.05 makes it reach 1 every 6 frames: 1.000, 0.883, 0.767, 0.650, 0.533, 0.417, then clamped back to 1.0. If things drawn with the blend show time newest tick minus (1 - D8), the shown time moves 0.883 ticks on 5 frames and 0.583 on the no-step frame instead of 0.833 every frame: a 12 Hz hitch of about 30 %. Static plus live values; what reads D8 (Rayman, enemies, the world) not verified.
- Lab `tickfix 1` (built 22:09, sha 15dbe43d...): after the scheduler, our own unbiased blend (lag += steps - dt/step, clamped 0..1, D8 = 1 - lag). `tickfix 2`: D8 = 1 always (no blend; shows what reads it). Not tested yet: the relaunch at 22:09 stuck on Steam's ShowInterstitials again (Steam shows STOP, no game or Ubisoft process), ubi_clean had run.

- 2026-12-10 06:44 (RigB, tickfix build sha c6746f8b... then build 23): camera move by cycle position, tickfix 0 / 1 / 2: flat in every mode (98 to 102 %), frame-to-frame 5.7 / 6.4 / 3.0 / 5.2 / 5.4 % (follows the render thread's alternating frame times, as before). So the game camera does not use D8. TICKFIX log for mode 1: D8 1.000, 0.838, 0.681, 0.519, 0.361, 0.204, then 1.000 on the no-step frame. The game's own D8 read at the camera: decrements alternate about 0.05 / 0.17 (e.g. 0.727, 0.552, 0.500, 1.000, 0.946, 0.769, 0.718, 0.539, 0.488) so it is uneven both every 6th frame and frame to frame. Even (build 23 row) read at the camera: 0.999, 0.832, 0.665, 0.502, 0.331, 0.164 every cycle.
- What reads D8: not found. 0x24DE2B9 (TICK_INTERPOLATION_CHECK live) copies a 3-float vector from [[rva 87E69C0]+8]+0xAC into fw+0xE0 when mode 2 and the flag are set. Screenshots of the full 3D view can't show Rayman, so a headset A/B (build 23 "Motion timing") decides.
- Steam stall cause found 06:52: a launch while SteamVR (AppID 250820) still runs from the previous session waits in "ShowInterstitials" with no dialog shown, and continued the moment `lab.py release` closed SteamVR. launch.py now closes leftover SteamVR first; 07:01 launch went through.

### Engine stereo vs plain mono: does each draw our camera? (RigB 2026-12-10 11:00 to 11:30, build 23, buildid 26941194)

Method: grabeyes at rest and after a known head rotation (lab posetest, 5 and 10 degrees yaw or pitch), then fit the half tangent that maps one picture onto the other with an exact rotation homography (scratchpad rotfov.py); fovscale.py for zoom between pictures.

| Mode, declared view | Fit, sideways (yaw) | Fit, up/down (pitch) |
|---|---|---|
| Native stereo, symx 0, tan 1/1/1/1, +5 deg | 1.028 | 1.028 |
| Native stereo, symx 0, tan 1/1/1/1, -10 deg | 0.996 | 0.986 |
| Native stereo, symx 1, Pimax-like 1.084/0.943, 0.879 (drawn about 1.124 / 0.879) | 1.155 | 0.904 |
| Mono (alteye 3), symx 0, tan 1/1/1/1, +5 deg | 1.028 | 0.904 |

- Native stereo draws the camera we give it under head turn and tilt: within about 3 % both ways, sign of the error flips with the direction (measurement noise, Rayman animates). The engine's stereo is not bending the head-rotation geometry.
- Plain mono does not: the up/down view is about 13 % narrower than asked (mono vs native at the same declared view: zoom x 1.00, y 1.13). In mono the engine ignores the record's up/down tangents (1/1/0.5/0.5 and 1/1/1.13/1.13 change nothing) and the sideways tangent sets both axes at a fixed aspect (0.5/0.5/1/1: zoom 1.97 both ways). So Rebuilt Stereo and alternate eye (both mono) show a picture stretched up/down against what the headset is told: the world bends when you tilt your head (Steve, build 23 Rebuilt). Fix needed: in mono, declare the view the engine really draws (or find the aspect it uses).
- Sideways off-centre view via the record's offset fails in mono too (1.5/0.5/1/1: no clean shift, match 0.52), same as in stereo (build 4). Not a stereo-only term; the symx 1 inward turn stays the way to get lopsided lens views.
- Mono pictures also show an untextured brown block in the lower left where native shows grass: something (culling or streaming) follows a different view in mono. Not followed up.
- The mono picture's shape: our record aspect 1.0158 (faketan 1/1/1/1 with the HUD turn) times the measured up/down zoom 1.135 = 1.153, the eye picture's shape 4208/3652 = 1.152. Build 24 (`monovfix`, on by default) sets the told up/down tangents in mono to sideways half / (eye width / eye height). Rebuilt Stereo itself uses the engine's own view-to-clip from the Streamline constants, so the rebuilt eye matched the drawn one; only what the headset was told was wrong.
- In native, a third camera passes the camera hook each frame as engine eye 0: fov 1.2741 rad (73 deg), aspect 16:9, no offset, left as the game's. Probably the game's own flat view (culling or effects). Not followed up.
- 11:31 and 11:43: launches failed, Ubisoft launcher_log: UbiServicesLogin 401 NotAuthorized, "Failed to login". Needs Steve to sign in to Ubisoft Connect on RigB.

### Build 25 tracking log on RigB (2026-12-10 12:56, gameplay, SteamVR null headset at 72 Hz)

Per 2 s (TRACK) and per frame (TRACKF), 4 windows of 144 submits:
- Pose predicted for exactly the display time it was submitted for: 144 of 144 every window (offset 0 periods).
- Pose number moved by exactly one every submit (no repeat, no skip): 144 of 144. So pose sent = pose drawn, and each frame has a new pose.
- Pose age at submit 7.0 to 7.4 ms average, max 9.6 ms.
- Submit spacing 13.98 to 14.01 ms average, occasional pairs of 24.7 then 8.1 ms (one late frame then a catch-up).
- The submitted display times themselves step 0.72 and 1.43 periods alternately (10 and 20 ms) on RigB: the runtime's predicted display time is uneven here, although frames are submitted evenly. Likely RigB's null headset (window vsync), to be compared with Steve's Pimax run on RigA. If RigA does the same, each frame's head pose is predicted for a time 10 or 20 ms ahead while frames are shown every 13.9 ms: a head-motion judder at 36 Hz.
- Stats fix after this run (build 25 as handed off): submit spacing sd was computed wrong (showed 0.00); TRACK now also logs display time step avg and sd.

## Build 25 on RigA, Steve's head tracking run (2026-12-10 13:03 to 13:05, buildid 26941194)

Log `riga_20261210_130632_RaymanRetoldVR.log`, fpsVR `History_1796907793` (Pimax Dream Air, SteamVR 2.19.6, 72 Hz, eyes 3760x3264, 10181 frames, 751 reprojected, 0 dropped).

**The mod's tracking chain is clean on RigA.** Every TRACK window in Native: pose predicted for the exact display time it was submitted for (offset 0), pose number step 1, pose age 5 to 7 ms, submit spacing 13.89 ms sd 0.1 to 0.6, xrWaitFrame spacing 13.89, display time step exactly 1.00 period sd 0.00. (RigB's 10/20 ms alternation does not happen on RigA.) TICK: 72.0 fps, frame max 14.2 to 14.9 ms.

**But the GPU was over budget in the first Native minute.** fpsVR per second (GPU avg, compositor new frames byte 7):

| Time | Mode | fpsVR GPU avg ms | new frames/s | mod begin-to-picture-ready ms |
|---|---|---|---|---|
| 13:03:41 to 13:04:36 | Native, Game's timing | 13.8 rising to 22.6 | 52 to 72 | 13.1 to 13.2 flat |
| 13:04:37 to 13:04:53 | Rebuilt | 21 to 22.6 | 56 to 72 | 13.2 |
| 13:04:56 to 13:05:35 | Native (Even from 13:05:00) | 7.1 to 7.8 | 72 every second | 7.0 to 7.7 |

So SteamVR reprojected through the first part, which fits "world not locked". The GPU drop came with the stereo toggles at 13:04:53 to 13:04:56, before Even was set (13:05:00), so Even is not the cause. Same level throughout (no state change after 13:03:41). The rise over a minute and the drop on a mode toggle point at something in the mod piling up GPU work; not verified. Next: reproduce on RigB (Native 60 s in a level, watch picture-ready, toggle, compare).

## Rayman stutters against the world every 6th frame (RigB 2026-12-10 13:30 to 13:50, build 26 lab, buildid 26941194)

Steve: subtle rubber banding even with his head still, while the game camera pans. New lab command `grabseq n y0 h name` copies a strip of the left eye on n consecutive frames (no stall), `tools\rayman_track.py` block-matches Rayman (found by his red body) and the ground beside him per frame, `tools\blend_fit.py` fits the delay model. Rayman running in the hub, 72 to 90 frames per run, eye 4208x3652, strip rows 2100 to 2460.

Rayman's move through the world, px per frame, by position after the frame with 0 logic steps (ground moves 8 to 9 px every frame, even, sd under 1 px):

| Blend (tickfix) | pos 0 | pos 1 | pos 2 | pos 3 | pos 4 | pos 5 |
|---|---|---|---|---|---|---|
| 0 game's own | 8.0 / 8.6 | 1.1 / 3.6 | 12.2 / 13.8 | 7.2 / 8.9 | 8.1 / 8.8 | 8.1 / 8.8 |
| 1 Even | 6.5 | 3.1 | 16.3 | 8.0 | 7.3 | 7.4 |
| 2 always 1 (pure steps) | 9.8 | 1.3 | 10.1 | 10.3 | 9.3 | 10.3 |
| 5 Even on previous call's steps | 6.7 | -0.4 | 17.0 | 6.9 | 7.5 | 7.3 |

So the camera and world are smooth, but **Rayman nearly stops for one frame and then jumps about 1.5 frames' worth, 12 times a second**, in every blend mode. That is the rubber banding. Alternating blend (tickfix 4) fits: what is drawn on a frame is the logic count and blend of the previous scheduler call (render one frame behind), except that a frame with 0 steps does not take its own blend: the frame after it shows the same Rayman as the one before. So with any blend value the frame after a no-step frame is frozen; the game's blend then adds the missing distance on the next frame. Even cannot fix it, which matches Steve's "no difference".

Code (live, base 0x7FF7AC720000): after the scheduler call at 24DE103, `if (ret != 0 && steps > 0)` runs the step loop 24DE136..24DE621; after it, every frame, 24DE653..24DE674 calls 1A673F0(ctx, D8) when mode 2 and flag bit, which walks an object list and calls each object's virtual +0x40 with the blend (class check 0x2371cc09). Where the drawn state is handed to the renderer (inside the step loop, so skipped on no-step frames) not found yet. Not verified: which call that is. Next: find the per-step hand-off and make it run on no-step frames, or another way to give every frame a new Rayman.

**Follow-up tests (same session, 13:47 to 13:55):**
- `stepfill 1` (lab hook on the framework's vtable +0x28, after the blend apply): on 0-step frames while running, calls the hand-off the paused path runs (1A6D150 with ids at 8161E38, 8165278, 8161E34; 191E510; 1A707C0). Ran on every 0-step frame, no crash, **no change**: Rayman 8.4 / 0.9 / 14.5 / 7.8 / 7.9 / 7.4 px by position. So those phases are not what freezes him.
- `tickhz 72 1` (one 1/72 step every frame, blend 1, so no frame lacks a step): Rayman 7 px a frame but **still jumps about double (13 to 15 px) every 6 to 7 frames**, about 12 times a second. Camera trace: one game frame per render frame (no skipped game frames). So something that places Rayman runs on its own 60 Hz clock, independent of the logic steps: likely the animation (root motion or pose) ticking at a fixed 1/60 from real time. Not verified which system.
- RigB ran 69 to 70 fps (14.3 ms) in these runs, not 72; RigA ran 72.0. The 6-frame pattern is tied to the 0-step frame in the 60-tick runs, so it is not a RigB artefact, but RigB's rate adds noise.
- Still camera, Rayman idle (14:10, 96 frames, `grabseq 96 1500 1000`): per-block frame difference shows no hold on the frame after a 0-step frame anywhere (ratio 0.95 to 0.99 in Rayman's blocks). Pose animation updates every frame; the hitch is in actor position while moving. Added to FABLE_ANIM_CLOCK.md.
