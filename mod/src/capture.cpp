#include <intrin.h>
#include <algorithm>
// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
// Adapted from RiftApartVR's capture.cpp (same author, MIT).
//
// D3D12 side for the lab: finds the game's direct queue and its Present by hooking the system d3d12 and dxgi
// vtables (never game code), and copies the back buffer to a BMP on request, from the game's own image,
// so stereo checks do not depend on a desktop screenshot of a scaled window.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <MinHook.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include <mutex>
#include <cmath>
#include <cstring>
#include "capture.h"
#include "hud.h"

extern void Log(const char* fmt, ...);
int AltMode(); bool EyePairCams(float cams[2][16]); bool RbRecord(ID3D12GraphicsCommandList* l, int slot, int e, ID3D12Resource* const eye[2], const float cams[2][16], bool writeEye);
ID3D12Resource* RbOutTex(); ID3D12Resource* RbHeldTex(int e); bool EyePairCamsAny(float cams[2][16]); int AltCurEye(); int AltDrawEye();

static ID3D12Device* g_device;
static std::atomic<ID3D12CommandQueue*> g_queue{nullptr};
static std::atomic<uint64_t> g_presents{0};
static std::atomic<bool> g_ready{false};

using ExecuteFn = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
static ExecuteFn g_origExecute;
static PresentFn g_origPresent;
static Present1Fn g_origPresent1;

static std::atomic<std::wstring*> g_snapPath{nullptr};

// ---- copy tracing: which textures does the game copy, and grab one of them right after its copy ----
using CopyRegionFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, const D3D12_TEXTURE_COPY_LOCATION*, UINT, UINT, UINT,
                                              const D3D12_TEXTURE_COPY_LOCATION*, const D3D12_BOX*);
using CopyResourceFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*);
static CopyRegionFn g_origCopyRegion;
static CopyResourceFn g_origCopyResource;
static std::atomic<int> g_traceFrames{0};
static std::atomic<int> g_copyIndex{0};       // copies into big textures since the last Present
static std::atomic<int> g_grabIndex{-1};      // which big copy of the next frame to grab
static std::atomic<int> g_grabArmed{0};
struct Grab { ID3D12Resource* buf = nullptr; D3D12_PLACED_SUBRESOURCE_FOOTPRINT print{}; int format = 0; std::wstring path; uint64_t at = 0; };
static std::mutex g_grabLock;
static std::vector<Grab> g_grabs;
static std::wstring g_grabName;
static std::atomic<int> g_eyeReq{0};     // set by command, turned into g_eyeArmed at the next Present
static std::atomic<int> g_eyeArmed{0};   // number of eye copies still to grab this frame
static std::wstring g_eyeName;
static int g_eyeSeen;

// ---- VR eyes: every frame, each eye copy (mode 4) is copied on into one of our own textures, in the game's list ----
static std::atomic<bool> g_eyesOn{false};
static std::atomic<int> g_eyeThisFrame{0};
static ID3D12Resource* g_eyeTex[2];
static std::atomic<int> g_eyeW{0}, g_eyeH{0}, g_eyeFmt{0};
static void (*g_eyeCallback)(void*, void*);
static std::atomic<uint64_t> g_eyePairs{0}, g_eyeMissing{0};
// build 46 (Steve's RigA run 2026-12-13 11:20: on a new level every frame had no eye pair and the game fell to 15 fps):
// eye copies per frame (0, 1, 2, 3+) and same-size copies that are not the eye picture, logged with EYESTAT.
static std::atomic<uint32_t> g_eyeHist[4], g_eyeOther{0};
static std::atomic<int> g_eyeStrict{1};  // lab eyestrict 0 = build 45 (any full copy of 800 px or more counts as an eye)
void CaptureEyeStrict(int on) { g_eyeStrict = on; Log("CMD eye copies: only the eye picture's size and format %d", on); }
std::atomic<int> g_altCopyCur{0};  // alternate eye: eye copies made while an eye job ran on this thread (else the tick's drawn eye is used)

// ---- game UI on its own panel: the engine's separate UI target, copied into our texture once both eyes are done ----
static std::atomic<ID3D12Resource*> g_uiRes{nullptr};
static std::atomic<int> g_uiState{(int)D3D12_RESOURCE_STATE_RENDER_TARGET};
static ID3D12Resource* g_uiTex;
static std::atomic<bool> g_uiFresh{false};
static std::atomic<void*> g_resVtbl[2];      // vtables of D3D12 resources seen (ours, the game's eye) for the finder
static std::atomic<int> g_uiGrabReq{0};
static std::wstring g_uiGrabPath;
static void GrabRecord(ID3D12GraphicsCommandList* list, ID3D12Resource* res, D3D12_RESOURCE_STATES state, const std::wstring& path);
static void UiCopy(ID3D12GraphicsCommandList* list) {
  ID3D12Resource* src = g_uiRes.load();
  if (!src) return;
  D3D12_RESOURCE_DESC d = src->GetDesc();
  if (g_uiTex) { D3D12_RESOURCE_DESC o = g_uiTex->GetDesc(); if (o.Width != d.Width || o.Height != d.Height || o.Format != d.Format) { g_uiTex->Release(); g_uiTex = nullptr; } }
  if (!g_uiTex) {
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC nd = d; nd.Flags = D3D12_RESOURCE_FLAG_NONE; nd.MipLevels = 1; nd.Alignment = 0; nd.DepthOrArraySize = 1;
    if (FAILED(g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &nd, D3D12_RESOURCE_STATE_COPY_SOURCE, nullptr, IID_PPV_ARGS(&g_uiTex)))) { Log("UI could not make the UI texture"); g_uiRes = nullptr; return; }
    Log("UI own UI texture %llux%u format %d (game state %d)", d.Width, d.Height, (int)d.Format, (int)g_uiState);
  }
  D3D12_RESOURCE_BARRIER b[2] = {};
  for (auto& x : b) { x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; x.Transition.Subresource = 0; }
  b[0].Transition.pResource = src; b[0].Transition.StateBefore = (D3D12_RESOURCE_STATES)g_uiState.load(); b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
  b[1].Transition.pResource = g_uiTex; b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE; b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
  int nb = b[0].Transition.StateBefore == D3D12_RESOURCE_STATE_COPY_SOURCE ? 1 : 0;
  list->ResourceBarrier(2 - nb, b + nb);
  D3D12_TEXTURE_COPY_LOCATION to{}, from{};
  to.pResource = g_uiTex; to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  from.pResource = src; from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  g_origCopyRegion(list, &to, 0, 0, 0, &from, nullptr);
  for (auto& x : b) std::swap(x.Transition.StateBefore, x.Transition.StateAfter);
  list->ResourceBarrier(2 - nb, b + nb);
  g_uiFresh = true;
  if (g_uiGrabReq.exchange(0)) GrabRecord(list, g_uiTex, D3D12_RESOURCE_STATE_COPY_SOURCE, g_uiGrabPath);
}
void CaptureGrabUi(const wchar_t* path) { g_uiGrabPath = path; g_uiGrabReq = 1; }
void CaptureSetUi(void* res, int state) { g_uiRes = (ID3D12Resource*)res; g_uiState = state; Log("UI panel source %p, state %d", res, state); }
void* CaptureUiTex(int* w, int* h, int* fmt) {
  if (void* t = HudLastTex(w, h, fmt)) return t;  // the game's HUD (hud.cpp): panel size, read straight from the HUD texture
  if (!g_uiRes.load() || !g_uiTex || !HudFresh()) return nullptr;
  D3D12_RESOURCE_DESC d = g_uiTex->GetDesc(); *w = (int)d.Width; *h = (int)d.Height; *fmt = (int)d.Format; return g_uiTex;
}

