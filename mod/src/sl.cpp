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
void RbNoteTag(uint32_t type, ID3D12Resource* r, uint32_t state, const uint32_t* ext);
void RbNoteConst(const void* c);
void RbAtEval(void* cmd);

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
static std::atomic<int> g_matLog{0};   // lab (twitch, 2026-12-11): log the next n constant calls' camera and reprojection matrices
extern std::atomic<uint32_t> g_gameFrameNo;
static std::mutex g_mx;
static uint32_t g_reset8, g_resetOther;
static uint32_t g_evalN[4], g_evalOther, g_evalFail, g_tagN, g_constN, g_resetN;
static uint32_t g_vpMask;               // viewports seen (bit per id < 32)
static char g_tagLast[16][128];         // last tag line per buffer type (0..15)
static float g_jit[2][2];               // last jitter per viewport 0/1
static int g_lastEvalResult;
static std::atomic<int> g_evalSkip{0};
void SlEvalSkip(int on) { g_evalSkip = on; }
// Per-eye DLSS (build 13): while the right eye's upscale runs, every Streamline call it makes is sent to this viewport
// instead (0 = off). The ViewportHandle type id is learned from the first slSetConstants call.
static std::atomic<uint32_t> g_vpOverride{0};
static uint8_t g_vpHdr[32]; static std::atomic<bool> g_vpTypeKnown{false};  // header (next, type id, version) of a real ViewportHandle
static std::atomic<uint32_t> g_ovrN{0};
static std::atomic<int> g_eyeResetFix{1}; static std::atomic<uint64_t> g_ovrTick{0}; static std::atomic<uint8_t> g_lastReset2{1}; static std::atomic<uint32_t> g_resetFixed{0};
static std::atomic<int> g_presetOvr{0};
void SlPreset(int n) { g_presetOvr = n; }
void SlEyeResetFix(int on) { g_eyeResetFix = on; }
void SlViewportOverride(uint32_t vp) { g_vpOverride = vp; if (vp) g_ovrTick = GetTickCount64(); }
// slDLSSSetOptions(viewport, options) for our own viewport, with the game's current options (the game calls it only
// when its options change, so a second viewport never gets any: evaluate then fails with 26, missing constants).
void SlJitterForget();
int SlSetOptionsFor(uint32_t vp, const void* options, void* fn) {
  if (!fn || !g_vpTypeKnown.load() || !Readable(options, 64)) return -1;
  uint8_t vh[40]; memcpy(vh, g_vpHdr, 32); *(uint32_t*)(vh + 32) = vp; *(uint32_t*)(vh + 36) = 0;
  // Lab (perf pass): dlsspreset n sends both eyes the game's options with every DLSS model preset field set to n
  // (DLSSOptions, Streamline 2.x: dlaa +60, quality +64, balanced +68, performance +72, ultra performance +76, ultra
  // quality +80; 0 default, 5 E, 6 F, 10 J, 11 K, 12 L, 13 M). -1 logs the game's own values once.
  if (Readable(options, 48)) {  // forget the jitter phase count only when the DLSS mode or output size changes
    const uint32_t* oo = (const uint32_t*)options; static uint32_t s_o[3];
    if (oo[8] != s_o[0] || oo[9] != s_o[1] || oo[10] != s_o[2]) { s_o[0] = oo[8]; s_o[1] = oo[9]; s_o[2] = oo[10]; SlJitterForget(); }
  }
  int pv = g_presetOvr.load();
  if (pv != 0 && Readable(options, 128)) {
    const uint32_t* o = (const uint32_t*)options;
    static int s_logged = 0; if (s_logged != pv) { s_logged = pv; Log("DLSSPRESET game options: mode %u output %ux%u presets dlaa %u quality %u balanced %u performance %u ultraperf %u ultraquality %u | override %d", o[8], o[9], o[10], o[15], o[16], o[17], o[18], o[19], o[20], pv); }
    if (pv > 0) {
      alignas(8) uint8_t cp[128]; memcpy(cp, options, 128);
      for (int k = 15; k <= 20; k++) ((uint32_t*)cp)[k] = (uint32_t)pv;
      uint8_t v8[40]; memcpy(v8, vh, 40); *(uint32_t*)(v8 + 32) = 8;
      ((int(__cdecl*)(const void*, const void*))fn)(v8, cp);
      return ((int(__cdecl*)(const void*, const void*))fn)(vh, cp);
    }
  }
  return ((int(__cdecl*)(const void*, const void*))fn)(vh, options);
}
// Returns a pointer to use instead of vh: a copy with the value replaced when the override is on.
static const void* Ovr(const void* vh, uint8_t* buf) {
  uint32_t o = g_vpOverride.load();
  if (!o || !Readable(vh, 40)) return vh;
  memcpy(buf, vh, 40); *(uint32_t*)(buf + 32) = o; g_ovrN++; return buf;
}

