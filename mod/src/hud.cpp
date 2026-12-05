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

static std::atomic<int> g_mode{0};      // 0 off, 1 HUD on the panel
static std::atomic<int> g_probe{0};     // drawer calls left to log
static ID3D12Resource* g_tex;
static ID3D12DescriptorHeap* g_heap;
static D3D12_CPU_DESCRIPTOR_HANDLE g_texRtv;
static DXGI_FORMAT g_texFmt;
static std::atomic<uint64_t> g_clearedAt{~0ull};
static std::atomic<uint64_t> g_drawnAt{~0ull};
static std::mutex g_texLock;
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
      if (!isUi && t_watchUi && rd.Width >= 1600 && rd.Height >= 900 && ri.fmt == DXGI_FORMAT_R8G8B8A8_UNORM) {
        isUi = true; t_watchUi = false;
        if (g_leftUi.exchange(ri.res) != ri.res) { static std::atomic<int> told{0}; if (told++ < 6) Log("HUD left eye UI target %p %llux%u f%d on list %p", ri.res, rd.Width, rd.Height, (int)ri.fmt, cl); }
      }
      if (isUi && EnsureTex(rd, ri.fmt)) {
        uint64_t f = CapturePresentCount();
        if (g_clearedAt.exchange(f) != f) { const float z[4] = {0, 0, 0, 0}; cl->ClearRenderTargetView(g_texRtv, z, 0, nullptr); }
        g_drawnAt = f; ++t_swaps;
        g_origOMSet(cl, 1, &g_texRtv, FALSE, ds); done = true;
      }
    }
  }
  if (!done) g_origOMSet(cl, n, rt, single, ds);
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
static void STDMETHODCALLTYPE HookDraw(ID3D12GraphicsCommandList* cl, UINT a, UINT b, UINT c, UINT d) { if (t_inDrawer) ++t_draws; g_origDraw(cl, a, b, c, d); if (g_seqFrames.load() > 0) SeqDraw(cl); }
static void STDMETHODCALLTYPE HookDrawIdx(ID3D12GraphicsCommandList* cl, UINT a, UINT b, UINT c, INT d, UINT e) { if (t_inDrawer) ++t_draws; g_origDrawIdx(cl, a, b, c, d, e); if (g_seqFrames.load() > 0) SeqDraw(cl); }

void HudInstallHooks(void* devv, void* listv) {
  auto* dev = (ID3D12Device*)devv; auto* cl = (ID3D12GraphicsCommandList*)listv;
  void** lv = *reinterpret_cast<void***>(cl);
  void** dv = *reinterpret_cast<void***>(dev);
  MH_STATUS a = MH_CreateHook(lv[46], (void*)&HookOMSet, (void**)&g_origOMSet);
  MH_STATUS b = MH_CreateHook(lv[12], (void*)&HookDraw, (void**)&g_origDraw);
  MH_STATUS c = MH_CreateHook(lv[13], (void*)&HookDrawIdx, (void**)&g_origDrawIdx);
  MH_STATUS d = MH_CreateHook(dv[20], (void*)&HookCreateRtv, (void**)&g_origCreateRtv);
  if (a == MH_OK) a = MH_EnableHook(lv[46]);
  if (b == MH_OK) b = MH_EnableHook(lv[12]);
  if (c == MH_OK) c = MH_EnableHook(lv[13]);
  if (d == MH_OK) d = MH_EnableHook(dv[20]);
  g_hooked = a == MH_OK && d == MH_OK;
  Log("HUD hooks OMSetRenderTargets %s Draw %s DrawIndexed %s CreateRenderTargetView %s", MH_StatusToString(a), MH_StatusToString(b), MH_StatusToString(c), MH_StatusToString(d));
}

void HudSetMode(int m) { g_mode = m; Log("HUD panel mode %d", m); }
int HudMode() { return g_mode; }
void HudProbe(int n) { g_probe = n; }
// The HUD texture holds this frame's HUD (or last frame's): false when the game drew no UI lately, so a stale HUD never shows.
bool HudFresh() { uint64_t d = g_drawnAt.load(), f = CapturePresentCount(); return d != ~0ull && f - d <= 2; }