static bool EnsureEyeTex(const D3D12_RESOURCE_DESC& like) {
  if (g_eyeTex[0] && g_eyeW.load() == (int)like.Width && g_eyeH.load() == (int)like.Height) return true;
  if (g_eyeTex[0]) return false;  // size change mid-run: not handled in groundwork
  D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC d = like; d.Flags = D3D12_RESOURCE_FLAG_NONE; d.MipLevels = 1; d.Alignment = 0;
  for (int e = 0; e < 2; e++)
    if (FAILED(g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_SOURCE, nullptr, IID_PPV_ARGS(&g_eyeTex[e])))) {
      Log("EYES could not make eye textures"); return false;
    }
  g_eyeW = (int)like.Width; g_eyeH = (int)like.Height; g_eyeFmt = (int)like.Format;
  Log("EYES own eye textures %llux%u format %d", like.Width, like.Height, like.Format);
  return true;
}

static void WriteBmp(const std::wstring& path, const uint8_t* data, UINT pitch, UINT w, UINT h, int format);
// ---- lab: grabseq, a strip of the left eye on n consecutive frames, for motion cadence (build 26) ----
struct SeqBuf { ID3D12Resource* buf = nullptr; D3D12_PLACED_SUBRESOURCE_FOOTPRINT print{}; uint64_t present = 0; double ms = 0; };
static std::mutex g_seqLock;
static std::vector<SeqBuf> g_seq;
static std::atomic<int> g_seqNext{-1}, g_seqY0{0}, g_seqH{0}, g_seqDone{0};
static std::wstring g_seqName;
static void SeqCopy(ID3D12GraphicsCommandList* list, ID3D12Resource* eye, const D3D12_RESOURCE_DESC& d) {
  int i = g_seqNext.load();
  if (i < 0) return;
  std::lock_guard<std::mutex> l(g_seqLock);
  if (i >= (int)g_seq.size()) return;
  SeqBuf& b = g_seq[i];
  UINT y0 = (UINT)g_seqY0.load(), h = (UINT)g_seqH.load();
  if (y0 + h > d.Height) { y0 = 0; h = d.Height < h ? d.Height : h; }
  if (!b.buf) {
    D3D12_RESOURCE_DESC sd = d; sd.Height = h; UINT64 total = 0;
    g_device->GetCopyableFootprints(&sd, 0, 1, 0, &b.print, nullptr, nullptr, &total);
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1;
    bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&b.buf)))) { Log("GSEQ no buffer"); g_seqNext = -1; return; }
  }
  D3D12_TEXTURE_COPY_LOCATION to{}, from{};
  to.pResource = b.buf; to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint = b.print;
  from.pResource = eye; from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; from.SubresourceIndex = 0;
  D3D12_BOX box{0, y0, 0, (UINT)d.Width, y0 + h, 1};
  g_origCopyRegion(list, &to, 0, 0, 0, &from, &box);
  LARGE_INTEGER q, f; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f);
  b.present = g_presents.load(); b.ms = q.QuadPart * 1000.0 / f.QuadPart;
  Log("GSEQ %d t %.3f present %llu", i, b.ms, b.present);
  if (i + 1 >= (int)g_seq.size()) { g_seqNext = -1; g_seqDone = 1; } else g_seqNext = i + 1;
}
static void SeqWrite() {
  if (!g_seqDone.load()) return;
  std::lock_guard<std::mutex> l(g_seqLock);
  if (g_seq.empty() || g_presents.load() < g_seq.back().present + 8) return;
  g_seqDone = 0;
  for (size_t i = 0; i < g_seq.size(); i++) {
    SeqBuf& b = g_seq[i]; void* p = nullptr;
    if (b.buf && SUCCEEDED(b.buf->Map(0, nullptr, &p))) {
      wchar_t nm[32]; swprintf(nm, 32, L"_%03zu.bmp", i);
      WriteBmp(g_seqName + nm, (const uint8_t*)p, b.print.Footprint.RowPitch, b.print.Footprint.Width, b.print.Footprint.Height, b.print.Footprint.Format);
      b.buf->Unmap(0, nullptr);
    }
    if (b.buf) b.buf->Release();
  }
  Log("GSEQ written %zu strips to %ls_*.bmp", g_seq.size(), g_seqName.c_str());
  g_seq.clear();
}
void CaptureGrabSeq(const wchar_t* base, int n, int y0, int h) {
  std::lock_guard<std::mutex> l(g_seqLock);
  if (!g_seq.empty()) { Log("GSEQ busy"); return; }
  g_seqName = base; g_seq.resize(n > 0 && n <= 240 ? n : 60); g_seqY0 = y0; g_seqH = h > 0 ? h : 96; g_seqDone = 0; g_seqNext = 0;
  Log("GSEQ armed %zu frames, rows %d..%d", g_seq.size(), y0, y0 + g_seqH.load());
}