static const char* BufName(uint32_t t) {
  static const char* n[] = {"depth", "mvec", "hudless", "in-color", "out-color", "rr-albedo", "rr-specalb", "rr-indirect", "rr-reflect", "rr-normal", "rr-rough", "rr-?", "ui-color+a", "ui-color", "?", "?"};
  return t < 16 ? n[t] : "?";
}

// ResourceTag (sl_core_types.h 2.x): base 32 (next, type id, version), Resource* +32, buffer type +40, lifecycle +44,
// Extent {top, left, width, height} inline at +48; 64 bytes. Resource: native ID3D12Resource* +40, state +64.
static const uint8_t kTagId[16] = {0xad, 0x5a, 0x6a, 0x4c, 0x45, 0xb4, 0x6c, 0x49, 0x87, 0xff, 0x1a, 0xf3, 0x84, 0x5b, 0xe6, 0x53};
static std::atomic<uint32_t> g_evalTagSeen{0};
static std::atomic<uint32_t> g_slInW{0}, g_slOutW{0};
static void NoteTagStruct(const uint8_t* t, bool fromEval) {
  if (!Readable(t, 64) || memcmp(t + 8, kTagId, 16) != 0) return;
  const uint8_t* res = *(const uint8_t* const*)(t + 32);
  uint32_t type = *(const uint32_t*)(t + 40);
  if (!Readable(res, 68)) return;
  ID3D12Resource* d3d = *(ID3D12Resource* const*)(res + 40);
  if (!Readable(d3d, 8)) return;
  RbNoteTag(type, d3d, *(const uint32_t*)(res + 64), (const uint32_t*)(t + 48));
  if (fromEval && type < 32) g_evalTagSeen |= 1u << type;
  const uint32_t* ext = (const uint32_t*)(t + 48);  // Extent {top, left, width, height}
  if (type == 3 && ext[2]) g_slInW = ext[2]; else if (type == 4 && ext[2]) g_slOutW = ext[2];
}
// Jitter phase count N, learned from the engine's own sequence (FABLE_JITTER.md): the index i = 1..N is decoded from
// the jitter Streamline gets (x = ri2(i) - 0.5, y = 0.5 - ri3(i)); while the mod does not force it, N is the last i
// before it wraps to 1. Forgotten when the game sets new DLSS options (render size can change N).
static std::atomic<int> g_jitN{0}, g_jitLastI{0}; static std::atomic<bool> g_jitForcing{false};
static float RadInv(int n, int b) { float f = 1, r = 0; while (n) { f /= b; r += f * (n % b); n /= b; } return r; }
static int JitDecode(float x, float y) {
  for (int i = 1; i <= 128; i++) if (fabsf(RadInv(i, 2) - 0.5f - x) < 0.002f && fabsf(0.5f - RadInv(i, 3) - y) < 0.002f) return i;
  return 0;
}
static void JitLearn(int vp, float x, float y) {
  if (vp != 8 && vp != 40 && vp != 0) return;
  int i = JitDecode(x, y); if (!i) return;
  int last = g_jitLastI.exchange(i);
  static int s_cand = 0;
  if (!g_jitForcing.load() && i == 1 && last >= 8) {  // the same wrap twice in a row before it counts
    if (last == s_cand && last != g_jitN.load()) { g_jitN = last; Log("JITTER phase count learned: %d", last); }
    s_cand = last;
  }
}
int SlJitterPhases() { return g_jitN.load(); }
void SlJitterForcing(bool on) { g_jitForcing = on; }
void SlJitterForget() { if (g_jitN.exchange(0)) Log("JITTER phase count forgotten (DLSS options changed)"); }
float SlLastJitX(int vp) { return g_jit[vp & 1][0]; }
static int __cdecl HookEval(uint32_t feature, const void* frame, const void** inputs, uint32_t n, void* cmd) {
  if (feature == 0 && n <= 16 && Readable(inputs, 8 * n))  // tags given with the evaluate call (and their chains)
    for (uint32_t i = 0; i < n; i++) { const uint8_t* p = (const uint8_t*)inputs[i]; for (int k = 0; k < 8 && Readable(p, 32); k++) { NoteTagStruct(p, true); p = *(const uint8_t* const*)p; } }
  const void* in2[16]; uint8_t vb[40]; uint32_t evp = 0xFFFFFFFFu;
  if (n <= 16 && Readable(inputs, 8 * n)) {
    memcpy(in2, inputs, 8 * n);
    for (uint32_t i = 0; i < n; i++)
      if (g_vpTypeKnown.load() && Readable(in2[i], 40) && memcmp((const uint8_t*)in2[i] + 8, g_vpHdr + 8, 16) == 0) { in2[i] = Ovr(in2[i], vb); evp = ViewportOf(in2[i]); }
    inputs = in2;
  }
  // Lab (perf pass): slskip 1 answers "done" without running the upscale, so the frame rate difference is DLSS's own GPU cost.
  if (feature == 0) RbAtEval(cmd);  // Rebuilt Stereo: this eye's depth and motion, before DLSS runs
  int r = (g_evalSkip.load() && feature == 0) ? 0 : g_origEval(feature, frame, inputs, n, cmd);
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
  if (g_detail.load() > 0) { g_detail--; Log("SLCALL evaluate feature %u inputs %u viewport %d result %d thread %lu", feature, n, (int)evp, r, GetCurrentThreadId()); }
  return r;
}

