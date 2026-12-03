// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
#pragma once
// Hooks the system D3D12 queue and DXGI Present (not game code) once the game's device is up.
void CaptureStart();
bool CaptureReady();
// Copies the back buffer to a BMP at the next Present.
void CaptureSnap(const wchar_t* path);
// Logs every copy into a texture 800+ wide for the next n frames.
void CaptureTrace(int frames);
// Grabs the destination of the index-th such copy of a frame (counted from a Present), right after the copy.
void CaptureGrabCopy(int index, const wchar_t* path);
// Grabs both per-eye copies (CopyResource of a full-size image) of the next frame to <base>_0.bmp and <base>_1.bmp.
void CaptureGrabEyes(const wchar_t* base);