static void EyeCopy(ID3D12GraphicsCommandList* list, ID3D12Resource* gameEye, const D3D12_RESOURCE_DESC& d) {
  int e = g_eyeThisFrame++;
  if (e > 1 || !EnsureEyeTex(d)) return;
  g_resVtbl[0] = *(void**)g_eyeTex[0]; g_resVtbl[1] = *(void**)gameEye;
  D3D12_RESOURCE_BARRIER b[2] = {};
  for (auto& x : b) { x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; }
  b[0].Transition.pResource = gameEye; b[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
  b[1].Transition.pResource = g_eyeTex[e]; b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE; b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
  list->ResourceBarrier(2, b);
  g_origCopyResource(list, g_eyeTex[e], gameEye);
  for (auto& x : b) std::swap(x.Transition.StateBefore, x.Transition.StateAfter);
  list->ResourceBarrier(2, b);
  if (e == 0) SeqCopy(list, g_eyeTex[0], d);
  if (e == 1) UiCopy(list);  // both eyes' UI passes are done by the right eye's copy
  if (e == 1 && g_uiGrabReq.load()) {  // lab: uigrab saves the HUD panel's texture when the HUD is on its own panel
    int hw, hh, hf;
    if (ID3D12Resource* ht = (ID3D12Resource*)HudLastTex(&hw, &hh, &hf)) { g_uiGrabReq = 0; GrabRecord(list, ht, D3D12_RESOURCE_STATE_RENDER_TARGET, g_uiGrabPath); }
  }
  EyeCopyNote(e);
}

static void DescLine(const char* what, ID3D12Resource* r, char* out, size_t n) {
  if (!r) { snprintf(out, n, "%s null", what); return; }
  D3D12_RESOURCE_DESC d = r->GetDesc();
  snprintf(out, n, "%s %p %llux%u fmt %d dim %d mips %u arr %u flags %x", what, r, d.Width, d.Height, d.Format, d.Dimension, d.MipLevels, d.DepthOrArraySize, d.Flags);
}

static void GrabRecord(ID3D12GraphicsCommandList* list, ID3D12Resource* res, D3D12_RESOURCE_STATES state, const std::wstring& path) {
  D3D12_RESOURCE_DESC d = res->GetDesc();
  Grab g; UINT64 total = 0; g.format = d.Format;
  g_device->GetCopyableFootprints(&d, 0, 1, 0, &g.print, nullptr, nullptr, &total);
  D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
  D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1;
  bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  if (FAILED(g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g.buf)))) { Log("GRAB no buffer"); return; }
  D3D12_RESOURCE_BARRIER bar{}; bar.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; bar.Transition.pResource = res;
  bar.Transition.Subresource = 0; bar.Transition.StateBefore = state; bar.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
  if (state != D3D12_RESOURCE_STATE_COPY_SOURCE) list->ResourceBarrier(1, &bar);
  D3D12_TEXTURE_COPY_LOCATION to{}, from{};
  to.pResource = g.buf; to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint = g.print;
  from.pResource = res; from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; from.SubresourceIndex = 0;
  g_origCopyRegion(list, &to, 0, 0, 0, &from, nullptr);
  std::swap(bar.Transition.StateBefore, bar.Transition.StateAfter);
  if (state != D3D12_RESOURCE_STATE_COPY_SOURCE) list->ResourceBarrier(1, &bar);
  g.path = path; g.at = g_presents.load();
  Log("GRAB %llux%u fmt %d recorded", d.Width, d.Height, (int)d.Format);
  std::lock_guard<std::mutex> l(g_grabLock); g_grabs.push_back(g);
}
static void AfterCopy(ID3D12GraphicsCommandList* list, ID3D12Resource* src, ID3D12Resource* dst, const char* kind) {
  if (!dst) return;
  D3D12_RESOURCE_DESC d = dst->GetDesc();
  if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.Width < 800) return;
  int idx = g_copyIndex++;
  if (g_traceFrames.load() > 0) {
    char a[200], b[200]; DescLine("src", src, a, sizeof a); DescLine("dst", dst, b, sizeof b);
    Log("COPY %s #%d list %p %s | %s", kind, idx, list, a, b);
  }
  if (g_eyesOn.load() && strcmp(kind, "resource") == 0 && src) {
    D3D12_RESOURCE_DESC sd = src->GetDesc();
    // Depth-family formats are never the eye picture (2026-12-08 18:30: a 4208x3652 R32G8X24 copy at VR start became the eye texture format).
    auto depthFmt = [](DXGI_FORMAT f) { return (f >= 19 && f <= 22) || (f >= 39 && f <= 41) || (f >= 44 && f <= 47) || f == 55; };
    if (sd.Width == d.Width && sd.Height == d.Height && !depthFmt(d.Format) && !depthFmt(sd.Format)) {
      bool other = g_eyeStrict.load() && g_eyeTex[0] && (g_eyeW.load() != (int)d.Width || g_eyeH.load() != (int)d.Height || g_eyeFmt.load() != (int)d.Format);
      if (other) {
        static int logged; if (logged < 8) { logged++; Log("EYES full copy %llux%u format %d is not the eye picture (%dx%d format %d): not counted", d.Width, d.Height, (int)d.Format, g_eyeW.load(), g_eyeH.load(), g_eyeFmt.load()); }
        ++g_eyeOther;
      } else { int e = g_eyeThisFrame.load(); EyeCopy(list, dst, d); HudNoteEye(src, e); }
    }
  }
  bool eyeGrab = false;
  std::wstring eyePath;
  if (g_eyeArmed.load() > 0 && strcmp(kind, "resource") == 0 && src) {
    D3D12_RESOURCE_DESC sd = src->GetDesc();
    if (sd.Width == d.Width && sd.Height == d.Height) {
      eyeGrab = true;
      eyePath = g_eyeName + L"_" + std::to_wstring(g_eyeSeen++) + L".bmp";
      g_eyeArmed--;
    }
  }
  if (eyeGrab || (g_grabArmed.load() && idx == g_grabIndex.load() && g_device)) {
    if (!eyeGrab) g_grabArmed = 0;
    Grab g; UINT64 total = 0; g.format = d.Format;
    g_device->GetCopyableFootprints(&d, 0, 1, 0, &g.print, nullptr, nullptr, &total);
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1;
    bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g.buf)))) { Log("GRAB no buffer"); return; }
    D3D12_RESOURCE_BARRIER bar{}; bar.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; bar.Transition.pResource = dst;
    bar.Transition.Subresource = 0; bar.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; bar.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &bar);
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = g.buf; to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint = g.print;
    from.pResource = dst; from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; from.SubresourceIndex = 0;
    g_origCopyRegion(list, &to, 0, 0, 0, &from, nullptr);
    std::swap(bar.Transition.StateBefore, bar.Transition.StateAfter);
    list->ResourceBarrier(1, &bar);
    g.path = eyeGrab ? eyePath : g_grabName; g.at = g_presents.load();
    Log("GRAB big copy #%d (%s) recorded into list %p, dst %llux%u fmt %d", idx, kind, list, d.Width, d.Height, d.Format);
    std::lock_guard<std::mutex> l(g_grabLock); g_grabs.push_back(g);
  }
}

static void STDMETHODCALLTYPE HookCopyRegion(ID3D12GraphicsCommandList* l, const D3D12_TEXTURE_COPY_LOCATION* dst, UINT x, UINT y, UINT z,
                                             const D3D12_TEXTURE_COPY_LOCATION* src, const D3D12_BOX* box) {
  g_origCopyRegion(l, dst, x, y, z, src, box);
  if (dst && src && dst->Type == D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX && dst->SubresourceIndex == 0)
    AfterCopy(l, src->pResource, dst->pResource, "region");
}
// The mod's own copies (Rebuilt Stereo) go around the hook, so they are never taken for the game's eye copy.
void CaptureRawCopy(ID3D12GraphicsCommandList* l, ID3D12Resource* dst, ID3D12Resource* src) { if (g_origCopyResource) g_origCopyResource(l, dst, src); else l->CopyResource(dst, src); }
static void STDMETHODCALLTYPE HookCopyResource(ID3D12GraphicsCommandList* l, ID3D12Resource* dst, ID3D12Resource* src) {
  g_origCopyResource(l, dst, src);
  AfterCopy(l, src, dst, "resource");
}