static int __cdecl HookTag(const void* frame, const void* viewport, const void* tags, uint32_t n, void* cmd) {
  uint32_t vp = ViewportOf(viewport);
  bool detail = g_detail.load() > 0;
  for (uint32_t i = 0; i < n && i < 16; i++) {
    const uint8_t* t = (const uint8_t*)tags + 64 * i;  // ResourceTag: base 32, Resource* 32, type 40, lifecycle 44, Extent 48 (inline)
    if (!Readable(t, 64)) break;
    NoteTagStruct(t, false);
    const uint8_t* res = *(const uint8_t* const*)(t + 32);
    uint32_t type = *(const uint32_t*)(t + 40), life = *(const uint32_t*)(t + 44);
    const uint32_t* ext = (const uint32_t*)(t + 48);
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
  uint8_t vb[40]; return g_origTag(frame, Ovr(viewport, vb), tags, n, cmd);
}

static int __cdecl HookConst(const void* c, const void* frame, const void* viewport) {
  if (!g_vpTypeKnown.load() && Readable(viewport, 40)) { memcpy(g_vpHdr, viewport, 32); *(void**)g_vpHdr = nullptr; g_vpTypeKnown = true; }
  uint8_t vb[40]; viewport = Ovr(viewport, vb);
  uint32_t vp = ViewportOf(viewport);
  { extern int AltMode(); extern void TwinNoteConst(const void*); if ((AltMode() == 5 || AltMode() == 2) && Readable(c, 452)) TwinNoteConst(c); }
  // Per-eye DLSS: the game's own check marks the first eye (viewport 8) for a history reset every frame (it compares
  // against state the second eye left), while the second eye's flag follows real resets (camera cuts). The first eye
  // takes the second eye's last flag instead.
  alignas(16) static thread_local uint8_t cb[512];
  if (g_eyeResetFix.load() && Readable(c, 452)) {
    uint8_t rflag = ((const uint8_t*)c)[447];
    if (g_vpOverride.load()) g_lastReset2 = rflag;
    else if (vp == 8 && rflag && GetTickCount64() - g_ovrTick.load() < 1000) {  // only while a second eye is being upscaled
      memcpy(cb, c, 452); cb[447] = g_lastReset2.load(); c = cb; g_resetFixed++; }
  }
  if (Readable(c, 452)) {
    const uint8_t* b = (const uint8_t*)c;
    const float* j = (const float*)(b + 352);
    const float* m = (const float*)(b + 360);
    uint8_t reset = b[447];
    {
      std::lock_guard<std::mutex> l(g_mx);
      g_constN++; if (reset) { g_resetN++; if (vp == 8) g_reset8++; else g_resetOther++; }
      if (vp < 2) { g_jit[vp][0] = j[0]; g_jit[vp][1] = j[1]; }
      JitLearn((int)vp, j[0], j[1]);
      if (vp < 32) g_vpMask |= 1u << vp;
    }
    if (g_detail.load() > 0) {
      g_detail--;
      const float* cam = (const float*)(b + 424);
      Log("SLCALL constants vp %u jitter %.3f %.3f mvec scale %.5f %.5f near %.3f far %.1f fov %.3f aspect %.4f flags %u %u %u %u %u %u %u", vp, j[0], j[1], m[0], m[1], cam[0], cam[1], cam[2], cam[3], b[444], b[445], b[446], b[447], b[448], b[449], b[450]);
    }
  }
  if (g_matLog.load() > 0 && Readable(c, 452)) {
    g_matLog--;
    const float* f = (const float*)((const uint8_t*)c + 32);  // viewToClip 16, clipToView 16, clipToLens 16, clipToPrevClip 16, prevClipToClip 16
    const float* k = f + 48; const float* cp = (const float*)((const uint8_t*)c + 376);
    LARGE_INTEGER q; QueryPerformanceCounter(&q);
    Log("SLMAT vp %u frame %u qpc %lld | v2c %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f | c2p %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f | pos %.5f %.5f %.5f up %.5f %.5f %.5f right %.5f %.5f %.5f fwd %.5f %.5f %.5f | flags %u %u %u %u",
        vp, g_gameFrameNo.load(), (long long)q.QuadPart, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11], f[12], f[13], f[14], f[15],
        k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], k[8], k[9], k[10], k[11], k[12], k[13], k[14], k[15],
        cp[0], cp[1], cp[2], cp[3], cp[4], cp[5], cp[6], cp[7], cp[8], cp[9], cp[10], cp[11],
        ((const uint8_t*)c)[444], ((const uint8_t*)c)[445], ((const uint8_t*)c)[446], ((const uint8_t*)c)[447]);
  }
  if (Readable(c, 452)) RbNoteConst(c);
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
void SlMatLog(int n) { g_matLog = n; }

