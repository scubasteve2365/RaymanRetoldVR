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

## Not found or not verified, in one list

| Item | State |
|---|---|
| Anything at run time | Nothing checked in a running game. All "proven" rows are static. |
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