// ---- render target trace (probe for build 5: where the game draws its HUD and menus) ----
// "rtlog N": for N frames, every command list's sequence of render targets (size, format) with the draws into each.
#include <unordered_map>
using CreateRtvFn = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
static CreateRtvFn g_origCreateRtv;
using OMSetFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*);
static OMSetFn g_origOMSet;
using DrawFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT);
using DrawIdxFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, INT, UINT);
static DrawFn g_origDraw; static DrawIdxFn g_origDrawIdx;
static std::mutex g_rtvLock;
static std::unordered_map<SIZE_T, ID3D12Resource*> g_rtvMap;
static std::atomic<int> g_rtFrames{0};
struct RtSeg { ID3D12Resource* res; UINT n; int draws; };
static std::unordered_map<ID3D12GraphicsCommandList*, std::vector<RtSeg>> g_rtSeq;
static std::vector<ID3D12GraphicsCommandList*> g_rtOrder;
static void STDMETHODCALLTYPE HookCreateRtv(ID3D12Device* d, ID3D12Resource* r, const D3D12_RENDER_TARGET_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h) {
  g_origCreateRtv(d, r, v, h);
  std::lock_guard<std::mutex> l(g_rtvLock); g_rtvMap[h.ptr] = r;
}
static std::atomic<int> g_uiKill{0};  // probe: 1 = binds of an eye-sized RGBA8 target get no render target (does the HUD vanish?)
void CaptureUiKill(int v) { g_uiKill = v; }
static void STDMETHODCALLTYPE HookOMSet(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE* rt, BOOL single, const D3D12_CPU_DESCRIPTOR_HANDLE* ds) {
  g_origOMSet(cl, n, rt, single, ds);
  if (g_rtFrames.load() <= 0) return;
  ID3D12Resource* r = nullptr;
  std::lock_guard<std::mutex> l(g_rtvLock);
  if (n && rt) { auto it = g_rtvMap.find(rt[0].ptr); if (it != g_rtvMap.end()) r = it->second; }
  auto& v = g_rtSeq[cl];
  if (v.empty()) g_rtOrder.push_back(cl);
  if (!v.empty() && v.back().res == r && v.back().n == n) return;
  v.push_back({r, n, 0});
}
using BeginRpFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList4*, UINT, const D3D12_RENDER_PASS_RENDER_TARGET_DESC*, const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC*, D3D12_RENDER_PASS_FLAGS);
static BeginRpFn g_origBeginRp;
static void STDMETHODCALLTYPE HookBeginRp(ID3D12GraphicsCommandList4* cl4, UINT n, const D3D12_RENDER_PASS_RENDER_TARGET_DESC* rt, const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC* ds, D3D12_RENDER_PASS_FLAGS f) {
  g_origBeginRp(cl4, n, rt, ds, f);
  if (g_rtFrames.load() <= 0) return;
  auto* cl = reinterpret_cast<ID3D12GraphicsCommandList*>(cl4);
  ID3D12Resource* r = nullptr;
  std::lock_guard<std::mutex> l(g_rtvLock);
  if (n && rt) { auto it = g_rtvMap.find(rt[0].cpuDescriptor.ptr); if (it != g_rtvMap.end()) r = it->second; }
  auto& v = g_rtSeq[cl];
  if (v.empty()) g_rtOrder.push_back(cl);
  v.push_back({r, n + 100, 0});  // n + 100 marks a render pass
}
static void RtDraw(ID3D12GraphicsCommandList* cl) {
  if (g_rtFrames.load() <= 0) return;
  std::lock_guard<std::mutex> l(g_rtvLock);
  auto it = g_rtSeq.find(cl);
  if (it != g_rtSeq.end() && !it->second.empty()) it->second.back().draws++;
}
static void STDMETHODCALLTYPE HookDraw(ID3D12GraphicsCommandList* cl, UINT a, UINT b, UINT c2, UINT d) { g_origDraw(cl, a, b, c2, d); RtDraw(cl); }
using ExecIndFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64);
static ExecIndFn g_origExecInd;
static void STDMETHODCALLTYPE HookExecInd(ID3D12GraphicsCommandList* cl, ID3D12CommandSignature* sig, UINT n, ID3D12Resource* a, UINT64 b, ID3D12Resource* c2, UINT64 d) { g_origExecInd(cl, sig, n, a, b, c2, d); RtDraw(cl); }
static void STDMETHODCALLTYPE HookDrawIdx(ID3D12GraphicsCommandList* cl, UINT a, UINT b, UINT c2, INT d, UINT e) { g_origDrawIdx(cl, a, b, c2, d, e); RtDraw(cl); }
static void RtFrameEnd() {
  if (g_rtFrames.load() <= 0) return;
  std::lock_guard<std::mutex> l(g_rtvLock);
  Log("RT frame, %zu command lists with render targets, %zu views known", g_rtOrder.size(), g_rtvMap.size());
  for (auto* cl : g_rtOrder) {
    std::string s; char b[160];
    for (auto& sg : g_rtSeq[cl]) {
      if (sg.res) { D3D12_RESOURCE_DESC d = sg.res->GetDesc(); snprintf(b, sizeof b, " [%p %llux%u f%d x%u: %d]", (void*)sg.res, d.Width, d.Height, (int)d.Format, sg.n, sg.draws); }
      else snprintf(b, sizeof b, " [? x%u: %d]", sg.n, sg.draws);
      s += b;
      if (s.size() > 3500) { Log("RT list %p%s", (void*)cl, s.c_str()); s.clear(); }
    }
    if (!s.empty()) Log("RT list %p%s", (void*)cl, s.c_str());
  }
  g_rtSeq.clear(); g_rtOrder.clear();
  g_rtFrames--;
}
void CaptureRtLog(int frames) { g_rtFrames = frames; }
// ---- clear probe: which render targets are cleared each frame, to what colour (the UI layer clears to transparent) ----
using ClearRtvFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_CPU_DESCRIPTOR_HANDLE, const FLOAT*, UINT, const D3D12_RECT*);
static ClearRtvFn g_origClearRtv;
// Viewport probe (lab, env RRVR_VP_PROBE): logs each new viewport size with the game code that set it (rva of the caller),
// to find where the game letterboxes a non-16:9 eye picture. Command vplog n arms it for n new entries.
using SetVpFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_VIEWPORT*);
static SetVpFn g_origSetVp;
std::atomic<int> g_vpLog{0};
static void STDMETHODCALLTYPE HookSetVp(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_VIEWPORT* vp) {
  if (g_vpLog > 0 && n && vp) {
    static std::mutex mu; static std::vector<uint64_t> seen;
    uintptr_t ra = (uintptr_t)_ReturnAddress(); HMODULE mod = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)ra, &mod);
    uint64_t key = ((uint64_t)(int)vp[0].Width << 40) ^ ((uint64_t)(int)vp[0].Height << 20) ^ ((uint64_t)(int)vp[0].TopLeftY << 8) ^ (ra - (uintptr_t)mod);
    std::lock_guard<std::mutex> l(mu);
    if (std::find(seen.begin(), seen.end(), key) == seen.end() && seen.size() < 4000) {
      seen.push_back(key); g_vpLog--;
      Log("VP %u viewports, first %.0f,%.0f %.0fx%.0f depth %.2f..%.2f, caller %s+%llX", n, vp[0].TopLeftX, vp[0].TopLeftY, vp[0].Width, vp[0].Height, vp[0].MinDepth, vp[0].MaxDepth,
          mod == GetModuleHandleW(nullptr) ? "exe" : "other", (unsigned long long)(ra - (uintptr_t)mod));
    }
  }
  g_origSetVp(cl, n, vp);
}
static std::atomic<int> g_clearFrames{0};
static void ClearNote(ID3D12Resource* r, const float* col, const char* how) {
  if (!r) { Log("CLEAR %s unknown view, colour %.2f %.2f %.2f %.2f", how, col[0], col[1], col[2], col[3]); return; }
  D3D12_RESOURCE_DESC d = r->GetDesc();
  if (d.Width < 256) return;
  Log("CLEAR %s %p %llux%u format %d flags %x colour %.2f %.2f %.2f %.2f", how, r, d.Width, d.Height, (int)d.Format, (int)d.Flags, col[0], col[1], col[2], col[3]);
}
static void STDMETHODCALLTYPE HookClearRtv(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE h, const FLOAT* col, UINT n, const D3D12_RECT* rc) {
  g_origClearRtv(cl, h, col, n, rc);
  if (g_clearFrames.load() <= 0 || !col) return;
  ID3D12Resource* r = nullptr;
  { std::lock_guard<std::mutex> l(g_rtvLock); auto it = g_rtvMap.find(h.ptr); if (it != g_rtvMap.end()) r = it->second; }
  ClearNote(r, col, "rtv");
}
static void STDMETHODCALLTYPE HookBeginRp2(ID3D12GraphicsCommandList4* cl4, UINT n, const D3D12_RENDER_PASS_RENDER_TARGET_DESC* rt, const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC* ds, D3D12_RENDER_PASS_FLAGS f) {
  g_origBeginRp(cl4, n, rt, ds, f);
  if (g_clearFrames.load() <= 0 || !rt) return;
  for (UINT i = 0; i < n; i++) {
    ID3D12Resource* r = nullptr;
    { std::lock_guard<std::mutex> l(g_rtvLock); auto it = g_rtvMap.find(rt[i].cpuDescriptor.ptr); if (it != g_rtvMap.end()) r = it->second; }
    if (rt[i].BeginningAccess.Type == D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_CLEAR) ClearNote(r, rt[i].BeginningAccess.Clear.ClearValue.Color, "pass");
  }
}
void CaptureClearLog(int frames) { g_clearFrames = frames; }
#include <unordered_set>
// Walks memory from root up to depth levels (0x200 bytes per object) and logs every pointer that is a render target.
int g_findSpan = 0x200;
void CaptureFindRt(void* root, int depth) {
  std::unordered_set<void*> rts;
  { std::lock_guard<std::mutex> l(g_rtvLock); for (auto& kv : g_rtvMap) rts.insert(kv.second); }
  Log("UIFIND from %p, %zu render targets known", root, rts.size());
  struct Node { uint8_t* p; int d; std::string path; };
  std::vector<Node> q{{(uint8_t*)root, 0, ""}};
  std::unordered_set<void*> seen;
  int hits = 0;
  for (size_t i = 0; i < q.size() && q.size() < 20000; i++) {
    Node n = q[i];
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(n.p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || n.p + g_findSpan > (uint8_t*)mbi.BaseAddress + mbi.RegionSize) continue;
    for (int o = 0; o < g_findSpan; o += 8) {
      void* v = *(void**)(n.p + o);
      if (!v || (uintptr_t)v < 0x10000 || ((uintptr_t)v & 7)) continue;
      char step[24]; snprintf(step, sizeof step, "%s+%X", n.path.empty() ? "" : "->", o);
      bool isRes = rts.count(v) > 0;
      if (!isRes) {
        MEMORY_BASIC_INFORMATION m2{};
        if (VirtualQuery(v, &m2, sizeof m2) && m2.State == MEM_COMMIT && !(m2.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && (uint8_t*)v + 8 <= (uint8_t*)m2.BaseAddress + m2.RegionSize) {
          void* vt = *(void**)v;
          isRes = vt && (vt == g_resVtbl[0].load() || vt == g_resVtbl[1].load());
        }
      }
      if (isRes) {
        D3D12_RESOURCE_DESC dd = ((ID3D12Resource*)v)->GetDesc();
        if (hits++ < 40) Log("UIFIND render target %p at %s%s: %llux%u format %d flags %x", v, n.path.c_str(), step, dd.Width, dd.Height, (int)dd.Format, (int)dd.Flags);
        continue;
      }
      if (n.d < depth && !seen.count(v)) { seen.insert(v); q.push_back({(uint8_t*)v, n.d + 1, n.path + step}); }
    }
  }
  Log("UIFIND done, %d hits, %zu objects read", hits, q.size());
}
static thread_local ID3D12CommandQueue* t_lastDirectQ;  // the last direct queue this thread executed on (build 30)
static void STDMETHODCALLTYPE HookExecute(ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* lists) {
  if (!g_queue.load() && q->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
    g_queue = q;
    Log("D3D game direct queue %p", q);
  }
  {  // build 30: log every queue the game uses (the mono copy must run on the swap chain's own queue)
    static ID3D12CommandQueue* seen[16]; static std::atomic<int> nSeen{0};
    int k = nSeen.load(); bool known = false;
    for (int i = 0; i < k && i < 16; i++) if (seen[i] == q) { known = true; break; }
    if (!known && k < 16) { seen[k] = q; nSeen = k + 1; Log("D3D queue %d used by the game: %p type %d, thread %u", k, q, (int)q->GetDesc().Type, GetCurrentThreadId()); }
    if (q->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) t_lastDirectQ = q;
  }
  g_origExecute(q, n, lists);
}

static void WriteBmp(const std::wstring& path, const uint8_t* data, UINT pitch, UINT w, UINT h, int format) {
  if (format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
    // HDR scene colour: simple tone map to 8 bits, enough to see the picture.
    std::vector<uint8_t> tmp((size_t)w * h * 4);
    for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) {
      const uint16_t* s = reinterpret_cast<const uint16_t*>(data + y * pitch) + x * 4;
      for (int c = 0; c < 4; ++c) {
        uint16_t hv = s[c]; int e = (hv >> 10) & 31, m = hv & 1023;
        float f = e == 0 ? m / 16777216.f : (1.f + m / 1024.f) * ldexpf(1.f, e - 15);
        if (hv & 0x8000) f = 0;
        f = f / (1.f + f);
        tmp[((size_t)y * w + x) * 4 + c] = (uint8_t)(powf(f, 1 / 2.2f) * 255.f + .5f);
      }
    }
    WriteBmp(path, tmp.data(), w * 4, w, h, DXGI_FORMAT_R8G8B8A8_UNORM);
    return;
  }
  FILE* f = _wfopen(path.c_str(), L"wb");
  if (!f) { Log("SNAP could not open file, errno %d", errno); return; }
  // 8-bit RGBA or BGRA only; 10-bit formats are unpacked to 8 bits.
  const bool bgra = format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
  const bool r10 = format == DXGI_FORMAT_R10G10B10A2_UNORM;
  const bool alphaOnly = path.find(L"alpha") != std::wstring::npos;  // lab: a file name with "alpha" gets the alpha channel as grey
  const uint32_t row = w * 3 + (4 - (w * 3) % 4) % 4;
  BITMAPFILEHEADER fh{}; BITMAPINFOHEADER ih{};
  fh.bfType = 0x4d42; fh.bfOffBits = sizeof(fh) + sizeof(ih); fh.bfSize = fh.bfOffBits + row * h;
  ih.biSize = sizeof(ih); ih.biWidth = w; ih.biHeight = -static_cast<LONG>(h); ih.biPlanes = 1; ih.biBitCount = 24;
  fwrite(&fh, sizeof(fh), 1, f); fwrite(&ih, sizeof(ih), 1, f);
  std::vector<uint8_t> line(row);
  for (UINT y = 0; y < h; ++y) {
    const uint8_t* s = data + y * pitch;
    for (UINT x = 0; x < w; ++x) {
      uint8_t r, g, b;
      if (r10) {
        uint32_t v = *reinterpret_cast<const uint32_t*>(s + x * 4);
        r = (uint8_t)((v & 0x3FF) >> 2); g = (uint8_t)(((v >> 10) & 0x3FF) >> 2); b = (uint8_t)(((v >> 20) & 0x3FF) >> 2);
      } else if (bgra) { b = s[x * 4]; g = s[x * 4 + 1]; r = s[x * 4 + 2]; }
      else { r = s[x * 4]; g = s[x * 4 + 1]; b = s[x * 4 + 2]; }
      if (alphaOnly && !r10) r = g = b = s[x * 4 + 3];
      line[x * 3] = b; line[x * 3 + 1] = g; line[x * 3 + 2] = r;
    }
    fwrite(line.data(), row, 1, f);
  }
  fclose(f);
}

