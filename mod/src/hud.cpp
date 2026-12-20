// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
//
// The game's HUD on its own room-fixed panel (Steve, 2026-12-05). The game draws its UI straight onto each eye picture
// (RenderUIEarly, RE_NOTES "Build 6, UI probes"), so there is no separate UI picture to take. Instead, while the game's
// UI drawers run for the left eye, the eye's render target view is swapped for one of our own transparent texture
// (OMSetRenderTargets, system d3d12 vtable, never game code). The right eye's drawers are skipped, so the 3D world in
// both eyes has no HUD, and our texture holds the HUD alone. capture.cpp copies it out after the right eye and xr.cpp
// shows it on a quad in the room.
#include <windows.h>
#include <d3d12.h>
#include <MinHook.h>
#include <cstring>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <string>
#include <cstdio>
#include "capture.h"
#include "hud.h"

extern void Log(const char* fmt, ...);

using OMSetFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*);
using DrawFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT);
using DrawIdxFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, INT, UINT);
using CreateRtvFn = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
static OMSetFn g_origOMSet;
static DrawFn g_origDraw;
static DrawIdxFn g_origDrawIdx;
static CreateRtvFn g_origCreateRtv;
static bool g_hooked;

struct RtvInfo { ID3D12Resource* res; DXGI_FORMAT fmt; };
static std::mutex g_mapLock;
static std::unordered_map<SIZE_T, RtvInfo> g_rtv;

// The last render targets bound on this thread (the UI drawers record on their own thread).
struct Bound { ID3D12GraphicsCommandList* cl = nullptr; UINT n = 0; D3D12_CPU_DESCRIPTOR_HANDLE rt[8] = {}; BOOL single = FALSE; bool hasDs = false; D3D12_CPU_DESCRIPTOR_HANDLE ds = {}; };
static thread_local Bound t_bound;
static thread_local bool t_inDrawer, t_redirect;
static thread_local SIZE_T t_eyeRtv;
static thread_local int t_omsets, t_draws, t_swaps;
static thread_local Bound t_saved;
static thread_local ID3D12GraphicsCommandList* t_hudList;  // the list whose render target is the HUD texture now (this thread)
// Lab 58s: the same per list, for every thread (the engine records one list on several threads).
static std::mutex g_hudListLock;
void PromptFixDraw(void* cl); void PromptFixBind(void* cl); void PromptFixUnbind(void* cl); void PromptFixInstall(void* dev, void* list);
void* UiOrig(int slot, void* core); void UiRegisterDetour(int slot, void* fn); void UiSlotBegin(void* cl); void UiSlotEnd(void* cl, char* out, size_t cap);
struct HudSess { DWORD tid; uint64_t f; uint32_t n[6]; };  // events while the HUD texture is bound: 0 EI 1 draw 2 mesh 3 dispatch 4 rebind 5 other threads
static std::unordered_map<ID3D12GraphicsCommandList*, HudSess> g_hudLists;
static std::atomic<int> g_hudListN{0};
static std::atomic<int> g_hudSessLog{0};
void HudSessLog(int n) { g_hudSessLog = n; Log("HUDSESS log the next %d HUD texture binds", n); }
// how: 0 bound now, 1 another target bound, 2 closed. why: what ended it (log only).
static void HudListSet(ID3D12GraphicsCommandList* cl, int how, const char* why) {
  if (how && g_hudListN.load() == 0) return;
  std::lock_guard<std::mutex> l(g_hudListLock);
  auto it = g_hudLists.find(cl);
  if (how == 0) { if (it != g_hudLists.end()) { it->second.n[4]++; return; } g_hudLists[cl] = {GetCurrentThreadId(), CapturePresentCount(), {}}; UiSlotBegin(cl); }
  else if (it != g_hudLists.end()) {
    if (g_hudSessLog.load() > 0) { g_hudSessLog--; const HudSess& h = it->second; char sl[900]; UiSlotEnd(cl, sl, sizeof sl);
      Log("HUDSESS list %p bound on thread %lu frame %llu, ended on thread %lu frame %llu by %s | EI %u draws %u mesh %u dispatch %u rebinds %u (of them on other threads %u) | vtable %p om %p ei %p close %p | slots%s", cl, h.tid, (unsigned long long)h.f,
          GetCurrentThreadId(), (unsigned long long)CapturePresentCount(), why, h.n[0], h.n[1], h.n[2], h.n[3], h.n[4], h.n[5], (void*)*(void***)cl, (*(void***)cl)[46], (*(void***)cl)[59], (*(void***)cl)[9], sl); }
    else UiSlotEnd(cl, nullptr, 0);
    g_hudLists.erase(it);
  }
  g_hudListN = (int)g_hudLists.size();
}
// True while the list's target is the HUD texture; counts the event (kind as in HudSess).
bool HudListCount(void* cl, int kind) {
  if (g_hudListN.load() == 0) return false;
  std::lock_guard<std::mutex> l(g_hudListLock);
  auto it = g_hudLists.find((ID3D12GraphicsCommandList*)cl);
  if (it == g_hudLists.end()) return false;
  it->second.n[kind]++; if (it->second.tid != GetCurrentThreadId()) it->second.n[5]++;
  return true;
}
bool HudListIs(void* cl);
void HudListClosed(void* cl) { HudListSet((ID3D12GraphicsCommandList*)cl, 2, "Close"); }
bool HudListCount(void* cl, int kind); void UiProbeAnyDraw(ID3D12GraphicsCommandList* cl); bool UiProbeArmed(); bool UiProbeDraw(ID3D12GraphicsCommandList* cl, bool indexed, UINT count, UINT inst); void UiProbeInstall(void* dev, void* list);

