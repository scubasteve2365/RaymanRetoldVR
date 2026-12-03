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

## Probe 1 (version.dll, built 2026-12-03, not run yet)

`mod\src\main.cpp`. No VR, no rendering. Signatures for the frame call, limit request, 60 write, tick update, stereo mode read and eye setup; globals decoded from their RIP-relative operands and compared with HOOK_MAP. The framework singleton pointer is a static RVA (0x87E70C0) with no signature yet, trusted only when the other signatures sit at their HOOK_MAP addresses: needs a signature before build 1. Frame counting by redirecting the main loop's `call` at exe+2C9AE2F (a call-site patch in `.tls`, not a protected body) to a stub that calls the original. Live commands: `fps`, `focussleep`, `stereo`, `eyedist`, `screensize`, `state`, `stopwrites`.
