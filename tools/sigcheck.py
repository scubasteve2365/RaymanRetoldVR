#!/usr/bin/env python3
"""Signature check for Rayman Legends Retold VR (HOOK_MAP.md).

Loads the game exe, scans every executable section (picked by section
flags, not by name) and prints how many times each signature matches.
Every row must show exactly 1.

Usage:
    py -3.12 tools\\sigcheck.py [path to RaymanLegendsRetold_steam.exe]

Two kinds of rows:
  SIG  a byte pattern, ?? is a wildcard (displacements and call targets).
  STR  a text string that must exist once in the data sections and be
       referenced by exactly one "lea reg, [rip+x]" in the code.

Read only. Needs only the Python standard library.
"""
import hashlib
import mmap
import struct
import sys

DEFAULT_EXE = r"E:\SteamLibrary\steamapps\common\Rayman Legends Retold\RaymanLegendsRetold_steam.exe"

IMAGE_SCN_CNT_CODE = 0x00000020
IMAGE_SCN_MEM_EXECUTE = 0x20000000

# name, pattern. Addresses in HOOK_MAP.md are for build 26720422.
SIGS = [
    # --- frame limiter and VSync (application main loop) ---
    ("LIMIT_REQUEST",
     "C5 FA 10 15 ?? ?? ?? ?? C5 FA 10 0D ?? ?? ?? ?? 48 8B 06 C6 44 24 20 00 48 89 F1 41 B1 01 FF 50 48"),
    ("LIMIT_GAME_60_WRITE",
     "C7 05 ?? ?? ?? ?? 00 00 70 42 C7 05 ?? ?? ?? ?? 00 00 70 42 C6 05 ?? ?? ?? ?? 00"),
    ("LIMIT_WAIT",
     "C5 FA 10 86 B0 04 00 00 C5 F0 57 C9 C5 F8 2E C1 76 44 C5 FA 10 0D ?? ?? ?? ?? C5 F8 2E C8 76 36"),
    ("LIMIT_SET_VFUNC",
     "0F B6 91 A5 04 00 00 39 D0 72 19 77 08 C5 F2 5F 89 A8 04 00 00 C5 FA 11 89 A8 04 00 00"),
    ("LIMIT_OFF_FLAG",
     "80 3D ?? ?? ?? ?? 00 0F B6 05 ?? ?? ?? ?? B9 01 00 00 00 0F 44 C8 88 8E A4 04 00 00 88 86 A5 04 00 00"),
    ("VSYNC_READ",
     "C5 FA 10 8E B0 04 00 00 31 C0 80 BE A4 04 00 00 00 75 06 8B 05 ?? ?? ?? ??"),
    ("FRAME_CALL_AND_FOCUS_SLEEP",
     "48 89 F1 E8 ?? ?? ?? ?? 89 C3 84 C0 0F 84 ?? ?? ?? ?? 80 BE 4A 06 00 00 00 75 1C 80 BE 4B 06 00 00 01 75 13 "
     "80 BE 4D 06 00 00 00 75 0A B9 5A 00 00 00 E8 ?? ?? ?? ??"),
    # --- gameplay tick (UbiArt framework inside the exe) ---
    ("TICK_STEP_SCHEDULER",
     "8B B1 C0 00 00 00 C5 FA 10 3D ?? ?? ?? ?? C5 C2 59 05 ?? ?? ?? ?? 31 C0 C5 F8 2F F0 76 17 C5 CA 5E 05 ?? ?? ?? ??"),
    ("TICK_STEP_SCHEDULER_2",
     "C7 81 CC 00 00 00 89 88 88 3C C5 CA 5E 05 ?? ?? ?? ??"),
    ("TICK_UPDATE_CALLS_SCHEDULER",
     "48 89 F1 E8 ?? ?? ?? ?? C5 FA 10 86 C8 00 00 00 C5 FA 11 05 ?? ?? ?? ?? 85 FF"),
    ("TICK_INTERPOLATION_CHECK",
     "83 BE A8 00 00 00 02 75 34 F6 86 B4 00 00 00 01 74 2B 48 8B 05 ?? ?? ?? ?? 48 8B 40 08"),
    # --- camera record and projection ---
    ("CAM_SET_TRANSFORM",
     "C5 F8 28 02 C5 F8 C2 01 04 C4 E2 79 0E C0 75 3A C5 F8 28 42 10"),
    ("CAM_SET_FOV",
     "C5 FA 10 81 00 01 00 00 C5 F8 2E C1 75 02 7B 12"),
    ("CAM_SET_ASPECT",
     "C5 FA 10 81 04 01 00 00 C5 F8 2E C1 75 02 7B 12"),
    ("CAM_SET_NEAR_FAR",
     "C5 FA 10 81 F8 00 00 00 C5 F8 2E C1 75 13 7A 11 C5 FA 10 81 FC 00 00 00 C5 F8 2E C2"),
    ("CAM_SET_PROJ_OFFSET",
     "C5 FB 10 89 08 01 00 00 C5 FB 10 02 C5 F0 C2 C8 04 C5 F0 C6 C9 50 C4 E2 79 0F C9 74 1F"),
    ("PROJ_BUILD",
     "C5 FA 10 86 00 01 00 00 C5 FA 59 05 ?? ?? ?? ?? E8 ?? ?? ?? ??"),
    ("VIEWDATA_BUILD",
     "E8 ?? ?? ?? ?? C4 C1 78 28 06 C5 F8 29 06 C4 C1 78 28 46 10 C5 F8 29 46 10 C4 C1 78 28 46 20 C5 F8 29 46 20 "
     "C4 C1 78 28 46 30"),
    ("CAM_COMPONENT_APPLY",
     "C5 FA 10 89 B8 02 00 00 48 8D 7C 24 20 48 89 F9 E8 ?? ?? ?? ?? C5 FA 10 8B BC 02 00 00 48 89 F9"),
    ("GAMECAM_BUILD_A",
     "48 89 F1 48 89 DA E8 ?? ?? ?? ?? 48 89 F1 C5 78 29 C9 E8 ?? ?? ?? ??"),
    ("GAMECAM_BUILD_B",
     "48 8D 54 24 30 48 89 F1 E8 ?? ?? ?? ?? 48 89 F1 C5 78 29 C1 E8 ?? ?? ?? ??"),
    ("ASPECT_16_9_READ",
     "C4 E2 79 18 25 ?? ?? ?? ?? C5 C8 57 E4 C5 F8 2E 0D ?? ?? ?? ?? 0F 86 ?? ?? ?? ?? C5 FA 16 C4 C4 E2 49 99 05 "
     "?? ?? ?? ??"),
    # --- per-eye view setup (the engine's own stereo 3D path) ---
    ("EYE_SETUP_CALL",
     "4D 8B 47 10 4C 89 F9 48 89 F2 41 89 D9 E8 ?? ?? ?? ?? 4A 8D 0C 37 48 81 C1 60 60 03 00"),
    ("EYE_SETUP_BODY",
     "C5 FA 10 0D ?? ?? ?? ?? C5 FA 10 15 ?? ?? ?? ?? C5 F2 59 C2 C5 F2 5E 0D ?? ?? ?? ?? C5 F2 59 F2 83 FF 02"),
    ("EYE_SETUP_MODE",
     "C5 FA 5E F1 8B 93 F8 19 00 00 83 FA 03 74 14 83 FA 02 75 1C"),
    ("EYE_COUNT",
     "31 C0 41 83 BF F8 19 00 00 00 49 8D 8F 30 02 00 00 48 89 4C 24 70"),
    ("STEREO_MODE_READ",
     "8B 84 24 08 01 00 00 83 F8 05 75 0D 8B 05 ?? ?? ?? ?? 89 84 24 08 01 00 00 83 F8 06"),
    # --- render path ---
    ("DXGI_PRESENT_CALL",
     "41 09 C0 48 8B 01 89 DA FF 50 40 85 C0 40 0F 94 C5 8B 05 ?? ?? ?? ??"),
    ("DXGI_PRESENT_INTERVAL",
     "8B 5E 0C 83 7E 60 00 74 31 48 83 7E 78 00 74 2A 4C 8B 35 ?? ?? ?? ??"),
    ("CREATE_SWAPCHAIN",
     "C5 FB 10 83 7C 01 00 00 C5 FB 10 8B 6C 01 00 00 C5 F0 16 C0 C5 F8 11 44 24 48 48 8D 0D ?? ?? ?? ?? 31 D2 "
     "E8 ?? ?? ?? ?? 48 8B 44 24 28"),
    # --- lens distortion pass ---
    ("LENS_DISTORTION_MASK_FULL",
     "48 89 44 24 40 48 C7 44 24 48 01 00 00 00 C7 44 24 58 00 10 10 32 4C 8D 05 ?? ?? ?? ?? 48 8D 4C 24 60 "
     "48 8D 54 24 40 45 31 C9"),
    # --- gameplay state, per-eye render job and UI passes (UI pass, 2026-12-04) ---
    ("GPSTATE_MAP_GETTER",
     "48 8B 05 ?? ?? ?? ?? 48 8B 80 A8 00 00 00 C3"),
    ("GPSTATE_IS_CURRENT",
     "E8 ?? ?? ?? ?? 48 89 C1 44 8B 05 ?? ?? ?? ?? 48 BA 19 7C 4A 7F B9 79 37 9E 49 0F AF D0 48 89 D0 48 C1 E8 20 31 D0 44 8B 49 0C 46 8D 14 4D FF FF FF FF 31 D2 41 F7 F2 48 8B 01 4B 8D 0C 49 48 8D 0C C8 4E 8D 0C 89 41 8B 14 91 4C 8D 0C 52 46 3B 04 C8 74 10 0F 1F 00 8B 14 91 4C 8D 0C 52 46 3B 04 C8 75 F3 48 63 CA 48 8D 0C 49 48 8B 44 C8 08 8B 40 28 3B 46 08 0F 94 C3"),
    ("GPSTATE_IN_LIST",
     "E8 ?? ?? ?? ?? 48 89 C1 44 8B 05 ?? ?? ?? ?? 48 BA 19 7C 4A 7F B9 79 37 9E 49 0F AF D0 48 89 D0 48 C1 E8 20 31 D0 44 8B 49 0C 46 8D 14 4D FF FF FF FF 31 D2 41 F7 F2 48 8B 01 4B 8D 0C 49 48 8D 0C C8 4E 8D 0C 89 41 8B 14 91 4C 8D 0C 52 46 3B 04 C8 74 10 0F 1F 00 8B 14 91 4C 8D 0C 52 46 3B 04 C8 75 F3 48 63 CA 48 8D 0C 49 48 8B 4C C8 08 8B 41 18 48 85 C0 74 1F 48 8B 49 10 8B 56 08"),
    ("GPSTATE_IS_DEFAULT",
     "E8 ?? ?? ?? ?? 8B 40 08 3B 05 ?? ?? ?? ?? 0F 94 C0 48 83 C4 28 C3"),
    ("WEBM_UPDATE_FRAME",
     "80 BE A2 01 00 00 01 0F 85 ?? ?? ?? ?? 31 ED 83 BE 14 01 00 00 FF 74 32"),
    ("EYE_RENDER_JOB_CALLS",
     "83 BE F8 19 00 00 00 4C 8B B4 24 80 00 00 00 74 34 C7 86 F0 1A 00 00 01 00 00 00 C7 87 E0 B5 04 00 01 00 00 00 49 8B 06 4C 89 F1 48 89 F2 FF 50 08"),
    ("UI_ONDRAWUI_PASS_SETUP",
     "41 0F B6 86 B1 01 00 00 8B 84 83 C4 FC 00 00 48 8B 8B B0 FC 00 00 48 69 C0 D0 B6 04 00 48 8D 14 01 48 63 84 01 E0 B5 04 00 48 69 C0 70 75 00 00 4C 8D 04 10 49 81 C0 C0 75 03 00 48 8D 15 ?? ?? ?? ?? 4C 89 F9 41 B1 01"),
    ("UI_ONDRAWUI_ENTRY_AREA",
     "48 89 D9 31 D2 E8 ?? ?? ?? ?? 44 8B B7 70 03 00 00 4D 85 F6 74 2C"),
    ("UI_NORMAL_DRAW_CALL",
     "48 8B 87 A0 04 00 00 48 85 C0 74 24 48 8D 97 60 04 00 00 48 89 5C 24 70 48 8D 4C 24 70 48 89 4C 24 40 48 8B 8F A8 04 00 00 4C 8D 44 24 40 FF D0 48 8D B6 C8 1A 00 00 8B 05 ?? ?? ?? ?? 65 48 8B 0C 25 58 00 00 00"),
    ("UI_FOREGROUND_DRAW_CALL",
     "48 8B 87 F0 04 00 00 48 85 C0 74 27 48 89 5C 24 70 48 8D 4C 24 70 48 89 4C 24 40 48 8B 8F F8 04 00 00 48 81 C7 B0 04 00 00 4C 8D 44 24 40 48 89 FA FF D0 4D 85 ED 48 8B 74 24 60 74 40"),
    ("SB_ONDRAWUI_BODY",
     "8B 84 87 C4 FC 00 00 48 8B 8F B0 FC 00 00 48 69 C0 D0 B6 04 00 48 01 C1 48 81 C1 78 45 03 00 E8 ?? ?? ?? ?? 44 8B 63 10 41 83 FC FF"),
    ("SB_ONDRAWUI_DRAWER_CALL",
     "31 C9 F3 41 0F BC CC 41 BD FE FF FF FF 41 D3 C5 48 8B 4C CB 18 48 8B 01 48 89 FA 49 89 F0 FF 90 80 00 00 00 45 21 EC"),
    ("UI_RENDER_LATE_CALL",
     "F6 D3 4C 8B 8C 24 70 0A 00 00 4C 8D 84 24 78 0D 00 00 80 E3 01 88 5C 24 28 48 8B 84 24 90 00 00 00 48 89 44 24 20 48 8B 8C 24 88 00 00 00 48 89 FA"),
    ("TONEMAP_COMPOSITE_CALL",
     "48 8D 94 24 78 02 00 00 4C 8D 84 24 70 0A 00 00 48 8B 8C 24 40 01 00 00 E8 ?? ?? ?? ?? 48 8B 84 24 C0 00 00 00"),
    ("TONEMAP_UI_SEPARATED",
     "48 83 BC 24 50 01 00 00 00 4C 8B BC 24 F0 05 00 00 74 13 49 8B 4F 18 48 8D 15 ?? ?? ?? ?? 45 31 C0"),
    ("FG_PROVIDER_RTT_GET",
     "49 8B 8F 70 35 03 00 48 85 C9 0F 84 ?? ?? ?? ?? 48 8B 01 48 8D 94 24 E0 03 00 00 FF 90 88 00 00 00 4C 8B B4 24 E0 03 00 00"),
    ("FG_PROVIDER_ASSIGN",
     "48 8B 86 A8 5B 00 00 48 8B 8F 70 35 03 00 48 39 C8 74 1A 48 89 87 70 35 03 00 48 85 C0 74 04 F0 FF 40 08"),
    ("UI_RENDERUI_GET_TARGET",
     "49 8B 4E 08 C6 44 24 20 00 48 8D 54 24 60 4C 8D 84 24 B0 00 00 00 41 B1 01 C5 F8 77 E8 ?? ?? ?? ??"),
    ("UI_RENDERUI_DELEGATE_LOOP",
     "4D 8B 7E 08 49 8B 87 60 01 00 00 48 85 C0 74 72 8B 40 F0"),
    ("UI_TARGET_SELECT",
     "41 0F B6 87 6E 46 03 00 34 01 0A 84 24 B0 00 00 00 0F 84 ?? ?? ?? ?? 49 83 BF 40 01 00 00 00 0F 84 ?? ?? ?? ??"),
    ("UI_TARGET_EYE_OUTPUT",
     "49 8D 97 30 01 00 00 48 89 F9 E8 ?? ?? ?? ?? 41 83 BF E0 B5 04 00 00 0F 84 ?? ?? ?? ??"),
    # --- 16:9 picture lock: viewport aspect preset, camera view rect (aspect pass, 2026-12-06) ---
    ("VIEWPORT_ASPECT_APPLY",
     "56 57 53 48 83 EC 30 48 8B 41 40 48 8B B0 90 00 00 00 48 85 F6 0F 84 ?? ?? ?? ??"),
    ("VIEWPORT_ASPECT_ENUM_TEST",
     "83 79 0C 00 74 4B 48 83 C1 0C E8 ?? ?? ?? ?? C5 FA 7E 46 20 C5 FA 7E 4E 28 C5 F1 FA C0 C5 F8 5B C8 C5 FA 16 D1"),
    ("VIEWPORT_ASPECT_LETTERBOX",
     "C5 F8 2E D1 0F 86 ?? ?? ?? ?? C5 F9 7E C1 0F AF 48 0C 49 89 C0 89 C8 99 41 F7 78 08"),
    ("VIEWPORT_ASPECT_SET",
     "56 48 83 EC 40 39 51 0C 74 54 89 51 0C 48 89 CE"),
    ("ASPECT_PRESET_GET",
     "48 63 01 48 8D 04 40 48 8D 0D ?? ?? ?? ?? 48 8D 04 C1 C3"),
    ("VIEWPORT_MSG_REAPPLY",
     "48 8B 89 88 01 00 00 31 C0 41 81 F8 E3 EA 00 00 7F 28 41 81 F8 88 EA 00 00 0F 84 ?? ?? ?? ?? 41 81 F8 E3 EA 00 00 0F 85 ?? ?? ?? ??"),
    ("VIEWPORT_RECT_TO_CAMERA",
     "48 8B 8E F8 00 00 00 C5 C1 14 D6 C5 F9 29 54 24 50 C5 F1 6C C0 C5 F9 7F 44 24 30 48 8D 54 24 30 4C 8D 44 24 50 E8 ?? ?? ?? ?? C6 86 00 01 00 00 01"),
    ("VIEWPORT_CALLBACKS_DISPATCH",
     "48 8B 8E F0 00 00 00 48 8B 96 F8 00 00 00 E8 ?? ?? ?? ?? C5 F8 28 74 24 60"),
    ("CAM_SET_VIEWRECT",
     "56 57 53 48 83 EC 20 48 89 D6 48 89 CF 48 8D 99 F0 03 00 00 48 89 D9 E8 ?? ?? ?? ?? C5 F8 10 06 C5 F8 11 87 64 02 00 00 C5 F8 10 06"),
    ("CAM_SET_VIEWRECT2",
     "41 56 56 57 53 48 83 EC 28 4C 89 C6 48 89 D7 48 89 CB 4C 8D B1 F0 03 00 00 4C 89 F1 E8 ?? ?? ?? ?? C5 F8 10 07 C5 F8 11 83 64 02 00 00 C5 F8 10 06"),
    ("CAM_SET_SIZE",
     "56 57 53 48 83 EC 20 48 89 D6 48 89 CF 48 8D 99 F0 03 00 00 48 89 D9 E8 ?? ?? ?? ?? 8B 06 89 87 84 02 00 00 8B 46 04"),
    ("GCLIENT_UPDATEVIEW_CALL",
     "48 89 D9 48 89 FA 49 89 F0 E8 ?? ?? ?? ?? 48 89 F9 48 89 F2"),
    ("GCLIENT_ASPECT_FROM_RECT",
     "8B 86 70 02 00 00 2B 86 68 02 00 00 7E 24 8B 8E 6C 02 00 00 2B 8E 64 02 00 00 C5 F2 2A C1 C5 F2 2A C8 C5 FA 5E C9 48 8B 0D ?? ?? ?? ??"),
    ("BORDERS_DRAW_GATE",
     "80 B9 88 00 00 00 01 0F 85 ?? ?? ?? ?? 48 89 CE 48 83 B9 80 00 00 00 00 0F 84 ?? ?? ?? ?? 48 89 D7 E8 ?? ?? ?? ?? C5 FA 7E 70 4C"),
    ("BORDERS_READ_RECT",
     "C5 FA 7E 70 4C 8B 87 64 02 00 00 44 8B AF 68 02 00 00 8B 9F 6C 02 00 00 8B AF 70 02 00 00 C4 C1 79 7E F7"),
    ("EYE_SIZE_FROM_RECT",
     "48 8B 4E 10 C5 FA 7E 81 6C 02 00 00 C5 FA 7E 89 64 02 00 00 C5 F9 FA C1 80 BE D0 5B 00 00 00 74 26"),
    ("EYE_RECT_STEREO",
     "48 8B 86 64 02 00 00 48 89 44 24 50 48 8B 44 24 38 48 89 44 24 58 48 8D 54 24 50 48 89 F1 E8 ?? ?? ?? ?? 48 8D 8C 24 90 00 00 00"),
    ("VIEW_UPDATE_SET_SIZE",
     "48 8B 7E 10 48 8B 0D ?? ?? ?? ?? 48 8D 5C 24 50 48 89 DA E8 ?? ?? ?? ?? 48 89 F9 48 89 DA E8 ?? ?? ?? ??"),
    ("VIEW_SIZE_OVERRIDE_READ",
     "44 8B A6 DC 1A 00 00 8B 8E E0 1A 00 00 44 89 E2 09 CA 4C 89 6C 24 78 0F 84 ?? ?? ?? ??"),
]