static std::atomic<int> g_mode{0};      // 0 off, 1 HUD on the panel
static std::atomic<int> g_probe{0};     // drawer calls left to log
// Two HUD textures, one per frame in turn: the panel copy reads last frame's while the game draws the next into the other.
static ID3D12Resource* g_texs[2];
static ID3D12DescriptorHeap* g_heap;
static D3D12_CPU_DESCRIPTOR_HANDLE g_rtvs[2];
static std::atomic<int> g_drawnIdx{0};
static std::atomic<bool> g_cvFailedFinal{false};  // the panel pass could not be made: no panel
static DXGI_FORMAT g_texFmt;
static std::atomic<uint64_t> g_clearedAt{~0ull};
static std::atomic<uint64_t> g_drawnAt{~0ull};
static std::mutex g_texLock;
float HudClearAlphaNow();
// The game's per-eye output targets (several, one per frame in flight), learnt from the per-eye copies capture.cpp sees.
// Measured 2026-12-05 (hudseq): per eye, on the render thread, the game binds the depth-of-field target (3068x1726 f63),
// runs the menus drawer, binds that eye's own UI target (eye size, RGBA8, one per frame in flight), runs the HUD drawer;
// the queued UI draws land in that UI target, and the post pass later joins it onto the eye picture (5216x2934 output).
// So the first eye-size bind after the left eye's menus drawer is the left eye's UI target: we swap it for ours.
static thread_local bool t_watchUi;
static std::atomic<ID3D12Resource*> g_leftUi{nullptr};
static std::atomic<int> g_playNow{0};  // the left eye's UI drawers ran in a play state this frame
void HudNoteEye(void*, int) {}
static bool EnsureTex(const D3D12_RESOURCE_DESC& like, DXGI_FORMAT fmt);
// Build 65: in the world map (and other popups) the game binds a display-size RGBA8 target (3840x2160 measured) right
// after the left eye's menus drawer and only then the eye's UI target. The watch took the first one, so every other
// frame the real UI target was not swapped and the map's UI landed in the eye picture as well as on the panel
// (HUDSTAT "menus drawer 240 (swapped 120)"; Steve, build 63: a second HUD glued to the headset). The watch now passes
// over a target that is not the HUD textures' size while that size was in use in the last 36 frames (uiwatch 0: old).
static std::atomic<int> g_watchSize{1}, g_watchPassed{0};
static bool WatchSizeOk(const D3D12_RESOURCE_DESC& rd);
void HudWatchSize(int on) { g_watchSize = on; Log("HUD UI target watch: %s", on ? "passes over targets of another size than the HUD textures (build 65)" : "takes the first big RGBA8 target (builds 8 to 64)"); }

