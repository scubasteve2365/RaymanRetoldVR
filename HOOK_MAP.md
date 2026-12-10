# Rayman Legends Retold VR: hook map

Written by the one-time reversing pass on 2026-12-03. Static analysis only: the exe was read as it is on disk, the game was never launched. "Proven" below means proven by reading the code on disk. Nothing here has been checked in a running game yet, so the first job of the feasibility evening is to confirm the must-have rows with read-only probes.

Check every signature with `py -3.12 tools\sigcheck.py` before any build work and after every game update. Every row must show exactly 1.

## The exe this map is for

| Item | Value |
|---|---|
| Exe | `RaymanLegendsRetold_steam.exe` (the only exe in the game folder) |
| Folder on RigB | `E:\SteamLibrary\steamapps\common\Rayman Legends Retold` |
| Steam app / depot | 4084710 / 4084711 |
| Steam buildid | 26720422 |
| File version | 1.1.0.0 (product and version strings are blank) |
| Size | 446,763,512 bytes |
| sha256 | `b06e8be021b15354d59952db392f4087847a4cd03ddc22d463223acff4a2472d` |
| PE timestamp | 1794880189 |
| Image base | 0x140000000 (all addresses below are offsets from the exe base) |

## Protection

| Finding | Detail |
|---|---|
| Denuvo | Yes. Its code is in the section named `.trace` (277 MB, executable and writable), plus `.UBX2` and `.UBX4`. The entry point is in `.UBX4`. |
| Normal game code | In the section named `.tls` (83 MB), plain and readable on disk. Not encrypted. |
| SteamStub | No `.bind` section. Not present. |
| Imports | Calls to Windows, DXGI and Streamline do not go through normal import call sites. Denuvo redirects them. Do not look for import call sites; hook DXGI and Streamline objects at run time (vtables, exports). |
| Moved functions | Some real engine functions live in `.trace` (readable, often with XOR-hidden constants). Rows that sit there are marked PROTECTED. Never patch or hook inside them. Hook the caller in `.tls`, or write the global they write. |
| RTTI | Almost none (197 names, lambdas only). Anchors are strings: profiler function names, setting names, command line option names. |
| Other | `VMProtectSDK64.dll` sits in the game folder. `upc_r2_loader64.dll` (Ubisoft Connect) is imported. |

Section names are misleading here, so sigcheck.py picks sections by their execute flag, not by name.

Proxy DLL candidates (static imports of the exe): `VERSION.dll`, `WINMM.dll`, `dxgi.dll` (only CreateDXGIFactory2), `DINPUT8.dll`. XInput is not a static import. Any proxy must chain-load.

## The short answers

1. **The 60 fps cap is a frame limiter in the main loop, not a fixed tick.** The game's own start-up code asks the engine for a 60 fps maximum at a higher priority than the menu setting. Lifting it is one float (or one skipped request).
2. **Gameplay steps at a fixed 1/60 second with an accumulator, and the picture is interpolated between steps.** So at 72 Hz the game should stay at normal speed: five logic steps for every six frames, smoothed by the engine's own interpolation. Proven from the code on disk, not yet seen in a running game.
3. **The engine has its own stereo 3D path** (setting "Stereo3D": Off, On, Left/Right, Top/Bottom, Red/Green, with eye distance and screen size). It renders each eye from the same frame with a shifted camera and an off-axis projection. This is the natural place for native stereo: both eyes, one game tick, the engine doing its own culling per eye. Whether it still works in this build is not verified.

## 4. Game tick and the 60 fps cap (most important)

How it works, from the code:

- The main loop frame function (0x2C90950, application vtable 0x5DFAA88 slot 3) clears the frame rate limits every frame, then calls the "set limits" function twice. First at priority 0 with the user's menu limit (float at 0x8362238, default -1 = none). Then at priority 1 with a game minimum (float 0x8362230) and a game maximum (float 0x8362234). The higher priority wins.
- The game's init function (0x492D950) writes 60.0 to both 0x8362230 and 0x8362234. On disk both are -1.0. That write is the hard 60 cap.
- The wait itself: if the maximum is above 0, the loop waits until last frame time + 1/maximum.
- The command line option `-fpslimit` writes the same two floats (read in a PROTECTED function, 0x1213AA30). `-perfstudio` and `-noidle` set a "no limit" byte (0x89B2549). Command line options were not tested and Steam offline plus Denuvo may or may not accept them: assumed.
- The gameplay framework (UbiArt, class `ITF::ApplicationFramework`) has a step scheduler. Mode 2 (the default set in its constructor) is fixed 1/60 steps with an accumulator. It runs 0, 1 or 2 steps per frame, clamps the frame time to 2/60, and passes an interpolation factor to the renderer.

| Name | What it does | Address | Signature | Found by | Proven or assumed |
|---|---|---|---|---|---|
| LIMIT_REQUEST | Main loop loads game min and max fps (globals 0x8362230 / 0x8362234) and calls SetFrameRateLimits at priority 1. Must-have. | 0x2C90AB4 | `C5 FA 10 15 ?? ?? ?? ?? C5 FA 10 0D ?? ?? ?? ?? 48 8B 06 C6 44 24 20 00 48 89 F1 41 B1 01 FF 50 48` | Followed the limit fields back from the wait | Proven (static) |
| LIMIT_GAME_60_WRITE | Game init writes 60.0 to both limit globals. Second signature for the cap. | 0x492E66B | `C7 05 ?? ?? ?? ?? 00 00 70 42 C7 05 ?? ?? ?? ?? 00 00 70 42 C6 05 ?? ?? ?? ?? 00` | Write references to the two globals | Proven (static) |
| LIMIT_WAIT | The wait: reads app+0x4B0 (max fps), computes the target time from app+0x4B8, sleeps. | 0x2C91887 | `C5 FA 10 86 B0 04 00 00 C5 F0 57 C9 C5 F8 2E C1 76 44 C5 FA 10 0D ?? ?? ?? ?? C5 F8 2E C8 76 36` | Read the frame function | Proven (static) |
| LIMIT_SET_VFUNC | SetFrameRateLimits(this, min, max, priority, flag). App vtable +0x48, function 0x2C92390. Stores min at app+0x4A8, max at app+0x4B0. | 0x2C9239E | `0F B6 91 A5 04 00 00 39 D0 72 19 77 08 C5 F2 5F 89 A8 04 00 00 C5 FA 11 89 A8 04 00 00` | Target of the call in LIMIT_REQUEST | Proven (static) |
| LIMIT_OFF_FLAG | Reads the "no limit" byte (0x89B2549, set by -perfstudio / -noidle) into app+0x4A4 / +0x4A5. | 0x2C90A47 | `80 3D ?? ?? ?? ?? 00 0F B6 05 ?? ?? ?? ?? B9 01 00 00 00 0F 44 C8 88 8E A4 04 00 00 88 86 A5 04 00 00` | Read the frame function | Proven (static); effect assumed |
| VSYNC_READ | Reads the present interval global (0x836223C, dword, default 1) unless app+0x4A4 is set. Goes to the swap chain object +0xC. | 0x2C915C6 | `C5 FA 10 8E B0 04 00 00 31 C0 80 BE A4 04 00 00 00 75 06 8B 05 ?? ?? ?? ??` | Reference to the VSync setting's global | Proven (static) |
| TICK_STEP_SCHEDULER | UbiArt step scheduler (function 0x24C4510). Turns the frame time into a number of 1/60 logic steps. Must-have (read first, change only if needed). | 0x24C4591 | `8B B1 C0 00 00 00 C5 FA 10 3D ?? ?? ?? ?? C5 C2 59 05 ?? ?? ?? ?? 31 C0 C5 F8 2F F0 76 17 C5 CA 5E 05 ?? ?? ?? ??` | String `ITF::ApplicationFramework_SnowDrop`, then the update | Proven (static) |
| TICK_STEP_SCHEDULER_2 | Same function, the place that writes the logic step 1/60 (0x3C888889) to framework+0xCC. Second signature. | 0x24C45C6 | `C7 81 CC 00 00 00 89 88 88 3C C5 CA 5E 05 ?? ?? ?? ??` | Same | Proven (static) |
| TICK_UPDATE_CALLS_SCHEDULER | Framework update (0x24C3E40) calls the scheduler, then loops framework+0xC0 logic steps. | 0x24C3EF3 | `48 89 F1 E8 ?? ?? ?? ?? C5 FA 10 86 C8 00 00 00 C5 FA 11 05 ?? ?? ?? ?? 85 FF` | Same | Proven (static) |
| TICK_INTERPOLATION_CHECK | Checks mode == 2 and the interpolation flag, then passes the blend factor on. | 0x24C40A9 | `83 BE A8 00 00 00 02 75 34 F6 86 B4 00 00 00 01 74 2B 48 8B 05 ?? ?? ?? ?? 48 8B 40 08` | Same | Proven (static) |
| STR_UBIART_FRAMEWORK | String anchor for the framework's display function. | ref at 0x24C6434 | string `virtual ITF::ApplicationFramework_SnowDrop::display` | String search | Proven (static) |

Framework object fields (singleton pointer at global 0x87E70C0):

| Offset | Meaning | Default |
|---|---|---|
| +0xA8 | Step mode: 0 = one fixed 1/60 step per frame, 1 = one step of real frame time, 2 = fixed 1/60 with accumulator | 2 |
| +0xAC | Largest frame time accepted | 2/60 s |
| +0xB4 | Interpolation flag | 1 |
| +0xB8 | Time scale | 1.0 |
| +0xC0 | Logic steps this frame | |
| +0xC4 | Raw frame time (from global 0x86E09B0) | |
| +0xC8 | Scaled frame time | |
| +0xCC | Logic step length | 1/60 s |
| +0xD0 | Accumulator | |
| +0xD8 / +0xDC | Interpolation factor and 1 minus it | |

The defaults come from the constructor at 0x10A07D50, which is PROTECTED (in `.trace`, readable, constants XOR-hidden and decoded by hand). Do not hook it. Read the fields from the singleton at run time.

What is a guess: that the mode stays 2 during play (something could change it at run time, for example in cutscenes or the music levels), and that every system uses the framework step and not the raw frame time. Below 30 fps the clamp makes the game run slow, which matters for the performance gate.

First probe: log mode, steps per frame, raw frame time and time scale each frame at 60, then lift the cap and log again. Normal speed at 72 means about 0.83 steps per frame on average.

## 1 and 2. Game camera and projection

The engine camera record (one per camera):

| Offset | Meaning |
|---|---|
| +0x00 | Camera-to-world 4x4, rows, position at +0x30 |
| +0x40 | Second matrix (view), returned by getter 0x1BBF3E0 |
| +0x80 | Third matrix (projection or view-projection), returned by getter 0x1BBF400 |
| +0xE0 | Dirty flag |
| +0xF8 / +0xFC | Near / far |
| +0x100 | Field of view |
| +0x104 | Aspect ratio |
| +0x108 / +0x10C | Projection offset x, y (off-axis shift) |

Which matrix at +0x40 / +0x80 is which is assumed from the names of the setters, not proven.

| Name | What it does | Address | Signature | Found by | Proven or assumed |
|---|---|---|---|---|---|
| CAM_SET_TRANSFORM | Sets the camera-to-world matrix on the record. 12 callers. Must-have. | 0x1BBEBE0 | `C5 F8 28 02 C5 F8 C2 01 04 C4 E2 79 0E C0 75 3A C5 F8 28 42 10` | Followed the eye setup code back to the record | Proven (static) |
| CAM_SET_FOV | Sets FOV (+0x100). | 0x1BBEA70 | `C5 FA 10 81 00 01 00 00 C5 F8 2E C1 75 02 7B 12` | Same | Proven (static) |
| CAM_SET_ASPECT | Sets aspect (+0x104). 14 callers. | 0x1BBEAE0 | `C5 FA 10 81 04 01 00 00 C5 F8 2E C1 75 02 7B 12` | Same | Proven (static) |
| CAM_SET_NEAR_FAR | Sets near and far. | 0x1BBEAA0 | `C5 FA 10 81 F8 00 00 00 C5 F8 2E C1 75 13 7A 11 C5 FA 10 81 FC 00 00 00 C5 F8 2E C2` | Same | Proven (static) |
| CAM_SET_PROJ_OFFSET | Sets the off-axis projection shift. 8 callers. | 0x1BBEBA0 | `C5 FB 10 89 08 01 00 00 C5 FB 10 02 C5 F0 C2 C8 04 C5 F0 C6 C9 50 C4 E2 79 0F C9 74 1F` | Same | Proven (static) |
| PROJ_BUILD | Inside the lazy update (0x1BBEFD0) that rebuilds the matrices when the dirty flag is set. This is the projection builder. Must-have. | 0x1BBF13E | `C5 FA 10 86 00 01 00 00 C5 FA 59 05 ?? ?? ?? ?? E8 ?? ?? ?? ??` | Readers of the FOV field | Proven that it builds from FOV, aspect, near, far, offset; matrix layout assumed |
| VIEWDATA_BUILD | Copies a camera record into the per-view render data (function 0x1BE9D70, 13 callers). Drawing side. | 0x1BE9D8C | `E8 ?? ?? ?? ?? C4 C1 78 28 06 C5 F8 29 06 C4 C1 78 28 46 10 C5 F8 29 46 10 C4 C1 78 28 46 20 C5 F8 29 46 20 C4 C1 78 28 46 30` | Callers of the getters | Proven (static) |
| CAM_COMPONENT_APPLY | Engine camera component pushes its values to the record (function 0x2017160, virtual). Transform at this+0x230, near +0x2B0, far +0x2B4, FOV +0x2B8, aspect +0x2BC. | 0x20172AD | `C5 FA 10 89 B8 02 00 00 48 8D 7C 24 20 48 89 F9 E8 ?? ?? ?? ?? C5 FA 10 8B BC 02 00 00 48 89 F9` | Callers of the setters | Proven (static); whether gameplay uses it is assumed |
| GAMECAM_BUILD_A | The UbiArt gameplay camera is turned into an engine camera here (function 0x2665A30, called from 0x2667280). Calls CAM_SET_TRANSFORM. Reads the UbiArt camera position at +0x4C / +0x50 / +0x54 and FOV at +0xB0. Must-have: this is where the game camera for the diorama comes from. | 0x2665B6B | `48 89 F1 48 89 DA E8 ?? ?? ?? ?? 48 89 F1 C5 78 29 C9 E8 ?? ?? ?? ??` | Callers of CAM_SET_TRANSFORM inside the UbiArt module | Proven that it sets a camera; that it is the gameplay camera is assumed |
| GAMECAM_BUILD_B | A second UbiArt camera build (function 0x2666290, called from 0x2666A50). Second signature for the game camera. | 0x26669B9 | `48 8D 54 24 30 48 89 F1 E8 ?? ?? ?? ?? 48 89 F1 C5 78 29 C1 E8 ?? ?? ?? ??` | Same | Assumed (which of A and B runs in play is not known) |
| ASPECT_16_9_READ | One reader of the fixed 16:9 float (global 0x836224C), in 0x3FC0510. | 0x3FC0608 | `C4 E2 79 18 25 ?? ?? ?? ?? C5 C8 57 E4 C5 F8 2E 0D ?? ?? ?? ?? 0F 86 ?? ?? ?? ?? C5 FA 16 C4 C4 E2 49 99 05 ?? ?? ?? ??` | References to the global | Proven it reads the global; what it does with it is assumed (letterbox or viewport fit) |