// On the Present thread, before the game's Present: the back buffer holds the finished frame.
static ID3D12CommandQueue* PresentQueue(IDXGISwapChain* chain);
static void Snap(IDXGISwapChain* chain, const std::wstring& path) {
  ID3D12CommandQueue* q = PresentQueue(chain);
  if (!q || !g_device) { Log("SNAP no queue yet"); return; }
  IDXGISwapChain3* c3 = nullptr; ID3D12Resource* res = nullptr;
  if (FAILED(chain->QueryInterface(IID_PPV_ARGS(&c3))) || FAILED(c3->GetBuffer(c3->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&res)))) {
    Log("SNAP no back buffer"); if (c3) c3->Release(); return;
  }
  const D3D12_RESOURCE_DESC d = res->GetDesc();
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT print{}; UINT64 total = 0;
  g_device->GetCopyableFootprints(&d, 0, 1, 0, &print, nullptr, nullptr, &total);
  ID3D12CommandAllocator* alloc = nullptr; ID3D12GraphicsCommandList* list = nullptr; ID3D12Fence* fence = nullptr; ID3D12Resource* buf = nullptr;
  D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
  D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1;
  bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  bool ok = SUCCEEDED(g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))) &&
            SUCCEEDED(g_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, nullptr, IID_PPV_ARGS(&list))) &&
            SUCCEEDED(g_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) &&
            SUCCEEDED(g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&buf)));
  if (ok) {
    D3D12_RESOURCE_BARRIER bar{}; bar.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; bar.Transition.pResource = res;
    bar.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bar.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT; bar.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &bar);
    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    dst.pResource = buf; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = print;
    src.pResource = res; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; src.SubresourceIndex = 0;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    std::swap(bar.Transition.StateBefore, bar.Transition.StateAfter);
    list->ResourceBarrier(1, &bar);
    list->Close();
    ID3D12CommandList* lists[] = {list};
    g_origExecute(q, 1, lists);
    q->Signal(fence, 1);
    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    fence->SetEventOnCompletion(1, ev);
    DWORD wait = WaitForSingleObject(ev, 3000);
    CloseHandle(ev);
    void* p = nullptr;
    if (wait == WAIT_OBJECT_0 && SUCCEEDED(buf->Map(0, nullptr, &p))) {
      WriteBmp(path, static_cast<uint8_t*>(p), print.Footprint.RowPitch, print.Footprint.Width, print.Footprint.Height, d.Format);
      buf->Unmap(0, nullptr);
      Log("SNAP %llux%u format %d present %llu -> %ls", d.Width, d.Height, d.Format, g_presents.load(), path.c_str());
    } else Log("SNAP wait %lu failed, device removed reason %lx", wait, g_device->GetDeviceRemovedReason());
  } else Log("SNAP could not make copy objects");
  if (buf) buf->Release(); if (fence) fence->Release(); if (list) list->Release(); if (alloc) alloc->Release();
  res->Release(); c3->Release();
}

