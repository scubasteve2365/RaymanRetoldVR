// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
#pragma once
#include <cstdint>
// The game's HUD on its own room-fixed panel: the left eye's UI drawers draw into our texture, the right eye's are skipped.
void HudInstallHooks(void* device, void* commandList);  // from capture.cpp's setup, with its throwaway device and list
void HudSetMode(int mode);   // 0 off (HUD hidden or in the eyes as before), 1 HUD on the panel in play
int HudMode();
void HudProbe(int drawerCalls);  // log the render target bound at the next n drawer calls
// Around each UI drawer call: HudEnter returns 0 skip, 1 draw as the game does, 2 draw redirected. Always call HudLeave.
int HudEnter(int eye, bool inPlay, const char* which);
void HudLeave(int how, const char* which);
void HudSeq(int frames);  // probe: log every render target bind and its draws for n frames
bool HudFresh();  // the HUD texture was drawn in the last two frames
void HudClearAlpha(float a);   // lab: alpha the HUD texture is cleared to each frame (1, as the game's own UI target)
void HudConvertMode(int on);    // lab: 0 copies the HUD to the panel as it is, 1 turns the game's see-through alpha into coverage
// Draws src (the HUD texture, RENDER_TARGET) into the panel's swapchain image dst (RENDER_TARGET, half size), alpha = 1 - alpha.
bool HudConvert(void* list, void* src, void* dst, int imageIndex, int w, int h, int fmt);
void* HudLastTex(int* w, int* h, int* fmt);  // the HUD texture drawn last (RENDER_TARGET state); w, h give the panel size