Signatures for the five CAM_SET rows start at the function's first byte. They are tiny leaf functions with no other unique bytes, so this could not be avoided. Hook them at their call sites or by wrapping, they are not protected.

Readers of the projection and camera, marked drawing or culling:

| Reader | Kind | How sure |
|---|---|---|
| 0x1BE9D70 (VIEWDATA_BUILD) and its 13 callers | Drawing | Proven it feeds the view data |
| 0x406CD80 (per-eye setup, see below) | Drawing and culling for that eye | Proven (static) |
| Callers of 0x1BBF480 (18): 0x39863F0, 0x3A7DFB0, 0x3D96E00, 0x40756B0, 0x40762C0, 0x40ECB70, 0x40F8C60, 0x40F9720, 0x15FB4DD0 (PROTECTED) | Culling or frustum work | Assumed from shape, not traced one by one |
| GAMECAM_BUILD_A also builds six planes (calls 0xC2E4D0 six times) | UbiArt-side culling frustum | Assumed |
| Other 16:9 readers: 0x3A20AC0, 0x3F60250, 0x3F83350, 0x40222E0, 0x40224B0, and 16/9 constants in 0x2013A80, 0x201F6C0, 0x2020900 | Not sorted | Not traced |

Not found: the gameplay plane distance as a named value. Best guess: the UbiArt playfield is the plane z = 0 and the distance is the UbiArt camera's z (camera object +0x54). Confirm with a read-only probe in a level.

## The engine's own stereo path (the lead for native stereo)

| Name | What it does | Address | Signature | Found by | Proven or assumed |
|---|---|---|---|---|---|
| EYE_SETUP_CALL | Loop in 0x406AE80 that calls the per-eye setup (0x406CD80: this = view, out = eye data, source camera = [view+0x10], eye = 0, 1, 2). Must-have. | 0x406AF80 | `4D 8B 47 10 4C 89 F9 48 89 F2 41 89 D9 E8 ?? ?? ?? ?? 4A 8D 0C 37 48 81 C1 60 60 03 00` | Strings `stereo3d`, `Gfx_ViewEyeData`, then readers of the eye distance | Proven (static) |
| EYE_SETUP_BODY | Inside the per-eye setup: loads eye distance (float 0x848AFD4) and screen size (float 0x848AFD8), moves the camera sideways by half the eye distance, shifts the projection. Second signature. | 0x406D011 | `C5 FA 10 0D ?? ?? ?? ?? C5 FA 10 15 ?? ?? ?? ?? C5 F2 59 C2 C5 F2 5E 0D ?? ?? ?? ?? C5 F2 59 F2 83 FF 02` | Same | Proven (static) |
| EYE_SETUP_MODE | Per-eye setup reads the view's stereo mode (view+0x19F8): 2 halves the width (left/right), 3 halves the height (top/bottom). | 0x406CF29 | `C5 FA 5E F1 8B 93 F8 19 00 00 83 FA 03 74 14 83 FA 02 75 1C` | Same | Proven (static) |
| EYE_COUNT | Picks 1 eye or 3 eye slots (centre, left, right) from view+0x19F8. Each eye's data is 0x7570 bytes. | 0x406AF19 | `31 C0 41 83 BF F8 19 00 00 00 49 8D 8F 30 02 00 00 48 89 4C 24 70` | Same | Proven (static) |
| STEREO_MODE_READ | View creation (0x40675B0): when the caller asks for mode 5 ("use the setting") it reads the global stereo mode (0x8CFFB64). | 0x4069162 | `8B 84 24 08 01 00 00 83 F8 05 75 0D 8B 05 ?? ?? ?? ?? 89 84 24 08 01 00 00 83 F8 06` | References to the setting's global | Proven (static) |
| STR_STEREO_SAVE_TEX | String anchor in `Gfx_View::SaveStereoTex` (0x4071A00), where each eye's picture is kept. Likely the place to copy eye images out. | ref at 0x4071DB7 | string `void Gfx_View::SaveStereoTex()` | String search | Assumed |

The engine's eye maths: eye position = camera position minus or plus (camera right × eye distance / 2); projection offset x = minus or plus (eye distance / screen size / 2). That is a standard parallel off-axis rig, the same shape the diorama needs. The mod would feed headset values in place of the two floats, or replace the per-eye camera at EYE_SETUP_CALL.

Not verified, and the first thing to test: that the stereo path still runs in this build (shaders `stereo3d/leftright`, `topdown`, `redgreen` are referenced from 0x4062890), that it draws both eyes from one game tick (it looks that way: one loop, one frame), and what it costs.

## 3. Render path

| Name | What it does | Address | Signature | Found by | Proven or assumed |
|---|---|---|---|---|---|
| DXGI_PRESENT_CALL | In `MR_DXGI_SwapChain::Present(uint)` (0x97A690): the real IDXGISwapChain::Present call (`call [rax+0x40]`). Must-have. | 0x97A72C | `41 09 C0 48 8B 01 89 DA FF 50 40 85 C0 40 0F 94 C5 8B 05 ?? ?? ?? ??` | Profiler string | Proven (static) |
| DXGI_PRESENT_INTERVAL | Same function: loads the sync interval from this+0xC. Second signature. | 0x97A6B3 | `8B 5E 0C 83 7E 60 00 74 31 48 83 7E 78 00 74 2A 4C 8B 35 ?? ?? ?? ??` | Same | Proven (static) |
| STR_DXGI_PRESENT | String anchor for that function. Vtables 0x5557548 and 0x606A668. Callers 0x39C2BE8, 0x39C34B1. | ref at 0x97AAA9 | string `virtual void MR_DXGI_SwapChain::Present(uint)` | String search | Proven (static) |
| STR_RC_PRESENT | `MR_DX12_RenderContext::Present()` (0x948470, vtable 0x5556998): the frame kick on the D3D12 side. | ref at 0x948B9F | string `virtual void MR_DX12_RenderContext::Present()` | String search | Proven it is that function; its role as the frame kick is assumed |
| CREATE_SWAPCHAIN | `MGW_WindowThreadPC::CreateSwapChain` (0x2CA69B0, called from 0x2C976C5). | 0x2CA6AAC | `C5 FB 10 83 7C 01 00 00 C5 FB 10 8B 6C 01 00 00 C5 F0 16 C0 C5 F8 11 44 24 48 48 8D 0D ?? ?? ?? ?? 31 D2 E8 ?? ?? ?? ?? 48 8B 44 24 28` | Profiler string | Proven (static) |
| STR_CREATE_SWAPCHAIN | String anchor for it. | ref at 0x2CA6AC6 | string `MGW_WindowThreadPC::CreateSwapChain` | String search | Proven (static) |
| STR_DLSS_UPSCALE | `Gfx_DLSS::UpscaleInternal(Gfx_View*, ...)` (0x3933C10, called from 0x3933BE6). It takes the view, so it should run once per view. | ref at 0x3936100 | string `bool Gfx_DLSS::UpscaleInternal(Gfx_View *, const MR_TempPixelStorage &, const MR_TempPixelStorage &)` | String search | Proven it is that function; per-eye behaviour not verified |
| View render | Per-view work starts at view creation 0x40675B0 and the eye loop 0x406AE80 (rows above). | | see EYE rows | | Proven (static) |

Streamline: the exe imports `sl.interposer.dll` (slInit, slSetD3DDevice, slEvaluateFeature, slSetConstants, slGetNewFrameToken, slGetFeatureFunction, slSetTagForFrame and more). DLLs in the folder: sl.interposer, sl.common, sl.dlss, sl.dlss_d, sl.dlss_g, sl.pcl, sl.reflex, nvngx_dlss, nvngx_dlssd, nvngx_dlssg. The call sites are hidden by Denuvo, so hook Streamline by its exports at run time. A `-nostreamline` command line option exists. FSR 3.1 (`amd_fidelityfx_dx12.dll`) and XeSS (`libxess.dll`, `libxess_fg.dll`) have their own frame generation swap chain classes.

## 5. Settings the menu reads

Engine graphics settings are registered in 0x3E23370 and 0x3E28480 (key, label, apply callback). Each setting object keeps its value at +0x58. The anchor for each is its label string, which sigcheck.py checks is referenced once. The callback writes the global listed.

| Setting | Anchor string (sigcheck row) | Ref | Callback | Global written | Values |
|---|---|---|---|---|---|
| VSync | `VSync` (SET_VSYNC) | 0x3E26DD5 | | dword 0x836223C | present interval, default 1 |
| Frame limit on | `Frame Rate Limit` (SET_FRAME_LIMIT_ON) | 0x3E272C3 | 0x15B2C6E0 PROTECTED | 0x8CAE4B0, float 0x8362238 | |
| Frame limit value | `Custom Frame Rate` (SET_FRAME_LIMIT_VALUE) | 0x3E273FC | 0x15B2F5F0 PROTECTED | 0x84699F0, float 0x8362238 | -1 = none |
| Upscaler | `Upscaling Type` (SET_UPSCALER) | 0x3E23C23 | 0x3E27B00 | 0x8CAE4C0 | Off, TAA, FSR, FSR3, XeSS, DLSS, PSSR |
| Upscaler quality | `Upscaling Quality` (SET_UPSCALER_QUALITY) | 0x3E251B8 | 0x15B2ABC0 PROTECTED | 0x8469A04 | |
| Upscaler mode | `Upscaling Mode` (SET_UPSCALER_MODE) | 0x3E2577E | | 0x8469A08 | |
| Frame generation | `Frame Generator Type` (SET_FRAMEGEN) | 0x3E242EF | 0x3E27F50 | 0x8CAE4B8 | |
| Frame generation mode | `Frame Generation Mode` (SET_FRAMEGEN_MODE) | 0x3E248B9 | 0x3E28020 | | 2x, 3x, 4x |
| Reflex | `Nvidia Reflex` (SET_REFLEX) | 0x3E27A08 | 0x3E28410 | | |
| Ray reconstruction | `Ray Reconstruction` (SET_RAY_RECONSTRUCTION) | 0x3E249ED | | byte 0x8A81B81 | |
| RT reflections | `Reflection Probes` (SET_REFLECTION_PROBES) | 0x3E38B25 | | 0x8452850, 0x8A80A20 | Off, LightProbe, Raytraced, Baked |
| RT specular | `Specular Quality` (SET_RT_SPECULAR) | 0x3E3E0F5 | 0x15B8A050 PROTECTED | not resolved | |
| Ambient occlusion | `Ambient Occlusion Quality` (SET_AO) | 0x3E32497 | 0x15B69C30 PROTECTED | 0x848AFF9, 0x8CFFD12 | |
| Screen-space reflections | `Screen-Space Reflections` (SET_SSR) | 0x3E3A6A1 | 0x15B17F00 PROTECTED | not resolved | |
| Motion blur | `Motion Blur` (SET_MOTION_BLUR) | 0x3E3587D | 0x3E44AB0 | byte 0x8CA69C0 | |
| Chromatic aberration | key `chromatic aberration` (SET_CHROMATIC_ABERRATION) | 0x3E35748 | 0x3E1C470 | byte 0x8455FC8 | |
| Bloom | `Bloom Mode` (SET_BLOOM) | 0x3E353C5 | 0x3E44A80 | dword 0x8455F90 (dirt 0x8455F94, glare 0x8CA6BD0) | |
| Vignette | key `vignette` (SET_VIGNETTE) | 0x3E40096 | 0x3E1C020 | byte 0x8CA6B80 | |
| Depth of field | `Depth of Field` (SET_DOF) | 0x3E4063C | 0x15B8EAF0 PROTECTED | 0x8CA6899 | |
| Contact shadows | `Contact Shadows` (SET_CONTACT_SHADOWS) | 0x3E2E691 | | 0x8A80EC3 and next bytes | |
| Stereo 3D | `Stereo3D` (SET_STEREO3D) | 0x3E41500 | 0x15B9BB60 PROTECTED | dword 0x8CFFB64 | Off, On (needs OS support), Left/Right, Top/Bottom, Red/Green |
| Stereo eye distance | `Eye distance(m)` (SET_STEREO_EYE_DIST) | 0x3E41651 | | float 0x848AFD4 | metres |
| Stereo screen size | `Screen size(m)` (SET_STEREO_SCREEN_SIZE) | 0x3E417A7 | | float 0x848AFD8 | metres |

Rules for these: where the callback is PROTECTED, set the value through the setting object or write the global, never hook the callback. The addresses of the globals come from reading the callbacks, so they are proven for the plain callbacks and for the globals listed, and "not resolved" where the callback hides it.

Assumed, not verified: that the game's own options menu drives these engine settings (the menu may expose fewer of them, or use its own names), and that writing a global mid-game takes effect without the callback running.