// Sequence probe (hudseq n): per frame, every render target bind with its draw count, in order, plus where the UI drawers ran.
static std::atomic<int> g_seqFrames{0};
static std::mutex g_seqLock;
struct Seg { DWORD tid; ID3D12GraphicsCommandList* cl; ID3D12Resource* res; int w, h, f, draws; const char* mark; };
static std::vector<Seg> g_seq;
static uint64_t g_seqAt = ~0ull;
static void SeqFlushIfNewFrame() {
  uint64_t f = CapturePresentCount();
  if (g_seqAt == f) return;
  if (g_seqAt != ~0ull && !g_seq.empty()) {
    Log("HUDSEQ frame %llu, %zu binds", (unsigned long long)g_seqAt, g_seq.size());
    std::string line; char b[200];
    for (auto& g : g_seq) {
      if (g.mark) snprintf(b, sizeof b, " <%s t%lu %p>", g.mark, g.tid, (void*)g.cl);
      else if (g.w < 1000 && !g.draws) continue;
      else snprintf(b, sizeof b, " [t%lu %p %p %dx%d f%d: %d]", g.tid, (void*)g.cl, (void*)g.res, g.w, g.h, g.f, g.draws);
      line += b; if (line.size() > 3000) { Log("HUDSEQ%s", line.c_str()); line.clear(); }
    }
    if (!line.empty()) Log("HUDSEQ%s", line.c_str());
    g_seqFrames--;
  }
  g_seq.clear(); g_seqAt = f;
}
static void SeqDraw(ID3D12GraphicsCommandList* cl) {
  std::lock_guard<std::mutex> l(g_seqLock);
  for (auto it = g_seq.rbegin(); it != g_seq.rend(); ++it) if (it->cl == cl && !it->mark) { it->draws++; return; }
}
static void SeqMark(const char* m) {
  std::lock_guard<std::mutex> l(g_seqLock); SeqFlushIfNewFrame();
  if (g_seqFrames.load() > 0) g_seq.push_back({GetCurrentThreadId(), nullptr, nullptr, 0, 0, 0, 0, m});
}
void HudSeq(int frames) { g_seqFrames = frames; }
static void STDMETHODCALLTYPE HookCreateRtv(ID3D12Device* d, ID3D12Resource* r, const D3D12_RENDER_TARGET_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h) {
  g_origCreateRtv(d, r, v, h);
  if (!r) return;
  DXGI_FORMAT f = v ? v->Format : r->GetDesc().Format;
  std::lock_guard<std::mutex> l(g_mapLock); g_rtv[h.ptr] = {r, f};
}
static bool LookRtv(SIZE_T h, RtvInfo* out) {
  std::lock_guard<std::mutex> l(g_mapLock);
  auto it = g_rtv.find(h); if (it == g_rtv.end()) return false; *out = it->second; return true;
}
static void STDMETHODCALLTYPE HookOMSet(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE* rt, BOOL single, const D3D12_CPU_DESCRIPTOR_HANDLE* ds) {
  if (t_inDrawer) ++t_omsets;
  bool done = false;
  if (g_mode.load() && g_playNow.load() && rt && n == 1) {
    RtvInfo ri{};
    if (LookRtv(rt[0].ptr, &ri)) {
      D3D12_RESOURCE_DESC rd = ri.res->GetDesc();
      bool isUi = ri.res == g_leftUi.load();
      if (!isUi && t_watchUi && rd.Width >= 1600 && rd.Height >= 900 && ri.fmt == DXGI_FORMAT_R8G8B8A8_UNORM && WatchSizeOk(rd)) {
        isUi = true; t_watchUi = false;
        if (g_leftUi.exchange(ri.res) != ri.res) { static std::atomic<int> told{0}; if (told++ < 40) Log("HUD left eye UI target %p %llux%u f%d on list %p", ri.res, rd.Width, rd.Height, (int)ri.fmt, cl); }
      }
      if (isUi && EnsureTex(rd, ri.fmt)) {
        uint64_t f = CapturePresentCount();
        int ti = (int)(f & 1);
        if (g_clearedAt.exchange(f) != f) { const float z[4] = {0, 0, 0, HudClearAlphaNow()}; cl->ClearRenderTargetView(g_rtvs[ti], z, 0, nullptr); }
        g_drawnIdx = ti;
        g_drawnAt = f; ++t_swaps;
        g_origOMSet(cl, 1, &g_rtvs[ti], FALSE, ds); done = true;
      }
    }
  }
  if (!done) g_origOMSet(cl, n, rt, single, ds);
  if (done) t_hudList = cl; else if (t_hudList == cl) t_hudList = nullptr;
  if (done) PromptFixBind(cl); else PromptFixUnbind(cl);
  if (UiProbeArmed()) {
    if (done) { HudListSet(cl, 0, ""); void UiSlotCheck(void*); UiSlotCheck(cl); }
    else if (g_hudListN.load()) { char why[160]; RtvInfo ri{}; bool k = rt && n && LookRtv(rt[0].ptr, &ri); D3D12_RESOURCE_DESC d{}; if (k) d = ri.res->GetDesc();
      snprintf(why, sizeof why, "OMSet n%u rt %p %llux%u f%d ds %d", n, k ? (void*)ri.res : nullptr, d.Width, d.Height, (int)ri.fmt, ds != nullptr); HudListSet(cl, 1, why); }
  }
  if (g_seqFrames.load() > 0) {
    RtvInfo ri{}; bool k = rt && n && LookRtv(rt[0].ptr, &ri);
    D3D12_RESOURCE_DESC d{}; if (k) d = ri.res->GetDesc();
    std::lock_guard<std::mutex> l(g_seqLock); SeqFlushIfNewFrame();
    if (g_seqFrames.load() > 0) g_seq.push_back({GetCurrentThreadId(), cl, k ? ri.res : nullptr, (int)d.Width, (int)d.Height, (int)ri.fmt, 0, nullptr});
  }
  Bound& b = t_bound;
  b.cl = cl; b.n = n > 8 ? 8 : n; b.single = single;
  if (rt) for (UINT i = 0; i < b.n; i++) b.rt[i] = single ? rt[0] : rt[i];
  b.single = FALSE;
  b.hasDs = ds != nullptr; if (ds) b.ds = *ds;
}
void PerfOnList(void* cl); bool PerfSkipCall(void* cl); void PerfInstallListHooks(void** lv);  // perf.cpp, lab only
static void STDMETHODCALLTYPE HookDraw(ID3D12GraphicsCommandList* cl, UINT a, UINT b, UINT c, UINT d) { PromptFixDraw(cl); PerfOnList(cl); if (PerfSkipCall(cl)) return; if (t_inDrawer) ++t_draws; if (UiProbeArmed()) { UiProbeAnyDraw(cl); if (HudListCount(cl, 1) && !UiProbeDraw(cl, false, a, b)) return; } ((DrawFn)UiOrig(12, (void*)g_origDraw))(cl, a, b, c, d); if (g_seqFrames.load() > 0) SeqDraw(cl); }
static void STDMETHODCALLTYPE HookDrawIdx(ID3D12GraphicsCommandList* cl, UINT a, UINT b, UINT c, INT d, UINT e) { PromptFixDraw(cl); PerfOnList(cl); if (PerfSkipCall(cl)) return; if (t_inDrawer) ++t_draws; if (UiProbeArmed()) { UiProbeAnyDraw(cl); if (HudListCount(cl, 1) && !UiProbeDraw(cl, true, a, b)) return; } ((DrawIdxFn)UiOrig(13, (void*)g_origDrawIdx))(cl, a, b, c, d, e); if (g_seqFrames.load() > 0) SeqDraw(cl); }