# name, text. One lea reference in code each.
STRS = [
    ("STR_RC_PRESENT", "virtual void MR_DX12_RenderContext::Present()"),
    ("STR_DXGI_PRESENT", "virtual void MR_DXGI_SwapChain::Present(uint)"),
    ("STR_CREATE_SWAPCHAIN", "MGW_WindowThreadPC::CreateSwapChain"),
    ("STR_DLSS_UPSCALE",
     "bool Gfx_DLSS::UpscaleInternal(Gfx_View *, const MR_TempPixelStorage &, const MR_TempPixelStorage &)"),
    ("STR_LENS_MASK_FULL", "void Gfx_DistortionMask::RenderFullLensDistortionMask(Gfx_View *)"),
    ("STR_LENS_MASK_CREATE", "void Gfx_DistortionMask::CreateLensDistortionMask(Gfx_View *)"),
    ("STR_ENV_LENS_DISTORTION", "Env_LensDistortionEnabled"),
    ("STR_UBIART_FRAMEWORK", "virtual ITF::ApplicationFramework_SnowDrop::display"),
    ("STR_STEREO_SAVE_TEX", "void Gfx_View::SaveStereoTex()"),
    # graphics settings, by the label each setting is registered with
    ("SET_VSYNC", "VSync"),
    ("SET_FRAME_LIMIT_ON", "Frame Rate Limit"),
    ("SET_FRAME_LIMIT_VALUE", "Custom Frame Rate"),
    ("SET_UPSCALER", "Upscaling Type"),
    ("SET_UPSCALER_QUALITY", "Upscaling Quality"),
    ("SET_UPSCALER_MODE", "Upscaling Mode"),
    ("SET_FRAMEGEN", "Frame Generator Type"),
    ("SET_FRAMEGEN_MODE", "Frame Generation Mode"),
    ("SET_REFLEX", "Nvidia Reflex"),
    ("SET_RAY_RECONSTRUCTION", "Ray Reconstruction"),
    ("SET_REFLECTION_PROBES", "Reflection Probes"),
    ("SET_RT_SPECULAR", "Specular Quality"),
    ("SET_AO", "Ambient Occlusion Quality"),
    ("SET_SSR", "Screen-Space Reflections"),
    ("SET_MOTION_BLUR", "Motion Blur"),
    ("SET_CHROMATIC_ABERRATION", "chromatic aberration"),
    ("SET_BLOOM", "Bloom Mode"),
    ("SET_VIGNETTE", "vignette"),
    ("SET_DOF", "Depth of Field"),
    ("SET_CONTACT_SHADOWS", "Contact Shadows"),
    ("SET_STEREO3D", "Stereo3D"),
    ("SET_STEREO_EYE_DIST", "Eye distance(m)"),
    ("SET_STEREO_SCREEN_SIZE", "Screen size(m)"),
    # --- gameplay state, UI passes, video (UI pass, 2026-12-04) ---
    ("STR_GPSTATE_COMPONENT_FIELD",
     "myCurrentStateEnum"),
    ("STR_GPSTATE_LIST_ANCHOR",
     "GameManager_Pause"),
    ("STR_UI_ONDRAWUI",
     "void Gfx_UINodeRenderer::Internal::OnDrawUI(Gfx_View *, Gfx_Resource *)"),
    ("STR_UI_ADDVIEW",
     "Gfx_UINodeRenderer::AddView"),
    ("STR_UI_FOREGROUND",
     "UI Foreground"),
    ("STR_SB_ONDRAWUI",
     "SB::OnDrawUI"),
    ("STR_UI_RENDERUI",
     "void Gfx_ViewHelper::RenderUI()"),
    ("STR_UI_EARLY",
     "void Gfx_ViewHelper::RenderUIEarly()"),
    ("STR_UI_RENDER_LATE",
     "void Gfx_PostEffectUI::RenderLate(Gfx_View *, Gfx_PostEffectUIResources &, MR_Texture *, const Gfx_PostEffectBloom &, bool)"),
    ("STR_UI_SCENE_TO_UI_UPSCALE",
     "Gfx_PostEffect::Scene to UI upscale"),
    ("STR_UI_SEPARATED_OUTPUT",
     "UI Separated Output"),
    ("STR_DLSSG_SEPARATED_UI",
     "dlss-fg/separated ui"),
    ("STR_WEBM_UPDATE_FRAME",
     "void Gfx_WebmMovieImpl::UpdateFrameTexture()"),
    ("STR_BORDERS_MODULE", "SB.AspectRatioBorders"),
    ("STR_BORDERS_DESC", "Fills non-16:9 screen borders with a pattern"),
    ("STR_ASPECT_ENUM", "FreeAspect, _16_9, _16_10, _21_9, _32_9, _2_35_1, _2_39_1, _4_3, _5_4, _3_2, _1_1"),
    ("STR_GCLIENT_CONNECT",
     "GClient_RenderCallback::ConnectToView Wait for rendering done before attaching to draw callbacks"),
]