Not found: film grain and lens distortion as menu settings (neither is registered). Sharpening exists (0x8CA6750). The settings file was not located: the strings `%s/settings.cfg` and `graphic presets.cfg` exist, but RigB has no game folder in Documents yet because the game has not been run there.

## 6. Full-screen warps

| Name | What it does | Address | Signature | Found by | Proven or assumed |
|---|---|---|---|---|---|
| LENS_DISTORTION_MASK_FULL | In `Gfx_DistortionMask::RenderFullLensDistortionMask(Gfx_View*)` (0x3931110): the full-screen lens distortion pass. | 0x3931293 | `48 89 44 24 40 48 C7 44 24 48 01 00 00 00 C7 44 24 58 00 10 10 32 4C 8D 05 ?? ?? ?? ?? 48 8D 4C 24 60 48 8D 54 24 40 45 31 C9` | Profiler string | Proven it is that function |
| STR_LENS_MASK_FULL | String anchor for it. | ref at 0x39314C4 | string `void Gfx_DistortionMask::RenderFullLensDistortionMask(Gfx_View *)` | String search | Proven (static) |
| STR_LENS_MASK_CREATE | `CreateLensDistortionMask` (0x3930E10). | ref at 0x39310DF | string `void Gfx_DistortionMask::CreateLensDistortionMask(Gfx_View *)` | String search | Proven (static) |
| STR_ENV_LENS_DISTORTION | The switch: environment parameter `Env_LensDistortionEnabled`, id 0x266, registered here. It is level or environment data, not a menu setting. | ref at 0x397C96E | string `Env_LensDistortionEnabled` | String search | Proven it is registered; who reads it is not traced |

Also present, not traced: lens distortion settings K1, K2, Ay, a magnifier and an anamorphic squeeze (`Gfx_PostEffectLensDistortionSettings`, post effect settings registered in 0x3968810), a "UI World Distortion" pass, and distortion-field shaders for DLSS and FSR3.

The "bends the playfield" question is not answered. Two candidates exist in the code: a camera move (BCC camera behaviours such as LocalBankRotation, `enableGlobalCameraTilt` in 0x43AC7B0, `bendTransitionDuration` in 0x1B58020), or the lens distortion pass above. Telling them apart needs a running game: watch the camera matrix and the `Env_LensDistortionEnabled` value in a level that bends. A camera or geometry bend is fine for stereo. A screen warp must be switched off in VR.

## 7. Focus and window

| Name | What it does | Address | Signature | Found by | Proven or assumed |
|---|---|---|---|---|---|
| FRAME_CALL_AND_FOCUS_SLEEP | Main loop (0x2C9A8D0): calls the frame function, then if the window has no focus (app+0x64A == 0), the sleep flag is on (app+0x64B == 1) and app+0x64D == 0, it sleeps 90 ms. That drops the game to about 11 fps when unfocused. The signature starts at the frame call (0x2C9AE2C); the focus test is at 0x2C9AE3E. Must-have. | 0x2C9AE2C | `48 89 F1 E8 ?? ?? ?? ?? 89 C3 84 C0 0F 84 ?? ?? ?? ?? 80 BE 4A 06 00 00 00 75 1C 80 BE 4B 06 00 00 01 75 13 80 BE 4D 06 00 00 00 75 0A B9 5A 00 00 00 E8 ?? ?? ?? ??` | Followed the callers of the frame function | Proven (static) |

Related: the focus byte is updated in 0x2C98390, the sleep flag is set at 0x2CA6E40, and the command line option `-nofocussleep` (global 0x89B2788) turns it off. Clearing app+0x64B is the clean way.

Not found: the gameplay pause on focus loss (a script event `Script/ITFSD/OnPauseRequest` exists, not traced), and the window and desktop size checks (options `xsize`, `ysize`, `lowres`, `windowed`, `borderlessfullscreen` and a minimum viewport height at 0x8A81C30 exist, not traced).

## 8. Menu, pause and video state, and the 2D UI pass (added 2026-12-04)

