// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
// Structure follows RiftApartVR's xr.cpp (same author, MIT): OpenXR on the game's own D3D12 device and direct queue,
// a worker thread owns xrWaitFrame and xrBeginFrame so the game never blocks inside OpenXR, and the Present thread
// copies the two finished eye images to the swapchains and ends the frame.
//
// Groundwork stage: each eye's finished image goes on a quad layer seen only by that eye (a stereo screen fixed in
// the room). The eye cameras are still the engine's own; driving them from the headset is the next step.
#include <windows.h>
#include <d3d12.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#define XR_NO_PROTOTYPES
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D12
#include <openxr/openxr.h>
#include "capture.h"
#include <openxr/openxr_platform.h>
#include "xr.h"
#include "hud.h"

extern void Log(const char* fmt, ...);

#define XRFN(name) static PFN_##name p_##name;
static PFN_xrGetInstanceProcAddr g_gipa;
XRFN(xrCreateInstance)
XRFN(xrGetInstanceProperties)
XRFN(xrGetSystem)
XRFN(xrGetSystemProperties)
XRFN(xrEnumerateViewConfigurationViews)
XRFN(xrCreateSession)
XRFN(xrCreateReferenceSpace)
XRFN(xrLocateSpace)
XRFN(xrPollEvent)
XRFN(xrBeginSession)
XRFN(xrEndSession)
XRFN(xrRequestExitSession)
XRFN(xrWaitFrame)
XRFN(xrBeginFrame)
XRFN(xrEndFrame)
XRFN(xrLocateViews)
XRFN(xrEnumerateSwapchainFormats)
XRFN(xrCreateSwapchain)
XRFN(xrDestroySwapchain)
XRFN(xrEnumerateSwapchainImages)
XRFN(xrAcquireSwapchainImage)
XRFN(xrWaitSwapchainImage)
XRFN(xrReleaseSwapchainImage)
XRFN(xrGetD3D12GraphicsRequirementsKHR)

static XrInstance g_inst = XR_NULL_HANDLE;
static XrSystemId g_sys = 0;
static XrSession g_sess = XR_NULL_HANDLE;
static XrSpace g_local = XR_NULL_HANDLE, g_view = XR_NULL_HANDLE;
static XrSwapchain g_chain[2];
static std::vector<XrSwapchainImageD3D12KHR> g_images[2];
static int g_w, g_h;
// Build 59: with the 16:9 letterbox on the depth screen, each eye's band goes into its own band-sized swapchain, so
// the compositor gets a texture a third smaller (Steve's build 58 Pimax run: xrEndFrame 2.4 to 2.9 ms with the two
// full-size quads, 0.6 ms with the projection layer, 65 fresh frames a second). Lab `smallquad 0` = full-size chains.
static XrSwapchain g_bandChain[2];
static std::vector<XrSwapchainImageD3D12KHR> g_bandImages[2];
static int g_bandH, g_bandFail;
static int64_t g_chainFmt;
static std::atomic<int> g_smallQuad{1};
static bool s_useBand[2];
void XrSetSmallQuad(int on) { g_smallQuad = on; Log("XR small band quads %d", on); }
static ID3D12Device* g_dev;
static ID3D12CommandQueue* g_queue;
static std::atomic<bool> g_running{false};
static std::atomic<int64_t> g_periodNs{0};
static std::atomic<int64_t> g_minPeriodNs{0};  // shortest frame period seen: the headset's own rate (SteamVR doubles or triples the period when frames are late)
static char g_runtimeName[128];

// Frame hand-over between the worker (wait + begin) and the Present thread (end).
static std::mutex g_frameLock;
static bool g_frameOpen;
static XrTime g_frameTime;
static HANDLE g_frameEnded;
static std::atomic<uint64_t> g_begun{0}, g_submitted{0}, g_noFrame{0}, g_endFail{0};

// Screen placement (local space), set at the first frame and on recenter.
static std::atomic<float> g_screenDist{1.0f}, g_screenWidth{1.85f};  // the stage: Ori VR defaults (Steve, 2026-11-04)
static std::atomic<bool> g_recenter{true};
static std::atomic<bool> g_projection{false};
static std::mutex g_viewLock;
static XrView g_drawnViews[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
static bool g_haveDrawn;
static XrPosef g_screenPose{{0, 0, 0, 1}, {0, 0, -2.5f}};
static float g_placeHead[3], g_placeYaw;
static bool g_placed;
static std::atomic<int> g_recenterCount{0};  // counts every recenter (menu, start, runtime); main.cpp re-takes its head origin on change

// Mod menu: a picture made on the CPU (main.cpp), on its own quad, fixed in the room where it opened.
static std::mutex g_menuLock;
static std::vector<uint32_t> g_menuPixels;
static int g_menuW, g_menuH;
static std::atomic<bool> g_menuVisible{false}, g_menuDirty{false}, g_menuPlaced{false};
static XrSwapchain g_menuChain = XR_NULL_HANDLE;
static std::vector<XrSwapchainImageD3D12KHR> g_menuImages;
static int g_menuChainW, g_menuChainH;
static ID3D12Resource* g_menuUpload;
static XrPosef g_menuPose{{0, 0, 0, 1}, {0, 0, -1}};
static std::atomic<float> g_menuDist{1.2f}, g_menuWidth{1.1f}, g_menuDrop{0.15f};

// Copy work, one allocator and list per swapchain image slot, guarded by a fence.
static ID3D12CommandAllocator* g_alloc[3];
static ID3D12GraphicsCommandList* g_list[3];
static ID3D12Fence* g_fence;
// Build 8: OpenXR gets its own command queue. With the game's queue, SteamVR's waits for its compositor landed in the
// game's GPU queue: at a real 72 Hz the GPU sat idle (56% busy) and the game fell to 49 fps (RigB 2026-12-05; no
// submit: 72). Now the game queue only signals when a frame's eyes are ready; our queue waits for that, copies, and
// the game queue waits for our short copy before it overwrites the eye textures. RRVR_GAME_QUEUE=1 restores the old way.
static ID3D12CommandQueue* g_xrQueue;
static ID3D12Fence* g_gameFence;
static uint64_t g_gameVal;
static uint64_t g_fenceValue;
static uint64_t g_slotFence[3];
static int g_slot;

template <class T>
static bool Fn(const char* name, T& out) {
  PFN_xrVoidFunction f = nullptr;
  XrResult r = g_gipa(g_inst, name, &f);
  out = reinterpret_cast<T>(f);
  if (XR_FAILED(r) || !f) { Log("XR no function %s: %d", name, (int)r); return false; }
  return true;
}

static int g_recW, g_recH, g_maxW, g_maxH;
bool XrRecommendedSize(int* w, int* h, int* mw, int* mh) { *w = g_recW; *h = g_recH; *mw = g_maxW; *mh = g_maxH; return g_recW > 0; }
bool XrInit(const wchar_t* dir) {
  if (g_inst) return true;
  std::wstring path = std::wstring(dir) + L"\\openxr_loader.dll";
  HMODULE lib = LoadLibraryW(path.c_str());
  if (!lib) { Log("XR loader not loaded from the game folder, error %lu", GetLastError()); return false; }
  g_gipa = reinterpret_cast<PFN_xrGetInstanceProcAddr>(GetProcAddress(lib, "xrGetInstanceProcAddr"));
  if (!g_gipa || !Fn("xrCreateInstance", p_xrCreateInstance)) return false;
  XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
  strcpy_s(ci.applicationInfo.applicationName, "RaymanRetoldVR");
  strcpy_s(ci.applicationInfo.engineName, "Snowdrop");
  ci.applicationInfo.apiVersion = XR_API_VERSION_1_0;
  const char* ext[] = {XR_KHR_D3D12_ENABLE_EXTENSION_NAME};
  ci.enabledExtensionCount = 1;
  ci.enabledExtensionNames = ext;
  XrResult r = p_xrCreateInstance(&ci, &g_inst);
  if (XR_FAILED(r)) { Log("XR xrCreateInstance failed: %d (is SteamVR or another OpenXR runtime installed?)", (int)r); return false; }
  if (!Fn("xrGetInstanceProperties", p_xrGetInstanceProperties) || !Fn("xrGetSystem", p_xrGetSystem) ||
      !Fn("xrGetSystemProperties", p_xrGetSystemProperties) || !Fn("xrEnumerateViewConfigurationViews", p_xrEnumerateViewConfigurationViews) ||
      !Fn("xrCreateSession", p_xrCreateSession) || !Fn("xrCreateReferenceSpace", p_xrCreateReferenceSpace) ||
      !Fn("xrLocateSpace", p_xrLocateSpace) || !Fn("xrPollEvent", p_xrPollEvent) || !Fn("xrBeginSession", p_xrBeginSession) ||
      !Fn("xrEndSession", p_xrEndSession) || !Fn("xrRequestExitSession", p_xrRequestExitSession) || !Fn("xrWaitFrame", p_xrWaitFrame) ||
      !Fn("xrBeginFrame", p_xrBeginFrame) || !Fn("xrEndFrame", p_xrEndFrame) || !Fn("xrLocateViews", p_xrLocateViews) ||
      !Fn("xrEnumerateSwapchainFormats", p_xrEnumerateSwapchainFormats) || !Fn("xrCreateSwapchain", p_xrCreateSwapchain) || !Fn("xrDestroySwapchain", p_xrDestroySwapchain) ||
      !Fn("xrEnumerateSwapchainImages", p_xrEnumerateSwapchainImages) || !Fn("xrAcquireSwapchainImage", p_xrAcquireSwapchainImage) ||
      !Fn("xrWaitSwapchainImage", p_xrWaitSwapchainImage) || !Fn("xrReleaseSwapchainImage", p_xrReleaseSwapchainImage) ||
      !Fn("xrGetD3D12GraphicsRequirementsKHR", p_xrGetD3D12GraphicsRequirementsKHR))
    return false;
  XrInstanceProperties ip{XR_TYPE_INSTANCE_PROPERTIES};
  if (XR_SUCCEEDED(p_xrGetInstanceProperties(g_inst, &ip))) {
    strncpy_s(g_runtimeName, ip.runtimeName, _TRUNCATE);
    Log("XR runtime %s %u.%u.%u", ip.runtimeName, XR_VERSION_MAJOR(ip.runtimeVersion), XR_VERSION_MINOR(ip.runtimeVersion), XR_VERSION_PATCH(ip.runtimeVersion));
  }
  XrSystemGetInfo si{XR_TYPE_SYSTEM_GET_INFO};
  si.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
  r = p_xrGetSystem(g_inst, &si, &g_sys);
  if (XR_FAILED(r)) { Log("XR xrGetSystem failed: %d (is a headset on?)", (int)r); return false; }
  XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES};
  p_xrGetSystemProperties(g_inst, g_sys, &sp);
  uint32_t n = 0;
  p_xrEnumerateViewConfigurationViews(g_inst, g_sys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &n, nullptr);
  std::vector<XrViewConfigurationView> v(n, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
  p_xrEnumerateViewConfigurationViews(g_inst, g_sys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, n, &n, v.data());
  if (n >= 2) { Log("XR headset '%s', recommended %ux%u per eye", sp.systemName, v[0].recommendedImageRectWidth, v[0].recommendedImageRectHeight);
    g_recW = (int)v[0].recommendedImageRectWidth; g_recH = (int)v[0].recommendedImageRectHeight; g_maxW = (int)v[0].maxImageRectWidth; g_maxH = (int)v[0].maxImageRectHeight; }
  return true;
}

static void PollEvents() {
  XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
  while (p_xrPollEvent(g_inst, &ev) == XR_SUCCESS) {
    if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
      auto* s = reinterpret_cast<XrEventDataSessionStateChanged*>(&ev);
      Log("XR session state %d", (int)s->state);
      if (s->state == XR_SESSION_STATE_READY) {
        XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
        bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        XrResult r = p_xrBeginSession(g_sess, &bi);
        Log("XR xrBeginSession %d", (int)r);
        if (XR_SUCCEEDED(r)) g_running = true;
      } else if (s->state == XR_SESSION_STATE_STOPPING) {
        g_running = false;
        p_xrEndSession(g_sess);
        Log("XR session ended by the runtime");
      }
    } else if (ev.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
      g_recenter = true;
    }
    ev = {XR_TYPE_EVENT_DATA_BUFFER};
  }
}

