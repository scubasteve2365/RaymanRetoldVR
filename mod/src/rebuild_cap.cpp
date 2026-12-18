// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
//
// Rebuilt Stereo step 2: each eye's depth, motion vectors and camera.
// Ported from Wo Long VR's rebuild.inc (same author, MIT, WoLongVR commit 843ae13). At each eye's DLSS call (Streamline
// slEvaluateFeature, on the game's command list, before DLSS runs) the depth and motion vectors the game tagged for DLSS
// are copied into that eye's own textures, and the eye's Streamline constants (camera, projection, jitter) are kept with
// them. The eye comes from the DLSS upscale hook (RbSlEye), which knows the view being upscaled.
#include <windows.h>
#include <d3d12.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <algorithm>

extern void Log(const char* fmt, ...);
void CaptureRawCopy(ID3D12GraphicsCommandList* l, ID3D12Resource* dst, ID3D12Resource* src);
int AltMode();
void RbMvFixAtDlss(ID3D12GraphicsCommandList* l, int eye, const uint8_t* c, ID3D12Resource* gameMv, uint32_t gameState, bool oneEye);

struct RbTagged { ID3D12Resource* res = nullptr; uint32_t state = 0; uint32_t ext[4] = {}; };
static RbTagged g_rbTag[5];                 // by Streamline buffer type: 0 depth, 1 motion, 3 input colour, 4 output colour
static std::mutex g_rbMx;
static std::atomic<int> g_rbCap{0};         // lab `rbcap 1`; always on in Rebuilt Stereo
static std::atomic<int> g_slEye{-1};        // 0 left, 1 right while that eye's DLSS upscale runs, else -1
ID3D12Resource* g_rbDepth[2] = {};
ID3D12Resource* g_rbMv[2] = {};
bool g_rbValid[2] = {};
uint32_t g_rbW = 0, g_rbH = 0;
uint8_t g_rbConst[2][452];                  // the eye's Streamline constants at its last copy
static uint8_t g_rbConstNow[2][452];        // the latest constants set for each eye (set before evaluate)
static bool g_rbConstHave[2];
static std::atomic<uint64_t> c_rbNoTag{0}, c_rbNoEye{0}, c_rbConstN{0};
static std::atomic<uint32_t> g_rbCopyN[2];