def sections(m):
    e_lfanew = struct.unpack_from("<I", m, 0x3C)[0]
    nsec = struct.unpack_from("<H", m, e_lfanew + 6)[0]
    optsize = struct.unpack_from("<H", m, e_lfanew + 20)[0]
    off = e_lfanew + 24 + optsize
    out = []
    for i in range(nsec):
        s = off + i * 40
        name = m[s:s + 8].rstrip(b"\0").decode("latin1")
        vsize, va, rsize, raw = struct.unpack_from("<IIII", m, s + 8)
        flags = struct.unpack_from("<I", m, s + 36)[0]
        out.append((name, va, vsize, raw, rsize, flags))
    return out


def is_code(flags):
    return bool(flags & (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_CNT_CODE))


def scan_sig(m, secs, pattern):
    toks = pattern.split()
    best = (0, 0)
    i = 0
    while i < len(toks):
        if toks[i] != "??":
            j = i
            while j < len(toks) and toks[j] != "??":
                j += 1
            if j - i > best[1] - best[0]:
                best = (i, j)
            i = j
        else:
            i += 1
    lit = bytes(int(t, 16) for t in toks[best[0]:best[1]])
    fixed = [(k, int(t, 16)) for k, t in enumerate(toks) if t != "??"]
    hits = []
    for name, va, vsize, raw, rsize, flags in secs:
        if not is_code(flags) or rsize == 0:
            continue
        pos = raw
        end = raw + rsize
        while True:
            p = m.find(lit, pos, end)
            if p < 0:
                break
            s0 = p - best[0]
            if s0 >= raw and s0 + len(toks) <= end:
                if all(m[s0 + k] == v for k, v in fixed):
                    hits.append(va + s0 - raw)
            pos = p + 1
    return hits