static bool g_endPending;   // under g_frameLock
// Pacing (RiftApartVR's XrPaceWait): the game starts each frame when the worker's xrWaitFrame returns, so the game's frames
// run on the headset's beat instead of the game's own 72 Hz clock, which drifts against it and made every frame late.
static std::atomic<uint64_t> g_waitSeq{0};
static std::atomic<int64_t> g_waitTime{0};  // predictedDisplayTime of the latest xrWaitFrame, set before the game is released
static HANDLE g_waitEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
static std::atomic<int> g_pace{1};
static std::atomic<int> g_predictAdd{0};  // lab: extra periods of prediction when paced
void XrSetPredictAdd(int n) { g_predictAdd = n; Log("XR paced prediction: latest wait display time + %d periods", n); }
static std::atomic<int64_t> g_readyTicks{0}; static std::atomic<int> g_readyN{0};  // xrBeginFrame to the game's picture being ready (SteamVR counts this as app CPU time)
static std::atomic<int64_t> g_paceTicks{0};
void XrSetPace(int on) { g_pace = on; Log("XR pace the game on xrWaitFrame %d", on); }
int XrPaceOn() { return g_pace; }
double XrPaceMs() { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return g_paceTicks.exchange(0) * 1000.0 / f.QuadPart; }
void XrPaceWait() {
  static uint64_t seen;
  const int64_t period = g_periodNs;
  if (!g_pace || !g_running || period <= 0) return;
  LARGE_INTEGER t0, t1; QueryPerformanceCounter(&t0);
  const ULONGLONG limitMs = (ULONGLONG)(period * 3 / 2 / 1000000) + 1, start = GetTickCount64();
  while (g_waitSeq.load() == seen && GetTickCount64() - start < limitMs) WaitForSingleObject(g_waitEvent, 2);
  seen = g_waitSeq.load();
  QueryPerformanceCounter(&t1); g_paceTicks += t1.QuadPart - t0.QuadPart;
}
static void EndPendingLocked();
static void TrackWait(int64_t qpc); static void TrackSubmit(XrTime t); static void TrackStatsLog();  // build 25, defined near XrLocateEyes
static DWORD WINAPI Worker(void*) {
  for (;;) {
    PollEvents();
    if (!g_running) { Sleep(20); continue; }
    XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState fs{XR_TYPE_FRAME_STATE};
    if (XR_FAILED(p_xrWaitFrame(g_sess, &wi, &fs))) { Sleep(5); continue; }
    g_periodNs = fs.predictedDisplayPeriod;
    g_waitTime = fs.predictedDisplayTime; ++g_waitSeq; SetEvent(g_waitEvent);
    { LARGE_INTEGER wq; QueryPerformanceCounter(&wq); TrackWait(wq.QuadPart); }
    if (fs.predictedDisplayPeriod > 0) { int64_t mp = g_minPeriodNs.load(); if (!mp || fs.predictedDisplayPeriod < mp) { g_minPeriodNs = fs.predictedDisplayPeriod; Log("XR headset rate %.2f Hz (frame period %.3f ms)", 1e9 / (double)fs.predictedDisplayPeriod, fs.predictedDisplayPeriod / 1e6); } }
    XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
    XrResult r = p_xrBeginFrame(g_sess, &bi);
    if (XR_FAILED(r)) { Log("XR xrBeginFrame %d", (int)r); continue; }
    ++g_begun;
    LARGE_INTEGER b0; QueryPerformanceCounter(&b0);
    {
      std::lock_guard<std::mutex> l(g_frameLock);
      g_frameOpen = true;
      g_frameTime = fs.predictedDisplayTime;
    }
    // Wait for the Present thread to end it. If the game is late, end it empty so the runtime keeps going.
    DWORD wr = WaitForSingleObject(g_frameEnded, (DWORD)(fs.predictedDisplayPeriod / 1000000 * 2 + 5));
    if (wr == WAIT_OBJECT_0) {
      LARGE_INTEGER b1; QueryPerformanceCounter(&b1); g_readyTicks += b1.QuadPart - b0.QuadPart; ++g_readyN;
      std::lock_guard<std::mutex> l(g_frameLock);
      if (g_endPending) EndPendingLocked();
    } else {
      std::lock_guard<std::mutex> l(g_frameLock);
      if (g_endPending) EndPendingLocked();
      else if (g_frameOpen) {
        XrFrameEndInfo ei{XR_TYPE_FRAME_END_INFO};
        ei.displayTime = g_frameTime;
        ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        p_xrEndFrame(g_sess, &ei);
        g_frameOpen = false;
        ++g_noFrame;
      }
    }
  }
}

bool XrStartSession(void* device, void* queue, int eyeW, int eyeH, int dxgiFormat) {
  if (g_sess || !g_inst) return g_sess != XR_NULL_HANDLE;
  g_dev = static_cast<ID3D12Device*>(device);
  g_queue = static_cast<ID3D12CommandQueue*>(queue);
  XrGraphicsRequirementsD3D12KHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D12_KHR};
  p_xrGetD3D12GraphicsRequirementsKHR(g_inst, g_sys, &req);
  XrGraphicsBindingD3D12KHR gb{XR_TYPE_GRAPHICS_BINDING_D3D12_KHR};
  gb.device = g_dev;
  gb.queue = g_queue;
  if (!getenv("RRVR_GAME_QUEUE")) {
    D3D12_COMMAND_QUEUE_DESC qd{}; qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (SUCCEEDED(g_dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&g_xrQueue))) && SUCCEEDED(g_dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_gameFence)))) {
      gb.queue = g_xrQueue; Log("XR own command queue for the headset (the game's queue never waits on the compositor)");
    } else { if (g_xrQueue) g_xrQueue->Release(); g_xrQueue = nullptr; Log("XR own queue not made, using the game's queue"); }
  } else Log("XR using the game's queue (RRVR_GAME_QUEUE)");
  XrSessionCreateInfo ci{XR_TYPE_SESSION_CREATE_INFO};
  ci.next = &gb;
  ci.systemId = g_sys;
  XrResult r = p_xrCreateSession(g_inst, &ci, &g_sess);
  if (XR_FAILED(r)) { Log("XR xrCreateSession failed: %d", (int)r); g_sess = XR_NULL_HANDLE; return false; }
  XrReferenceSpaceCreateInfo rs{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
  rs.poseInReferenceSpace.orientation.w = 1;
  rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
  p_xrCreateReferenceSpace(g_sess, &rs, &g_local);
  rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
  p_xrCreateReferenceSpace(g_sess, &rs, &g_view);
  // The game's eye images are 8-bit sRGB-encoded RGBA. An sRGB swapchain of the same family takes a raw copy.
  int64_t want = dxgiFormat == DXGI_FORMAT_B8G8R8A8_UNORM ? DXGI_FORMAT_B8G8R8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
  uint32_t nf = 0;
  p_xrEnumerateSwapchainFormats(g_sess, 0, &nf, nullptr);
  std::vector<int64_t> formats(nf);
  p_xrEnumerateSwapchainFormats(g_sess, nf, &nf, formats.data());
  bool have = false;
  for (int64_t f : formats) have |= f == want;
  if (!have) { Log("XR swapchain format %lld not offered", want); return false; }
  g_w = eyeW; g_h = eyeH; g_chainFmt = want;
  for (int e = 0; e < 2; e++) {
    XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    sc.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    sc.format = want; sc.sampleCount = 1; sc.width = eyeW; sc.height = eyeH; sc.faceCount = 1; sc.arraySize = 1; sc.mipCount = 1;
    r = p_xrCreateSwapchain(g_sess, &sc, &g_chain[e]);
    if (XR_FAILED(r)) { Log("XR xrCreateSwapchain failed: %d", (int)r); return false; }
    uint32_t ni = 0;
    p_xrEnumerateSwapchainImages(g_chain[e], 0, &ni, nullptr);
    g_images[e].assign(ni, {XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
    p_xrEnumerateSwapchainImages(g_chain[e], ni, &ni, reinterpret_cast<XrSwapchainImageBaseHeader*>(g_images[e].data()));
  }
  for (int i = 0; i < 3; i++) {
    g_dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&g_alloc[i]));
    g_dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_alloc[i], nullptr, IID_PPV_ARGS(&g_list[i]));
    g_list[i]->Close();
  }
  g_dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_fence));
  g_frameEnded = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  Log("XR session made, two swapchains %dx%d format %lld, %u images each", eyeW, eyeH, want, (unsigned)g_images[0].size());
  if (HANDLE t = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr)) CloseHandle(t);
  return true;
}

