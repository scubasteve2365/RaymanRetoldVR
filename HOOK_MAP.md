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
