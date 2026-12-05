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