bool XrRunning() { return g_running.load(); }
// The rate the game is limited to. Never the throttled period: following it fed back (late frames -> SteamVR halves
// the period -> the game limited lower -> 24 fps on RigA, build 2). A rate under 60 seen from the start is a throttled
// one (SteamVR divides by whole numbers), so it is multiplied back up.
double XrDisplayHz() {
  int64_t p = g_minPeriodNs.load();
  if (p <= 0) return 0;
  double hz = 1e9 / (double)p;
  if (hz < 59.0) hz *= ceil(59.0 / hz);
  return hz;
}
double XrFramePeriodHz() { int64_t p = g_periodNs.load(); return p > 0 ? 1e9 / (double)p : 0; }
void XrSetScreen(float distance, float width) {
  g_screenDist = distance; g_screenWidth = width;
  if (!g_placed) { g_recenter = true; return; }
  // Same head point and facing as the last placement: only the distance and size change.
  g_screenPose.position = {g_placeHead[0] - sinf(g_placeYaw) * distance, g_placeHead[1], g_placeHead[2] - cosf(g_placeYaw) * distance};
}
int XrRecenterCount() { return g_recenterCount.load(); }
// Build 47 (Steve 2026-12-13): every menu change ran SettingsApply, which called this and re-placed the menu at the
// current gaze. Now only a real change of distance or drop moves it, and then from where it was opened, not the gaze.
static float g_menuHead[3], g_menuYaw; static bool g_menuHeadSet;
static void MenuPoseFromAnchor() {
  float d = g_menuDist;
  if (!g_projection && d > g_screenDist - 0.15f) d = std::max(0.3f, g_screenDist - 0.15f);  // stage mode: always in front of the stage
  float fx = -sinf(g_menuYaw), fz = -cosf(g_menuYaw);
  g_menuPose.position = {g_menuHead[0] + fx * d, g_menuHead[1] - g_menuDrop, g_menuHead[2] + fz * d};
  g_menuPose.orientation = {0, sinf(g_menuYaw / 2), 0, cosf(g_menuYaw / 2)};
}
void XrSetMenuPlace(float distance, float width, float drop) {
  bool moved = distance != g_menuDist.load() || drop != g_menuDrop.load();
  g_menuDist = distance; g_menuWidth = width; g_menuDrop = drop;
  if (moved && g_menuPlaced.load() && g_menuHeadSet) MenuPoseFromAnchor();
}
void XrMenuShow(const uint32_t* rgba, int width, int height) {
  {
    std::lock_guard<std::mutex> l(g_menuLock);
    g_menuPixels.assign(rgba, rgba + (size_t)width * height);
    g_menuW = width; g_menuH = height;
  }
  g_menuDirty = true;
  if (!g_menuVisible.exchange(true)) g_menuPlaced = false;
}
void XrMenuHide() { g_menuVisible = false; }