void HudInstallHooks(void* devv, void* listv) {
  auto* dev = (ID3D12Device*)devv; auto* cl = (ID3D12GraphicsCommandList*)listv;
  void** lv = *reinterpret_cast<void***>(cl);
  void** dv = *reinterpret_cast<void***>(dev);
  MH_STATUS a = MH_CreateHook(lv[46], (void*)&HookOMSet, (void**)&g_origOMSet);
  UiRegisterDetour(12, (void*)&HookDraw); UiRegisterDetour(13, (void*)&HookDrawIdx);
  MH_STATUS b = MH_CreateHook(lv[12], (void*)&HookDraw, (void**)&g_origDraw);
  MH_STATUS c = MH_CreateHook(lv[13], (void*)&HookDrawIdx, (void**)&g_origDrawIdx);
  MH_STATUS d = MH_CreateHook(dv[20], (void*)&HookCreateRtv, (void**)&g_origCreateRtv);
  if (a == MH_OK) a = MH_EnableHook(lv[46]);
  if (b == MH_OK) b = MH_EnableHook(lv[12]);
  if (c == MH_OK) c = MH_EnableHook(lv[13]);
  if (d == MH_OK) d = MH_EnableHook(dv[20]);
  PerfInstallListHooks(lv);
  UiProbeInstall(devv, listv);  // lab only (vrlab_uiprobe.txt)
  PromptFixInstall(devv, listv);
  g_hooked = a == MH_OK && d == MH_OK;
  Log("HUD hooks OMSetRenderTargets %s Draw %s DrawIndexed %s CreateRenderTargetView %s", MH_StatusToString(a), MH_StatusToString(b), MH_StatusToString(c), MH_StatusToString(d));
}