Second static pass, same exe (buildid 26720422, sha256 checked again). The game was not launched. "Proven" means proven by reading the code on disk; nothing in this section has been seen in a running game yet. All 34 new rows (21 signatures, 13 strings) matched exactly once on RigB on 2026-12-04, with a copy of sigcheck.py holding only these rows. Working files on RigB: `C:\VRLab\scratch\fable_ui_pass\` (FINDINGS.md, sigcheck_ui.py, state_list.py).

Short answers:

1. **Menus, pause and loading: one readable field.** The game keeps a "GameplayState" singleton component. Its field `myCurrentStateEnum` (component +0x28) is an index that names the screen the game is in: `Default` (normal play), `MainMenu`, `PauseMenu`, `Popup`, `Loading`, `CinematicSequence` and 15 more. The pause is a gameplay state, not a time scale change, which is why the tick could not tell.
2. **Videos are UI.** Pre-rendered videos are WebM movies played as widgets inside the Snowdrop UI, so both eyes get the same picture. No global "video playing" flag was found. Use the gameplay state (which state the intro video uses must be logged once) or watch `Gfx_WebmMovieImpl::UpdateFrameTexture`.
3. **The UI is drawn once per eye, straight into that eye's final picture, by one pass: `Gfx_ViewHelper::RenderUI` (0x40C1C90).** Its drawer loop runs both the Snowdrop UI (menus, title text, videos) and the game's HUD. Skipping the one call at 0x40C1EDC for an eye should remove all 2D UI from that eye. The place where the UI's target is chosen is the call at 0x40C1DA2.

### Reading the gameplay state

```
P    = *(uint64*)(exe + 0x8A385B0)          // engine global, null before the world exists
M    = *(uint64*)(P + 0xA8)                  // singleton component table (hash map)
key  = *(uint32*)(exe + 0x87CA6BC)           // GameplayState component type id (-1 before start-up sets it)
// hash map lookup, as the game does it (0x1CFF5F0, 0x43A9C40, 0x43BA390, 0x4388550):
n       = *(uint32*)(M + 0x0C)               // entry count
entries = *(uint64*)(M + 0x00)               // n entries of 24 bytes: +0 uint32 key, +8 uint64 value
next    = entries + n*24                     // n uint32 "next" indexes
buckets = next + n*4                         // (2n-1) uint32 bucket heads
p   = (uint64)key * 0x9E3779B97F4A7C19
h   = (uint32)(p >> 32) ^ (uint32)p
idx = buckets[h % (2n-1)]
while (entries[idx].key != key) idx = next[idx]   // the game has no "not found" exit: guard idx < n and add a loop limit
comp = entries[idx].value                    // GameplayState component, 0x30 bytes
current   = *(int32*)(comp + 0x28)           // myCurrentStateEnum index: the flag
list      = *(uint64*)(comp + 0x10)          // active state list, 16-byte entries, index at +8
listCount = *(uint32*)(comp + 0x18)
```

- Proven by GPSTATE_IS_CURRENT (function 0x1CFF5F0): `mov eax,[value+0x28]; cmp eax,[arg+8]; sete bl`.
- comp+0x10 / +0x18 is searched by GPSTATE_IN_LIST (0x1CFF690). Assumed to be the stack of active states (for example PauseMenu on top of Default). Use it if `current` alone is not enough.
- Component descriptor at 0x87CA6A8: size 0x30, type id at 0x87CA6BC, name "GameplayState", field "myCurrentStateEnum" of type `GPF_EPC_GameplayStateEnum` (registration at 0x1E395BA and 0x1E3BE01).
- Read all of it with guarded reads (null and range checks) from the mod's own thread or the frame hook. No hook is needed.

State values. Each state is a 16-byte global {registry pointer, int32 index at +8}. The index is given out by name at start-up, so **read the index at run time from global + 8, never hard-code it**. It is 0x7FFFFFFF until registered. The names are proven; the meanings are assumed from the names.

| State name | Global | Meaning (assumed) | Suggested picture in VR |
|---|---|---|---|
| Default | 0x87CA6E8 | normal play | 3D world |
| Loading | 0x8D1CED8 | loading | Screen |
| Sequence | 0x8D1CEF8 | scripted sequence | check at run time |
| CinematicSequence | 0x8D1CCB0 | cutscene | check at run time |
| LevelSequence | 0x8D1CF08 | level intro or outro | check at run time |
| ProgressionExecution | 0x8D1CF18 | unlock or progression screen | Screen |
| QuickNavigation | 0x8D1CF78 | quick travel menu | Screen |
| Shop | 0x8D1CF88 | shop | Screen |
| GenericNoInput | 0x8D1CF68 | input blocked | check at run time |
| GenericUI | 0x8D1CF98 | generic UI screen | Screen |
| GenericUIandPause | 0x8D1CEB8 | UI screen with the game paused | Screen |
| Popup | 0x8D1CFA8 | popup | Screen |
| MainMenu | 0x8D1CFB8 | main menu (probably the title too) | Screen |
| PostLoading | 0x8D1CF28 | after loading | check at run time |
| PortalAnimation | 0x8D1CFC8 | painting or portal animation | check at run time |
| NPCInteraction | 0x8D1CFD8 | talking to an NPC | check at run time |
| PauseMenu | 0x8D1CCA0 | pause menu | Screen |
| 8bitMenu | 0x8D1CF38 | 8-bit level menu | Screen |
| IntraLevelTransition | 0x8D1CF48 | transition inside a level | check at run time |
| LoadingSequence | 0x8D1CF58 | loading sequence (likely the intro video) | Screen |
| LoadingRequested | 0x8D1CFE8 | loading about to start | Screen |

Finding the globals by signature (so a patch does not break it):

- Map global 0x8A385B0: GPSTATE_MAP_GETTER match is `48 8B 05 disp32`, disp at match+3.
- Type id global 0x87CA6BC: GPSTATE_IS_CURRENT match+8 is `44 8B 05 disp32`, disp at match+11.
- Default: GPSTATE_IS_DEFAULT match+8 is `cmp eax,[rip+disp]`, disp at match+10, target is Default+8 (0x87CA6F0).
- The other 20: from the one code reference of the string "GameManager_Pause" (STR_GPSTATE_LIST_ANCHOR, 0x4431D1A). The first state block's `lea rsi,[rip+disp]` is at ref+0x3D, then one block every 0x56 bytes, 20 blocks. In each block `48 8D 35 disp32` gives the global and the `lea rdx,[rip+disp]` at block+0x16 gives the name string. Stop when the bytes are not `48 8D 35`. Match by name.

Video: the UI node type table (0x3FA5E30) registers "bink video" and "webm video"; the game ships WebM (`Gfx_WebmMovieImpl`), no Bink library was found. `UpdateFrameTexture` (0x4130990, reached through the thunk 0x4161000 `mov rcx,[rdx]; jmp 0x4130990`) uploads a frame when impl+0x1A2 == 1. A cheap detector if the state is not enough: count calls to it, "video playing" = called within the last 0.5 s (that it runs every video frame is assumed). Start and stop is 0x412C7D0 (`dl` = 1 starts, 0 stops), impl at movie+0x38.

### Where the UI is drawn, for one eye

1. Eye loop 0x406AE80 (EYE_RENDER_JOB_CALLS): when the stereo mode (view+0x19F8) is not 0 it sets view+0x1AF0 = 1 and slot+0x4B5E0 = 1 and calls the view's render job (`[r14]->vfunc+8(r14, view)`), then sets both to 2 and calls it again, then back to 0. In mono it calls once with 0. So everything in the view render, UI included, runs once per eye. slot = `*(view+0xFCB0) + frameSlot*0x4B6D0`, frameSlot = `*(int*)(view + 0xFCC4 + tls[0x1B1]*4)` (tls = the per-thread block from `gs:[0x58]` indexed by the dword at exe+0x8D65780). Per-eye data = slot + eye*0x7570.
2. Post effects: `Gfx_PostEffect::Render` (0x3BC21F0) calls `Gfx_PostEffectUI::RenderLate` (0x3C21340, the blur behind menus), then "Scene to UI upscale" (the scene scaled to the output size), then `ToneMapAndComposite` (0x3BCA1F0). The upscaler runs before this.
3. **`Gfx_ViewHelper::RenderUI` (0x40C1C90)**, a job queued by the view render at 0x40BA157. It asks 0x4072770 for the target (call at 0x40C1DA2). That function returns: if slot+0x3466E == 1, a global target at `*(exe+0x8CAA180) + 0xD98`; else if the current eye (slot+0x4B5E0) is 2 and slot+0x170 is set, the right eye output at slot+0x160; else the eye output at slot+0x130. It binds the target (`ctx->vfunc+0x1A0`), calls every drawer on the view's list at view+0x160 (`call [rax+rbp+0x40]` at 0x40C1EDC), then unbinds.
4. Drawers on view+0x160:
   - `Gfx_UINodeRenderer::Internal::OnDrawUI` (0x3FB9170): Snowdrop UI, so menus, title text and videos. Two passes, "UI Normal" (`call rax` at 0x3FB93EC) and "UI Foreground" (`call rax` at 0x3FB946C). Registered by `Gfx_UINodeRenderer::AddView` (0x15E8A220, PROTECTED, never hook).
   - `SB::OnDrawUI` (0xC76690): the game's own HUD drawers, up to 32, `call [rax+0x80]` at 0xC767BE. Registered by 0xCF71900 (PROTECTED).
   - Other UI lists on the view, not needed for the skip: +0x158 OnDrawUIBlurMask (0x3FB9B10), +0x138 OnPreDrawPostFx (0x3FB8E90, "UI World Distortion"), +0x180 (0x3FB9870), +0xC8 (0x3FB8E50), +0x68 (0x3FBA060). `Gfx_ViewHelper::RenderUIEarly` (0x40C1620) calls +0x158 and, only when byte 0x845C63E == 1, also +0x160.

Recommended hooks (all call sites in plain code):

| Goal | Hook | Notes |
|---|---|---|
| Remove all UI from an eye | Skip `call [rax+rbp+0x40]` at 0x40C1EDC when that eye should have no UI | Covers menus, HUD and videos. The view is r15 there (`r15 = [r14+8]`). Eye = `*(int*)(slot+0x4B5E0)`: 1 left, 2 right, 0 mono. |
| Snowdrop UI only | Skip `call rax` at 0x3FB93EC and 0x3FB946C | Keeps the pass setup, only the drawing goes. |
| Game HUD only | Skip `call [rax+0x80]` at 0xC767BE | |
| UI into the mod's own texture | Wrap the call at 0x40C1DA2 (to 0x4072770) and return the mod's target, or write slot+0x3466E = 1 each frame after OnPreDrawPostFx | The byte's meaning is assumed and only a write of 0 was found (0x3FBD179). Needs a probe. |
| Engine's own "UI separate" path | With frame generation on, the engine renders "hudless" and "separated ui" pictures per view and tags them for Streamline | Lead only. Whether it exists per eye in stereo is not verified. |

Why binding no target for eye-sized RGBA8 did not remove "Press any key": not settled by the code. RenderUI binds the eye's output through the engine's own context, and the D3D12 calls are made later. Candidates: the UI pass uses a different view of the same texture (for example sRGB, format 29) that the filter on format 28 missed; or the probe saw a different OMSetRenderTargets call than the one the UI draws under. Probe 3 below settles it.

| Name | What it does | Address | Signature | Found by | Proven or assumed |
|---|---|---|---|---|---|
| GPSTATE_MAP_GETTER | Getter 0x3279200: returns `*(*(0x8A385B0)+0xA8)`, the singleton component table. Must-have. | 0x3279200 | `48 8B 05 ?? ?? ?? ?? 48 8B 80 A8 00 00 00 C3` | Callee of every gameplay-state check | Proven (static) |
| GPSTATE_IS_CURRENT | "Is current gameplay state" (function 0x1CFF5F0): looks up the GameplayState component and compares comp+0x28 with the state's index. Must-have. | 0x1CFF5F9 | `E8 ?? ?? ?? ?? 48 89 C1 44 8B 05 ?? ?? ?? ?? 48 BA 19 7C 4A 7F B9 79 37 9E 49 0F AF D0 48 89 D0 48 C1 E8 20 31 D0 44 8B 49 0C 46 8D 14 4D FF FF FF FF 31 D2 41 F7 F2 48 8B 01 4B 8D 0C 49 48 8D 0C C8 4E 8D 0C 89 41 8B 14 91 4C 8D 0C 52 46 3B 04 C8 74 10 0F 1F 00 8B 14 91 4C 8D 0C 52 46 3B 04 C8 75 F3 48 63 CA 48 8D 0C 49 48 8B 44 C8 08 8B 40 28 3B 46 08 0F 94 C3` | Readers of the state enum globals | Proven (static) |
| GPSTATE_IN_LIST | "Is state in the active list" (function 0x1CFF690): comp+0x10 list, comp+0x18 count. | 0x1CFF699 | `E8 ?? ?? ?? ?? 48 89 C1 44 8B 05 ?? ?? ?? ?? 48 BA 19 7C 4A 7F B9 79 37 9E 49 0F AF D0 48 89 D0 48 C1 E8 20 31 D0 44 8B 49 0C 46 8D 14 4D FF FF FF FF 31 D2 41 F7 F2 48 8B 01 4B 8D 0C 49 48 8D 0C C8 4E 8D 0C 89 41 8B 14 91 4C 8D 0C 52 46 3B 04 C8 74 10 0F 1F 00 8B 14 91 4C 8D 0C 52 46 3B 04 C8 75 F3 48 63 CA 48 8D 0C 49 48 8B 4C C8 08 8B 41 18 48 85 C0 74 1F 48 8B 49 10 8B 56 08` | Same | Proven it reads the list; that it is the state stack is assumed |
| GPSTATE_IS_DEFAULT | "Is Default state" (function 0x43BA390). Gives the Default global. | 0x43BA409 | `E8 ?? ?? ?? ?? 8B 40 08 3B 05 ?? ?? ?? ?? 0F 94 C0 48 83 C4 28 C3` | Readers of the type id global | Proven (static) |
| STR_GPSTATE_LIST_ANCHOR | String "GameManager_Pause"; the 20 state blocks start at ref+0x3D, stride 0x56. | ref at 0x4431D1A | string `GameManager_Pause` | String search | Proven (static) |
| STR_GPSTATE_COMPONENT_FIELD | Field name in the component registration. | ref at 0x1E3BE01 | string `myCurrentStateEnum` | String search | Proven (static) |
| WEBM_UPDATE_FRAME | Inside `Gfx_WebmMovieImpl::UpdateFrameTexture` (0x4130990): impl+0x1A2 == 1 means a new video frame. | 0x4130A36 | `80 BE A2 01 00 00 01 0F 85 ?? ?? ?? ?? 31 ED 83 BE 14 01 00 00 FF 74 32` | Profiler string | Proven it is that function; "called every video frame" assumed |
| STR_WEBM_UPDATE_FRAME | String anchor for it. | ref at 0x4130F97 | string `void Gfx_WebmMovieImpl::UpdateFrameTexture()` | String search | Proven (static) |
| EYE_RENDER_JOB_CALLS | Eye loop runs the view render job for eye 1, then eye 2 (view+0x1AF0 and slot+0x4B5E0 = eye). | 0x406C608 | `83 BE F8 19 00 00 00 4C 8B B4 24 80 00 00 00 74 34 C7 86 F0 1A 00 00 01 00 00 00 C7 87 E0 B5 04 00 01 00 00 00 49 8B 06 4C 89 F1 48 89 F2 FF 50 08` | Writers of slot+0x4B5E0 | Proven (static) |
| UI_RENDERUI_GET_TARGET | RenderUI asks 0x4072770 for the UI's target; the `call` is the last 5 bytes (0x40C1DA2). The place to redirect the UI. | 0x40C1D86 | `49 8B 4E 08 C6 44 24 20 00 48 8D 54 24 60 4C 8D 84 24 B0 00 00 00 41 B1 01 C5 F8 77 E8 ?? ?? ?? ??` | String `void Gfx_ViewHelper::RenderUI()` | Proven (static) |
| UI_RENDERUI_DELEGATE_LOOP | RenderUI's loop over view+0x160; the drawer call is at 0x40C1EDC (0x7C after the match). Skip per eye to remove all UI. Must-have. | 0x40C1E60 | `4D 8B 7E 08 49 8B 87 60 01 00 00 48 85 C0 74 72 8B 40 F0` | Same | Proven (static) |
| UI_TARGET_SELECT | In 0x4072770: if slot+0x3466E == 1 (and the caller's flag is 0) use the global target `*(0x8CAA180)+0xD98`. | 0x40727E8 | `41 0F B6 87 6E 46 03 00 34 01 0A 84 24 B0 00 00 00 0F 84 ?? ?? ?? ?? 49 83 BF 40 01 00 00 00 0F 84 ?? ?? ?? ??` | Callee of RenderUI | Proven it branches; what the byte means is assumed |
| UI_TARGET_EYE_OUTPUT | Same function: eye output slot+0x130, or slot+0x160 when slot+0x4B5E0 == 2. | 0x4072963 | `49 8D 97 30 01 00 00 48 89 F9 E8 ?? ?? ?? ?? 41 83 BF E0 B5 04 00 00 0F 84 ?? ?? ?? ??` | Same | Proven (static) |
| STR_UI_RENDERUI | String anchor of RenderUI. | ref at 0x40C1FD8 | string `void Gfx_ViewHelper::RenderUI()` | String search | Proven (static) |
| UI_ONDRAWUI_PASS_SETUP | OnDrawUI (0x3FB9170) builds the "UI Normal" pass for the current eye. | 0x3FB9303 | `41 0F B6 86 B1 01 00 00 8B 84 83 C4 FC 00 00 48 8B 8B B0 FC 00 00 48 69 C0 D0 B6 04 00 48 8D 14 01 48 63 84 01 E0 B5 04 00 48 69 C0 70 75 00 00 4C 8D 04 10 49 81 C0 C0 75 03 00 48 8D 15 ?? ?? ?? ?? 4C 89 F9 41 B1 01` | Profiler string | Proven (static) |
| UI_ONDRAWUI_ENTRY_AREA | Early in OnDrawUI (0xA6 after its entry). Second signature. | 0x3FB9216 | `48 89 D9 31 D2 E8 ?? ?? ?? ?? 44 8B B7 70 03 00 00 4D 85 F6 74 2C` | Same | Proven (static) |
| UI_NORMAL_DRAW_CALL | OnDrawUI calls the "UI Normal" drawer (this+0x4A0), `call rax` at 0x3FB93EC. | 0x3FB93BE | `48 8B 87 A0 04 00 00 48 85 C0 74 24 48 8D 97 60 04 00 00 48 89 5C 24 70 48 8D 4C 24 70 48 89 4C 24 40 48 8B 8F A8 04 00 00 4C 8D 44 24 40 FF D0 48 8D B6 C8 1A 00 00 8B 05 ?? ?? ?? ?? 65 48 8B 0C 25 58 00 00 00` | Same | Proven it calls a delegate; that it draws the UI is assumed from the pass names |
| UI_FOREGROUND_DRAW_CALL | OnDrawUI calls the "UI Foreground" drawer (this+0x4F0), `call rax` at 0x3FB946C. | 0x3FB943B | `48 8B 87 F0 04 00 00 48 85 C0 74 27 48 89 5C 24 70 48 8D 4C 24 70 48 89 4C 24 40 48 8B 8F F8 04 00 00 48 81 C7 B0 04 00 00 4C 8D 44 24 40 48 89 FA FF D0 4D 85 ED 48 8B 74 24 60 74 40` | Same | Same |
| STR_UI_ONDRAWUI | String anchor of OnDrawUI. | ref at 0x3FB96AC | string `void Gfx_UINodeRenderer::Internal::OnDrawUI(Gfx_View *, Gfx_Resource *)` | String search | Proven (static) |
| STR_UI_FOREGROUND | Pass name in OnDrawUI. | ref at 0x3FB93AC | string `UI Foreground` | String search | Proven (static) |
| STR_UI_ADDVIEW | `Gfx_UINodeRenderer::AddView` (0x15E8A220, PROTECTED): registers OnDrawUI on view+0x160. Read only, never hook. | ref at 0x15E8A22D | string `Gfx_UINodeRenderer::AddView` | String search | Proven (static) |
| SB_ONDRAWUI_BODY | `SB::OnDrawUI` (entry 0xC76690, 0xD4 before the match): the game's HUD drawers. | 0xC76764 | `8B 84 87 C4 FC 00 00 48 8B 8F B0 FC 00 00 48 69 C0 D0 B6 04 00 48 01 C1 48 81 C1 78 45 03 00 E8 ?? ?? ?? ?? 44 8B 63 10 41 83 FC FF` | Profiler string | Proven (static) |
| SB_ONDRAWUI_DRAWER_CALL | Its drawer loop, `call [rax+0x80]` at 0xC767BE. | 0xC767A0 | `31 C9 F3 41 0F BC CC 41 BD FE FF FF FF 41 D3 C5 48 8B 4C CB 18 48 8B 01 48 89 FA 49 89 F0 FF 90 80 00 00 00 45 21 EC` | Same | Proven (static) |
| STR_SB_ONDRAWUI | String anchor. | ref at 0xC76849 | string `SB::OnDrawUI` | String search | Proven (static) |
| STR_UI_EARLY | `Gfx_ViewHelper::RenderUIEarly` (0x40C1620). | ref at 0x40C1997 | string `void Gfx_ViewHelper::RenderUIEarly()` | String search | Proven (static) |
| UI_RENDER_LATE_CALL | `Gfx_PostEffect::Render` calls `Gfx_PostEffectUI::RenderLate` (UI blur and combine), call at 0x3BC39CB. | 0x3BC399A | `F6 D3 4C 8B 8C 24 70 0A 00 00 4C 8D 84 24 78 0D 00 00 80 E3 01 88 5C 24 28 48 8B 84 24 90 00 00 00 48 89 44 24 20 48 8B 8C 24 88 00 00 00 48 89 FA` | Profiler string | Proven (static) |
| STR_UI_RENDER_LATE | String anchor. | ref at 0x3C22B02 | string `void Gfx_PostEffectUI::RenderLate(Gfx_View *, Gfx_PostEffectUIResources &, MR_Texture *, const Gfx_PostEffectBloom &, bool)` | String search | Proven (static) |
| STR_UI_SCENE_TO_UI_UPSCALE | Scene picture scaled to the output size before the composite. | ref at 0x3BC3C01 | string `Gfx_PostEffect::Scene to UI upscale` | String search | Proven it exists; role assumed from the name |
| TONEMAP_COMPOSITE_CALL | `Gfx_PostEffect::Render` calls `ToneMapAndComposite` (0x3BCA1F0), call at 0x3BC47AE. | 0x3BC4796 | `48 8D 94 24 78 02 00 00 4C 8D 84 24 70 0A 00 00 48 8B 8C 24 40 01 00 00 E8 ?? ?? ?? ?? 48 8B 84 24 C0 00 00 00` | Caller search | Proven (static) |
| TONEMAP_UI_SEPARATED | In ToneMapAndComposite: names the UI output "UI Separated Output" when the frame generation provider gave one. | 0x3BCCA23 | `48 83 BC 24 50 01 00 00 00 4C 8B BC 24 F0 05 00 00 74 13 49 8B 4F 18 48 8D 15 ?? ?? ?? ?? 45 31 C0` | String search | Proven (static) |
| STR_UI_SEPARATED_OUTPUT | String anchor. | ref at 0x3BCCA3A | string `UI Separated Output` | String search | Proven (static) |
| FG_PROVIDER_RTT_GET | Render reads the frame generation provider (slot+0x33570) and gets its targets (`vfunc+0x88`). Null when frame generation is off. | 0x3BC4014 | `49 8B 8F 70 35 03 00 48 85 C9 0F 84 ?? ?? ?? ?? 48 8B 01 48 8D 94 24 E0 03 00 00 FF 90 88 00 00 00 4C 8B B4 24 E0 03 00 00` | Following the UI output back | Proven (static) |
| FG_PROVIDER_ASSIGN | Eye loop copies view+0x5BA8 into slot+0x33570 (and +0x5BB0 into +0x33578). | 0x406C8D3 | `48 8B 86 A8 5B 00 00 48 8B 8F 70 35 03 00 48 39 C8 74 1A 48 89 87 70 35 03 00 48 85 C0 74 04 F0 FF 40 08` | Writers of slot+0x33570 | Proven (static) |
| STR_DLSSG_SEPARATED_UI | `Gfx_FrameGeneratorContext_DLSS::Schedule` (0x3995280) names "dlss-fg/separated ui" and "dlss-fg/hudless". | ref at 0x3995528 | string `dlss-fg/separated ui` | String search | Proven (static) |

Looked for and not found: a UbiArt menu manager singleton (the string "MenuManager" has no code reference); a GameManager "is in pause" flag; a global "video playing" flag or movie list; who writes comp+0x28; who sets slot+0x3466E to 1; the D3D12 format of the UI pass's target view (not readable statically).

Run-time probes, in order (1 and 2 fit in one launch):

1. **State log**, read only, no hooks: resolve the chain, log `current` with its name each time it changes, plus the active list. Visit the title, intro video, main menu, settings, a level, pause, a loading screen and a cutscene. This fills in the "check at run time" rows and gives the Auto table.
2. **UI skip per eye**: a live command that skips the call at 0x40C1EDC when slot+0x4B5E0 is 1, then 2. Screenshot both eyes. Expect the HUD, menus, title text and videos gone from that eye only.
3. **UI target**: a thread-local flag around the 0x40C1EDC call; log the target view format and size of OMSetRenderTargets on that thread. Explains the earlier miss.
4. **Separate target**: write slot+0x3466E = 1 each frame after OnPreDrawPostFx; see whether the UI leaves the eyes and what `*(0x8CAA180)+0xD98` holds.
5. **Frame generation path**, only if 4 fails: frame generation on in the game's menu, log Streamline `slSetTagForFrame` buffer types and sizes per eye.

## 9. The 16:9 picture lock (added 2026-12-06)

Static reading of the exe on disk only (buildid 26720422, sha256 `b06e8be021b15354d59952db392f4087847a4cd03ddc22d463223acff4a2472d`, both checked on RigB 2026-12-06). The game was not launched. "Proven" means proven by reading the code. Nothing in this section has been checked in a running game. All 23 new rows matched exactly once on RigB with the pass's own scan; the merged 120-row `tools\sigcheck.py` has not been run as one file yet. Working files on RigB: `C:\VRLab\scratch\fable_aspect_pass\` (FINDINGS.md, sigcheck_aspect.py, sigcheck_aspect_out.txt, dd.py, k169.py, callscan.py, tr264.py).

### Short answers

1. **The lock is an aspect preset on the game's viewport, not a render setting.** The game picture lives in a UI viewport widget. A small controller object has an aspect preset number at +0xC: 0 = Free Aspect, 1 = 16:9, 2 = 16:10, 3 = 21:9 and so on (11 presets, table at 0x6631FC0). `VIEWPORT_ASPECT_APPLY` (0x45574C0) compares the widget's width / height with the preset and, when they differ, gives the widget margins so a rectangle of the preset shape is left in the middle. With preset 0 the margins are zero and the picture fills the widget.
2. **The widget's rectangle becomes the camera's view rectangle** (camera +0x264, four ints: left, top, right, bottom), written by `VIEWPORT_RECT_TO_CAMERA` (0x454A9C2, the call at 0x454A9E7). Render target sizes, the game camera's aspect, the UI rect and the patterned border all follow from that rectangle.
3. **There is no tolerance.** The compare is `abs(width/height - preset) < 0.00001`. So the code says 1920x1061 does not fill: it should give a 1886x1061 picture with 17 px bars left and right. The "fills up to about 1.81" note in RE_NOTES is most likely those 17 px bars going unseen. The probe below settles it.
4. **Safest change:** write 0 to the preset field (controller +0xC) and let the game re-apply it (it re-applies after every UI layout pass, so a resize does it, or call 0x45574C0 once). No protected code is touched. Fallback if the preset is not the cause at run time: replace the two rectangles passed at the call site 0x454A9E7.
5. **Not found:** who chooses 16:9 in the shipped game. The constructor sets Free Aspect (0). The only writers are the viewport's "load state" function (PROTECTED, reads the key `viewportaspectratio` from saved layout state) and a menu callback (0x4557450). Assumed: the game's saved viewport state says `_16_9`.

### Objects

| Object | How to reach it | Fields |
|---|---|---|
| Game render callback (`GClient_RenderCallback`, vtable 0x65F39B8, built at 0x4391FE0) | `rdx` at the call `GCLIENT_UPDATEVIEW_CALL` (0x4392C49), every frame | +0x70 Gfx_View (so +0x80 = the view's source camera pointer, view+0x10), +0x88 render view (view+0x18) |
| Render view (0x140 bytes, built at 0x45494B0) | `*(callback + 0x88)` | +0x90 the widget that gets the margins, +0x128 / +0x130 list and count of render callbacks, +0x138 viewport controller |
| Viewport controller (0x50 bytes, vtable 0x6651B68, built at 0x4556230) | `*(render view + 0x138)`; also `rcx` of 0x45574C0 | **+0xC int32 aspect preset (0 = Free Aspect, 1 = 16:9)**, +0x40 render view, +0x48 camera controller |
| Margin widget | `*(render view + 0x90)` | +0x20..+0x2C rect (left, top, right, bottom), +0xA8..+0xB4 margins (left, top, right, bottom, in 96 dpi units), +0xB8 dpi, +0xBC "margins set" byte |
| Viewport widget (vtable 0x6651648, built in PROTECTED 0x16CD8C20) | `this` of 0x454A870 | +0x58 origin (x, y), +0xF0 render view, +0xF8 camera, +0x100 "rect valid" byte |
| Camera (engine camera record, same layout as "camera record" above) | `*(viewport widget + 0xF8)`; `r8` at `GCLIENT_UPDATEVIEW_CALL`; `*(callback + 0x80)` | +0x100 FOV, +0x104 aspect, **+0x264 view rect (left, top, right, bottom)**, +0x274 second rect (unclipped), +0x284 / +0x288 output size (w, h) |

The chain "callback +0x88 is the render view, its +0x138 is the controller" is read from 0x438CDE0 (it does `[[rdx+0x88]+0x138]`, then `+0x48`, then uses a matrix at `+0x90`, the same offsets the controller's own message handler 0x45C9660 uses). Strong, but confirm with the probe.

### The preset table (0x6631FC0, read-only data, 24-byte entries: name pointer, int w, int h, float ratio)

| Index | Name | w | h | ratio |
|---|---|---|---|---|
| 0 | Free Aspect | 0 | 0 | 0 |
| 1 | 16:9 | 16 | 9 | 1.7778 |
| 2 | 16:10 | 16 | 10 | 1.6 |
| 3 | 21:9 | 64 | 27 | 2.3704 |
| 4 | 32:9 | 32 | 9 | 3.5556 |
| 5 | 2.35:1 | 235 | 100 | 2.35 |
| 6 | 2.39:1 | 239 | 100 | 2.39 |
| 7 | 4:3 | 4 | 3 | 1.3333 |
| 8 | 5:4 | 5 | 4 | 1.25 |
| 9 | 3:2 | 3 | 2 | 1.5 |
| 10 | 1:1 | 1 | 1 | 1 |

No preset fits a headset eye (1.151 on RigA), so Free Aspect is the one to use.

### What 0x45574C0 does

```
widget = *(*(ctrl + 0x40) + 0x90)            // return if null
margins = 0,0,0,0
if (*(int*)(ctrl + 0xC) != 0) {
    p = &table[*(int*)(ctrl + 0xC)]           // ASPECT_PRESET_GET 0x4451420
    w = widget.right - widget.left ; h = widget.bottom - widget.top
    a = (float)w / (float)h
    if (abs(a - p.ratio) >= 0.00001) {        // float at 0x539FB88, shared constant, do not touch
        if (p.ratio > a)  top = bottom = (h - w * p.h / p.w) / 2      // letterbox, integer maths
        else              left = right = (w - h * p.w / p.h) / 2      // pillarbox
    }
}
dpi = widget->vfunc[0xD8]() ; if (dpi != 96) margins = margins * 96 / dpi
store at widget + 0xA8.. (skipped when unchanged), widget + 0xBC = 1, widget->vfunc[0x120]()   // asks for a new layout
```

Callers of 0x45574C0, all of them:

| Caller | What it is |
|---|---|
| 0x45C980E in 0x45C9660 | The viewport pane's message handler. Message 0xEA88 is sent by the UI layout pass (0x44EA190 in 0x44EA100) after every layout. So the preset is applied again after each layout, for example after a resize. Controller = `*(pane + 0x188)`. |
| 0x4557460 in 0x4557450 | `VIEWPORT_ASPECT_SET(ctrl, preset)`: writes +0xC when different, calls apply, sends message 0xEADF. Used as the callback of an aspect drop-down menu built in 0x4557C50. No direct callers. |
| 0x16D05B5B in 0x16D058D0 | PROTECTED (in `.trace`). The controller's "load state": reads the key `viewportaspectratio` (a preset name such as `_16_9`, parsed by 0x45E1C20), writes +0xC, calls apply. Called once from the pane set-up 0x45C8B10 with the pane's saved state (key `view`). Never hook this. |

### From the widget to the camera (0x454A870, the viewport widget's update, registered as a delegate by PROTECTED 0x16CD8C20)

1. Gets the widget's rect (`vfunc[0x20]`), adds the origin at +0x58, converts both corners with 0x455F810: the full rect.
2. Gets the clipped rect (0x454AC80) and converts it the same way.
3. If both are not empty: `CAM_SET_VIEWRECT2(camera = *(this+0xF8), &clipped, &full)` at **0x454A9E7**. It writes camera +0x264 (clipped) and +0x274 (full) and sets a dirty flag at camera +0x3F4. Then `this+0x100 = 1`.
4. Calls 0x454A740 (at 0x454AA01), which calls every enabled render callback of the render view: `vfunc[0x40](callback, camera)`. For the game that is `GClient_RenderCallback` 0x4392BF0, which calls the game hook 0x438CDE0 and then `Gfx_View::Update` (0x4066CE0).

0x454A740 has one caller, 0x454A870, so the game's per-frame view update runs through this function. That is the evidence the shipped game uses this viewport path and not only an editor.

### Numbers the code predicts

| Output (UI size) | Preset | Margins | Camera rect (left, top, right, bottom) | Picture |
|---|---|---|---|---|
| 1920x1080 | 1 | 0 | 0, 0, 1920, 1080 | fills |
| 1920x1061 | 1 | left = right = 17 | 17, 0, 1903, 1061 | 1886x1061, 17 px bars at the sides |
| 2560x2560 | 1 | top = bottom = 560 | 0, 560, 2560, 2000 | 2560x1440 (matches build 4) |
| 2560x2400 | 1 | top = bottom = 480 | 0, 480, 2560, 1920 | 2560x1440 (matches build 4) |
| 1920x720 | 1 | left = right = 320 | 320, 0, 1600, 720 | 1280x720 (matches) |
| 3600x3120 | 1 | top = bottom = 547 | 0, 547, 3600, 2573 | 3600x2026 |
| any | 0 | 0 | 0, 0, W, H | fills |

The build session measured rows 552..2577 at 3600x3120, not 547..2573. Margins of 552 with a 2025 high picture are exactly what this code gives when the UI thinks the window is 3600x3129, 9 px taller than the 3120 back buffer. So the GetWindowRect hook probably leaves the game's UI 9 px too tall. Inferred, not proven: log the margin widget's rect in the probe.

### What uses the rectangle

| Reader | Address | What it does with it | When |
|---|---|---|---|
| Game hook 0x438CDE0 (`GCLIENT_ASPECT_FROM_RECT`) | 0x438CFEF | aspect = (right-left)/(bottom-top), then CAM_SET_ASPECT on the game camera record at `*(0x870CDF0) + 0x10` (tail jump at 0xC00374, one of the 14 CAM_SET_ASPECT callers). This is why eye 0 reports 1.7778. | every frame |
| `Gfx_View::Update` 0x4066CE0 (`VIEW_UPDATE_SET_SIZE`) | 0x4066E53 | camera size (+0x284 / +0x288) = back buffer size from the render device `*(0x8717060)` (0x995C30) | every frame |
| Eye loop 0x406AE80 (`EYE_SIZE_FROM_RECT`) | 0x406B1A0 | view size = rect right-bottom minus left-top of `*(view+0x10)`, unless view+0x1ADC / +0x1AE0 (a forced size, both non-zero) is set. Compared with the cached size at view+0x5BC8 (valid byte +0x5BD0). On a change it sets slot+0x35584 = 1 and calls 0x406D1C0, which rebuilds the targets. | checked every frame, rebuilt on change |
| Eye loop, render sizes | 0x406B281..0x406B6DE | render rect = (0, 0, scale x w, scale x h) from the eye camera's rect (slot+0x35814..+0x35820), upscaler output rect = (0, 0, w, h). Written to the four per-eye cameras (slot+0x355B0, +0x36060, +0x36B10, +0x375C0, each + eye x 0x7570) with CAM_SET_VIEWRECT / CAM_SET_SIZE. The scale table picks by rect height (>= 1081). **So the intermediate targets shrink to the picture rectangle; they are not buffer-sized with a viewport inside.** That fits the pipeline sizes seen (scene 3068x1726 for a 5216x2934 picture). | every frame |
| Per-eye setup 0x406CD80 (`EYE_RECT_STEREO`) | 0x406CF66 | for eyes 1 and 2: aspect = camera size w/h (the back buffer, possibly halved in modes 2 and 3), and eye rect = (source left, source top, size w, size h). This is why eyes 1 and 2 report the back buffer aspect (1.8096) and the picture starts at the source rect's top-left. | every frame |
| UI safe area 0x3FC0510 (`ASPECT_16_9_READ` above) | 0x3FC0608 | starts from the camera rect, then keeps the UI inside a 16:9 box in the middle when the rect is not 16:9 (uses 16/9 at 0x836224C and 9/16 at 0x5A09884), gated by byte 0x836225C. Good for VR: the UI should stay 16:9 inside a taller eye. | when the UI lays out |
| UI nodes 0x3A20AC0, 0x3F60250, 0x40222E0, 0x40224B0, free camera 0x3F83350 | | read the UI reference aspect 0x836224C (a tunable, default 16/9, nobody writes it) to scale UI things. Not the picture. | |
| Border drawer `SB.AspectRatioBorders` 0x4392E00 (`BORDERS_READ_RECT`) | 0x4392E42 | draws the tiled texture `ui_txt_menu_tileablebg.dds` in each strip between the camera rect and the back buffer edge. Module object at `*(0x8D20060)`: +0x88 Enabled byte, +0x8C Style, +0x90 / +0x94 / +0x98 colours. Draws nothing when the rect fills. | every frame, in the UI pass |
| `Gfx_View::SaveStereoTex` 0x4071A00, `Gfx_ViewHelper::RenderUI` 0x40C1C90 | | do not read the rect themselves (no +0x264 access). They work on the per-eye targets, which already have the picture's size. | |

Stored where: the rect is in the camera object (heap), rewritten by the viewport widget's update. The margins are in the margin widget (heap), rewritten after each UI layout. The preset is in the controller (heap), written once at set-up as far as the code shows.

### How to make the picture fill any buffer shape

Recommended: write the preset (data only).

1. Hook the call site `GCLIENT_UPDATEVIEW_CALL` (0x4392C49, plain code in `.tls`, runs every frame on the thread that updates the viewport). At that call `rdx` = render callback, `r8` = camera.
2. `ctrl = *(*(rdx + 0x88) + 0x138)`. Check the pointers and that `*(ctrl)` is exe + 0x6651B68 (the controller's vtable) before trusting it.
3. When VR wants a free shape and `*(int*)(ctrl + 0xC) != 0`: remember the old value, write 0. The game applies it after the next UI layout pass (the resize the mod already does at VR start causes one). If no layout comes, call `0x45574C0(ctrl)` once from this hook; it is the same call the game's own menu makes.
4. On VR off or at exit, write the old value back, so a 16:9 default is never lost (see "Saved state" below).

Alternative with the same effect: detour the entry of 0x45574C0 (`.tls`, 18 position-independent bytes at the start) and zero `[rcx+0xC]` before the original runs.

Fallback: if the probe shows the preset is already 0 and the margins come from somewhere else, detour the call at 0x454A9E7 (`CAM_SET_VIEWRECT2`, rcx = camera, rdx = clipped rect, r8 = full rect) and pass (0, 0, W, H) for both. This leaves the widget's margins alone and only changes what the renderer sees. The UI layout then still thinks the picture is 16:9, which may shift UI: second choice.

Not recommended: editing the preset table (read-only data, would need a protection change on the image); forcing view+0x1ADC / +0x1AE0 (changes the size but not the rect the game camera, UI and border use; no writer found); the floats 0x836224C and 0x8D00BD4 and the byte 0x836225C (UI only, as the build session saw).

What else changes, and what could break:

| Thing | Effect of a free shape |
|---|---|
| Game camera aspect | Follows the rect by itself (0x438CFEF). Eye 0 will report the buffer's aspect. FOV is horizontal, so the view gets taller, not narrower. |
| Eyes 1 and 2 | Already use the back buffer aspect. With the rect filling, rect and size agree. The mod's own camera overrides keep working. |
| Render targets | Rebuilt once when the rect size changes (0x406D1C0). More pixels than the 16:9 strip: 3756x3264 is 12.3 MP per eye against 7.9 MP for 3756x2113. Measure the cost. |
| UI | The safe area function keeps it in a centred 16:9 box. Not proven for every screen (videos, title art drawn full screen may stretch or show edges). |
| Patterned border | Not drawn when the rect fills. |
| UbiArt gameplay | Not traced. The gameplay camera, level culling and spawn limits may assume a 16:9 play area: things above and below the old picture may pop in, be missing, or show level edges. The engine-side culling uses the eye cameras, so it should follow. Check by script in a level with tall scenery. |
| Saved state | The controller's "save state" (PROTECTED 0x16D00C10) writes the preset name back under `viewportaspectratio`. If the game saves viewport state on exit, Free Aspect could stick for flat play too. Restore the old value before exit, and check one flat launch without the mod after the first test. |
| 2D screen-space effects | Not traced (vignette, lens distortion mask, screen warps use the per-eye target size, so they should scale). |

### Probe and zero-difference control

Read-only probe, at the hook on `GCLIENT_UPDATEVIEW_CALL` (log once per second and on change). `rv = *(rdx + 0x88)`, `ctrl = *(rv + 0x138)`.

| Value | Where | Expect at 1920x1061 | Expect at a 3600x3120 buffer |
|---|---|---|---|
| preset | `*(int*)(ctrl + 0xC)` | 1 | 1 |
| controller vtable | `*(ctrl)` minus exe base | 0x6651B68 | 0x6651B68 |
| margin widget rect | `*(rv + 0x90) + 0x20`, 4 ints | 0, 0, 1920, 1061 (or offset by the widget's origin) | height 3120, or 3129 if the hook leaves the UI 9 px tall |
| margins, set byte, dpi | `*(rv + 0x90) + 0xA8`, 4 ints; +0xBC; +0xB8 | 17, 0, 17, 0 (at 96 dpi); 1; 96 | 0, 547, 0, 547 (or 552) |
| camera rect | `r8 + 0x264`, 4 ints | 17, 0, 1903, 1061 | 0, 552, 3600, 2577 (as measured) |
| camera full rect | `r8 + 0x274`, 4 ints | same | same |
| camera size | `r8 + 0x284`, 2 ints | 1920, 1061 | 3600, 3120 |
| camera aspect | `r8 + 0x104` float | about 1.7776 | 1.7778 |
| view cached size | `rdx + 0x70 + 0x5BC8`, 2 ints | 1886, 1061 | 3600, 2025 |
| same camera? | `*(rdx + 0x80) == r8` | yes (assumed) | yes |
| thread id | of the hook | log it before ever calling 0x45574C0 from here | |

If preset reads 1 and the rect matches the margins, the finding is confirmed. If preset reads 0 while bars are present, stop and use the fallback.

Zero-difference control: with a 16:9 buffer (for example 5216x2934) write preset 0 and force one layout (or call 0x45574C0). Margins were already zero, so the camera rect must stay 0, 0, W, H and both eye images must be pixel-identical to the run with preset 1 (same paused frame). Second control: write the value it already has (1) and call 0x45574C0: nothing may change.

### Plan for the build session

1. Run `py -3.12 tools\sigcheck.py`. All 120 rows must show 1.
2. Read-only probe: hook `GCLIENT_UPDATEVIEW_CALL`, log the table above at 1920x1061 flat and at `clientsize 3600 3120`. Also look at a flat 1920x1061 screenshot for the 17 px side strips.
3. Zero-difference control at a 16:9 eye size, as above.
4. The change behind a setting and a live command (for example `freeaspect 0/1`): write preset 0, cause a layout, log preset, margins and camera rect again. Expect margins 0 and rect 0, 0, 3600, 3120.
5. Check by script: eye image bbox = the whole buffer (no black rows), dy between eyes still 0, both eyes same frame number, game speed still 1.000 at 72, fps and GPU time against the 16:9 run at the same pixel count.
6. Look at: title screen, a video, the pause menu, the HUD in play, a level with tall scenery (pop-in at top and bottom), a level that scrolls vertically.
7. Restore the preset on VR off and at exit, then one flat launch without the mod to see the game still letterboxes a non-16:9 window.
8. If the UI height is 3129 for a 3120 buffer, fix the GetWindowRect growth so both agree.

### Table rows

| Name | What it does | Address | Signature | Found by | Proven or assumed |
|---|---|---|---|---|---|
| VIEWPORT_ASPECT_APPLY | Entry of the function that turns the aspect preset (controller +0xC) into margins on the viewport's widget. rcx = controller. The 16:9 decision. | 0x45574C0 | `56 57 53 48 83 EC 30 48 8B 41 40 48 8B B0 90 00 00 00 48 85 F6 0F 84 ?? ?? ?? ??` | String `SB.AspectRatioBorders`, the border drawer's rect, the rect setter's callers, the preset table | Proven (static) what it does; that the shipped game's preset is 1 is assumed |
| VIEWPORT_ASPECT_ENUM_TEST | Same function: `cmp [rcx+0xC],0`, preset look-up, width/height of the widget. Second signature. | 0x45574E7 | `83 79 0C 00 74 4B 48 83 C1 0C E8 ?? ?? ?? ?? C5 FA 7E 46 20 C5 FA 7E 4E 28 C5 F1 FA C0 C5 F8 5B C8 C5 FA 16 D1` | Same | Proven (static) |
| VIEWPORT_ASPECT_LETTERBOX | Same function: the letterbox branch, height = width x preset h / preset w, margin = (h - that) / 2. | 0x45575DE | `C5 F8 2E D1 0F 86 ?? ?? ?? ?? C5 F9 7E C1 0F AF 48 0C 49 89 C0 89 C8 99 41 F7 78 08` | Same | Proven (static) |
| VIEWPORT_ASPECT_SET | Set preset and apply: (rcx = controller, edx = preset). The game's own way to change it (menu callback). | 0x4557450 | `56 48 83 EC 40 39 51 0C 74 54 89 51 0C 48 89 CE` | Callers of VIEWPORT_ASPECT_APPLY | Proven (static) |
| ASPECT_PRESET_GET | Returns &table[preset]; the instruction at match+7 is `lea rcx,[rip+x]` to the preset table 0x6631FC0. | 0x4451420 | `48 63 01 48 8D 04 40 48 8D 0D ?? ?? ?? ?? 48 8D 04 C1 C3` | 16/9 float search in read-only data | Proven (static) |
| VIEWPORT_MSG_REAPPLY | Pane message handler: on message 0xEA88 (sent after every UI layout) calls VIEWPORT_ASPECT_APPLY with `*(pane+0x188)`. | 0x45C96CF | `48 8B 89 88 01 00 00 31 C0 41 81 F8 E3 EA 00 00 7F 28 41 81 F8 88 EA 00 00 0F 84 ?? ?? ?? ?? 41 81 F8 E3 EA 00 00 0F 85 ?? ?? ?? ??` | Callers of VIEWPORT_ASPECT_APPLY | Proven (static) |
| VIEWPORT_RECT_TO_CAMERA | Viewport widget update (function 0x454A870): loads camera `[rsi+0xF8]` and calls CAM_SET_VIEWRECT2 with the widget's rects. The call is at match+0x25 = 0x454A9E7. Fallback hook. | 0x454A9C2 | `48 8B 8E F8 00 00 00 C5 C1 14 D6 C5 F9 29 54 24 50 C5 F1 6C C0 C5 F9 7F 44 24 30 48 8D 54 24 30 4C 8D 44 24 50 E8 ?? ?? ?? ?? C6 86 00 01 00 00 01` | Callers of CAM_SET_VIEWRECT2 | Proven (static) |
| VIEWPORT_CALLBACKS_DISPATCH | Same function: calls 0x454A740 (render view `[rsi+0xF0]`, camera `[rsi+0xF8]`), which runs every render callback's update. The call is at match+0xE = 0x454AA01. | 0x454A9F3 | `48 8B 8E F0 00 00 00 48 8B 96 F8 00 00 00 E8 ?? ?? ?? ?? C5 F8 28 74 24 60` | Same | Proven (static) |
| CAM_SET_VIEWRECT | Sets the camera view rect: copies 16 bytes from rdx to camera +0x264 and +0x274. 23 callers, all secondary or per-eye cameras. Function entry. | 0x1BE9CB0 | `56 57 53 48 83 EC 20 48 89 D6 48 89 CF 48 8D 99 F0 03 00 00 48 89 D9 E8 ?? ?? ?? ?? C5 F8 10 06 C5 F8 11 87 64 02 00 00 C5 F8 10 06` | Writers of camera +0x264 | Proven (static) |
| CAM_SET_VIEWRECT2 | Sets rect (rdx to +0x264) and full rect (r8 to +0x274). Two callers: the viewport widget (0x454A9E7) and TAA (0x3C0ED45). Function entry. | 0x1BE9D00 | `41 56 56 57 53 48 83 EC 28 4C 89 C6 48 89 D7 48 89 CB 4C 8D B1 F0 03 00 00 4C 89 F1 E8 ?? ?? ?? ?? C5 F8 10 07 C5 F8 11 83 64 02 00 00 C5 F8 10 06` | Same | Proven (static) |
| CAM_SET_SIZE | Sets the camera output size (+0x284, +0x288). Function entry. | 0x1BEA0C0 | `56 57 53 48 83 EC 20 48 89 D6 48 89 CF 48 8D 99 F0 03 00 00 48 89 D9 E8 ?? ?? ?? ?? 8B 06 89 87 84 02 00 00 8B 46 04` | Per-eye setup | Proven (static) |
| GCLIENT_UPDATEVIEW_CALL | In `GClient_RenderCallback` update (0x4392BF0): `call 0x438CDE0` with rdx = render callback, r8 = camera. The call is at match+9 = 0x4392C49. Probe and change go here. | 0x4392C40 | `48 89 D9 48 89 FA 49 89 F0 E8 ?? ?? ?? ?? 48 89 F9 48 89 F2` | vtable 0x65F39B8, string `GClient_RenderCallback::ConnectToView` | Proven (static); thread assumed |
| GCLIENT_ASPECT_FROM_RECT | In 0x438CDE0: game camera aspect = camera rect width / height, then CAM_SET_ASPECT on `*(0x870CDF0)+0x10`. | 0x438CFEF | `8B 86 70 02 00 00 2B 86 68 02 00 00 7E 24 8B 8E 6C 02 00 00 2B 8E 64 02 00 00 C5 F2 2A C1 C5 F2 2A C8 C5 FA 5E C9 48 8B 0D ?? ?? ?? ??` | Read the function | Proven (static) |
| BORDERS_DRAW_GATE | Border drawer 0x4392E00: tests module +0x88 (Enabled) and the texture at +0x80. rcx = module `*(0x8D20060)`, rdx = camera. | 0x4392E1C | `80 B9 88 00 00 00 01 0F 85 ?? ?? ?? ?? 48 89 CE 48 83 B9 80 00 00 00 00 0F 84 ?? ?? ?? ?? 48 89 D7 E8 ?? ?? ?? ?? C5 FA 7E 70 4C` | Strings `SB.AspectRatioBorders`, `Fills non-16:9 screen borders with a pattern` | Proven (static) |
| BORDERS_READ_RECT | Same function: reads the back buffer size (+0x4C of the first swap chain buffer) and the camera rect +0x264..+0x270. | 0x4392E42 | `C5 FA 7E 70 4C 8B 87 64 02 00 00 44 8B AF 68 02 00 00 8B 9F 6C 02 00 00 8B AF 70 02 00 00 C4 C1 79 7E F7` | Same | Proven (static) |
| EYE_SIZE_FROM_RECT | Eye loop: view size = rect size of `*(view+0x10)`, compared with the cache at view+0x5BC8; a change rebuilds the targets (0x406D1C0). | 0x406B1A0 | `48 8B 4E 10 C5 FA 7E 81 6C 02 00 00 C5 FA 7E 89 64 02 00 00 C5 F9 FA C1 80 BE D0 5B 00 00 00 74 26` | Readers of camera +0x264 | Proven (static) |
| EYE_RECT_STEREO | Per-eye setup: eye rect = (source left, source top, size w, size h), then CAM_SET_VIEWRECT and CAM_SET_ASPECT (size w / h). Eyes 1 and 2 only. | 0x406CF66 | `48 8B 86 64 02 00 00 48 89 44 24 50 48 8B 44 24 38 48 89 44 24 58 48 8D 54 24 50 48 89 F1 E8 ?? ?? ?? ?? 48 8D 8C 24 90 00 00 00` | Same | Proven (static) |
| VIEW_UPDATE_SET_SIZE | `Gfx_View::Update` (0x4066CE0): camera size = back buffer size from the render device `*(0x8717060)`. | 0x4066E53 | `48 8B 7E 10 48 8B 0D ?? ?? ?? ?? 48 8D 5C 24 50 48 89 DA E8 ?? ?? ?? ?? 48 89 F9 48 89 DA E8 ?? ?? ?? ??` | Callers of CAM_SET_SIZE | Proven (static) |
| VIEW_SIZE_OVERRIDE_READ | Eye loop reads view+0x1ADC / +0x1AE0, a forced view size (used in place of the rect size when both are non-zero). Lead only, no writer found. | 0x406B350 | `44 8B A6 DC 1A 00 00 8B 8E E0 1A 00 00 44 89 E2 09 CA 4C 89 6C 24 78 0F 84 ?? ?? ?? ??` | Read the eye loop | Proven it is read; meaning assumed |
| STR_BORDERS_MODULE | String anchor: module name getter of the border module (vtable 0x661E2A8). | ref at 0x440B6D0 | string `SB.AspectRatioBorders` | String search | Proven (static) |
| STR_BORDERS_DESC | String anchor: its description. | ref at 0x440B6E0 | string `Fills non-16:9 screen borders with a pattern` | String search | Proven (static) |
| STR_ASPECT_ENUM | String anchor: the preset enum's name parser (0x45E1C20). | ref at 0x45E1C46 | string `FreeAspect, _16_9, _16_10, _21_9, _32_9, _2_35_1, _2_39_1, _4_3, _5_4, _3_2, _1_1` | String search | Proven (static) |
| STR_GCLIENT_CONNECT | String anchor: `GClient_RenderCallback` constructor (0x4391FE0). | ref at 0x43920D2 | string `GClient_RenderCallback::ConnectToView Wait for rendering done before attaching to draw callbacks` | String search | Proven (static) |

Signatures for the three CAM_SET rows and for VIEWPORT_ASPECT_APPLY / VIEWPORT_ASPECT_SET start at the function's first byte.

### Globals, constants and fields

| Name | Address or offset | Type | Values | On disk |
|---|---|---|---|---|
| Aspect preset | controller +0xC (heap) | int32 | 0 Free Aspect, 1 16:9, 2 16:10, 3 21:9, 4 32:9, 5 2.35:1, 6 2.39:1, 7 4:3, 8 5:4, 9 3:2, 10 1:1 | set to 0 by the constructor (0x4556265) |
| Preset table | 0x6631FC0 | 11 x {char*, int w, int h, float ratio, pad} | see table above | read-only data |
| Aspect compare tolerance | 0x539FB88 | float | 0.00001 | read-only, shared with other code: do not change |
| Margins | margin widget +0xA8..+0xB4, +0xBC | 4 x int32, byte | left, top, right, bottom in 96 dpi units | heap |
| Camera view rect | camera +0x264..+0x270 | 4 x int32 | left, top, right, bottom in back buffer pixels | heap |
| Camera full rect | camera +0x274..+0x280 | 4 x int32 | same before clipping | heap |
| Camera output size | camera +0x284, +0x288 | 2 x int32 | back buffer w, h | heap |
| View cached size | Gfx_View +0x5BC8, valid byte +0x5BD0 | 2 x int32, byte | last rect size | heap |
| View forced size | Gfx_View +0x1ADC, +0x1AE0 | 2 x int32 | 0, 0 = use the rect | heap |
| Game camera manager | 0x870CDF0 | pointer | camera record at +0x10, mode at +0x130 | zero on disk |
| Render device | 0x8717060 | pointer | back buffer list at +0xFC0, count +0xFC8; buffer size at buffer +0x4C | zero on disk |
| Border module | 0x8D20060 | pointer | +0x80 texture, +0x88 Enabled (1), +0x8C Style (0 or 1), +0x90 / +0x94 / +0x98 colours; settings file `SB_AspectRatioBorders_Settings.cfg` | zero on disk |
| UI reference aspect | 0x836224C | float | 16/9, read only by UI code, no writer | 1.7778 |
| UI safe area gate | 0x836225C | byte | 1 | 01 |

### Looked at and ruled out

| Item | What it really is |
|---|---|
| 0x3FC0510 / 0x3FC0540 (16/9 at 0x836224C, 0x5A09880, 9/16 at 0x5A09884, 50 px margins) | UI safe area rect from the camera rect. Follows the rect, does not make it. |
| 0x3A20AC0, 0x40222E0, 0x40224B0 (virtual, tables 0x6070B00, 0x64BCF00, 0x64BD340), 0x3F60250 | UI layout nodes that scale by the UI reference aspect 0x836224C. |
| 0x3F83350 | A free or debug camera control that scales movement by aspect over 16/9. |
| 16/9 immediates in 0x2013A80, 0x201F6C0, 0x2020900 | Camera component constructors: default aspect fields (+0x1E0, +0x2BC, +0x2F0, +0x470). 0x2017160 pushes +0x2BC to a camera record. Not the game view's rect. |
| Float table 0x60AEF30 (1.333, 1.6, 1.778, 2.35, 2.39) | A list of film aspect ratios, no direct code reference found. |
| 0x8D00BD4 (16/9 at run time) | Zero on disk, no direct code reference in plain code. Part of some run-time object. Not traced; poking it did nothing. |
| Other 16/9 values (float 0x7BF5080, double 16/9 at 0x7BF34F0, double 9/16 at 0x6C98B68) | No code reference found. |
| CAM_SET_ASPECT callers | 0xC00374 game camera from the rect (above); 0x20172CD camera component; 0x406CF95 per-eye, buffer size ratio; 0x3A77C6A..0x3A77F89 six cube faces; 0x3A8581B, 0x3E96946, 0x3EA8095 (1.0), 0x40FA568 secondary views; 0x15C0F3E4 PROTECTED tail call. None passes a fixed 16:9 to the game view. |
| Other CAM_SET_VIEWRECT callers (0x38D6FF7, 0x38E6DB0, 0x3A77CE1.., 0x3C0DD2E TAA, 0x3E7FA01, 0x3E968EC, 0x3E99F7A sky, 0x3EA81E3, 0x3FBC3BA UI, 0x406B695.. eye loop, 0x406F199, 0x40781FE, 0x438987B `TargetToCameraObstacle`) | Secondary views or the engine's own per-eye cameras. None in protected code. |
| Protected code writing +0x264 (0xE706B17, 0xED22D36, 0xFB972CE) | Constructors of unrelated objects that zero a field at the same offset. |
| MGW_WindowThreadPC, CreateSwapChain, ResizeBuffers path | Not where the lock is: the buffer takes any size; the fit happens later in the UI viewport. |
| "Min Viewport Height" (0x8A81C30), flags 0x8A81C2A / 0x8A81C2C | Read in the eye loop's render scale choice, not in the fit. Not traced. |
| ITF / UbiArt screen ratio | No ITF-side 16:9 fit found. The game side only reads the rect (0x438CFEF). Gameplay assumptions about a 16:9 play area were not traced. |

### Not found

| Item | State |
|---|---|
| Who sets the preset to 16:9 in the shipped game | Not found. Constructor default is 0. Assumed: the protected load-state function with saved state `viewportaspectratio = _16_9`. The probe shows the value. |
| A tolerance near 1.81 | Does not exist in this code. Expect 17 px side bars at 1920x1061. |
| Where the viewport state is stored and whether it is saved on exit | Not found (strings `Layouts/PersistentDockables`, `MFM_ViewportDockable-{}`; no loose file in the game folder). |
| A global pointer straight to the controller | Not looked for; the per-frame hook gives it. |
| Thread of the viewport update | Assumed the UI / main update thread. Log the thread id in the probe before calling 0x45574C0 from the hook. |
| UbiArt culling and camera limits with a taller view | Not traced. Run-time check. |
| Why the 3600x3120 picture sat at rows 552..2577 | Inferred: UI height 3129 against a 3120 buffer. Not proven. |

## 10. Actor positions: the per-step snapshot, the blend and the hand-off to Snowdrop (added 2026-12-10)

Static reading of the exe on disk only, **buildid 26941194**, sha256 `4716c421c7736387c5c8f219ba6d0597d9cc1a1124332b4f82eb323de49227ed`, 454,618,616 bytes, PE timestamp 1795643372. The game was not launched and no process was read. "Proven" means proven by reading the code. Nothing in this section has been seen live. **Addresses in this section are rvas in the 26941194 exe (the same as live rvas).** Rows in sections 1 to 9 were written for 26720422; around the framework they are this build minus 0x1A210 (checked by signature: TICK_UPDATE_CALLS_SCHEDULER 0x24DE103, TICK_STEP_SCHEDULER 0x24DE7A1, TICK_STEP_SCHEDULER_2 0x24DE7D6, TICK_INTERPOLATION_CHECK 0x24DE2B9, one match each). In this build plain code is the section named `.data1` and the protected code is `.srdata`, `.UBX2`, `.UBX4`. Every signature below matched exactly once in the executable sections with the pass's own scan; they are not in `tools\sigcheck.py` yet. Working files on RigB: `C:\VRLab\scratch\fable_anim_pass\` (FINDINGS.md, disassembly of each function named here, constrefs.txt, strings_all.txt, scripts). The questions and the answer in plain words are in FABLE_ANIM_CLOCK.md.

### Short answers

1. **Every moving thing shares one mechanism.** The world object W (`*(exe+0x8729428)`) keeps a list of "pickables to update" for this frame at W+0x220 (count +0x228). Rayman, enemies, lums, platforms and friezes are all pickables (class id 0x2371CC09 is the Pickable base; Actor 0x97CA628B and classes 0x5921DA17, 0x99BA2AA8, 0xA2E15233 derive from it). A pickable gets on the list when its update runs, and its update runs only inside the logic step loop.
2. **On a frame with 0 logic steps the list is empty.** The blend apply (0x1A673F0) walks an empty list and the bridge to Snowdrop pushes nothing, so every moving thing keeps the transform of the frame before. That is the frozen frame, for the whole scene.
3. **Each drawn instance keeps three transforms**: P0 (previous step) at instance+0x3A0, P1 (newest step) at +0x3E0, P2 (output) at +0x420, 64 bytes each, position at +0x30 of each. The snapshot (0x1A67340, once per logic step) shifts P1 to P0 and P2 to P1. The blend leaf (0xC87390) sets P2 = P1 with position = lerp(P0.pos, P1.pos, D8). **Only position is blended; rotation and scale come from the newest step.**
4. **The push to Snowdrop** is 0xC85E20: it writes the 4x4 built from P2 into the Snowdrop entity's transform component (`*(exe+0x87442D8)`, component type id at 0x8A6060C).
5. **Pose animation is separate and runs every frame**: 0x1A67540, called before the scheduler, walks the list of interpolated pickables at W+0xBF0 (count +0xBF8) and calls each one's virtual +0x150 (for an Actor: every component's virtual +0x80). This matches the runtime finding that the pose changes on every frame.
6. **No second 60 Hz clock was found in plain code.** The scheduler is the only fixed-step accumulator. The 12 Hz double step seen with a forced 1/72 step per frame is not explained by code read here (candidates and the probe that decides are in FABLE_ANIM_CLOCK.md).

### Order of one game frame (proven, static)

```
Snowdrop job 0x43EAAE0 (UbiArt gameplay)
  0x2683CB0 game frame
    0x24DE050 framework update
      0x24DE0FE  0x1A67540(W)          per-frame component pass (pose), every frame
      0x24DE103  scheduler 0x24DE720   steps, step length, blend D8
      step loop (only if gameplay runs and steps > 0), per step:
        ... 0x1A68950(W, step) world update -> 0x1A68A60 actor update in 5 groups (0x1A6C670)
              per actor 0x1A6F210 -> registerForBridge 0x1A47550(W, pickable)
        0x24DE4FA  0x1A67340(W)        SNAPSHOT: P0 <- P1 <- P2, once per step
      0x24DE674  0x1A673F0(W, D8)      BLEND over W+0x220, every frame
      fw vtable +0x28
  0x2684310 -> 0x1A67620(W, 64)        moves pending registrations (W+0x280 / +0x288, lock W+0x298) into W+0x220, makes 64 jobs
  64 x 0x26845A0 -> 0x1A678D0          BRIDGE: per listed pickable virtual +0x148, then per instance 0xC87280 (pose + push 0xC85E20)
  0x26845B0 -> 0x1A67A50               clears W+0x220 and each pickable's in-list flag (+0x198)