static void MenuPlace(XrTime t) {
  XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
  if (XR_FAILED(p_xrLocateSpace(g_view, g_local, t, &loc)) || !(loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) return;
  const XrQuaternionf& q = loc.pose.orientation;
  float fx = -(2 * (q.x * q.z + q.w * q.y)), fz = -(1 - 2 * (q.x * q.x + q.y * q.y));
  float len = sqrtf(fx * fx + fz * fz);
  if (len < 1e-4f) return;
  fx /= len; fz /= len;
  g_menuYaw = atan2f(-fx, -fz);
  g_menuHead[0] = loc.pose.position.x; g_menuHead[1] = loc.pose.position.y; g_menuHead[2] = loc.pose.position.z; g_menuHeadSet = true;
  MenuPoseFromAnchor();
  g_menuPlaced = true;
}

// Records the menu picture's upload into list (only when it changed) and fills the layer. False when no menu shows.
static bool MenuRecord(ID3D12GraphicsCommandList* list, XrTime t, XrCompositionLayerQuad* out) {
  int w, h;
  { std::lock_guard<std::mutex> l(g_menuLock); w = g_menuW; h = g_menuH; }
  if (!w || !h) return false;
  if (!g_menuChain) {
    XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    sc.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    sc.format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; sc.sampleCount = 1; sc.width = w; sc.height = h; sc.faceCount = 1; sc.arraySize = 1; sc.mipCount = 1;
    XrResult r = p_xrCreateSwapchain(g_sess, &sc, &g_menuChain);
    if (XR_FAILED(r)) { Log("MENU swapchain failed %d", (int)r); g_menuChain = XR_NULL_HANDLE; g_menuVisible = false; return false; }
    uint32_t n = 0;
    p_xrEnumerateSwapchainImages(g_menuChain, 0, &n, nullptr);
    g_menuImages.assign(n, {XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
    p_xrEnumerateSwapchainImages(g_menuChain, n, &n, reinterpret_cast<XrSwapchainImageBaseHeader*>(g_menuImages.data()));
    g_menuChainW = w; g_menuChainH = h;
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = (UINT64)w * h * 4; rd.Height = 1;
    rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&g_menuUpload)))) {
      Log("MENU upload buffer failed"); g_menuVisible = false; return false;
    }
    Log("MENU panel swapchain %dx%d", w, h);
    g_menuDirty = true;
  }
  if (w != g_menuChainW || h != g_menuChainH) return false;  // fixed panel size for the session
  if (!g_menuPlaced) MenuPlace(t);
  if (g_menuDirty.exchange(false)) {
    // A new image only when the menu changed.
    void* mapped = nullptr;
    if (SUCCEEDED(g_menuUpload->Map(0, nullptr, &mapped))) {
      std::lock_guard<std::mutex> l(g_menuLock);
      memcpy(mapped, g_menuPixels.data(), g_menuPixels.size() * 4);
      g_menuUpload->Unmap(0, nullptr);
    }
    uint32_t idx = 0;
    XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    p_xrAcquireSwapchainImage(g_menuChain, &ai, &idx);
    XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO}; wi.timeout = 100000000;
    p_xrWaitSwapchainImage(g_menuChain, &wi);
    ID3D12Resource* dst = g_menuImages[idx].texture;
    D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = dst;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    list->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION d{}, s{};
    d.pResource = dst; d.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    s.pResource = g_menuUpload; s.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    s.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    s.PlacedFootprint.Footprint.Width = w; s.PlacedFootprint.Footprint.Height = h; s.PlacedFootprint.Footprint.Depth = 1;
    s.PlacedFootprint.Footprint.RowPitch = w * 4;
    list->CopyTextureRegion(&d, 0, 0, 0, &s, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(1, &b);
    XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    p_xrReleaseSwapchainImage(g_menuChain, &ri);
  }
  *out = {XR_TYPE_COMPOSITION_LAYER_QUAD};
  out->layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
  out->space = g_local;
  out->eyeVisibility = XR_EYE_VISIBILITY_BOTH;
  out->subImage.swapchain = g_menuChain;
  out->subImage.imageRect = {{0, 0}, {w, h}};
  out->pose = g_menuPose;
  float mw = g_menuWidth;
  out->size = {mw, mw * h / (float)w};
  return true;
}
// ---- the game's own UI (HUD, menus, videos) on a room-fixed panel where the screen is, over the 3D world ----
static std::atomic<float> g_cropU0[2] = {0.f, 0.f}, g_cropU1[2] = {1.f, 1.f};
static std::atomic<bool> g_cropOn{false};
// Build 59 (Steve, build 58 headset: "the screen is square, it should be 16:9"): the depth screen's shape comes from the
// stage window (height / width, set by StageEye), and with the letterbox on the game draws a 16:9 band in the middle of
// the headset-shaped eye picture, so both quads show only that band.
static std::atomic<float> g_quadHW{0.f};
static std::atomic<bool> g_letter{false};
void XrSetQuadWindow(float hOverW) { g_quadHW = hOverW; }
void XrSetLetter(bool on) { g_letter = on; }
static void LetterRows(int w, int h, int* y0, int* hh) {
  *y0 = 0; *hh = h;
  if (!g_letter.load()) return;
  int b = (int)lroundf(w * 9.f / 16.f);
  if (b > 16 && b < h) { *y0 = (h - b) / 2; *hh = b; }
}
static std::atomic<float> g_uiNudge{0.02f};   // build 77: HUD quad this far in front of the Screen view's eye quads
void XrSetUiNudge(float m) { if (m < 0.f) m = 0.f; if (m > 0.5f) m = 0.5f; g_uiNudge = m; Log("CMD HUD quad %.3f m in front of the screen", m); }
static std::atomic<int> g_uiPanel{0};         // 1: show the panel (set by main.cpp when the UI goes to its own target)
static std::atomic<int> g_uiUnpremul{0};      // lab: 1 = the UI picture is not premultiplied
static std::atomic<float> g_uiWidthScale{1.0f};
static XrSwapchain g_uiChain = XR_NULL_HANDLE;
static std::vector<XrSwapchainImageD3D12KHR> g_uiImages;
static int g_uiChainW, g_uiChainH, g_uiChainFmt, g_uiFail;
static XrCompositionLayerQuad g_endUi;
static std::atomic<int> g_uiShownN{0}, g_uiSubN{0};
// Build 71: a full-screen video plays on the UI panel cropped to its 16:9 band, as wide as the screen (times videoscale),
// with the black room behind (no eye picture). Set every frame by main.cpp UpdateAuto.
static std::atomic<int> g_videoPanel{0};
static std::atomic<float> g_videoScale{1.0f};
void XrSetVideoPanel(int on) { if (g_videoPanel.exchange(on) != on) Log("XR video panel %d (16:9, %.2f x screen width, black around)", on, g_videoScale.load()); }
void XrSetVideoScale(float s) { if (s < 0.3f) s = 0.3f; if (s > 3.f) s = 3.f; g_videoScale = s; Log("CMD video panel width x%.2f", s); }
void XrSetUiPanel(int on, int unpremul, float widthScale) { g_uiPanel = on; g_uiUnpremul = unpremul; g_uiWidthScale = widthScale; }
static std::atomic<int> g_xsUi{0};  // build 67 lab: xruiseq, the UI panel picture on consecutive submits (prompt flicker)
static void XrSeqCopy(ID3D12GraphicsCommandList* list, ID3D12Resource* const src[2], uint64_t fenceVal);
static uint64_t XrNextFence();
static bool UiRecord(ID3D12GraphicsCommandList* list, XrCompositionLayerQuad* out) {
  int w = 0, h = 0, fmt = 0;
  ID3D12Resource* src = (ID3D12Resource*)CaptureUiTex(&w, &h, &fmt);
  if (!src || g_uiFail > 3) return false;
  // OpenXR runtimes offer the sRGB formats (SteamVR refused RGBA8 UNORM, -26); the bytes pass through as for the eyes.
  if (fmt == DXGI_FORMAT_R8G8B8A8_UNORM) fmt = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
  else if (fmt == DXGI_FORMAT_B8G8R8A8_UNORM) fmt = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
  // OpenXR runtimes offer the sRGB formats (SteamVR refused RGBA8 UNORM, -26); the bytes pass through as for the eyes.
  if (fmt == DXGI_FORMAT_R8G8B8A8_UNORM) fmt = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
  else if (fmt == DXGI_FORMAT_B8G8R8A8_UNORM) fmt = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
  if (g_uiChain && (w != g_uiChainW || h != g_uiChainH || fmt != g_uiChainFmt)) { p_xrDestroySwapchain(g_uiChain); g_uiChain = XR_NULL_HANDLE; }
  if (!g_uiChain) {
    XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    sc.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    sc.format = fmt; sc.sampleCount = 1; sc.width = w; sc.height = h; sc.faceCount = 1; sc.arraySize = 1; sc.mipCount = 1;
    XrResult r = p_xrCreateSwapchain(g_sess, &sc, &g_uiChain);
    if (XR_FAILED(r)) { Log("UI panel swapchain %dx%d format %d failed %d", w, h, fmt, (int)r); g_uiChain = XR_NULL_HANDLE; g_uiFail++; return false; }
    uint32_t n = 0;
    p_xrEnumerateSwapchainImages(g_uiChain, 0, &n, nullptr);
    g_uiImages.assign(n, {XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
    p_xrEnumerateSwapchainImages(g_uiChain, n, &n, reinterpret_cast<XrSwapchainImageBaseHeader*>(g_uiImages.data()));
    g_uiChainW = w; g_uiChainH = h; g_uiChainFmt = fmt;
    Log("UI panel swapchain %dx%d format %d", w, h, fmt);
  }
  uint32_t idx = 0;
  XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
  p_xrAcquireSwapchainImage(g_uiChain, &ai, &idx);
  XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO}; wi.timeout = 100000000;
  p_xrWaitSwapchainImage(g_uiChain, &wi);
  ID3D12Resource* dst = g_uiImages[idx].texture;
  if (!HudConvert(list, src, dst, (int)idx, w, h, fmt)) {  // the game's HUD alpha turned into coverage (hud.cpp), else a plain copy
  D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = dst;
  b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
  list->ResourceBarrier(1, &b);
  D3D12_TEXTURE_COPY_LOCATION to{}, from{};
  to.pResource = dst; to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  from.pResource = src; from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
  std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
  list->ResourceBarrier(1, &b);
  }
  if (g_xsUi.load()) {  // the converted panel picture, as the headset gets it
    D3D12_RESOURCE_BARRIER cb{}; cb.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; cb.Transition.pResource = dst; cb.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    cb.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; cb.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE; list->ResourceBarrier(1, &cb);
    ID3D12Resource* const two[2] = {dst, dst}; XrSeqCopy(list, two, XrNextFence());
    std::swap(cb.Transition.StateBefore, cb.Transition.StateAfter); list->ResourceBarrier(1, &cb);
  }
  XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
  p_xrReleaseSwapchainImage(g_uiChain, &ri);
  *out = {XR_TYPE_COMPOSITION_LAYER_QUAD};
  out->layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT | (g_uiUnpremul ? XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT : 0);
  out->space = g_local;
  out->eyeVisibility = XR_EYE_VISIBILITY_BOTH;
  out->subImage.swapchain = g_uiChain;
  out->subImage.imageRect = {{0, 0}, {w, h}};
  out->pose = g_screenPose;
  if (g_videoPanel.load()) {  // build 71: the video's 16:9 band only, as wide as the screen
    int b = (int)lroundf(w * 9.f / 16.f), y0 = 0, hh = h;
    if (b > 16 && b < h) { y0 = (h - b) / 2; hh = b; }
    out->subImage.imageRect = {{0, y0}, {(int32_t)w, hh}};
    float vw = g_screenWidth * g_videoScale.load();
    out->size = {vw, vw * hh / (float)w};
    return true;
  }
  if (g_cropOn.load()) {  // build 56: on the depth screen. Build 59: as tall as the screen; with the letterbox only the 16:9 band
    // Build 77 (Steve, build 75 on Pimax: the whole HUD flickers in Screen view): the two eye quads and the HUD quad sat
    // at the very same pose. The HUD now sits g_uiNudge metres nearer the head (toward the viewer along the quad's +Z),
    // so no compositor can treat them as one plane. Lab `uinudge <m>` (0 = builds 56 to 76).
    float nz = g_uiNudge.load(), yw = g_placeYaw;
    if (nz > 0.f) { out->pose.position.x += sinf(yw) * nz; out->pose.position.z += cosf(yw) * nz; }
    int y0, hh; LetterRows((int)w, (int)h, &y0, &hh);
    out->subImage.imageRect = {{0, y0}, {(int32_t)w, hh}};
    float sh = g_quadHW.load() > 0.05f ? g_screenWidth * g_quadHW.load() : g_screenWidth * 9.f / 16.f;
    out->size = {sh * w / (float)hh, sh};
    if (out->size.width > g_screenWidth * 1.02f) out->size = {g_screenWidth, g_screenWidth * hh / (float)w};
    return true;
  }
  float uw = g_screenWidth * g_uiWidthScale;
  // Eyes in the headset's shape (build 10) give a UI taller than 16:9: keep the 16:9 panel's height, so text stays the
  // same size and the HUD corners move in rather than up.
  if (w * 9 < h * 16) out->size = {uw * 9.0f / 16.0f * w / (float)h, uw * 9.0f / 16.0f};
  else out->size = {uw, uw * h / (float)w};
  return true;
}
void XrRecenter() { g_recenter = true; }
float XrScreenWidth() { return g_screenWidth; }
// Build 56, Screen with depth: the stage eye is drawn with equal left and right halves (the record's sideways offset is
// not a frustum shift, RE_NOTES), wider than the window; the quad shows only the window's part of it, per eye.
void XrSetQuadCrop(int eye, float u0, float u1) { if (eye < 0 || eye > 1) return; g_cropU0[eye] = u0; g_cropU1[eye] = u1; }
void XrQuadCropOn(bool on) { g_cropOn = on; }
float XrScreenDist() { return g_screenDist; }

static void PlaceScreen(XrTime t) {
  // Ahead of the head, level, facing it: yaw only.
  XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
  if (XR_FAILED(p_xrLocateSpace(g_view, g_local, t, &loc)) || !(loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) return;
  const XrQuaternionf& q = loc.pose.orientation;
  // Forward is -Z rotated by q.
  float fx = -(2 * (q.x * q.z + q.w * q.y)), fz = -(1 - 2 * (q.x * q.x + q.y * q.y));
  float len = sqrtf(fx * fx + fz * fz);
  if (len < 1e-4f) return;
  fx /= len; fz /= len;
  float yaw = atan2f(-fx, -fz);
  g_placeHead[0] = loc.pose.position.x; g_placeHead[1] = loc.pose.position.y; g_placeHead[2] = loc.pose.position.z;
  g_placeYaw = yaw; g_placed = true;
  float d = g_screenDist;
  g_screenPose.position = {loc.pose.position.x + fx * d, loc.pose.position.y, loc.pose.position.z + fz * d};
  g_screenPose.orientation = {0, sinf(yaw / 2), 0, cosf(yaw / 2)};
  g_recenter = false;
  g_menuPlaced = false;
  ++g_recenterCount;
  Log("XR screen placed %.2f m ahead, yaw %.1f deg", d, yaw * 57.2958f);
}

static std::atomic<int64_t> g_subTicks{0}, g_subWaitTicks{0};
static std::atomic<int64_t> g_endTicks{0};
// xrEndFrame on SteamVR waits for the GPU (measured 6.3 ms per frame on the game's Present thread, 2026-12-05).
// So the Present thread only copies the eyes and fills these; the worker thread calls xrEndFrame.
static XrCompositionLayerQuad g_endQuad[2], g_endMenu;
static XrCompositionLayerProjection g_endProj;
static XrCompositionLayerProjectionView g_endPv[2];
static const XrCompositionLayerBaseHeader* g_endLayers[5];
static XrFrameEndInfo g_endInfo;
static std::atomic<int> g_endOnWorker{1};  // lab: 0 ends the frame on the Present thread as before
static void EndPendingLocked() {
  LARGE_INTEGER t0, t1; QueryPerformanceCounter(&t0);
  XrResult r = p_xrEndFrame(g_sess, &g_endInfo);
  QueryPerformanceCounter(&t1); g_endTicks += t1.QuadPart - t0.QuadPart;
  g_endPending = false;
  if (XR_FAILED(r)) { if (g_endFail++ < 5) Log("XR xrEndFrame %d", (int)r); }
  else ++g_submitted;
}
void XrSetEndOnWorker(int on) { g_endOnWorker = on; Log("XR end frame on the %s thread", on ? "XR worker" : "Present"); }
double XrEndFrameMs() { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return g_endTicks.exchange(0) * 1000.0 / f.QuadPart; }
static std::atomic<int> g_subCount{0};
static std::atomic<int64_t> g_stage[5];  // acquire+wait, record+execute, release, end frame, menu
static const char* kStage[5] = {"acquire", "copy", "release", "end frame", "menu"};
struct StageTimer { int i; LARGE_INTEGER t0; StageTimer(int k) : i(k) { QueryPerformanceCounter(&t0); } ~StageTimer() { LARGE_INTEGER t; QueryPerformanceCounter(&t); g_stage[i] += t.QuadPart - t0.QuadPart; } };
void XrSubmitStages(char* out, size_t n, int count) {
  LARGE_INTEGER f; QueryPerformanceFrequency(&f);
  size_t o = 0; out[0] = 0;
  for (int i = 0; i < 5; i++) { double ms = g_stage[i].exchange(0) * 1000.0 / f.QuadPart / (count ? count : 1); o += snprintf(out + o, o < n ? n - o : 0, "%s%s %.3f", i ? ", " : "", kStage[i], ms); }
}
void XrSubmitCost(double* totalMs, double* waitMs, int* count) {
  LARGE_INTEGER f; QueryPerformanceFrequency(&f);
  *totalMs = g_subTicks.exchange(0) * 1000.0 / f.QuadPart; *waitMs = g_subWaitTicks.exchange(0) * 1000.0 / f.QuadPart; *count = g_subCount.exchange(0);
}
struct SubTimer { LARGE_INTEGER t0; SubTimer() { QueryPerformanceCounter(&t0); } ~SubTimer() { LARGE_INTEGER t; QueryPerformanceCounter(&t); g_subTicks += t.QuadPart - t0.QuadPart; ++g_subCount; } };
struct WaitTimer { LARGE_INTEGER t0; WaitTimer() { QueryPerformanceCounter(&t0); } ~WaitTimer() { LARGE_INTEGER t; QueryPerformanceCounter(&t); g_subWaitTicks += t.QuadPart - t0.QuadPart; } };
// Screen picture (splash screens, videos, menus on the fixed screen, build 38, Steve 2026-12-12): with only the two screen
// quads submitted, SteamVR fills the rest of the view with its own light void, which looked odd around the game's black
// splash screens. A small all-black projection layer goes under the quads, so the room around the screen is black.
static XrSwapchain g_blackChain = XR_NULL_HANDLE; static std::vector<XrSwapchainImageD3D12KHR> g_blackImages;
static ID3D12Resource* g_blackUpload; static uint32_t g_blackWritten = 0; static bool g_blackFailed = false;
static std::atomic<int> g_blackOn{1}, g_blackBehind{0};
// Videos and start-up splash screens with the picture on 3D world: the game's UI panel shows the video, and behind it the
// eyes would show what the engine draws there (a white void). Black instead (Steve, 2026-12-12).
void XrSetBlackBehind(int on) { if (g_blackBehind.exchange(on) != on) Log("XR black room behind the UI panel %d", on); }
void XrSetBlackVoid(int on) { g_blackOn = on; Log("CMD black room around the screen picture %d", on); }
// Build 62 (Steve, 2026-12-15): Screen view background Black or Green (pure 0,255,0, for chroma key). The void picture
// is 64 x 128: black on top, green below; the layer shows one half.
static std::atomic<int> g_voidGreen{0};
void XrSetVoidGreen(int on) { if (g_voidGreen.exchange(on) != on) Log("XR Screen view background %s", on ? "green" : "black"); }
static const int kBlackW = 64;
static bool BlackRecord(ID3D12GraphicsCommandList* list) {
  if (g_blackFailed || !g_blackOn.load()) return false;
  if (!g_blackChain) {
    g_blackFailed = true;
    XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    sc.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    sc.format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; sc.sampleCount = 1; sc.width = kBlackW; sc.height = 2 * kBlackW; sc.faceCount = 1; sc.arraySize = 1; sc.mipCount = 1;
    if (XR_FAILED(p_xrCreateSwapchain(g_sess, &sc, &g_blackChain))) { Log("XR black void swapchain failed"); g_blackChain = XR_NULL_HANDLE; return false; }
    uint32_t n = 0; p_xrEnumerateSwapchainImages(g_blackChain, 0, &n, nullptr);
    g_blackImages.assign(n, {XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
    p_xrEnumerateSwapchainImages(g_blackChain, n, &n, reinterpret_cast<XrSwapchainImageBaseHeader*>(g_blackImages.data()));
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = (UINT64)kBlackW * kBlackW * 8; rd.Height = 1;
    rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&g_blackUpload)))) { Log("XR black void upload failed"); return false; }
    void* m = nullptr; if (FAILED(g_blackUpload->Map(0, nullptr, &m))) return false;
    uint32_t* px = (uint32_t*)m; for (int i = 0; i < 2 * kBlackW * kBlackW; i++) px[i] = i < kBlackW * kBlackW ? 0xFF000000u : 0xFF00FF00u; g_blackUpload->Unmap(0, nullptr);
    g_blackFailed = false;
    Log("XR black void layer ready (%u images)", n);
  }
  if (g_blackWritten < g_blackImages.size()) {  // each image of the chain gets the black picture once
    uint32_t idx = 0; XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO}; p_xrAcquireSwapchainImage(g_blackChain, &ai, &idx);
    XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO}; wi.timeout = 100000000; p_xrWaitSwapchainImage(g_blackChain, &wi);
    ID3D12Resource* dst = g_blackImages[idx].texture;
    D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = dst; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST; list->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION d{}, sl{}; d.pResource = dst; d.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    sl.pResource = g_blackUpload; sl.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; sl.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    sl.PlacedFootprint.Footprint.Width = kBlackW; sl.PlacedFootprint.Footprint.Height = 2 * kBlackW; sl.PlacedFootprint.Footprint.Depth = 1; sl.PlacedFootprint.Footprint.RowPitch = kBlackW * 4;
    list->CopyTextureRegion(&d, 0, 0, 0, &sl, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter); list->ResourceBarrier(1, &b);
    XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO}; p_xrReleaseSwapchainImage(g_blackChain, &ri);
    g_blackWritten++;
  }
  return true;
}
// Lab `xrseq n x y w h name` (build 36, 2026-12-12): a box of both eye pictures as sent to the headset, on n consecutive
// submits, written raw (name_<i>_<eye>.raw, a header line in the log) after the last one. Steve sees Rebuilt as "very
// aliased, sharpen cranked up" in the headset, but single grabs look no sharper than Native: this shows frame to frame.
struct XrSeqBuf { ID3D12Resource* buf = nullptr; D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{}; uint64_t fence = 0; };
static std::mutex g_xsLock; static std::vector<XrSeqBuf> g_xs; static int g_xsNext = -1, g_xsX, g_xsY, g_xsW, g_xsH; static std::string g_xsName;
static bool g_xsBmp = false; static std::atomic<int> g_xsDone{0};
static void XsWriteBmp(const char* path, const uint8_t* p, UINT pitch, UINT w, UINT h) {  // 24-bit, from 8-bit RGBA
  FILE* f = fopen(path, "wb"); if (!f) return;
  UINT row = (w * 3 + 3) & ~3u, size = 54 + row * h;
  uint8_t hd[54] = {'B', 'M'}; memcpy(hd + 2, &size, 4); uint32_t off = 54, hs = 40, img = row * h; uint16_t planes = 1, bpp = 24;
  memcpy(hd + 10, &off, 4); memcpy(hd + 14, &hs, 4); memcpy(hd + 18, &w, 4); memcpy(hd + 22, &h, 4); memcpy(hd + 26, &planes, 2); memcpy(hd + 28, &bpp, 2); memcpy(hd + 34, &img, 4);
  fwrite(hd, 1, 54, f);
  std::vector<uint8_t> r(row, 0);
  for (UINT y = 0; y < h; y++) { const uint8_t* s = p + (size_t)pitch * (h - 1 - y); for (UINT x = 0; x < w; x++) { r[x * 3] = s[x * 4 + 2]; r[x * 3 + 1] = s[x * 4 + 1]; r[x * 3 + 2] = s[x * 4]; } fwrite(r.data(), 1, row, f); }
  fclose(f);
}
// Motion capture from the menu (Test tab): bmp files the menu turns into JPEGs for riga_snaps. Returns once written.
bool XrSeqDone() { return g_xsDone.exchange(0) != 0; }
void XrSeqArmBmp(int n, int x, int y, int w, int h, const char* name);
static uint64_t XrNextFence() { return g_fenceValue + 1; }
void XrSeqUi(int on) { g_xsUi = on; }
void XrSeqArm(int n, int x, int y, int w, int h, const char* name) {
  std::lock_guard<std::mutex> l(g_xsLock);
  if (!g_xs.empty()) { Log("XRSEQ busy"); return; }
  g_xsBmp = false;
  if (n < 1 || n > 240) n = 48; g_xs.resize(n * 2); g_xsX = x; g_xsY = y; g_xsW = w; g_xsH = h; g_xsName = name; g_xsNext = 0;
  Log("XRSEQ armed %d submits, box %d,%d %dx%d", n, x, y, w, h);
}
void XrSeqArmBmp(int n, int x, int y, int w, int h, const char* name) {
  XrSeqArm(n, x, y, w, h, name); std::lock_guard<std::mutex> l(g_xsLock); g_xsBmp = true; g_xsDone = 0;
}
static void XrSeqCopy(ID3D12GraphicsCommandList* list, ID3D12Resource* const src[2], uint64_t fenceVal) {
  std::lock_guard<std::mutex> l(g_xsLock);
  if (g_xsNext < 0 || g_xsNext * 2 >= (int)g_xs.size()) return;
  for (int e = 0; e < 2; e++) {
    XrSeqBuf& b = g_xs[g_xsNext * 2 + e];
    D3D12_RESOURCE_DESC d = src[e]->GetDesc();
    UINT x = (UINT)g_xsX, y = (UINT)g_xsY, w = (UINT)g_xsW, h = (UINT)g_xsH;
    if (x + w > d.Width) x = 0; if (x + w > d.Width) w = (UINT)d.Width; if (y + h > d.Height) y = 0; if (y + h > d.Height) h = d.Height;
    if (!b.buf) {
      D3D12_RESOURCE_DESC sd = d; sd.Width = w; sd.Height = h; sd.MipLevels = 1; sd.DepthOrArraySize = 1; UINT64 total = 0;
      g_dev->GetCopyableFootprints(&sd, 0, 1, 0, &b.fp, nullptr, nullptr, &total);
      D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
      D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1;
      bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
      if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&b.buf)))) { Log("XRSEQ no buffer"); g_xsNext = -1; return; }
    }
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = b.buf; to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint = b.fp;
    from.pResource = src[e]; from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_BOX box{x, y, 0, x + w, y + h, 1};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, &box);
    b.fence = fenceVal;
  }
  g_xsNext++;
}
static void XrSeqWrite() {
  std::lock_guard<std::mutex> l(g_xsLock);
  if (g_xs.empty() || g_xsNext * 2 < (int)g_xs.size()) return;
  if (g_fence->GetCompletedValue() < g_xs.back().fence) return;
  for (size_t i = 0; i < g_xs.size(); i++) {
    XrSeqBuf& b = g_xs[i]; void* p = nullptr;
    if (b.buf && SUCCEEDED(b.buf->Map(0, nullptr, &p))) {
      char nm[512]; snprintf(nm, sizeof nm, "%s_%03zu_%zu.%s", g_xsName.c_str(), i / 2, i % 2, g_xsBmp ? "bmp" : "raw");
      if (g_xsBmp) XsWriteBmp(nm, (const uint8_t*)p, b.fp.Footprint.RowPitch, b.fp.Footprint.Width, b.fp.Footprint.Height);
      else { FILE* f = fopen(nm, "wb"); if (f) { fwrite(p, 1, (size_t)b.fp.Footprint.RowPitch * b.fp.Footprint.Height, f); fclose(f); } }
      b.buf->Unmap(0, nullptr);
    }
  }
  Log("XRSEQ written %zu pictures to %s_*.raw: width %u height %u pitch %u format %d", g_xs.size(), g_xsName.c_str(), g_xs[0].fp.Footprint.Width, g_xs[0].fp.Footprint.Height, g_xs[0].fp.Footprint.RowPitch, (int)g_xs[0].fp.Footprint.Format);
  for (auto& b : g_xs) if (b.buf) b.buf->Release();
  g_xs.clear(); g_xsNext = -1; g_xsDone = 1;
}
void XrSubmit(void* leftEye, void* rightEye) {
  SubTimer st;
  XrSeqWrite();
  std::unique_lock<std::mutex> l(g_frameLock);
  if (!g_frameOpen) return;
  XrTime t = g_frameTime;
  TrackSubmit(t);
  if (g_recenter) PlaceScreen(t);
  // Wait for this slot's last copies before reusing its allocator.
  int s = g_slot; g_slot = (g_slot + 1) % 3;
  if (g_fence->GetCompletedValue() < g_slotFence[s]) {
    WaitTimer wt;
    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_fence->SetEventOnCompletion(g_slotFence[s], ev);
    WaitForSingleObject(ev, 100);
    CloseHandle(ev);
  }
  g_alloc[s]->Reset();
  ID3D12GraphicsCommandList* list = g_list[s];
  list->Reset(g_alloc[s], nullptr);
  ID3D12Resource* src[2] = {static_cast<ID3D12Resource*>(leftEye), static_cast<ID3D12Resource*>(rightEye)};
  uint32_t idx[2] = {};
  int bandY0 = 0, bandHH = g_h;
  bool band = g_smallQuad.load() && g_cropOn.load() && g_letter.load() && !g_projection.load() && g_bandFail < 3;
  if (band) { LetterRows(g_w, g_h, &bandY0, &bandHH); band = bandHH < g_h; }
  if (band && (!g_bandChain[0] || g_bandH != bandHH)) {
    for (int e = 0; e < 2; e++) if (g_bandChain[e]) { p_xrDestroySwapchain(g_bandChain[e]); g_bandChain[e] = XR_NULL_HANDLE; }
    for (int e = 0; e < 2 && band; e++) {
      XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
      sc.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
      sc.format = g_chainFmt; sc.sampleCount = 1; sc.width = g_w; sc.height = bandHH; sc.faceCount = 1; sc.arraySize = 1; sc.mipCount = 1;
      XrResult r = p_xrCreateSwapchain(g_sess, &sc, &g_bandChain[e]);
      if (XR_FAILED(r)) { Log("XR band swapchain %dx%d failed %d", g_w, bandHH, (int)r); g_bandChain[e] = XR_NULL_HANDLE; g_bandFail++; band = false; break; }
      uint32_t ni = 0;
      p_xrEnumerateSwapchainImages(g_bandChain[e], 0, &ni, nullptr);
      g_bandImages[e].assign(ni, {XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
      p_xrEnumerateSwapchainImages(g_bandChain[e], ni, &ni, reinterpret_cast<XrSwapchainImageBaseHeader*>(g_bandImages[e].data()));
    }
    if (band) { g_bandH = bandHH; Log("XR band swapchains %dx%d (rows %d..%d of %d)", g_w, bandHH, bandY0, bandY0 + bandHH, g_h); }
  }
  for (int e = 0; e < 2; e++) {
    s_useBand[e] = band && g_bandChain[e];
    XrSwapchain ch = s_useBand[e] ? g_bandChain[e] : g_chain[e];
    XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    { StageTimer stA(0); p_xrAcquireSwapchainImage(ch, &ai, &idx[e]); }
    XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = 100000000;
    { StageTimer stA(0); WaitTimer wt; p_xrWaitSwapchainImage(ch, &wi); }
    ID3D12Resource* dst = s_useBand[e] ? g_bandImages[e][idx[e]].texture : g_images[e][idx[e]].texture;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = dst;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;  // OpenXR D3D12 swapchain images rest in RENDER_TARGET
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    list->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = dst; to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.pResource = src[e]; from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_BOX box{0, 0, 0, (UINT)g_w, (UINT)g_h, 1};
    if (s_useBand[e]) box = {0, (UINT)bandY0, 0, (UINT)g_w, (UINT)(bandY0 + bandHH), 1};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, &box);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(1, &b);
  }
  XrCompositionLayerQuad& menuLayer = g_endMenu;
  bool menuOn;
  { StageTimer stM(4); menuOn = g_menuVisible && MenuRecord(list, t, &menuLayer); }
  bool vid = g_videoPanel.load() && g_uiPanel.load();  // build 71: a video on its own panel, in both picture layers
  bool uiOn = (g_cropOn.load() || (g_uiPanel && (g_projection.load() || vid))) && UiRecord(list, &g_endUi);  // build 56: also on the depth screen
  ++g_uiSubN; if (uiOn) ++g_uiShownN;  // build 62: HUD flicker check
  bool behind = (g_projection.load() || vid) && g_blackBehind.load() && g_blackOn.load() && uiOn;
  bool blackOn = (!g_projection.load() || behind) && BlackRecord(list);
  if (!g_xsUi.load()) XrSeqCopy(list, src, g_fenceValue + 1);
  { StageTimer stC(1); list->Close();
  ID3D12CommandList* lists[] = {list};
  g_slotFence[s] = ++g_fenceValue;
  if (g_xrQueue) {
    g_queue->Signal(g_gameFence, ++g_gameVal);     // this frame's eyes (and UI) are written once the game queue gets here
    g_xrQueue->Wait(g_gameFence, g_gameVal);
    g_xrQueue->ExecuteCommandLists(1, lists);
    g_xrQueue->Signal(g_fence, g_slotFence[s]);
    g_queue->Wait(g_fence, g_slotFence[s]);         // the next frame's eye copies wait for ours (a fraction of a ms)
  } else {
    g_queue->ExecuteCommandLists(1, lists);
    g_queue->Signal(g_fence, g_slotFence[s]);
  } }
  for (int e = 0; e < 2; e++) {
    XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    StageTimer stR(2); p_xrReleaseSwapchainImage(s_useBand[e] ? g_bandChain[e] : g_chain[e], &ri);
  }
  // One quad per eye, same place, each seen by one eye only: a stereo screen in the room.
  XrCompositionLayerQuad* quad = g_endQuad;
  const XrCompositionLayerBaseHeader** layers = g_endLayers;
  float width = g_screenWidth;
  for (int e = 0; e < 2; e++) {
    quad[e] = {XR_TYPE_COMPOSITION_LAYER_QUAD};
    quad[e].space = g_local;
    quad[e].eyeVisibility = e == 0 ? XR_EYE_VISIBILITY_LEFT : XR_EYE_VISIBILITY_RIGHT;
    quad[e].subImage.swapchain = g_chain[e];
    quad[e].subImage.imageRect = {{0, 0}, {g_w, g_h}};
    if (g_cropOn.load()) {
      float u0 = g_cropU0[e].load(), u1 = g_cropU1[e].load();
      int x0 = (int)lroundf(u0 * g_w), x1 = (int)lroundf(u1 * g_w);
      int y0, hh; LetterRows((int)g_w, (int)g_h, &y0, &hh);
      if (x0 >= 0 && x1 <= (int)g_w && x1 - x0 > 16) quad[e].subImage.imageRect = {{x0, y0}, {x1 - x0, hh}};
      if (s_useBand[e]) { quad[e].subImage.swapchain = g_bandChain[e]; quad[e].subImage.imageRect.offset.y = 0; quad[e].subImage.imageRect.extent.height = g_bandH;
        if (!(x0 >= 0 && x1 <= (int)g_w && x1 - x0 > 16)) quad[e].subImage.imageRect = {{0, 0}, {g_w, g_bandH}}; }
    }
    quad[e].pose = g_screenPose;
    quad[e].size = {width, width * (float)g_h / (float)g_w};
    if (g_cropOn.load() && g_quadHW.load() > 0.05f) quad[e].size.height = width * g_quadHW.load();
    layers[e] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad[e]);
  }
  XrCompositionLayerProjection& proj = g_endProj; proj = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
  XrCompositionLayerProjectionView* pv = g_endPv; pv[0] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}; pv[1] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
  bool useProj = false;
  if (g_projection.load() && !(behind && blackOn)) {
    std::lock_guard<std::mutex> vl(g_viewLock);
    if (g_haveDrawn) {
      for (int e = 0; e < 2; e++) {
        pv[e].pose = g_drawnViews[e].pose;
        pv[e].fov = g_drawnViews[e].fov;
        pv[e].subImage.swapchain = g_chain[e];
        pv[e].subImage.imageRect = {{0, 0}, {g_w, g_h}};
      }
      proj.space = g_local;
      proj.viewCount = 2;
      proj.views = pv;
      layers[0] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&proj);
      useProj = true;
    }
  }
  static XrCompositionLayerProjection s_blackProj; static XrCompositionLayerProjectionView s_blackPv[2];
  if (!useProj && blackOn) {  // black room under the two screen quads
    XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO}; li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO; li.displayTime = t; li.space = g_local;
    XrViewState vs{XR_TYPE_VIEW_STATE}; XrView v[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}; uint32_t n = 0;
    if (XR_SUCCEEDED(p_xrLocateViews(g_sess, &li, &vs, 2, &n, v)) && n == 2 && (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT)) {
      for (int e = 0; e < 2; e++) {
        s_blackPv[e] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        s_blackPv[e].pose = v[e].pose; s_blackPv[e].fov = v[e].fov;
        s_blackPv[e].subImage.swapchain = g_blackChain; s_blackPv[e].subImage.imageRect = {{0, (!behind && g_voidGreen.load()) ? kBlackW : 0}, {kBlackW, kBlackW}};
      }
      s_blackProj = {XR_TYPE_COMPOSITION_LAYER_PROJECTION}; s_blackProj.space = g_local; s_blackProj.viewCount = 2; s_blackProj.views = s_blackPv;
      if (behind) layers[0] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&s_blackProj);  // black in place of the eyes, the UI panel on top
      else { layers[2] = layers[1]; layers[1] = layers[0]; layers[0] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&s_blackProj); }
    } else blackOn = false;
  } else blackOn = false;
  if (behind && blackOn) useProj = true;  // one opaque projection layer (black), then the UI panel
  XrFrameEndInfo& ei = g_endInfo; ei = {XR_TYPE_FRAME_END_INFO};
  ei.displayTime = t;
  ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
  ei.layerCount = useProj ? 1 : blackOn ? 3 : 2;
  if (uiOn && (useProj || g_cropOn.load())) layers[ei.layerCount++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&g_endUi);
  if (menuOn) layers[ei.layerCount++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&menuLayer);  // last, so on top
  ei.layers = layers;
  if (vid) { static int vn; if (vn++ % 180 == 0) Log("VIDEOPANEL submit: %u layers, first %s, black %d, UI %d rect %d,%d %dx%d size %.2f x %.2f m, projection %d",
      ei.layerCount, layers[0]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION ? (behind && blackOn ? "black room" : "eyes") : "screen quad", (int)blackOn, (int)uiOn,
      g_endUi.subImage.imageRect.offset.x, g_endUi.subImage.imageRect.offset.y, g_endUi.subImage.imageRect.extent.width, g_endUi.subImage.imageRect.extent.height,
      g_endUi.size.width, g_endUi.size.height, (int)g_projection.load()); }
  g_frameOpen = false;
  g_endPending = true;
  if (!g_endOnWorker) EndPendingLocked();
  l.unlock();
  SetEvent(g_frameEnded);
}