bool RbCapOn() { return g_rbCap.load() || AltMode() == 2; }
void RbSetCap(int on) { g_rbCap = on; Log("REBUILD capture of depth, motion and camera per eye: %d", on); }
void RbSlEye(int engineEye) { g_slEye = engineEye == 1 ? 0 : engineEye == 2 ? 1 : -1; }
void RbNoteTag(uint32_t type, ID3D12Resource* r, uint32_t state, const uint32_t* ext) {
  if (type > 4 || !r) return;
  std::lock_guard<std::mutex> lk(g_rbMx);
  g_rbTag[type].res = r; g_rbTag[type].state = state;
  if (ext) memcpy(g_rbTag[type].ext, ext, 16); else memset(g_rbTag[type].ext, 0, 16);
}
void RbNoteConst(const void* c) {
  int e = g_slEye.load();
  if (e < 0 || !RbCapOn()) return;
  memcpy(g_rbConstNow[e], c, 452); g_rbConstHave[e] = true; c_rbConstN++;
}
ID3D12Resource* RbTexture(ID3D12Device* dev, UINT w, UINT h, DXGI_FORMAT f, D3D12_RESOURCE_FLAGS fl, D3D12_RESOURCE_STATES st) {
  D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h; d.DepthOrArraySize = 1;
  d.MipLevels = 1; d.Format = f; d.SampleDesc.Count = 1; d.Flags = fl;
  ID3D12Resource* r = nullptr;
  if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, st, nullptr, __uuidof(ID3D12Resource), (void**)&r))) return nullptr;
  return r;
}
void RbBarrier(ID3D12GraphicsCommandList* l, ID3D12Resource* r, uint32_t from, uint32_t to) {
  if (from == to) return;  // a barrier from a state to itself removed the device in Rift Apart
  D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = r;
  b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  b.Transition.StateBefore = (D3D12_RESOURCE_STATES)from; b.Transition.StateAfter = (D3D12_RESOURCE_STATES)to;
  l->ResourceBarrier(1, &b);
}
static void RbDumpAtDlss(int eye, ID3D12GraphicsCommandList* list);
// From the Streamline evaluate hook, DLSS only, before Streamline runs.
void RbAtEval(void* cmd) {
  if (!RbCapOn() || !cmd) return;
  int eye = g_slEye.load();
  if (eye < 0) { c_rbNoEye++; return; }
  RbTagged dt, mt;
  { std::lock_guard<std::mutex> lk(g_rbMx); dt = g_rbTag[0]; mt = g_rbTag[1]; }
  if (!dt.res || !mt.res) { c_rbNoTag++; return; }
  D3D12_RESOURCE_DESC dd = dt.res->GetDesc(), md = mt.res->GetDesc();
  auto* list = (ID3D12GraphicsCommandList*)cmd;
  if (!g_rbDepth[0] || g_rbW != dd.Width || g_rbH != dd.Height || g_rbMv[0]->GetDesc().Width != md.Width) {
    ID3D12Device* dev = nullptr;
    if (FAILED(dt.res->GetDevice(__uuidof(ID3D12Device), (void**)&dev))) return;
    g_rbW = (uint32_t)dd.Width; g_rbH = dd.Height;  // a size change leaves the old ones to the process (may be in flight)
    for (int e = 0; e < 2; e++) {
      g_rbDepth[e] = RbTexture(dev, g_rbW, g_rbH, dd.Format, dd.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
      g_rbMv[e] = RbTexture(dev, (UINT)md.Width, md.Height, md.Format, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
      g_rbValid[e] = false;
    }
    dev->Release();
    Log("REBUILD per-eye depth %ux%u format %u flags %#x state %#x extent %u,%u %ux%u | motion %llux%u format %u state %#x",
        g_rbW, g_rbH, (unsigned)dd.Format, (unsigned)dd.Flags, dt.state, dt.ext[1], dt.ext[0], dt.ext[2], dt.ext[3],
        (unsigned long long)md.Width, md.Height, (unsigned)md.Format, mt.state);
  }
  if (!g_rbDepth[eye] || !g_rbMv[eye]) return;
  D3D12_RESOURCE_BARRIER b[4] = {};
  auto tr = [](D3D12_RESOURCE_BARRIER& x, ID3D12Resource* r, uint32_t a, uint32_t c) {
    x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; x.Transition.pResource = r; x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    x.Transition.StateBefore = (D3D12_RESOURCE_STATES)a; x.Transition.StateAfter = (D3D12_RESOURCE_STATES)c; };
  int n = 0;
  if (dt.state != D3D12_RESOURCE_STATE_COPY_SOURCE) tr(b[n++], dt.res, dt.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
  if (mt.state != D3D12_RESOURCE_STATE_COPY_SOURCE) tr(b[n++], mt.res, mt.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
  tr(b[n++], g_rbDepth[eye], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  tr(b[n++], g_rbMv[eye], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  list->ResourceBarrier(n, b);
  CaptureRawCopy(list, g_rbDepth[eye], dt.res);
  CaptureRawCopy(list, g_rbMv[eye], mt.res);
  for (int i = 0; i < n; i++) std::swap(b[i].Transition.StateBefore, b[i].Transition.StateAfter);
  list->ResourceBarrier(n, b);
  if (g_rbConstHave[eye]) memcpy(g_rbConst[eye], g_rbConstNow[eye], 452);
  g_rbValid[eye] = true;
  g_rbCopyN[eye]++;
  if (g_rbConstHave[eye]) RbMvFixAtDlss(list, eye, g_rbConstNow[eye], mt.res, mt.state, AltMode() >= 1);
  RbDumpAtDlss(eye, list);
}

// Lab `rbdump <path>`: at the next DLSS call of each eye, its depth and motion copies go to readback buffers; two seconds
// later <path>_d0.raw, _m0.raw, _d1.raw, _m1.raw are written with a .txt (width height rowpitch format) and the eye's
// Streamline constants as <path>_c0.bin / _c1.bin (452 bytes). No fence: lab only, read long after the GPU finished.
static std::string g_rbDumpPath; static std::atomic<int> g_rbDumpLeft{0}; static ULONGLONG g_rbDumpAt = 0;
static ID3D12Resource* g_rbRead[2][2] = {};
static D3D12_PLACED_SUBRESOURCE_FOOTPRINT g_rbFp[2][2];
static uint8_t g_rbDumpConst[2][452];
void RbDumpStart(const char* path) { g_rbDumpPath = path; g_rbDumpLeft = 3; if (!RbCapOn()) RbSetCap(1); Log("REBUILD dump requested: %s", path); }
static void RbDumpAtDlss(int eye, ID3D12GraphicsCommandList* list) {
  if (!(g_rbDumpLeft.load() & (1 << eye))) return;
  ID3D12Device* dev = nullptr; if (FAILED(g_rbDepth[eye]->GetDevice(__uuidof(ID3D12Device), (void**)&dev))) return;
  for (int k = 0; k < 2; k++) {
    ID3D12Resource* src = k == 0 ? g_rbDepth[eye] : g_rbMv[eye];
    D3D12_RESOURCE_DESC d = src->GetDesc(); UINT64 total = 0;
    dev->GetCopyableFootprints(&d, 0, 1, 0, &g_rbFp[eye][k], nullptr, nullptr, &total);
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (g_rbRead[eye][k] && g_rbRead[eye][k]->GetDesc().Width < total) g_rbRead[eye][k] = nullptr;
    if (!g_rbRead[eye][k] && FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, __uuidof(ID3D12Resource), (void**)&g_rbRead[eye][k]))) continue;
    RbBarrier(list, src, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION a{}, s{};
    a.pResource = g_rbRead[eye][k]; a.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; a.PlacedFootprint = g_rbFp[eye][k];
    s.pResource = src; s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; s.SubresourceIndex = 0;
    list->CopyTextureRegion(&a, 0, 0, 0, &s, nullptr);
    RbBarrier(list, src, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  }
  dev->Release();
  memcpy(g_rbDumpConst[eye], g_rbConst[eye], 452);
  if (!(g_rbDumpLeft &= ~(1 << eye))) g_rbDumpAt = GetTickCount64() + 2000;
}
static void RbDumpWrite() {
  if (!g_rbDumpAt || GetTickCount64() < g_rbDumpAt) return;
  g_rbDumpAt = 0;
  for (int e = 0; e < 2; e++) {
    for (int k = 0; k < 2; k++) {
      ID3D12Resource* r = g_rbRead[e][k]; if (!r) continue;
      void* p = nullptr; D3D12_RANGE rg{0, (SIZE_T)r->GetDesc().Width};
      if (FAILED(r->Map(0, &rg, &p))) continue;
      std::string f = g_rbDumpPath + (k == 0 ? "_d" : "_m") + std::to_string(e);
      FILE* o = nullptr;
      if (!fopen_s(&o, (f + ".raw").c_str(), "wb") && o) { fwrite(p, 1, (size_t)r->GetDesc().Width, o); fclose(o); }
      if (!fopen_s(&o, (f + ".txt").c_str(), "w") && o) {
        fprintf(o, "%u %u %u %u\n", g_rbFp[e][k].Footprint.Width, g_rbFp[e][k].Footprint.Height, g_rbFp[e][k].Footprint.RowPitch, (unsigned)g_rbFp[e][k].Footprint.Format);
        fclose(o);
      }
      D3D12_RANGE none{0, 0}; r->Unmap(0, &none);
    }
    FILE* o = nullptr;
    if (!fopen_s(&o, (g_rbDumpPath + "_c" + std::to_string(e) + ".bin").c_str(), "wb") && o) { fwrite(g_rbDumpConst[e], 1, 452, o); fclose(o); }
  }
  Log("REBUILD dump written: %s_*", g_rbDumpPath.c_str());
}
// Step 3: both eyes' cameras each tick (camera-to-world rows: right, up, back, position), from the eye camera hook.
float g_rbCam[2][16];                       // latest prediction for each eye
static float g_rbReal[2][16], g_rbPred1[16];
static bool g_rbPredOk;
static float c_rbSelfMax = 0, c_rbPredMax = 0; static uint32_t c_rbPredN = 0;
static float MaxDiff(const float* a, const float* b) { float m = 0; for (int i = 0; i < 16; i++) m = std::max(m, fabsf(a[i] - b[i])); return m; }
void RbNoteCams(int v, const float* out, const float cams[2][16]) {
  c_rbSelfMax = std::max(c_rbSelfMax, MaxDiff(out, cams[v]));
  memcpy(g_rbCam, cams, sizeof g_rbCam); memcpy(g_rbReal[v], out, 64);
  if (v == 0) { memcpy(g_rbPred1, cams[1], 64); g_rbPredOk = true; }
  else if (g_rbPredOk && AltMode() == 0) { c_rbPredMax = std::max(c_rbPredMax, MaxDiff(out, g_rbPred1)); c_rbPredN++; g_rbPredOk = false; }
}
void RbCamStats(char* out, size_t n) {
  // The camera the mod set against the one Streamline got (cameraPos +376, up +388, right +400, fwd +412) for each eye.
  int k = 0;
  k += snprintf(out + k, n - k, "self %.5f | other eye predicted vs real %.5f over %u", c_rbSelfMax, c_rbPredMax, c_rbPredN);
  for (int e = 0; e < 2 && k < (int)n; e++) {
    const float* c = (const float*)g_rbConst[e]; const float* r = g_rbReal[e];
    float dp = 0, dr = 0, du = 0, df = 0, dfn = 0;
    for (int i = 0; i < 3; i++) { dp = std::max(dp, fabsf(c[94 + i] - r[12 + i])); du = std::max(du, fabsf(c[97 + i] - r[4 + i])); dr = std::max(dr, fabsf(c[100 + i] - r[i]));
      df = std::max(df, fabsf(c[103 + i] - r[8 + i])); dfn = std::max(dfn, fabsf(c[103 + i] + r[8 + i])); }
    k += snprintf(out + k, n - k, " | eye %d vs Streamline: pos %.4f right %.4f up %.4f fwd as row2 %.4f fwd as -row2 %.4f", e, dp, dr, du, df, dfn);
  }
  c_rbSelfMax = c_rbPredMax = 0; c_rbPredN = 0;
}
// Once a second from the stats line.
void RbStats(char* out, size_t n) {
  RbDumpWrite();
  const float* c0 = (const float*)g_rbConst[0]; const float* c1 = (const float*)g_rbConst[1];
  float dx = c1[94] - c0[94], dy = c1[95] - c0[95], dz = c1[96] - c0[96];  // cameraPos at +376
  float side = dx * c0[100] + dy * c0[101] + dz * c0[102];                // along the left eye's cameraRight (+400)
  snprintf(out, n, "capture %d copies left %u right %u (no tag %llu, no eye %llu, constants %llu) | right camera minus left: %.3f along right, %.3f apart",
           (int)RbCapOn(), g_rbCopyN[0].exchange(0), g_rbCopyN[1].exchange(0), (unsigned long long)c_rbNoTag.exchange(0), (unsigned long long)c_rbNoEye.exchange(0),
           (unsigned long long)c_rbConstN.exchange(0), side, sqrtf(dx * dx + dy * dy + dz * dz));
}