static thread_local int t_depth = 0;
// Alternate eye (engine mono, one eye a tick): the tick's picture is the back buffer. Copied at Present on the game's
// queue into the texture of the eye that tick was drawn for (from the pose pairing), before the game presents it.
static ID3D12CommandAllocator* g_mAlloc[3];
static ID3D12GraphicsCommandList* g_mList;
static ID3D12Fence* g_mFence;
static uint64_t g_mVal[3], g_mNext;
static int g_mSlot;
static int g_monoEye = -1;  // the eye the last mono copy went to (0 left, 1 right)
static std::atomic<uint32_t> g_twinPairs{0}, g_twinOdd{0};
void CaptureTwinStats(unsigned* pairs, unsigned* odd) { *pairs = g_twinPairs.exchange(0); *odd = g_twinOdd.exchange(0); }
// Build 30 (2026-12-11): the copy of the finished mono picture goes on the swap chain's own queue (IDXGISwapChain::GetDevice
// gives the queue on D3D12), so it runs after everything the game queued for that picture. Build 28/29 used the first
// direct queue the game executed on; if that is not the present queue, the copy can run before the frame is finished and
// read the buffer's old content (three buffers back = the other eye in Own Stereo: Steve's RigA snapshots were swapped).
// Lab `monoq 0` = the old queue.
static std::atomic<int> g_monoSwapQ{1};
void CaptureMonoQueue(int on) { g_monoSwapQ = on; Log("CMD mono copy on the %s", on ? "swap chain's queue" : "first game queue (build 29)"); }
// The swap chain's queue: GetDevice gives it on a plain D3D12 swap chain (null here: Streamline's proxy), otherwise the
// last direct queue the present thread executed on before Present (the game finishes the frame there, then presents).
static ID3D12CommandQueue* PresentQueue(IDXGISwapChain* chain) {
  static ID3D12CommandQueue* fromChain; static IDXGISwapChain* cachedFor; static ID3D12CommandQueue* lastLogged;
  static uint32_t n;
  if (chain != cachedFor) {
    ID3D12CommandQueue* sq = nullptr;
    if (SUCCEEDED(chain->GetDevice(IID_PPV_ARGS(&sq))) && sq) { sq->Release(); fromChain = sq; } else fromChain = nullptr;  // the swap chain keeps it alive
    cachedFor = chain;
  }
  ID3D12CommandQueue* pq = fromChain ? fromChain : t_lastDirectQ;
  if (pq != lastLogged || (++n % 7200) == 0) {
    lastLogged = pq;
    Log("EYES present queue %p (%s), first game queue %p: %s", pq, fromChain ? "from the swap chain" : "last direct queue on the present thread", g_queue.load(), pq == g_queue.load() ? "same" : "DIFFERENT");
  }
  return (g_monoSwapQ.load() && pq) ? pq : g_queue.load();
}
static bool MonoCopy(IDXGISwapChain* chain) {
  ID3D12CommandQueue* q = PresentQueue(chain);
  if (!q || !g_device) return false;
  IDXGISwapChain3* s3 = nullptr;
  if (FAILED(chain->QueryInterface(IID_PPV_ARGS(&s3)))) return false;
  ID3D12Resource* bb = nullptr;
  HRESULT hr = s3->GetBuffer(s3->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&bb));
  s3->Release();
  if (FAILED(hr) || !bb) return false;
  D3D12_RESOURCE_DESC d = bb->GetDesc();
  int e = EyeCopyNote(1) - 1;
  g_monoEye = e;
  if (e < 0 || e > 1 || !EnsureEyeTex(d) || (int)d.Format != g_eyeFmt.load()) { bb->Release(); return false; }
  if (!g_mList) {
    for (auto& a : g_mAlloc) g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a));
    g_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_mAlloc[0], nullptr, IID_PPV_ARGS(&g_mList));
    g_mList->Close();
    g_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_mFence));
    Log("EYES mono copy list made (alternate eye)");
  }
  int s = g_mSlot; g_mSlot = (g_mSlot + 1) % 3;
  if (g_mFence->GetCompletedValue() < g_mVal[s]) { HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr); g_mFence->SetEventOnCompletion(g_mVal[s], ev); WaitForSingleObject(ev, 100); CloseHandle(ev); }
  g_mAlloc[s]->Reset();
  g_mList->Reset(g_mAlloc[s], nullptr);
  D3D12_RESOURCE_BARRIER b[2] = {};
  for (auto& x : b) { x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; }
  b[0].Transition.pResource = bb; b[0].Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT; b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
  b[1].Transition.pResource = g_eyeTex[e]; b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE; b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
  g_mList->ResourceBarrier(2, b);
  g_origCopyResource(g_mList, g_eyeTex[e], bb);
  for (auto& x : b) std::swap(x.Transition.StateBefore, x.Transition.StateAfter);
  g_mList->ResourceBarrier(2, b);
  if (AltMode() == 2) {  // Rebuilt Stereo: the other eye rebuilt for this tick from both eyes' last pictures and depth
    float cams[2][16];
    if (EyePairCams(cams)) RbRecord(g_mList, s, e, g_eyeTex, cams, true);
  }
  if (g_eyeArmed.load() > 0 && (AltMode() != 5 || e == 1)) {  // lab grab (snapshot): both eyes as submitted this tick, drawn and held (Own Stereo: when the pair is complete)
    g_eyeArmed = 0;
    for (int k = 0; k < 2; k++) GrabRecord(g_mList, g_eyeTex[k], D3D12_RESOURCE_STATE_COPY_SOURCE, g_eyeName + L"_" + std::to_wstring(k) + L".bmp");
    Log("EYES alternate eye grab: drawn eye %d this tick", e + 1);
  }
  if (g_uiGrabReq.load()) {  // lab snapshot: the HUD panel's texture in the mono modes too (the eye-copy path never runs there)
    int hw, hh, hf;
    if (ID3D12Resource* ht = (ID3D12Resource*)HudLastTex(&hw, &hh, &hf)) { g_uiGrabReq = 0; GrabRecord(g_mList, ht, D3D12_RESOURCE_STATE_RENDER_TARGET, g_uiGrabPath); }
  }
  g_mList->Close();
  ID3D12CommandList* l = g_mList;
  g_origExecute(q, 1, &l);
  g_mVal[s] = ++g_mNext;
  q->Signal(g_mFence, g_mVal[s]);
  bb->Release();
  return true;
}
// Lab `rbscore <name>` (native stereo, rbcap 1): tick 1 keeps the right eye's picture, depth and camera as its held ones;
// tick 2 rebuilds the right eye from that tick's left eye and the held right (as Rebuilt Stereo would) and saves
// <name>_rebuilt.bmp, <name>_real.bmp (the right eye really drawn that tick) and <name>_held.bmp (plain alternate eye).
static std::atomic<int> g_rbScoreStep{0}; static std::wstring g_rbScoreName;
void CaptureRbScore(const char* name) { std::string n(name); g_rbScoreName = std::wstring(n.begin(), n.end()); g_rbScoreStep = 1; Log("RBSCORE armed: %s", name); }
static void RbScoreAtPresent() {
  int st = g_rbScoreStep.load();
  if (!st || !g_mList || AltMode()) { if (st && !g_mList && g_device && g_queue.load()) {
      for (auto& a : g_mAlloc) g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a));
      g_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_mAlloc[0], nullptr, IID_PPV_ARGS(&g_mList)); g_mList->Close();
      g_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_mFence)); }
    return; }
  float cams[2][16];
  if (!EyePairCamsAny(cams)) return;
  int s = g_mSlot; g_mSlot = (g_mSlot + 1) % 3;
  if (g_mFence->GetCompletedValue() < g_mVal[s]) { HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr); g_mFence->SetEventOnCompletion(g_mVal[s], ev); WaitForSingleObject(ev, 100); CloseHandle(ev); }
  g_mAlloc[s]->Reset(); g_mList->Reset(g_mAlloc[s], nullptr);
  bool ok = RbRecord(g_mList, s, st == 1 ? 1 : 0, g_eyeTex, cams, false);
  if (ok && st == 2) {
    GrabRecord(g_mList, RbOutTex(), D3D12_RESOURCE_STATE_COPY_SOURCE, g_rbScoreName + L"_rebuilt.bmp");
    GrabRecord(g_mList, g_eyeTex[1], D3D12_RESOURCE_STATE_COPY_SOURCE, g_rbScoreName + L"_real.bmp");
    GrabRecord(g_mList, RbHeldTex(1), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, g_rbScoreName + L"_held.bmp");
    Log("RBSCORE pictures recorded");
  }
  g_mList->Close(); ID3D12CommandList* l = g_mList; g_origExecute(g_queue.load(), 1, &l);
  g_mVal[s] = ++g_mNext; g_queue.load()->Signal(g_mFence, g_mVal[s]);
  g_rbScoreStep = ok ? (st == 1 ? 2 : 0) : st;
}
static void OnPresent(IDXGISwapChain* chain) {
  ++g_presents;
  int idx = g_copyIndex.exchange(0);
  int eyes = g_eyeThisFrame.exchange(0);
  g_eyeHist[eyes < 0 ? 0 : (eyes > 3 ? 3 : eyes)]++;
  if (g_eyesOn.load()) {
    if (eyes == 0 && AltMode() && MonoCopy(chain)) eyes = 1;
    if (eyes == 2 && g_rbScoreStep.load()) RbScoreAtPresent();
    // Own Stereo: the pair goes to the headset when its second picture (the right eye, frame B) is in. A left eye must
    // come between two right eyes, or the pictures are not a pair (counted; sent anyway so the headset keeps a picture).
    static int twinLast = -1;
    bool twinWait = false;
    if (eyes == 1 && AltMode() == 5) {
      if (g_monoEye == 0) twinWait = true;
      else if (twinLast == 0) ++g_twinPairs; else ++g_twinOdd;
      twinLast = g_monoEye;
    }
    if (twinWait) {}
    else if ((eyes == 2 || eyes == 1 && AltMode()) && g_eyeCallback) { ++g_eyePairs; g_eyeCallback(g_eyeTex[0], g_eyeTex[1]); }
    else ++g_eyeMissing;
  }
  if (g_eyeArmed.load() > 0 && !(AltMode() == 5 && g_monoEye == 0)) { Log("EYES frame ended with %d eye copies not seen", g_eyeArmed.load()); g_eyeArmed = 0; }
  if (g_eyeReq.exchange(0)) { g_eyeSeen = 0; g_eyeArmed = 2; extern std::atomic<int> g_rbDiag; extern void TagLogArm(int n); g_rbDiag = 4; TagLogArm(6); Log("EYES armed at present %llu", g_presents.load()); }
  RtFrameEnd();
  if (g_clearFrames.load() > 0) { Log("CLEAR frame end"); g_clearFrames--; }
  if (g_traceFrames.load() > 0) { Log("COPY frame end, %d big copies, present %llu", idx, g_presents.load()); g_traceFrames--; }
  {
    std::lock_guard<std::mutex> l(g_grabLock);
    for (size_t i = 0; i < g_grabs.size();) {
      Grab& g = g_grabs[i];
      if (g_presents.load() < g.at + 8) { i++; continue; }
      void* p = nullptr;
      if (SUCCEEDED(g.buf->Map(0, nullptr, &p))) {
        WriteBmp(g.path, static_cast<uint8_t*>(p), g.print.Footprint.RowPitch, g.print.Footprint.Width, g.print.Footprint.Height, g.format);
        g.buf->Unmap(0, nullptr);
        Log("GRAB written %ls", g.path.c_str());
      } else Log("GRAB map failed");
      g.buf->Release();
      g_grabs.erase(g_grabs.begin() + i);
    }
  }
  SeqWrite();
  if (std::wstring* p = g_snapPath.exchange(nullptr)) { Snap(chain, *p); delete p; }
}