static double ReadyMs() { LARGE_INTEGER f; QueryPerformanceFrequency(&f); int n = g_readyN.exchange(0); return n ? g_readyTicks.exchange(0) * 1000.0 / f.QuadPart / n : 0; }
void XrStats() {
  Log("XRBAND small %d crop %d letter %d projection %d fail %d rows %d (eye %dx%d) | UI panel shown %d of %d submits", g_smallQuad.load(), (int)g_cropOn.load(), (int)g_letter.load(), (int)g_projection.load(), g_bandFail, g_bandH, g_w, g_h, g_uiShownN.exchange(0), g_uiSubN.exchange(0));
  static uint64_t lb, ls, ln;
  uint64_t b = g_begun, s = g_submitted, n = g_noFrame;
  Log("XRSTAT running %d display %.2f Hz (now %.2f) | frames begun %llu submitted %llu ended empty %llu (since last) | pace %d waited %.1f ms | begin to picture ready avg %.2f ms", (int)g_running.load(), XrDisplayHz(), XrFramePeriodHz(),
      b - lb, s - ls, n - ln, g_pace.load(), XrPaceMs(), ReadyMs());
  lb = b; ls = s; ln = n;
  TrackStatsLog();
}

// ---- Build 25 tracking log (Steve 2026-12-10: "the world doesn't feel locked"): for every submitted frame, how far the
// display time its head pose was predicted for is from the display time it is submitted for (in frame periods), how
// old the pose is at submit, whether the pose number moved by exactly one, and how evenly frames are submitted.
static std::atomic<int64_t> g_locTarget{0}, g_locQpc{0};
void XrLastLocate(int64_t* target, int64_t* qpc) { *target = g_locTarget.load(); *qpc = g_locQpc.load(); }
static int64_t g_sentTarget, g_sentQpc; static uint32_t g_sentSeq; static int g_sentEye; static bool g_sentValid;
void XrNoteSentPose(int64_t target, int64_t qpc, uint32_t headSeq, int eye) { g_sentTarget = target; g_sentQpc = qpc; g_sentSeq = headSeq; g_sentEye = eye; g_sentValid = true; }
static std::atomic<int> g_trackLog{0};
void XrTrackLog(int n) { g_trackLog = n; Log("CMD per-frame tracking log for %d submits", n); }
struct TrackStats { int n = 0, ivN = 0, off[5] = {}, seqStep[4] = {}; double dstepSum = 0, dstepSq = 0; double ageSum = 0, ageMax = 0, ivSum = 0, ivSq = 0, ivMax = 0, ivMin = 1e9, waitIvSq = 0, waitIvSum = 0; int waitN = 0; };
static TrackStats g_ts; static std::mutex g_tsLock;
static void TrackSubmit(XrTime t) {
  static LARGE_INTEGER f; if (!f.QuadPart) QueryPerformanceFrequency(&f);
  static int64_t lastQ; static uint32_t lastSeq; static XrTime lastT;
  LARGE_INTEGER q; QueryPerformanceCounter(&q);
  const int64_t per = g_periodNs.load();
  if (!g_sentValid || per <= 0) return;
  double offP = (double)(g_sentTarget - t) / (double)per;      // + : pose predicted for a later display than submitted
  double age = (q.QuadPart - g_sentQpc) * 1000.0 / f.QuadPart;  // ms from pose read to submit
  double iv = lastQ ? (q.QuadPart - lastQ) * 1000.0 / f.QuadPart : 0;
  int step = (int)(g_sentSeq - lastSeq);
  {
    std::lock_guard<std::mutex> l(g_tsLock);
    int o = (int)lround(offP); o = o < -2 ? -2 : o > 2 ? 2 : o; g_ts.off[o + 2]++;
    g_ts.seqStep[step < 0 ? 3 : step > 2 ? 3 : step]++;
    g_ts.ageSum += age; if (age > g_ts.ageMax) g_ts.ageMax = age;
    if (lastT) { double ds = (double)(t - lastT) / (double)per; g_ts.dstepSum += ds; g_ts.dstepSq += ds * ds; }
    if (lastQ) { g_ts.ivN++; g_ts.ivSum += iv; g_ts.ivSq += iv * iv; if (iv > g_ts.ivMax) g_ts.ivMax = iv; if (iv < g_ts.ivMin) g_ts.ivMin = iv; }
    g_ts.n++;
  }
  if (g_trackLog > 0) { g_trackLog--; Log("TRACKF pose for %+.2f periods vs submitted display | pose age %.2f ms | pose number %u (+%d) eye %d | since last submit %.2f ms | display step %.2f periods",
                                          offP, age, g_sentSeq, step, g_sentEye, iv, lastT ? (double)(t - lastT) / (double)per : 0.0); }
  lastQ = q.QuadPart; lastSeq = g_sentSeq; lastT = t; g_sentValid = false;
}
static void TrackWait(int64_t qpc) {
  static LARGE_INTEGER f; if (!f.QuadPart) QueryPerformanceFrequency(&f);
  static int64_t last; if (last) { double iv = (qpc - last) * 1000.0 / f.QuadPart; std::lock_guard<std::mutex> l(g_tsLock); g_ts.waitIvSum += iv; g_ts.waitIvSq += iv * iv; g_ts.waitN++; }
  last = qpc;
}
static void TrackStatsLog() {
  TrackStats s; { std::lock_guard<std::mutex> l(g_tsLock); s = g_ts; g_ts = TrackStats(); }
  if (!s.n) return;
  int m = s.ivN > 0 ? s.ivN : 1; double dAvg = s.dstepSum / m, dSd = sqrt((std::max)(0.0, s.dstepSq / m - dAvg * dAvg)); double ivAvg = s.ivSum / m, ivSd = sqrt((std::max)(0.0, s.ivSq / m - ivAvg * ivAvg));
  double wAvg = s.waitN ? s.waitIvSum / s.waitN : 0, wSd = s.waitN ? sqrt((std::max)(0.0, s.waitIvSq / s.waitN - wAvg * wAvg)) : 0;
  Log("TRACK submits %d | pose predicted for display (periods from submitted) -2:%d -1:%d 0:%d +1:%d +2:%d | pose number step 0:%d 1:%d 2:%d other:%d | pose age avg %.2f max %.2f ms | submit spacing avg %.2f sd %.2f min %.2f max %.2f ms | xrWaitFrame spacing avg %.2f sd %.2f ms | display time step avg %.2f sd %.2f periods",
      s.n, s.off[0], s.off[1], s.off[2], s.off[3], s.off[4], s.seqStep[0], s.seqStep[1], s.seqStep[2], s.seqStep[3], s.ageSum / s.n, s.ageMax, ivAvg, ivSd, s.ivMin < 1e8 ? s.ivMin : 0, s.ivMax, wAvg, wSd, dAvg, dSd);
}

