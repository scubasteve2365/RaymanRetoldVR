// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
#pragma once
#include <cstdint>

// OpenXR on the game's own D3D12 device and direct queue (build 1 groundwork).
// Loads openxr_loader.dll from dir. Logs the runtime and the headset.
bool XrInit(const wchar_t* dir);
// The per-eye size the runtime asks for, and its largest (after XrInit).
bool XrRecommendedSize(int* w, int* h, int* maxW, int* maxH);
// Starts the session once the game's device and queue are known. Eye image size is the game's eye copy size.
bool XrStartSession(void* device, void* queue, int eyeW, int eyeH, int dxgiFormat);
bool XrRunning();
// Display rate of the headset, from the runtime's frame period (0 until known).
double XrDisplayHz();
double XrFramePeriodHz();  // the runtime's frame period now (throttled when frames are late)
// Present thread: both eye images are final (state COPY_SOURCE). Copies them to the swapchains and ends the frame.
void XrSubmit(void* leftEye, void* rightEye);
// Screen placement for the stereo screen used in groundwork: distance and width in metres.
void XrSetScreen(float distance, float width);
void XrRecenter();
float XrScreenWidth();
// Counts recenters (menu, start, the runtime's own): the eye cameras re-take their head origin when it changes.
int XrRecenterCount();
// Mod menu panel: RGBA pixels made on the CPU, shown on its own quad on top, fixed where it opened.
void XrMenuShow(const uint32_t* rgba, int width, int height);
void XrMenuHide();
// Full 3D view: the pose (x y z w, then position) and tangents (left right up down) eye e was drawn with.
void XrSetDrawnView(int e, const float pose[7], const float tans[4]);
void XrSetMenuPlace(float distance, float width, float drop);
float XrScreenDist();
// Lab: a status line every few seconds (frames begun, submitted, dropped).
void XrStats();
void XrPaceWait();
void XrSetPredictAdd(int n);
void XrSetPace(int on);
int XrPaceOn();
double XrPaceMs();
// Game thread: newest eye poses in the LOCAL space and the eye tangents (left, right, up, down; positive numbers).
// pose: qx qy qz qw px py pz. False until the runtime gives a frame.
bool XrLocateEyes(float pose[2][7], float tans[2][4]);
// Build 25 tracking log: the display time the last XrLocateEyes predicted for, and the QPC time it ran.
void XrLastLocate(int64_t* target, int64_t* qpc);
// Called just before XrSubmit with the pose pair being sent: the display time its pose was predicted for, when it was
// read (QPC), the head pose number it came from, and the engine eye drawn (0 both).
void XrNoteSentPose(int64_t target, int64_t qpc, uint32_t headSeq, int eye);
void XrTrackLog(int n);
// Projection layer with the poses the eyes were drawn with (camera from the headset), or the stereo screen quads.
void XrSetProjection(bool on);

// Lab: milliseconds spent in XrSubmit since the last call, the part of it spent waiting (fence, swapchain image), and calls.
void XrSubmitCost(double* totalMs, double* waitMs, int* count);
void XrSubmitStages(char* out, size_t n, int count);
void XrSetEndOnWorker(int on);
double XrEndFrameMs();  // total ms in xrEndFrame since the last call, any thread
// The game UI panel: on, the UI picture is not premultiplied (lab), width as a share of the screen width.
void XrSetUiPanel(int on, int unpremul, float widthScale);