static std::atomic<int> g_lastSync{-1}, g_lastFlags{0};
static std::atomic<bool> g_forceSync0{false};
void CaptureForceSync0(bool on) { g_forceSync0 = on; }
void CapturePresentInfo(int* sync, int* flags) { *sync = g_lastSync; *flags = g_lastFlags; }
using ResizeBuffersFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
static ResizeBuffersFn g_origResize;
static std::atomic<int> g_bufW{0}, g_bufH{0};
static std::atomic<IDXGISwapChain*> g_gameChain{nullptr};
static HRESULT STDMETHODCALLTYPE HookResize(IDXGISwapChain* s, UINT n, UINT w, UINT h, DXGI_FORMAT f, UINT fl) {
  UINT ow = w, oh = h;
  if (g_bufW > 0 && g_bufH > 0) { w = g_bufW; h = g_bufH; }
  HRESULT r = g_origResize(s, n, w, h, f, fl);
  Log("D3D ResizeBuffers game asked %ux%u, made %ux%u: %lx", ow, oh, w, h, r);
  return r;
}
void CaptureSetBufferSize(int w, int h) { g_bufW = w; g_bufH = h; }
// Makes the game's swap chain remake its buffers now (at the forced size), as a window resize would.
bool CaptureResizeNow() {
  IDXGISwapChain* s = g_gameChain.load();
  if (!s) return false;
  DXGI_SWAP_CHAIN_DESC d{};
  if (FAILED(s->GetDesc(&d))) return false;
  Log("D3D game swap chain %ux%u, %u buffers, flags %#x", d.BufferDesc.Width, d.BufferDesc.Height, d.BufferCount, d.Flags);
  return true;
}
static HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* s, UINT a, UINT b) {
  g_lastSync = (int)a; g_lastFlags = (int)b;
  if (g_forceSync0 && t_depth == 0) a = 0;  // VR: the game's own limit sets the pace, never the monitor's vsync
  if (t_depth == 0) g_gameChain = s;
  if (t_depth++ == 0) OnPresent(s);
  HRESULT r = g_origPresent(s, a, b);
  --t_depth;
  return r;
}
static HRESULT STDMETHODCALLTYPE HookPresent1(IDXGISwapChain1* s, UINT a, UINT b, const DXGI_PRESENT_PARAMETERS* p) {
  g_lastSync = (int)a; g_lastFlags = (int)b;
  if (g_forceSync0 && t_depth == 0) a = 0;
  if (t_depth++ == 0) OnPresent(s);
  HRESULT r = g_origPresent1(s, a, b, p);
  --t_depth;
  return r;
}