def find_strings(m, secs, text):
    pat = text.encode("latin1") + b"\0"
    out = []
    for name, va, vsize, raw, rsize, flags in secs:
        if is_code(flags) or rsize == 0:
            continue
        pos = raw
        while True:
            p = m.find(pat, pos, raw + rsize)
            if p < 0:
                break
            out.append(va + p - raw)
            pos = p + 1
    return out


def collect_lea_refs(m, secs, targets):
    """Every 'lea r64, [rip+disp32]' in code whose target is in targets."""
    want = set(targets)
    refs = {t: [] for t in want}
    if not want:
        return refs
    lo, hi = min(want), max(want)
    modrms = {0x05, 0x0D, 0x15, 0x1D, 0x25, 0x2D, 0x35, 0x3D}
    for name, va, vsize, raw, rsize, flags in secs:
        if not is_code(flags) or rsize == 0:
            continue
        end = raw + rsize
        pos = raw
        while True:
            p = m.find(b"\x8D", pos, end - 5)
            if p < 0:
                break
            pos = p + 1
            if p < raw + 1:
                continue
            if m[p + 1] not in modrms or m[p - 1] not in (0x48, 0x4C):
                continue
            disp = struct.unpack_from("<i", m, p + 2)[0]
            tgt = va + (p - raw) + 6 + disp
            if lo <= tgt <= hi and tgt in want:
                refs[tgt].append(va + (p - 1) - raw)
    return refs


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_EXE
    with open(path, "rb") as f:
        m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        h = hashlib.sha256()
        for off in range(0, len(m), 1 << 24):
            h.update(m[off:off + (1 << 24)])
        secs = sections(m)
        print("exe     %s" % path)
        print("size    %d" % len(m))
        print("sha256  %s" % h.hexdigest())
        code = [s for s in secs if is_code(s[5]) and s[4]]
        print("code sections by flags: %s" % ", ".join("%s(%d MB)" % (s[0], s[4] >> 20) for s in code))
        print()
        bad = 0
        print("%-30s %7s  %s" % ("signature", "matches", "address (exe+)"))
        for name, pat in SIGS:
            hits = scan_sig(m, secs, pat)
            if len(hits) != 1:
                bad += 1
            print("%-30s %7d  %s" % (name, len(hits), " ".join("%X" % x for x in hits[:6])))
        str_addrs = {}
        for name, text in STRS:
            str_addrs[name] = find_strings(m, secs, text)
        refs = collect_lea_refs(m, secs, [a for v in str_addrs.values() for a in v])
        print()
        print("%-30s %7s  %s" % ("string anchor", "matches", "code reference (exe+)"))
        for name, text in STRS:
            r = [x for a in str_addrs[name] for x in refs.get(a, [])]
            if len(r) != 1:
                bad += 1
            print("%-30s %7d  %s" % (name, len(r), " ".join("%X" % x for x in r[:6])))
        print()
        total = len(SIGS) + len(STRS)
        print("RESULT: %d of %d rows match exactly once%s" % (total - bad, total, "" if not bad else "  <-- FAIL"))
        return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