// Once a second, from the stats line: what Streamline was asked to do since the last call.
void SlStats(unsigned frames) {
  std::lock_guard<std::mutex> l(g_mx);
  if (!g_evalN[0] && !g_evalN[1] && !g_evalN[2] && !g_evalN[3] && !g_evalOther && !g_tagN && !g_constN) { Log("SLSTAT no Streamline calls in %u frames", frames); return; }
  Log("SLSTAT %u frames: evaluate DLSS %u, NRD %u, NIS %u, Reflex %u, other %u, failed %u (last result %d) | tag calls %u | constants %u (reset %u: vp8 %u other %u, first-eye resets cleared %u) | viewports seen %#x | jitter vp0 %.3f %.3f vp1 %.3f %.3f",
      frames, g_evalN[0], g_evalN[1], g_evalN[2], g_evalN[3], g_evalOther, g_evalFail, g_lastEvalResult, g_tagN, g_constN, g_resetN, g_reset8, g_resetOther, g_resetFixed.exchange(0), g_vpMask, g_jit[0][0], g_jit[0][1], g_jit[1][0], g_jit[1][1]);
  for (int t : {3, 4, 0, 1}) if (g_tagLast[t][0]) Log("SLSTAT   %s", g_tagLast[t]);
  if (uint32_t m = g_evalTagSeen.exchange(0)) Log("SLSTAT   tags given with evaluate: types %#x", m);
  memset(g_evalN, 0, sizeof g_evalN); g_evalOther = g_evalFail = g_tagN = g_constN = g_resetN = g_reset8 = g_resetOther = 0; g_vpMask = 0;
  for (auto& s : g_tagLast) s[0] = 0;
}