bool HudDrawingNow() { return t_hudList != nullptr; }
bool HudListIs(void* cl) { if (g_hudListN.load() == 0) return false; std::lock_guard<std::mutex> l(g_hudListLock); return g_hudLists.count((ID3D12GraphicsCommandList*)cl) != 0; }
void HudSetMode(int m) { g_mode = m; Log("HUD panel mode %d", m); }
int HudMode() { return g_mode; }
void HudProbe(int n) { g_probe = n; }
// The HUD texture holds this frame's HUD (or last frame's): false when the game drew no UI lately, so a stale HUD never shows.
bool HudFresh() { uint64_t d = g_drawnAt.load(), f = CapturePresentCount(); return d != ~0ull && f - d <= 2; }

static ID3D12Resource* g_retired[8]; static uint64_t g_retiredAt[8], g_texMatchAt, g_texMadeAt;
static bool EnsureTex(const D3D12_RESOURCE_DESC& like, DXGI_FORMAT fmt) {
  std::lock_guard<std::mutex> l(g_texLock);
  if (g_texs[1]) {
    D3D12_RESOURCE_DESC o = g_texs[0]->GetDesc();
    uint64_t now = CapturePresentCount();
    if (o.Width == like.Width && o.Height == like.Height && g_texFmt == fmt) { g_texMatchAt = now; return true; }
    // Build 61: the UI target can change size mid-run (Screen with depth in a level draws the UI 16:9, 4208x2368, while
    // the hub and 3D world use the headset shape). Build 62: the world map and popups draw UI at two sizes in turn every
    // frame; build 61 remade the textures each time and leaked them (video memory full, 24 fps, then a hang on RigA).
    // Now the textures change size only when the current size has not been used for 36 frames, at most once a second,
    // and only when a slot is free to keep the old pair until the GPU is surely done with it (300 frames).
    for (int k = 0; k < 8; k++) if (g_retired[k] && now - g_retiredAt[k] > 300) { g_retired[k]->Release(); g_retired[k] = nullptr; }
    if (now - g_texMatchAt < 36 || now - g_texMadeAt < 72) return false;
    int fr[2], nf = 0; for (int k = 0; k < 8 && nf < 2; k++) if (!g_retired[k]) fr[nf++] = k;
    if (nf < 2) return false;
    static std::atomic<int> told{0};
    if (told++ < 20) Log("HUD UI target size %llux%u f%d (HUD textures were %llux%u f%d): new HUD textures", like.Width, like.Height, (int)fmt, o.Width, o.Height, (int)g_texFmt);
    for (int i = 0; i < 2; i++) { g_retired[fr[i]] = g_texs[i]; g_retiredAt[fr[i]] = now; g_texs[i] = nullptr; }
  }
  auto* dev = (ID3D12Device*)CaptureGameDevice();
  if (!dev) return false;
  if (!g_heap) {
    D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = 2;
    if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_heap)))) { Log("HUD no RTV heap"); return false; }
    g_rtvs[0] = g_rtvs[1] = g_heap->GetCPUDescriptorHandleForHeapStart();
    g_rtvs[1].ptr += dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  }
  D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = like.Width; d.Height = like.Height;
  d.DepthOrArraySize = 1; d.MipLevels = 1; d.Format = fmt; d.SampleDesc.Count = 1; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  D3D12_CLEAR_VALUE cv{}; cv.Format = fmt; cv.Color[3] = 1.0f;
  for (int i = 0; i < 2; i++) {
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&g_texs[i])))) { Log("HUD could not make the HUD textures %llux%u f%d", like.Width, like.Height, (int)fmt); return false; }
    D3D12_RENDER_TARGET_VIEW_DESC rv{}; rv.Format = fmt; rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    g_origCreateRtv(dev, g_texs[i], &rv, g_rtvs[i]);
  }
  g_texFmt = fmt; g_texMadeAt = g_texMatchAt = CapturePresentCount();
  Log("HUD own HUD textures 2 x %llux%u format %d", like.Width, like.Height, (int)fmt);
  return true;
}
static bool WatchSizeOk(const D3D12_RESOURCE_DESC& rd) {
  if (!g_watchSize.load()) return true;
  std::lock_guard<std::mutex> l(g_texLock);
  if (!g_texs[1]) return true;
  D3D12_RESOURCE_DESC o = g_texs[0]->GetDesc();
  if (o.Width == rd.Width && o.Height == rd.Height) return true;
  if (CapturePresentCount() - g_texMatchAt >= 36) return true;   // the UI really changed size: EnsureTex remakes the textures
  g_watchPassed++; return false;
}
// The HUD texture the game finished last (RENDER_TARGET state), for the panel copy on the XR thread.
void* HudLastTex(int* w, int* h, int* fmt) {
  std::lock_guard<std::mutex> l(g_texLock);  // build 61: the textures can be remade when the UI target changes size
  if (!g_texs[1] || !HudFresh() || g_cvFailedFinal) return nullptr;
  ID3D12Resource* t = g_texs[g_drawnIdx.load()];
  D3D12_RESOURCE_DESC d = t->GetDesc(); *w = (int)d.Width / 2; *h = (int)d.Height / 2; *fmt = (int)d.Format; return t;
}

