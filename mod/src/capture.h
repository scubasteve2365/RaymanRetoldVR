// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
#pragma once
void HudNoteEye(void* res, int eye);
int EyeCopyNote(int eye);  // main.cpp: an eye copy was just recorded (pose pairing)  // hud.cpp: the source of each per-eye copy is that eye's output target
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
void CaptureGrabSeq(const wchar_t* base, int n, int y0, int h);
// VR eyes: with Stereo3D mode 4 on, copy each eye's finished image into our own texture every frame, and at each
// Present with both eyes call callback(left, right) (textures in COPY_SOURCE).
void CaptureEyes(bool on, void (*callback)(void*, void*));
bool CaptureEyeInfo(int* w, int* h, int* fmt);
void CaptureEyeStats(unsigned long long* pairs, unsigned long long* missing);
void CaptureEyeHist(unsigned* h, unsigned* other);
void CaptureEyeStrict(int on);
void CaptureTwinStats(unsigned* pairs, unsigned* odd);
void* CaptureGameDevice();
unsigned long long CapturePresentCount();
void* CaptureGameQueue();

// VR: present with sync interval 0 so the monitor's refresh never paces the game; the game's sync interval and flags as asked.
void CaptureForceSync0(bool on);
void CapturePresentInfo(int* sync, int* flags);

// Back buffer size forced on the game's next ResizeBuffers (0 = the game's own); the game draws each eye at that size.
void CaptureSetBufferSize(int w, int h);
bool CaptureResizeNow();

// Probe: log every command list's render targets and draws for this many frames.
void CaptureRtLog(int frames);
void CaptureUiKill(int v);
// Game UI panel: the resource the engine draws its separate UI into (state it rests in after the UI pass),
// copied into our own texture after the right eye's copy each frame. CaptureUiTex gives that copy (COPY_SOURCE).
void CaptureSetUi(void* res, int state);
void* CaptureUiTex(int* w, int* h, int* fmt);
// Probe: logs every pointer reachable from root (depth levels) that is a render target the game made a view for.
void CaptureFindRt(void* root, int depth);
void CaptureGrabUi(const wchar_t* path);  // BMP of our copy of the UI picture, next frame
void CaptureClearLog(int frames);  // probe: log render targets cleared (size, format, colour) for n frames