```

A second entry, job 0x43EA830, runs 0x2683CB0 when byte 0x8D44A80 == 1.

### Objects and fields

| Object | How to reach it | Fields |
|---|---|---|
| World W | `*(exe + 0x8729428)`; rcx at the blend and snapshot calls | +0x220 / +0x228 handles of pickables to update this frame and count; +0x280 / +0x288 pending registrations and count, lock at +0x298; +0xBF0 / +0xBF8 interpolated pickables and count; +0x2A0 actor groups |
| Handle to object | as 0x1A673F0 does it | `pool = *( *(exe+0x8728DF0) + (h & 0xF)*0x60 + 0x48 )`; valid when `*(uint32*)(pool + (h & 0xFFFFF0)) == h >> 24`; `obj = *(uint64*)(pool + (h & 0xFFFFF0) + 8)` |
| Pickable | from a handle | +0x10 flags (bit 0x10 = may register); +0x190 instance holder; +0x198 in-list flag. Virtuals: +0x08 IsClass(id), +0x38 snapshot, +0x40 blend(t), +0x148 bridge update, +0x150 per-frame update |
| Instance holder | `*(pickable + 0x190)` | +0x20 / +0x28 Snowdrop graphic instances and count; +0x30 further objects pushed with 0xC85E20 |
| Graphic instance (constructor 0xBFF070) | holder list | +0x1C8 / +0x1D0 entity handle (type 1 / type 2); +0x284 state (push needs >= 2); +0x398 byte, 0 = push at once inside the blend (constructor default), 1 = pushed later by the bridge; **+0x3A0 P0, +0x3E0 P1, +0x420 P2** (4x4, position row at +0x30: P0.pos +0x3D0, P1.pos +0x410, P2.pos +0x450); +0x460 dirty byte (push needs 1) |
| Framework | rsi inside 0x24DE050 (game object + 0x98) | same offsets as the table in section 4. The old singleton global has no references in this build |
| Step globals | exe + | 0x87ECAA0 current step length (about 110 readers); 0x87ECA90 game time; 0x87ECAAC step counter (an actor stamped with it is not updated twice); 0x87ECAA4 scaled frame time (no readers in plain code); 0x8707630 raw frame time |

Class vtables (IsClass at +0x08):

| Class id | IsClass | Vtable | Snapshot +0x38 | Blend +0x40 | Bridge +0x148 | Per frame +0x150 |
|---|---|---|---|---|---|---|
| 0x2371CC09 Pickable | 0x1AA1C20 | 0x5A3B728 | 0x1A47410 | 0x1A474A0 | 0x1A4F000 | |
| 0x97CA628B Actor | 0x19360C0 | 0x5A2B178 | 0x188AD40 (base, then components +0x30) | 0x188AD90 (base, then components +0x38 with t) | 0x188AF50 (base, then components +0x48) | 0x188AF00 (components +0x80) |
| 0x5921DA17 | 0x193A520 | 0x5A30CA8 | base | base | base | |
| 0x99BA2AA8 | 0x1A0F7E0 | 0x5A378A8 | base | base | 0x19A5C90 | |
| 0xA2E15233 | 0x1A0FA30 | 0x5A37AE8 | base | base | base | |

Base snapshot 0x1A47410 calls 0x1A011B0(holder), which runs 0xC87330 per instance (copies 0x80 bytes from +0x3E0 to +0x3A0). Base blend 0x1A474A0 calls 0x1A012D0(holder), which runs 0xC87390(instance, t) per instance. The blend leaf has a teleport guard: it does not lerp when the squared distance is not below the float at 0x53B2AD4.

registerForBridge 0x1A47550(W, pickable): needs pickable+0x10 bit 0x10 and +0x198 == 0, then sets +0x198 = 1. If the calling thread's entry in the table at 0x8A5CA88 (indexed by thread slot x 8) is not 0xDF567129, or its entry at 0x8A5AA88 is not 0, the pickable goes to the pending list W+0x280 under the lock; otherwise straight into W+0x220. 17 callers: the actor update (0x1A6F2F2 in 0x1A6F210), Pickable setters 0x1A474B0, 0x1A48BE0, 0x1A4CF00, 0x1A4E1C0, 0x1A4E970, 0x1A4F090, 0x1A7F590, 0x1A7F950, 0x1A7FB80, 0x1B71EA0, 0x1B720A0, and 3 in protected code.

Other writers of P2 (they set +0x460 and push): 0xBFAC10, 0xBFEDC0, 0xC4F990 (from 0x2690A70), 0xC67010 (SetTransform, slot 0 to 3, called only from PROTECTED 0xD184BE0), 0xCAC8D0, 0xCAD670, 0xC874B0. Which of them the actor logic uses each step was not found.

### Table rows

| Name | What it does | Address | Signature | Found by | Proven or assumed |
|---|---|---|---|---|---|
| ACTOR_BLEND_CALL | Framework update, after the step loop, every frame: `call 0x1A673F0` with rcx = W, xmm1 = D8 (fw+0xD8), rsi = framework. The call is at match+0x21 = 0x24DE674. **The fix goes here.** Must-have. | 0x24DE653 | `83 BE A8 00 00 00 02 75 1D F6 86 B4 00 00 00 01 74 14 48 8B 0D ?? ?? ?? ?? C5 FA 10 8E D8 00 00 00` | Read the framework update | Proven (static) |
| ACTOR_SNAPSHOT_CALL | Step loop, once per logic step: `call 0x1A67340` with rcx = W (P0 <- P1 <- P2 for every interpolated pickable). The call is at match+0x19 = 0x24DE4FA. | 0x24DE4E1 | `83 BE A8 00 00 00 02 75 15 F6 86 B4 00 00 00 01 74 0C 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ??` | Same | Proven (static) |
| ACTOR_BLEND_APPLY | Function entry: walks W+0x220 and calls virtual +0x40 (blend) with t on each pickable. Call it, do not patch it. | 0x1A673F0 | `41 56 56 57 53 48 83 EC 38 C5 F8 29 74 24 20 48 8B 05 ?? ?? ?? ?? 8B B8 20 02 00 00 48 85 FF 0F 84 ?? ?? ?? ??` | Target of ACTOR_BLEND_CALL | Proven (static) |
| ACTOR_SNAPSHOT_APPLY | Function entry: walks W+0xBF0 and calls virtual +0x38 (snapshot). | 0x1A67340 | `41 56 56 57 53 48 83 EC 28 8B B9 F0 0B 00 00 48 85 FF 0F 84 ?? ?? ?? ??` | Target of ACTOR_SNAPSHOT_CALL | Proven (static) |
| BRIDGE_REGISTER | registerForBridge(W, pickable), function entry. Puts a pickable on this frame's list (or the pending list from other threads). | 0x1A47550 | `56 57 53 48 83 EC 20 F6 42 10 10 74 09 83 BA 98 01 00 00 00 74 08 48 83 C4 20 5B 5F 5E` | Writers of W+0x220 | Proven (static) |
| INSTANCE_BLEND_LEAF | Per instance: P2 = P1, P2.pos = lerp(P0.pos, P1.pos, t), +0x460 = 1, and pushes at once when +0x398 == 0. Function entry. | 0xC87390 | `48 83 EC 48 C5 78 29 4C 24 30 C5 78 29 44 24 20 C5 F8 29 7C 24 10 C5 F8 29 34 24 4C 8D 81 E0 03 00 00 48 8D 91 F0 03 00 00 48 8D 81 00 04 00 00` | Callee chain of the Pickable blend virtual | Proven (static) |
| INSTANCE_SNAPSHOT_LEAF | Per instance: copies P1, P2 down to P0, P1. Function entry. | 0xC87330 | `C5 FC 10 81 E0 03 00 00 C5 FC 11 81 A0 03 00 00 C5 F8 28 81 00 04 00 00 C5 F8 29 81 C0 03 00 00` | Callee chain of the Pickable snapshot virtual | Proven (static) |
| INSTANCE_PUSH | Writes the instance's world matrix (from P2 and the parent, built by 0xC851B0) into the Snowdrop entity's transform component and marks it changed (0x3279500). Needs +0x460 == 1 and +0x284 >= 2. Function entry. **This is where a drawn transform reaches the renderer.** | 0xC85E20 | `41 56 56 57 53 48 81 EC 78 01 00 00 40 B6 01 80 B9 60 04 00 00 01 0F 85 ?? ?? ?? ?? 8B 81 84 02 00 00 83 F8 02 0F 8C ?? ?? ?? ??` | Callee of the blend leaf | Proven (static) |
| BRIDGE_UPDATE | Bridge job body (64 jobs per frame): per listed pickable virtual +0x148, then the holder's instances (0x1A01060, 0xC87280). Function entry. | 0x1A678D0 | `41 57 41 56 56 57 53 48 83 EC 20 89 D7 48 89 CE 48 8B 1D ?? ?? ?? ?? 8B 81 3C 09 00 00` | Asserts naming the list | Proven (static) |
| BRIDGE_PREPARE | Moves pending registrations into W+0x220 and makes the bridge jobs (W, 64). Function entry. Runs after the framework update, so after the blend. | 0x1A67620 | `41 57 41 56 41 54 56 57 53 48 83 EC 28 89 D6 48 89 CF 48 8D 99 98 02 00 00 48 89 D9 E8 ?? ?? ?? ??` | Same | Proven (static) |
| BRIDGE_CLEAR | Clears W+0x220 and every listed pickable's +0x198. Function entry. End of the frame's hand-off. | 0x1A67A50 | `41 57 41 56 56 57 53 48 83 EC 20 48 8B 3D ?? ?? ?? ?? 8B 9F 20 02 00 00` | Same | Proven (static) |
| GAMEFRAME_JOB_ORDER | In job 0x43EAAE0: the game frame call, then `0x1A67620(W, 0x40)`. Shows the order "framework update, then bridge". | 0x43EAB31 | `E8 ?? ?? ?? ?? 48 89 F1 BA 40 00 00 00 E8 ?? ?? ?? ??` | Callers of the game frame | Proven (static) |
| GAMEFRAME_CALLS_FRAMEWORK | In the game frame 0x2683CB0: loads the framework (game+0x98) and calls its update. | 0x2683E36 | `48 8B 8E 98 00 00 00 83 BE B0 00 00 00 00 0F 9F C2 E8 ?? ?? ?? ??` | Callers of the framework update | Proven (static) |

The signatures for function entries start at the function's first byte. None of these functions is protected; hook the call sites or call the functions, do not patch inside them.

### 1/60 and 60.0 in plain code (109 referencing functions, list in constrefs.txt on RigB)

| Function | What it does with it | Matters for the hitch? |
|---|---|---|
| 0x24DE720 scheduler | the only accumulator loop | yes, known |
| 0x18ED870 | velocity = position delta x 60 (assumes each call is 1/60 s) | speed error when the step is not 1/60 (1.2 times at 1/72) |
| 0x1A74B80, 0x1A737B0 | timeline: t += rate x dt, frame = round(t x 60) | scripted motion is quantised to 60 frames a second; not a 6-frame cadence by itself |
| 0x18AA160, 0x18AA1F0 | animation event window, frame = round(t x 60) | events only |
| 0x1A7BC50, 0x1A7E710, 0x1A7B110 | clip lengths in frames | no |
| 0x35C5C90 (Snowdrop) | sub-steps n = min(5, floor(dt x 60)), else one step of dt; no accumulator | no |
| 0xC2F150 | smoothing 1 - (1 - a)^(dt x 60), correct for any dt | no |
| 0xC70FA0, 0xC71220, 0xC8A950, 0xCA4120, 0xCA6230, 0xCB3C00, 0xCC14B0 | bridge fade timers on the raw frame time | no |

Protected code was not covered.

### Not found

| Item | State |
|---|---|
| A second fixed 60 Hz accumulator outside the scheduler | None in plain code. Protected code not read. |
| What explains the 12 Hz double step with one forced 1/72 step per frame | Not found. Probe P2 in FABLE_ANIM_CLOCK.md decides between "the logic's own position is uneven" and "something rewrites P2 after the blend". |
| Which setter the actor logic uses to write P2 each step | Not found (protected caller or virtual). |
| Who fills W+0xBF0 (the interpolated pickables list) | Not found in plain code. |
| Whether registrations from the actor update go straight to W+0x220 or to the pending list | Depends on the thread check in 0x1A47550. If pending, they reach the list after the blend has run. Probe P1 decides. |
| Why the render shows the transform one frame late | Not traced: whether the render reads the entity transforms before job 0x43EAAE0 writes them, or through a double buffer behind `*(exe+0x87442D8)`. Probe P3. |
| Readers of framework fields through a global, readers of 0x87ECAA4 | None found. |

## Not found or not verified, in one list

| Item | State |
|---|---|
| Anything at run time | Nothing in this map was checked in a running game by the reversing passes. All "proven" rows are static. Live results are in RE_NOTES.md. |
| Section 8 (gameplay state, UI pass) | Static only. Which state the intro video and cutscenes use, the UI skip per eye, and the UI target format need the probes listed in section 8. |
| Step mode during play | Default is fixed 1/60 with accumulator. Whether it changes at run time is unknown. |
| Engine stereo path works in this build | Unknown. First test. |
| Gameplay plane distance | Not found. Guess: plane z = 0, distance = UbiArt camera z. |
| Which matrix is at camera record +0x40 and +0x80 | Assumed. |
| Which of GAMECAM_BUILD_A / B is the gameplay camera | Assumed A. |
| Each projection reader sorted drawing or culling | Only the main ones. The 18 callers of 0x1BBF480 are assumed culling. |
| Playfield bend: camera or screen warp | Not determined. |
| SSR and RT specular globals | Hidden in protected callbacks. |
| Film grain, lens distortion menu settings | Do not exist as engine settings. |
| Does the game menu drive the engine settings | Assumed. |
| Settings file location | Not located. |
| Gameplay pause on focus loss | Not traced. |
| Window and desktop size checks | Not traced. |
| Command line options under Steam and Denuvo | Not tested. |