// eye 1 left, 2 right. inPlay: the game is in a play state with the 3D world shown (the HUD would ride on the head).
// Returns 0 skip the drawer, 1 draw it as the game does, 2 draw it (redirected; call HudLeave after).
int AltMode();
std::atomic<int> g_hudAnyEye{1};  // build 100 lab: `hudeye 0|1`
int HudEnter(int eye, bool on3D, bool playState, const char* which) {
  bool inPlay = on3D;
  t_inDrawer = true; t_omsets = t_draws = t_swaps = 0;
  if (g_seqFrames.load() > 0) SeqMark(eye == 1 ? (which[0] == 'H' ? "HUD L" : "menus L") : (which[0] == 'H' ? "HUD R" : "menus R"));
  int probe = g_probe.load() > 0 ? g_probe-- : 0;
  if (probe) {
    RtvInfo ri{}; bool known = t_bound.n && LookRtv(t_bound.rt[0].ptr, &ri);
    if (known) { D3D12_RESOURCE_DESC d = ri.res->GetDesc(); Log("HUDPROBE %s eye %d play %d thread %lu list %p bound %u: %p %llux%u res f%d view f%d ds %d", which, eye, inPlay, GetCurrentThreadId(), t_bound.cl, t_bound.n, ri.res, d.Width, d.Height, (int)d.Format, (int)ri.fmt, t_bound.hasDs); }
    else Log("HUDPROBE %s eye %d play %d thread %lu list %p bound %u: handle %llx not known", which, eye, inPlay, GetCurrentThreadId(), t_bound.cl, t_bound.n, (unsigned long long)(t_bound.n ? t_bound.rt[0].ptr : 0));
  }
  bool hide = playState && !g_mode;      // Hidden: no HUD while playing; menus, loading and videos still on the panel
  if (eye == 1) g_playNow = on3D && !hide && g_hooked;
  if (!on3D) return 1;                   // flat screen, or the HUD set to follow the head: as the game draws it
  if (hide) return 0;
  if (!g_hooked) return 1;
  // Build 100 lab (hudeye 1): in one eye a tick (Rebuilt, Own) the engine draws one eye a frame, so a left-eye-only panel
  // got the UI every other frame (36 Hz at 72 Hz: Steve's world prompts judder in panning, HUDSTAT 240 calls in 6.7 s).
  // With hudeye 1 the drawn eye's UI goes to the panel on every frame.
  if (eye != 1 && !(g_hudAnyEye.load() && AltMode() >= 1)) return 0;  // the right eye draws no UI; the left eye's UI target is swapped for the HUD texture (HookOMSet)
  if (which[0] == 'm') t_watchUi = true;
  return 1;
}
void HudLeave(int how, const char* which) {
  if (which[0] == 'H') t_watchUi = false;  // the UI target is bound between the two drawers; never catch a later target
  if (how == 2) {
    t_redirect = false;
    g_origOMSet(t_saved.cl, t_saved.n, t_saved.rt, FALSE, t_saved.hasDs ? &t_saved.ds : nullptr);
    t_bound = t_saved;
  }
  { static std::atomic<int> nH{0}, sH{0}, nM{0}, sM{0}, play{0};   // build 59: HUDSTAT, why a level's HUD stays in the eye
    if (how) { if (which[0] == 'H') { nH++; if (t_swaps) sH++; } else { nM++; if (t_swaps) sM++; } if (g_playNow.load()) play++; }
    if (nH.load() >= 240) Log("HUDSTAT HUD drawer %d (swapped %d), menus drawer %d (swapped %d), play %d, left UI %p, mode %d", nH.exchange(0), sH.exchange(0), nM.exchange(0), sM.exchange(0), play.exchange(0), (void*)g_leftUi.load(), g_mode.load()); }
    if (g_watchPassed.load() >= 240) Log("HUDSTAT UI target watch passed over %d targets of another size", g_watchPassed.exchange(0));
  static std::atomic<int> told{0};
  if ((how == 2 && told++ < 4) || g_probe.load() > 0) Log("HUD %s drawer done (%s): %d target binds, %d draws, %d swapped", which, how == 2 ? "on the panel" : how == 1 ? "normal" : "skipped", t_omsets, t_draws, t_swaps);
  t_inDrawer = false;
}