static DWORD WINAPI SetupThread(void*) {
  // Wait until the game has its own device up, then make a throwaway device of ours only to read the vtables.
  HMODULE d3d = nullptr;
  for (int i = 0; i < 600 && !(d3d = GetModuleHandleW(L"d3d12.dll")); ++i) Sleep(100);
  HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
  if (!d3d || !dxgi) { Log("D3D d3d12 or dxgi not loaded"); return 0; }
  Sleep(5000);
  using CreateDeviceFn = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
  auto createDevice = reinterpret_cast<CreateDeviceFn>(GetProcAddress(d3d, "D3D12CreateDevice"));
  ID3D12Device* dev = nullptr;
  if (!createDevice || FAILED(createDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))) { Log("D3D no device"); return 0; }
  D3D12_COMMAND_QUEUE_DESC qd{}; qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
  ID3D12CommandQueue* tmp = nullptr;
  if (FAILED(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&tmp)))) { Log("D3D no queue"); return 0; }
  void** vt = *reinterpret_cast<void***>(tmp);
  MH_CreateHook(vt[10], reinterpret_cast<void*>(&HookExecute), reinterpret_cast<void**>(&g_origExecute));
  Log("D3D ExecuteCommandLists hook %s", MH_StatusToString(MH_EnableHook(vt[10])));
  {
    ID3D12CommandAllocator* al = nullptr; ID3D12GraphicsCommandList* cl = nullptr;
    if (SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&al))) &&
        SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, IID_PPV_ARGS(&cl)))) {
      void** lv = *reinterpret_cast<void***>(cl);
      MH_CreateHook(lv[16], reinterpret_cast<void*>(&HookCopyRegion), reinterpret_cast<void**>(&g_origCopyRegion));
      MH_CreateHook(lv[17], reinterpret_cast<void*>(&HookCopyResource), reinterpret_cast<void**>(&g_origCopyResource));
      Log("D3D copy hooks %s %s", MH_StatusToString(MH_EnableHook(lv[16])), MH_StatusToString(MH_EnableHook(lv[17])));
      HudInstallHooks(dev, cl);  // HUD on its own panel (hud.cpp): OMSetRenderTargets, Draw, CreateRenderTargetView
      { extern void SlInstall(); SlInstall(); }  // Streamline probe (sl.cpp)
      // Render target probe hooks (rtlog) are off: two runs with them ended in a GPU reset and a silent exit (2026-12-04).
      if (false) {
      MH_CreateHook(lv[46], reinterpret_cast<void*>(&HookOMSet), reinterpret_cast<void**>(&g_origOMSet));
      MH_CreateHook(lv[12], reinterpret_cast<void*>(&HookDraw), reinterpret_cast<void**>(&g_origDraw));
      MH_CreateHook(lv[13], reinterpret_cast<void*>(&HookDrawIdx), reinterpret_cast<void**>(&g_origDrawIdx));
      MH_CreateHook(lv[59], reinterpret_cast<void*>(&HookExecInd), reinterpret_cast<void**>(&g_origExecInd)); Log("D3D probe ExecuteIndirect %s", MH_StatusToString(MH_EnableHook(lv[59])));
      MH_CreateHook(lv[68], reinterpret_cast<void*>(&HookBeginRp), reinterpret_cast<void**>(&g_origBeginRp)); Log("D3D probe BeginRenderPass %s", MH_StatusToString(MH_EnableHook(lv[68])));
      void** dv = *reinterpret_cast<void***>(dev);
      MH_CreateHook(dv[20], reinterpret_cast<void*>(&HookCreateRtv), reinterpret_cast<void**>(&g_origCreateRtv));
      Log("D3D probe hooks OMSetRenderTargets %s Draw %s DrawIndexed %s CreateRenderTargetView %s", MH_StatusToString(MH_EnableHook(lv[46])),
          MH_StatusToString(MH_EnableHook(lv[12])), MH_StatusToString(MH_EnableHook(lv[13])), MH_StatusToString(MH_EnableHook(dv[20])));
      }
      if (GetEnvironmentVariableA("RRVR_VP_PROBE", nullptr, 0) || GetFileAttributesA("rrvr_vp_probe.txt") != INVALID_FILE_ATTRIBUTES) { MH_CreateHook(lv[21], reinterpret_cast<void*>(&HookSetVp), reinterpret_cast<void**>(&g_origSetVp)); Log("D3D viewport probe %s", MH_StatusToString(MH_EnableHook(lv[21]))); }
      // Clear probe (clearlog): lab builds only, set RRVR_CLEAR_PROBE. Found the per-eye render targets on 2026-12-05; the UI has no own cleared target.
      if (GetEnvironmentVariableA("RRVR_CLEAR_PROBE", nullptr, 0)) {
        void** dv = *reinterpret_cast<void***>(dev);
        MH_CreateHook(dv[20], reinterpret_cast<void*>(&HookCreateRtv), reinterpret_cast<void**>(&g_origCreateRtv));
        MH_CreateHook(lv[48], reinterpret_cast<void*>(&HookClearRtv), reinterpret_cast<void**>(&g_origClearRtv));
        MH_STATUS rp = MH_UNKNOWN;
        ID3D12GraphicsCommandList4* cl4 = nullptr;
        if (SUCCEEDED(cl->QueryInterface(IID_PPV_ARGS(&cl4)))) { void** l4 = *reinterpret_cast<void***>(cl4); MH_CreateHook(l4[68], reinterpret_cast<void*>(&HookBeginRp2), reinterpret_cast<void**>(&g_origBeginRp)); rp = MH_EnableHook(l4[68]); cl4->Release(); }
        Log("D3D clear probe hooks CreateRenderTargetView %s ClearRenderTargetView %s BeginRenderPass %s", MH_StatusToString(MH_EnableHook(dv[20])), MH_StatusToString(MH_EnableHook(lv[48])), MH_StatusToString(rp));
      }
      cl->Release(); al->Release();
    } else Log("D3D no command list for copy hooks");
  }
  using CreateFactoryFn = HRESULT(WINAPI*)(UINT, REFIID, void**);
  auto create = reinterpret_cast<CreateFactoryFn>(GetProcAddress(dxgi, "CreateDXGIFactory2"));
  IDXGIFactory4* factory = nullptr;
  if (!create || FAILED(create(0, IID_PPV_ARGS(&factory)))) { Log("D3D no factory"); return 0; }
  WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.lpszClassName = L"RaymanRetoldVRDummy";
  RegisterClassW(&wc);
  HWND wnd = CreateWindowW(wc.lpszClassName, L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, nullptr, nullptr);
  DXGI_SWAP_CHAIN_DESC1 sd{}; sd.Width = 16; sd.Height = 16; sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.SampleDesc.Count = 1;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  IDXGISwapChain1* chain = nullptr;
  HRESULT hr = factory->CreateSwapChainForHwnd(tmp, wnd, &sd, nullptr, nullptr, &chain);
  if (FAILED(hr)) { Log("D3D dummy swapchain failed %lx", hr); return 0; }
  void** sv = *reinterpret_cast<void***>(chain);
  MH_CreateHook(sv[8], reinterpret_cast<void*>(&HookPresent), reinterpret_cast<void**>(&g_origPresent));
  MH_CreateHook(sv[22], reinterpret_cast<void*>(&HookPresent1), reinterpret_cast<void**>(&g_origPresent1));
  MH_CreateHook(sv[13], reinterpret_cast<void*>(&HookResize), reinterpret_cast<void**>(&g_origResize));
  Log("D3D Present hooks %s %s, ResizeBuffers %s", MH_StatusToString(MH_EnableHook(sv[8])), MH_StatusToString(MH_EnableHook(sv[22])), MH_StatusToString(MH_EnableHook(sv[13])));
  chain->Release(); factory->Release(); DestroyWindow(wnd); tmp->Release(); dev->Release();
  for (int i = 0; i < 300 && !g_queue.load(); ++i) Sleep(10);
  if (ID3D12CommandQueue* q = g_queue.load()) q->GetDevice(IID_PPV_ARGS(&g_device));
  Sleep(1000);
  Log("D3D game queue %p device %p, presents seen %llu", g_queue.load(), g_device, g_presents.load());
  g_ready = true;
  return 0;
}

void CaptureStart() {
  MH_Initialize();
  if (HANDLE t = CreateThread(nullptr, 0, SetupThread, nullptr, 0, nullptr)) CloseHandle(t);
}
bool CaptureReady() { return g_ready.load(); }
void CaptureSnap(const wchar_t* path) {
  if (std::wstring* old = g_snapPath.exchange(new std::wstring(path))) delete old;
}

void CaptureTrace(int frames) { g_traceFrames = frames; }
void CaptureGrabCopy(int index, const wchar_t* path) { g_grabName = path; g_grabIndex = index; g_grabArmed = 1; }
void CaptureGrabEyes(const wchar_t* base) { g_eyeName = base; g_eyeReq = 1; }

void CaptureEyes(bool on, void (*callback)(void*, void*)) { g_eyeCallback = callback; g_eyesOn = on; Log("EYES per-frame eye copies %s", on ? "on" : "off"); }
bool CaptureEyeInfo(int* w, int* h, int* fmt) { *w = g_eyeW; *h = g_eyeH; *fmt = g_eyeFmt; return g_eyeW.load() > 0; }
void CaptureEyeStats(unsigned long long* pairs, unsigned long long* missing) { *pairs = g_eyePairs; *missing = g_eyeMissing; }
void CaptureEyeHist(unsigned* h, unsigned* other) { for (int i = 0; i < 4; i++) h[i] = g_eyeHist[i].exchange(0); *other = g_eyeOther.exchange(0); }
void* CaptureGameDevice() { return g_device; }
unsigned long long CapturePresentCount() { return g_presents.load(); }
void* CaptureGameQueue() { return g_queue.load(); }
