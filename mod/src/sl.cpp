// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
//
// Lab probe: what the game asks NVIDIA Streamline (DLSS) to do in VR (Steve, 2026-12-06: the picture looks like the
// upscale step is missing). Hooks three exports of sl.interposer.dll (NVIDIA's DLL, not game code): slEvaluateFeature,
// slSetTagForFrame and slSetConstants. Read only: every call goes on unchanged. Struct layouts are Streamline 2.x
// (sl_struct.h, sl_consts.h): BaseStructure is 32 bytes (next, 16-byte type id, version).
#include <windows.h>
#include <d3d12.h>
#include <MinHook.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

extern void Log(const char* fmt, ...);

static bool Readable(const void* p, size_t n) {
  if (!p) return false;
  MEMORY_BASIC_INFORMATION mi{};
  if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
  return (const uint8_t*)p + n <= (const uint8_t*)mi.BaseAddress + mi.RegionSize;
}
static uint32_t ViewportOf(const void* vh) { return Readable(vh, 36) ? *(const uint32_t*)((const uint8_t*)vh + 32) : 0xFFFFFFFFu; }

using EvalFn = int(__cdecl*)(uint32_t, const void*, const void**, uint32_t, void*);
using TagFn = int(__cdecl*)(const void*, const void*, const void*, uint32_t, void*);
using ConstFn = int(__cdecl*)(const void*, const void*, const void*);
static EvalFn g_origEval;
static TagFn g_origTag;
static ConstFn g_origConst;

static std::atomic<int> g_detail{0};   // log the next n calls in full
static std::mutex g_mx;
static uint32_t g_evalN[4], g_evalOther, g_evalFail, g_tagN, g_constN, g_resetN;
static uint32_t g_vpMask;               // viewports seen (bit per id < 32)
static char g_tagLast[16][128];         // last tag line per buffer type (0..15)
static float g_jit[2][2];               // last jitter per viewport 0/1
static int g_lastEvalResult;

static const char* BufName(uint32_t t) {
  static const char* n[] = {"depth", "mvec", "hudless", "in-color", "out-color", "rr-albedo", "rr-specalb", "rr-indirect", "rr-reflect", "rr-normal", "rr-rough", "rr-?", "ui-color+a", "ui-color", "?", "?"};
  return t < 16 ? n[t] : "?";
}

static int __cdecl HookEval(uint32_t feature, const void* frame, const void** inputs, uint32_t n, void* cmd) {
  int r = g_origEval(feature, frame, inputs, n, cmd);
  uint32_t vp = 0xFFFFFFFFu;
  for (uint32_t i = 0; i < n && i < 8 && Readable(inputs, 8 * (i + 1)); i++)
    if (Readable(inputs[i], 36)) { const uint8_t* b = (const uint8_t*)inputs[i]; if (vp == 0xFFFFFFFFu) vp = *(const uint32_t*)(b + 32); }
  {
    std::lock_guard<std::mutex> l(g_mx);
    if (feature < 4) g_evalN[feature]++; else g_evalOther++;
    if (r != 0) g_evalFail++;
    g_lastEvalResult = r;
    if (vp < 32) g_vpMask |= 1u << vp;
  }
  if (g_detail.load() > 0) { g_detail--; Log("SLCALL evaluate feature %u inputs %u first input value %u result %d thread %lu", feature, n, vp, r, GetCurrentThreadId()); }
  return r;
}

static int __cdecl HookTag(const void* frame, const void* viewport, const void* tags, uint32_t n, void* cmd) {
  uint32_t vp = ViewportOf(viewport);
  bool detail = g_detail.load() > 0;
  for (uint32_t i = 0; i < n && i < 16; i++) {
    const uint8_t* t = (const uint8_t*)tags + 56 * i;  // ResourceTag: base 32, Resource* 32, type 40, lifecycle 44, Extent* 48
    if (!Readable(t, 56)) break;
    const uint8_t* res = *(const uint8_t* const*)(t + 32);
    uint32_t type = *(const uint32_t*)(t + 40), life = *(const uint32_t*)(t + 44);
    const uint32_t* ext = *(const uint32_t* const*)(t + 48);
    char line[128];
    unsigned long long w = 0; unsigned h = 0; int fmt = 0;
    if (Readable(res, 48)) {
      ID3D12Resource* d3d = *(ID3D12Resource* const*)(res + 40);
      if (Readable(d3d, 8) && Readable(*(void**)d3d, 8 * 10)) { D3D12_RESOURCE_DESC d = d3d->GetDesc(); w = d.Width; h = d.Height; fmt = (int)d.Format; }
    }
    if (Readable(ext, 16)) snprintf(line, sizeof line, "vp %u %s %llux%u f%d extent %u,%u %ux%u life %u", vp, BufName(type), w, h, fmt, ext[1], ext[0], ext[2], ext[3], life);
    else snprintf(line, sizeof line, "vp %u %s %llux%u f%d no extent life %u", vp, BufName(type), w, h, fmt, life);
    { std::lock_guard<std::mutex> l(g_mx); if (type < 16) strcpy_s(g_tagLast[type], line); }
    if (detail) Log("SLCALL tag %s", line);
  }
  { std::lock_guard<std::mutex> l(g_mx); g_tagN++; if (vp < 32) g_vpMask |= 1u << vp; }
  if (detail) g_detail--;
  return g_origTag(frame, viewport, tags, n, cmd);
}