// ---- alpha for the headset ----
// The game keeps the UI target's alpha as how much of the picture shows through (cleared to 1, each UI draw multiplies
// it down), and joins it as picture * alpha + UI. OpenXR wants coverage, so the copy to the panel's swapchain image is
// a small full-screen draw: colour as it is (already premultiplied), alpha = 1 - alpha.
#include <d3dcompiler.h>
static std::atomic<float> g_clearAlpha{1.0f};
static std::atomic<int> g_convert{1};
void HudClearAlpha(float a) { g_clearAlpha = a; Log("HUD clear alpha %.2f", a); }
void HudConvertMode(int on) { g_convert = on; Log("HUD alpha conversion %d", on); }
float HudClearAlphaNow() { return g_clearAlpha; }
static ID3D12RootSignature* g_cvRoot;
static ID3D12PipelineState* g_cvPso;
static DXGI_FORMAT g_cvFmt;
static ID3D12DescriptorHeap *g_cvSrvHeap, *g_cvRtvHeap;
static UINT g_cvRtvStep;
static bool g_cvFailed;
static const char* kCvSrc =
    "Texture2D<float4> t : register(t0);\n"
    "cbuffer k : register(b0) { uint invert; };\n"
    "float4 vs(uint i : SV_VertexID) : SV_Position { float2 p = float2((i << 1) & 2, i & 2); return float4(p * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
    "float3 lin(float3 c) { return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }\n"
    "float4 ps(float4 p : SV_Position) : SV_Target { int2 q = int2(p.xy) * 2;\n"
    "  float4 c = (t.Load(int3(q, 0)) + t.Load(int3(q + int2(1, 0), 0)) + t.Load(int3(q + int2(0, 1), 0)) + t.Load(int3(q + int2(1, 1), 0))) * 0.25;\n"
    "  float a = invert ? 1 - c.a : c.a; float3 rgb = SRGB ? lin(c.rgb) : c.rgb;\n"
    "  if (a < 0.01) return float4(0, 0, 0, 0);\n"
    "  return float4(min(rgb, a), a); }\n";