static bool EnsureTex(const D3D12_RESOURCE_DESC& like, DXGI_FORMAT fmt) {
  std::lock_guard<std::mutex> l(g_texLock);
  if (g_tex) {
    D3D12_RESOURCE_DESC o = g_tex->GetDesc();
    if (o.Width == like.Width && o.Height == like.Height && g_texFmt == fmt) return true;
    return false;  // size change mid-run: keep the old one, logged by the caller
  }
  auto* dev = (ID3D12Device*)CaptureGameDevice();
  if (!dev) return false;
  if (!g_heap) {
    D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = 1;
    if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_heap)))) { Log("HUD no RTV heap"); return false; }
    g_texRtv = g_heap->GetCPUDescriptorHandleForHeapStart();
  }
  D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = like.Width; d.Height = like.Height;
  d.DepthOrArraySize = 1; d.MipLevels = 1; d.Format = fmt; d.SampleDesc.Count = 1; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  D3D12_CLEAR_VALUE cv{}; cv.Format = fmt;
  if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&g_tex)))) { Log("HUD could not make the HUD texture %llux%u f%d", like.Width, like.Height, (int)fmt); return false; }
  D3D12_RENDER_TARGET_VIEW_DESC rv{}; rv.Format = fmt; rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
  g_origCreateRtv(dev, g_tex, &rv, g_texRtv);
  g_texFmt = fmt;
  CaptureSetUi(g_tex, (int)D3D12_RESOURCE_STATE_RENDER_TARGET);
  Log("HUD own HUD texture %llux%u format %d", like.Width, like.Height, (int)fmt);
  return true;
}

// eye 1 left, 2 right. inPlay: the game is in a play state with the 3D world shown (the HUD would ride on the head).
// Returns 0 skip the drawer, 1 draw it as the game does, 2 draw it (redirected; call HudLeave after).
int HudEnter(int eye, bool inPlay, const char* which) {
  t_inDrawer = true; t_omsets = t_draws = t_swaps = 0;
  if (g_seqFrames.load() > 0) SeqMark(eye == 1 ? (which[0] == 'H' ? "HUD L" : "menus L") : (which[0] == 'H' ? "HUD R" : "menus R"));
  int probe = g_probe.load() > 0 ? g_probe-- : 0;
  if (probe) {
    RtvInfo ri{}; bool known = t_bound.n && LookRtv(t_bound.rt[0].ptr, &ri);
    if (known) { D3D12_RESOURCE_DESC d = ri.res->GetDesc(); Log("HUDPROBE %s eye %d play %d thread %lu list %p bound %u: %p %llux%u res f%d view f%d ds %d", which, eye, inPlay, GetCurrentThreadId(), t_bound.cl, t_bound.n, ri.res, d.Width, d.Height, (int)d.Format, (int)ri.fmt, t_bound.hasDs); }
    else Log("HUDPROBE %s eye %d play %d thread %lu list %p bound %u: handle %llx not known", which, eye, inPlay, GetCurrentThreadId(), t_bound.cl, t_bound.n, (unsigned long long)(t_bound.n ? t_bound.rt[0].ptr : 0));
  }
  if (eye == 1) g_playNow = inPlay && g_mode && g_hooked;
  if (!inPlay) return 1;                 // menus, or the HUD set to follow the head: as the game draws it
  if (!g_mode || !g_hooked) return 0;    // HUD hidden in the 3D world
  if (eye != 1) return 0;  // the right eye draws no UI; the left eye's UI target is swapped for the HUD texture (HookOMSet)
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
  static std::atomic<int> told{0};
  if ((how == 2 && told++ < 4) || g_probe.load() > 0) Log("HUD %s drawer done (%s): %d target binds, %d draws, %d swapped", which, how == 2 ? "on the panel" : how == 1 ? "normal" : "skipped", t_omsets, t_draws, t_swaps);
  t_inDrawer = false;
}