static int __cdecl HookConst(const void* c, const void* frame, const void* viewport) {
  uint32_t vp = ViewportOf(viewport);
  if (Readable(c, 452)) {
    const uint8_t* b = (const uint8_t*)c;
    const float* j = (const float*)(b + 352);
    const float* m = (const float*)(b + 360);
    uint8_t reset = b[447];
    {
      std::lock_guard<std::mutex> l(g_mx);
      g_constN++; if (reset) g_resetN++;
      if (vp < 2) { g_jit[vp][0] = j[0]; g_jit[vp][1] = j[1]; }
      if (vp < 32) g_vpMask |= 1u << vp;
    }
    if (g_detail.load() > 0) {
      g_detail--;
      const float* cam = (const float*)(b + 424);
      Log("SLCALL constants vp %u jitter %.3f %.3f mvec scale %.5f %.5f near %.3f far %.1f fov %.3f aspect %.4f flags %u %u %u %u %u %u %u", vp, j[0], j[1], m[0], m[1], cam[0], cam[1], cam[2], cam[3], b[444], b[445], b[446], b[447], b[448], b[449], b[450]);
    }
  }
  return g_origConst(c, frame, viewport);
}

void SlInstall() {
  HMODULE m = GetModuleHandleW(L"sl.interposer.dll");
  if (!m) { Log("SL sl.interposer.dll not loaded: no Streamline probe"); return; }
  struct { const char* name; void* hook; void** orig; } h[] = {
    {"slEvaluateFeature", (void*)&HookEval, (void**)&g_origEval},
    {"slSetTagForFrame", (void*)&HookTag, (void**)&g_origTag},
    {"slSetConstants", (void*)&HookConst, (void**)&g_origConst},
  };
  for (auto& x : h) {
    void* p = (void*)GetProcAddress(m, x.name);
    int a = p ? MH_CreateHook(p, x.hook, x.orig) : -1, b = p ? MH_EnableHook(p) : -1;
    Log("SL hook %s at %p: %d %d", x.name, p, a, b);
  }
}
void SlDetail(int n) { g_detail = n; }

// Once a second, from the stats line: what Streamline was asked to do since the last call.
void SlStats(unsigned frames) {
  std::lock_guard<std::mutex> l(g_mx);
  if (!g_evalN[0] && !g_evalN[1] && !g_evalN[2] && !g_evalN[3] && !g_evalOther && !g_tagN && !g_constN) { Log("SLSTAT no Streamline calls in %u frames", frames); return; }
  Log("SLSTAT %u frames: evaluate DLSS %u, NRD %u, NIS %u, Reflex %u, other %u, failed %u (last result %d) | tag calls %u | constants %u (reset %u) | viewports seen %#x | jitter vp0 %.3f %.3f vp1 %.3f %.3f",
      frames, g_evalN[0], g_evalN[1], g_evalN[2], g_evalN[3], g_evalOther, g_evalFail, g_lastEvalResult, g_tagN, g_constN, g_resetN, g_vpMask, g_jit[0][0], g_jit[0][1], g_jit[1][0], g_jit[1][1]);
  for (int t : {3, 4, 0, 1}) if (g_tagLast[t][0]) Log("SLSTAT   %s", g_tagLast[t]);
  memset(g_evalN, 0, sizeof g_evalN); g_evalOther = g_evalFail = g_tagN = g_constN = g_resetN = 0; g_vpMask = 0;
  for (auto& s : g_tagLast) s[0] = 0;
}