// Lab `headsway amp_deg hz [slide_m]` (build 38, 2026-12-12): RigB's null headset never moves, and Steve sees Rebuilt
// Stereo noise only with head motion. Turns the located head about the vertical axis (and slides it sideways) by a sine,
// so every path downstream (eye cameras, rebuild, layer poses) sees real-looking head motion. 0 = off.
static std::atomic<float> g_swayAmp{0}, g_swayHz{0.5f}, g_swaySlide{0};
void XrHeadSway(float amp, float hz, float slide) { g_swayAmp = amp; g_swayHz = hz > 0 ? hz : 0.5f; g_swaySlide = slide; Log("CMD head sway %.2f deg at %.2f Hz, slide %.3f m", amp, g_swayHz.load(), slide); }
static void SwayApply(float pose[2][7], XrTime t) {
  float amp = g_swayAmp.load(), sl = g_swaySlide.load(); if (amp == 0 && sl == 0) return;
  double ph = 2.0 * 3.14159265358979 * g_swayHz.load() * (double)t * 1e-9;
  float a = (float)(amp * 3.14159265f / 180.f * sin(ph)), dx = (float)(sl * sin(ph));
  float cy = cosf(a * 0.5f), sy = sinf(a * 0.5f);  // rotation about +Y
  float cx = (pose[0][4] + pose[1][4]) * 0.5f, cz = (pose[0][6] + pose[1][6]) * 0.5f;
  for (int e = 0; e < 2; e++) {
    float x = pose[e][0], y = pose[e][1], z = pose[e][2], w = pose[e][3];
    // q' = qy * q, qy = (0, sy, 0, cy)
    pose[e][0] = cy * x + sy * z; pose[e][1] = cy * y + sy * w; pose[e][2] = cy * z - sy * x; pose[e][3] = cy * w - sy * y;
    float px = pose[e][4] - cx, pz = pose[e][6] - cz, ca = cosf(a), sa = sinf(a);
    pose[e][4] = cx + ca * px + sa * pz + dx; pose[e][6] = cz - sa * px + ca * pz;
  }
}
bool XrLocateEyes(float pose[2][7], float tans[2][4]) {
  if (!g_running) return false;
  XrTime t;
  { std::lock_guard<std::mutex> l(g_frameLock); t = g_frameTime; }
  if (!t) return false;
  XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO};
  li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
  // Paced: the game frame starts when xrWaitFrame returns and its picture is ready about one period later, in time for
  // that frame's display time. Read here before the worker's xrBeginFrame sets g_frameTime, the old t + period could be
  // one frame early or right, at random (a jitter in the predicted head pose).
  li.displayTime = g_pace && g_waitTime ? (XrTime)g_waitTime.load() + g_predictAdd.load() * g_periodNs.load() : t + g_periodNs.load();
  li.space = g_local;
  XrViewState vs{XR_TYPE_VIEW_STATE};
  XrView v[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
  uint32_t n = 0;
  if (XR_FAILED(p_xrLocateViews(g_sess, &li, &vs, 2, &n, v)) || n < 2) return false;
  { LARGE_INTEGER q; QueryPerformanceCounter(&q); g_locTarget = li.displayTime; g_locQpc = q.QuadPart; }
  if (!(vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT)) return false;
  for (int e = 0; e < 2; e++) {
    const XrPosef& p = v[e].pose;
    float o[7] = {p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w, p.position.x, p.position.y, p.position.z};
    memcpy(pose[e], o, sizeof o);
    tans[e][0] = tanf(-v[e].fov.angleLeft); tans[e][1] = tanf(v[e].fov.angleRight);
    tans[e][2] = tanf(v[e].fov.angleUp); tans[e][3] = tanf(-v[e].fov.angleDown);
  }
  SwayApply(pose, li.displayTime);
  return true;
}

// The eye cameras call this with the pose and tangents each eye was drawn with, so the projection layer
// tells the runtime exactly where each picture was taken from.
void XrSetDrawnView(int e, const float pose[7], const float tans[4]) {
  if (e < 0 || e > 1) return;
  XrView v{XR_TYPE_VIEW};
  v.pose.orientation = {pose[0], pose[1], pose[2], pose[3]};
  v.pose.position = {pose[4], pose[5], pose[6]};
  v.fov.angleLeft = -atanf(tans[0]); v.fov.angleRight = atanf(tans[1]);
  v.fov.angleUp = atanf(tans[2]); v.fov.angleDown = -atanf(tans[3]);
  std::lock_guard<std::mutex> l(g_viewLock);
  g_drawnViews[e] = v;
  if (e == 1) g_haveDrawn = true;
}
void XrSetProjection(bool on) { g_projection = on; Log("XR layer: %s", on ? "projection (eyes drawn from the headset pose)" : "stereo screen (two quads)"); }