static bool CvSetup(ID3D12Device* dev, DXGI_FORMAT fmt) {
  if (g_cvPso && g_cvFmt == fmt) return true;
  if (g_cvFailed) return false;
  g_cvFailed = true;
  HMODULE dc = LoadLibraryW(L"d3dcompiler_47.dll");
  auto compile = dc ? (decltype(&D3DCompile))GetProcAddress(dc, "D3DCompile") : nullptr;
  if (!compile) { Log("HUD no d3dcompiler_47"); return false; }
  ID3DBlob *vs = nullptr, *ps = nullptr, *err = nullptr;
  // An sRGB render target encodes on write: decode first so the panel gets the game's own bytes.
  bool srgb = fmt == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
  D3D_SHADER_MACRO mac[] = {{"SRGB", srgb ? "1" : "0"}, {nullptr, nullptr}};
  if (FAILED(compile(kCvSrc, strlen(kCvSrc), "hud", mac, nullptr, "vs", "vs_5_0", 0, 0, &vs, &err)) ||
      FAILED(compile(kCvSrc, strlen(kCvSrc), "hud", mac, nullptr, "ps", "ps_5_0", 0, 0, &ps, &err))) {
    Log("HUD shader compile failed %s", err ? (const char*)err->GetBufferPointer() : ""); return false;
  }
  D3D12_DESCRIPTOR_RANGE rg{}; rg.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; rg.NumDescriptors = 1;
  D3D12_ROOT_PARAMETER rp{}; rp.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; rp.DescriptorTable.NumDescriptorRanges = 1;
  rp.DescriptorTable.pDescriptorRanges = &rg; rp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  D3D12_ROOT_PARAMETER rps[2] = {rp, {}};
  rps[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; rps[1].Constants.Num32BitValues = 1; rps[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  D3D12_ROOT_SIGNATURE_DESC rd{}; rd.NumParameters = 2; rd.pParameters = rps;
  ID3DBlob* rs = nullptr;
  using SerFn = HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**, ID3DBlob**);
  auto ser = (SerFn)GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12SerializeRootSignature");
  if (!ser || FAILED(ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &rs, &err)) ||
      FAILED(dev->CreateRootSignature(0, rs->GetBufferPointer(), rs->GetBufferSize(), IID_PPV_ARGS(&g_cvRoot)))) { Log("HUD root signature failed"); return false; }
  D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
  pd.pRootSignature = g_cvRoot;
  pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()}; pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
  pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  pd.SampleMask = 0xFFFFFFFF;
  pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; pd.RasterizerState.DepthClipEnable = TRUE;
  pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  pd.NumRenderTargets = 1; pd.RTVFormats[0] = fmt; pd.SampleDesc.Count = 1;
  if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_cvPso)))) { Log("HUD pipeline failed (format %d)", (int)fmt); return false; }
  D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 1; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_cvSrvHeap)))) return false;
  hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = 8; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
  if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_cvRtvHeap)))) return false;
  g_cvRtvStep = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  g_cvFmt = fmt; g_cvFailed = false;
  Log("HUD alpha conversion pass ready (format %d)", (int)fmt);
  return true;
}
// src: the HUD texture the game finished last (RENDER_TARGET), dst: the panel's swapchain image at half its size
// (RENDER_TARGET), on the XR thread's own list. Each panel pixel is the average of 2x2 HUD pixels.
bool HudConvert(void* listv, void* srcv, void* dstv, int imageIndex, int w, int h, int fmt) {
  if (imageIndex < 0 || imageIndex >= 8) return false;
  auto* list = (ID3D12GraphicsCommandList*)listv; auto* src = (ID3D12Resource*)srcv; auto* dst = (ID3D12Resource*)dstv;
  auto* dev = (ID3D12Device*)CaptureGameDevice();
  if (!dev || !CvSetup(dev, (DXGI_FORMAT)fmt)) { g_cvFailedFinal = true; return false; }
  D3D12_SHADER_RESOURCE_VIEW_DESC sv{}; sv.Format = src->GetDesc().Format; sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sv.Texture2D.MipLevels = 1;
  dev->CreateShaderResourceView(src, &sv, g_cvSrvHeap->GetCPUDescriptorHandleForHeapStart());
  D3D12_CPU_DESCRIPTOR_HANDLE rtv = g_cvRtvHeap->GetCPUDescriptorHandleForHeapStart(); rtv.ptr += (SIZE_T)imageIndex * g_cvRtvStep;
  D3D12_RENDER_TARGET_VIEW_DESC rv{}; rv.Format = (DXGI_FORMAT)fmt; rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
  if (g_origCreateRtv) g_origCreateRtv(dev, dst, &rv, rtv); else dev->CreateRenderTargetView(dst, &rv, rtv);
  D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = src; b.Transition.Subresource = 0;
  b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  list->ResourceBarrier(1, &b);
  list->SetGraphicsRootSignature(g_cvRoot);
  list->SetPipelineState(g_cvPso);
  list->SetDescriptorHeaps(1, &g_cvSrvHeap);
  list->SetGraphicsRootDescriptorTable(0, g_cvSrvHeap->GetGPUDescriptorHandleForHeapStart());
  list->SetGraphicsRoot32BitConstant(1, g_convert.load() ? 1u : 0u, 0);
  D3D12_VIEWPORT vp{0, 0, (float)w, (float)h, 0, 1}; D3D12_RECT sc{0, 0, w, h};
  list->RSSetViewports(1, &vp); list->RSSetScissorRects(1, &sc);
  if (g_origOMSet) g_origOMSet(list, 1, &rtv, FALSE, nullptr); else list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
  list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  if (g_origDraw) g_origDraw(list, 3, 1, 0, 0); else list->DrawInstanced(3, 1, 0, 0);
  std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
  list->ResourceBarrier(1, &b);
  return true;
}
