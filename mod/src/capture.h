// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
#pragma once
// Hooks the system D3D12 queue and DXGI Present (not game code) once the game's device is up.
void CaptureStart();
bool CaptureReady();
// Copies the back buffer to a BMP at the next Present.
void CaptureSnap(const wchar_t* path);
