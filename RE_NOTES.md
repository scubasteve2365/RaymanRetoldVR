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
