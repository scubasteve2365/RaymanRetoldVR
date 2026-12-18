// Rayman Legends Retold VR: lab performance probes (the test PC only). Nothing here runs unless a lab file is in the game
// folder or a lab command is sent, so a player's install behaves exactly as without this file.
//
// All addresses are for Steam buildid 26941194 only (image size 0x1B9A2000); on any other exe every probe stays off.
// Found by the 2026-12-08 static pass (lab notes "Performance pass"): working files the lab notes.
//
// 1. Engine command line options, forced in memory (vrlab_opts.txt in the game folder, one option name per line).
//    The engine reads a bool option with one plain function, exe+351E70 (Option::Get). The hook answers "true" for
//    the listed options. Used for -noasynchcompute, which the device set-up (exe+CE99260) reads once at start.
// 2. The engine's own GPU markers (vrlab_pix.txt in the game folder, the same file that loads PIX).
//    Every render pass calls ctx->vfunc[0x378](ctx, isEnd, markerId, 0); in the shipped game that slot is an empty
//    function (exe+84C0). The probe points the slot at its own function, which calls BeginEvent / EndEvent on the
//    D3D12 command list the context is recording, so a PIX capture shows the engine's pass names. Marker names
//    come from the engine's own table ([exe+873DCF0]+0x11F8, 2011 buckets, entry: next, hash, id16, len16, text).
// 3. Graphics settings set the way the game's own options screen does it (commands "setlist" and "set"):
//    registry [exe+8CD6300]+0x80 (maps of key -> setting), then the setting's own set call and its "changed"
//    virtual (slot 0x38), which runs the apply callback. Runs on the game's main thread (frame hook).
//
// MIT licence, scubasteve2365.
#include "lab_dir.h"
#include <windows.h>
#include <d3d12.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <atomic>
#include <mutex>
#include <intrin.h>
#include <MinHook.h>

void Log(const char* fmt, ...);
extern uint8_t* g_base;
extern size_t g_imageSize;
extern std::string g_gameDir;

int GameVer();
static bool PerfVerOk() { return GameVer() == 1; }  // lab probes: buildid 26941194 only (unknown version: off)
// Settings the game's own way (Performance tab rows, lab set/setlist): 26941194 and 27387622 (lab notes "Port to 27387622").
static bool PerfSetOk() { return GameVer() == 1 || GameVer() == 2; }
static uint32_t SetMgrRva() { return GameVer() == 2 ? 0x8CE3E80 : 0x8CD6300; }
static uint32_t SetVt(int k) { static const uint32_t v1[3] = {0x649BFE8, 0x649C048, 0x649C0A8}, v2[3] = {0x64A8DC8, 0x64A8E28, 0x64A8E88}; return GameVer() == 2 ? v2[k] : v1[k]; }
static uint32_t SetEnumFn() { return GameVer() == 2 ? 0x3E45C00 : 0x3E3C370; }
static bool InImage(const void* p) { return (const uint8_t*)p >= g_base && (const uint8_t*)p < g_base + g_imageSize; }

// ---------------- 1. forced command line options ----------------
struct OptName { const char* name; uint32_t rva; };
static const OptName kOpts[] = {
  {"noasynchcompute", 0x873E230}, {"nosecondaryasynchcompute", 0x873E248}, {"asynchcompute", 0x873D818},
  {"secondaryasynchcompute", 0x873D9E0}, {"nodeferredcontext", 0x873E200}, {"nolistchaining", 0x873E218},
  {"nochaining", 0x873E2F0}, {"noraytracing", 0x86DB428}, {"noraytracingapi", 0x86DB410}, {"nopreemption", 0x873E308},
  {"flushtasks", 0x873D8A8}, {"transitionimmediately", 0x873DA10}, {"waitforflush", 0x873DA28}, {"novendor", 0x873DB30},
  {"nogputrace", 0x86DB440}, {"meshshaders", 0x873E1D0},
};
static bool g_optForce[sizeof kOpts / sizeof kOpts[0]];
static std::atomic<int> g_optSeen[sizeof kOpts / sizeof kOpts[0]];
static std::atomic<unsigned> g_optCalls{0};
using OptGetFn = bool(__fastcall*)(void*);
static OptGetFn g_origOptGet;
static bool __fastcall OptGetHook(void* opt) {
  unsigned n = g_optCalls++;
  if (n == 0) Log("OPT first option read, %llu ms after load", (unsigned long long)GetTickCount64());
  uint32_t rva = (uint32_t)((uint8_t*)opt - g_base);
  for (size_t i = 0; i < sizeof kOpts / sizeof kOpts[0]; i++) if (kOpts[i].rva == rva) {
    bool real = g_origOptGet(opt);
    if (g_optSeen[i]++ < 3) Log("OPT -%s read: game says %d, probe answers %d", kOpts[i].name, (int)real, (int)(real || g_optForce[i]));
    return real || g_optForce[i];
  }
  return g_origOptGet(opt);
}
void PerfEarly() {
  if (!PerfVerOk()) return;
  FILE* f = fopen((g_gameDir + "/vrlab_opts.txt").c_str(), "r");
  if (!f) return;
  char line[128]; int n = 0;
  while (fgets(line, sizeof line, f)) {
    char name[96] = {}; if (sscanf(line, " -%95s", name) < 1 && sscanf(line, " %95s", name) < 1) continue;
    bool known = false;
    for (size_t i = 0; i < sizeof kOpts / sizeof kOpts[0]; i++) if (!_stricmp(kOpts[i].name, name)) { g_optForce[i] = true; known = true; n++; }
    Log("OPT vrlab_opts.txt asks for -%s: %s", name, known ? "will be forced" : "NOT KNOWN to the probe");
  }
  fclose(f);
  if (!n) return;
  static const uint8_t kHead[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x70, 0x48, 0x89, 0xCE, 0x8B, 0x11};
  uint8_t* p = g_base + 0x351E70;
  if (memcmp(p, kHead, sizeof kHead) != 0) { Log("OPT option reader exe+351E70: bytes differ, not hooked"); return; }
  MH_Initialize();
  MH_STATUS a = MH_CreateHook(p, (void*)&OptGetHook, (void**)&g_origOptGet), b = MH_EnableHook(p);
  Log("OPT option reader exe+351E70 hooked: %s %s, %llu ms after load", MH_StatusToString(a), MH_StatusToString(b), (unsigned long long)GetTickCount64());
}

// ---------------- 2. GPU markers ----------------
static bool g_markWant;                 // probe wanted (build 50: always, so the Block Debug tab works at once)
static bool g_markEvents;               // vrlab_pix.txt present: also send the markers to D3D12 as PIX events
static std::atomic<int> g_markOn{1};
static void* g_clVtbl;                  // vtable of a D3D12 graphics command list
static std::atomic<int> g_listOff{-1};  // context + this = the D3D12 list it records into
static std::atomic<int> g_listOff2{-1}; // if >= 0: list = *(*(ctx + off) + off2)
static std::atomic<unsigned> g_markBegin{0}, g_markEnd{0}, g_markNoList{0};
static std::mutex g_markLock;
static std::vector<std::string> g_markName;   // by id
static std::vector<void*> g_patched;

static bool Readable(const void* p, size_t n) {
  MEMORY_BASIC_INFORMATION mi;
  if (!VirtualQuery(p, &mi, sizeof mi)) return false;
  if (mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
  return (const uint8_t*)p + n <= (const uint8_t*)mi.BaseAddress + mi.RegionSize;
}
static void MarkNamesLoad() {
  __try {
    uint8_t* reg = *(uint8_t**)(g_base + 0x873DCF0);
    if (!reg) return;
    uint8_t* tab = reg + 0x11F8;
    for (int b = 0; b < 2011; b++) {
      uint8_t* e = *(uint8_t**)(tab + b * 16);
      for (int guard = 0; e && guard < 4096; guard++, e = *(uint8_t**)e) {
        uint16_t id = *(uint16_t*)(e + 0xC), len = *(uint16_t*)(e + 0xE);
        if (g_markName.size() <= id) g_markName.resize((size_t)id + 1);
        if (g_markName[id].empty()) g_markName[id].assign((const char*)(e + 0x10), strnlen((const char*)(e + 0x10), len));
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static const char* MarkName(uint16_t id, char* tmp) {
  {
    std::lock_guard<std::mutex> g(g_markLock);
    if (id < g_markName.size() && !g_markName[id].empty()) return g_markName[id].c_str();
    MarkNamesLoad();
    if (id < g_markName.size() && !g_markName[id].empty()) return g_markName[id].c_str();
  }
  snprintf(tmp, 16, "marker %u", id); return tmp;
}
static ID3D12GraphicsCommandList* CtxList(void* ctx) {
  int o = g_listOff.load(); if (o < 0) return nullptr;
  __try {
    void* p = *(void**)((uint8_t*)ctx + o);
    int o2 = g_listOff2.load();
    if (o2 >= 0) { if (!p) return nullptr; p = *(void**)((uint8_t*)p + o2); }
    if (p && *(void**)p == g_clVtbl) return (ID3D12GraphicsCommandList*)p;
  } __except (EXCEPTION_EXECUTE_HANDLER) {}
  return nullptr;
}
// In buildid 26941194 the live context class (vtable exe+0x556F968) has a real function in the slot, exe+0x9909B0: it
// keeps a nesting depth at ctx+0x80 and records the top levels for the engine's own profiler. The probe runs first and
// then calls it, so the engine sees no difference.
// 4. Pass skip test (commands "skippass" and "passcount", lab notes "Pass skip test"). A pass whose name holds the
//    skip text has its draws, dispatches and ExecuteIndirects dropped on the list it records into, from its begin
//    marker to the matching end (nested markers counted). Barriers, clears and state calls still run, so resource
//    states stay valid; the pass's targets just keep old contents. "skippass <text> <n>" drops only the n-th time
//    the pass begins in a frame (1 = first eye, 2 = second eye, when the pass runs once per eye). Frames are told
//    apart by the engine's render frame counter, exe+8707668 (the one DLSS's once-a-frame guard reads).
static std::mutex g_skipLock;
static std::string g_skipText;                 // empty: off
static std::atomic<int> g_skipNth{0};          // 0: every time
struct SkipList { void* cl; int depth; DWORD tid; };  // build 51: also by thread (async compute work is recorded on another list)
static SkipList g_skipLists[32];
static std::atomic<int> g_skipActive{0};       // lists currently skipping (fast path for the draw hooks)
static std::atomic<unsigned> g_skipDropped{0}, g_skipHits{0};
static std::vector<uint8_t> g_skipMatch;       // per marker id: 0 unknown, 1 no, 2 yes (rebuilt on a new text)
static uint32_t g_occFrame[4096]; static uint16_t g_occN[4096];   // per marker id: frame seen, begins in it
static std::atomic<int> g_countFrames{0};      // passcount: frames left to count
static uint32_t g_countFirst, g_countLast; static unsigned g_countBegins[4096]; static bool g_countDone;
static uint32_t RenderFrame() { return *(volatile uint32_t*)(g_base + 0x8707668); }
static std::atomic<int> g_skipOnA{0};          // build 50: a skip text is set (fast path: no lock per marker when off)
static void SkipBegin(void* cl, uint16_t id) {
  if (!g_skipOnA.load(std::memory_order_relaxed) && g_skipActive.load(std::memory_order_relaxed) <= 0) return;
  std::lock_guard<std::mutex> g(g_skipLock);
  { DWORD me = GetCurrentThreadId(); for (auto& e : g_skipLists) if (e.cl && (e.cl == cl || e.tid == me)) { e.depth++; return; } }   // nested pass inside a skipped one
  if (g_skipText.empty() || id >= 4096) return;
  if (g_skipMatch.size() <= id) g_skipMatch.resize((size_t)id + 1, 0);
  if (!g_skipMatch[id]) {
    // build 51: names were only loaded when PIX events were sent (build 50), so nothing ever matched
    if (id >= g_markName.size() || g_markName[id].empty()) { std::lock_guard<std::mutex> ml(g_markLock); MarkNamesLoad(); }
    const char* nm = id < g_markName.size() ? g_markName[id].c_str() : "";
    g_skipMatch[id] = (nm[0] && strstr(nm, g_skipText.c_str())) ? 2 : 1;
  }
  if (g_skipMatch[id] != 2) return;
  int nth = g_skipNth.load();
  if (nth > 0) { uint32_t f = RenderFrame(); if (g_occFrame[id] != f) { g_occFrame[id] = f; g_occN[id] = 0; } if (++g_occN[id] != nth) return; }
  for (auto& e : g_skipLists) if (!e.cl) { e.cl = cl; e.depth = 1; e.tid = GetCurrentThreadId(); g_skipActive++; g_skipHits++; return; }
}
static void SkipEnd(void* cl) {
  if (g_skipActive.load(std::memory_order_relaxed) <= 0) return;
  std::lock_guard<std::mutex> g(g_skipLock);
  DWORD me = GetCurrentThreadId();
  for (auto& e : g_skipLists) if (e.cl && (e.cl == cl || e.tid == me)) { if (--e.depth <= 0) { e.cl = nullptr; e.depth = 0; e.tid = 0; g_skipActive--; } return; }
}
// Called by the draw and dispatch hooks: true drops the call.
bool PerfSkipCall(void* cl) {
  if (g_skipActive.load(std::memory_order_relaxed) <= 0) return false;
  std::lock_guard<std::mutex> g(g_skipLock);
  DWORD me = GetCurrentThreadId();
  for (auto& e : g_skipLists) if (e.cl && (e.cl == cl || e.tid == me)) { g_skipDropped++; return true; }
  return false;
}
static void CountBegin(uint16_t id) {
  if (g_countFrames.load(std::memory_order_relaxed) <= 0 || id >= 4096) return;
  uint32_t f = RenderFrame();
  std::lock_guard<std::mutex> g(g_skipLock);
  if (!g_countFirst) g_countFirst = f + 1;               // start on a whole frame
  if (f < g_countFirst) return;
  if (f != g_countLast) { g_countLast = f; if (--g_countFrames <= 0) { g_countDone = true; return; } }
  g_countBegins[id]++;
}
typedef uint64_t (__fastcall *MarkerFn)(void*, uint8_t, uint32_t, void*);
static MarkerFn g_markOrig;
static uint64_t __fastcall MarkerHook(void* ctx, uint8_t isEnd, uint32_t id, void* r9) {
  MarkerFn orig = g_markOrig;
  if (!g_markOn.load(std::memory_order_relaxed) || isEnd > 1) return orig ? orig(ctx, isEnd, id, r9) : 0;
  ID3D12GraphicsCommandList* cl = CtxList(ctx);
  // build 67 lab: in buildid 26941194 the context seldom holds the list at marker time (no-list 33 M against 12 k
  // begins). Passes are then told apart by thread: the skip already matches the recording thread.
  void* key = cl ? (void*)cl : (void*)((uintptr_t)GetCurrentThreadId() | 0x100000000ull);
  if (!cl) g_markNoList++;
  if (isEnd) { if (g_markEvents && cl) cl->EndEvent(); g_markEnd++; SkipEnd(key); }
  else {
    CountBegin((uint16_t)id); SkipBegin(key, (uint16_t)id);
    if (g_markEvents && cl) { char tmp[16]; const char* nm = MarkName((uint16_t)id, tmp); cl->BeginEvent(1 /* PIX ANSI string */, nm, (UINT)strlen(nm) + 1); }
    g_markBegin++;
  }
  return orig ? orig(ctx, isEnd, id, r9) : 0;
}
static void PatchVtable(void** vt) {
  std::lock_guard<std::mutex> g(g_markLock);
  for (void* p : g_patched) if (p == vt) return;
  void** slot = vt + 0x378 / 8;
  if (!InImage(vt) || (*slot != g_base + 0x84C0 && *slot != g_base + 0x9909B0)) { g_patched.push_back(vt); Log("MARKER context vtable exe+%X: slot 0x378 is exe+%llX, left alone", (unsigned)((uint8_t*)vt - g_base), (unsigned long long)((uint8_t*)*slot - g_base)); return; }
  DWORD old;
  if (*slot == g_base + 0x9909B0) g_markOrig = (MarkerFn)*slot;
  if (VirtualProtect(slot, 8, PAGE_READWRITE, &old)) { *slot = (void*)&MarkerHook; VirtualProtect(slot, 8, old, &old); Log("MARKER context vtable exe+%X: slot 0x378 now the probe (thread %lu)", (unsigned)((uint8_t*)vt - g_base), GetCurrentThreadId()); }
  else Log("MARKER context vtable exe+%X: VirtualProtect failed %lu", (unsigned)((uint8_t*)vt - g_base), GetLastError());
  g_patched.push_back(vt);
}
static int g_vote[0x800], g_voteTries, g_vote2Tries;
static void FindListOffset(uint8_t* ctx, void* cl) {
  // One thread at a time is enough; votes need not be exact.
  static std::atomic_flag busy = ATOMIC_FLAG_INIT;
  if (busy.test_and_set()) return;
  __try {
    if (Readable(ctx, 0x4000)) {
      for (int off = 8; off < 0x4000; off += 8) if (*(void**)(ctx + off) == cl) {
        if (++g_vote[off / 8] >= 24) { g_listOff2 = -1; g_listOff = off; Log("MARKER context + 0x%X holds the D3D12 list being recorded (24 of %d draws)", off, g_voteTries + 1); }
      }
      g_voteTries++;
      if (g_listOff.load() < 0 && g_voteTries >= 400 && g_vote2Tries < 50) {   // not a direct member: one level down
        g_vote2Tries++;
        for (int off = 8; off < 0x4000 && g_listOff.load() < 0; off += 8) {
          uint8_t* p = *(uint8_t**)(ctx + off);
          if (!p || ((uintptr_t)p & 7) || !Readable(p, 0x200)) continue;
          for (int o2 = 0; o2 < 0x200; o2 += 8) if (*(void**)(p + o2) == cl) { Log("MARKER list found one level down: *(context + 0x%X) + 0x%X (try %d)", off, o2, g_vote2Tries); if (g_vote2Tries >= 8) { g_listOff2 = o2; g_listOff = off; } }
        }
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {}
  busy.clear();
}
// Called by the D3D12 draw hooks (capture.cpp) with the list the game is recording on this thread.
void PerfOnList(void* cl) {
  if (!g_markWant) return;
  static thread_local void* t_vt;
  static thread_local int t_n;
  if (g_listOff.load(std::memory_order_relaxed) >= 0 && (++t_n & 0xFF)) return;   // settled: re-check a thread's context now and then
  __try {
    uint32_t idx = *(uint32_t*)(g_base + 0x8D8D5C0);
    uint8_t* tls = *(uint8_t**)(__readgsqword(0x58) + (uint64_t)idx * 8);
    if (!tls) return;
    uint8_t* ctx = *(uint8_t**)(tls + 0x1AC8);
    if (!ctx) return;
    void** vt = *(void***)ctx;
    if (!g_clVtbl) g_clVtbl = *(void**)cl;
    if (vt != t_vt) { t_vt = vt; if (InImage(vt)) PatchVtable(vt); }
    if (g_listOff.load() < 0 && *(void**)cl == g_clVtbl) FindListOffset(ctx, cl);
  } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

using DispatchFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT);
using ExecIndFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64);
void* UiOrig(int slot, void* core); void UiRegisterDetour(int slot, void* fn);
static DispatchFn g_origDispatch; static ExecIndFn g_origExecInd;
bool UiProbeDispatch(ID3D12GraphicsCommandList* cl, UINT x, UINT y, UINT z);
static void STDMETHODCALLTYPE HookDispatch(ID3D12GraphicsCommandList* cl, UINT x, UINT y, UINT z) { PerfOnList(cl); if (!UiProbeDispatch(cl, x, y, z)) return; if (PerfSkipCall(cl)) return; ((DispatchFn)UiOrig(14, (void*)g_origDispatch))(cl, x, y, z); }
bool UiProbeEI(ID3D12GraphicsCommandList* cl, void* sig, UINT n, void* args);
static void STDMETHODCALLTYPE HookExecInd(ID3D12GraphicsCommandList* cl, ID3D12CommandSignature* sg, UINT n, ID3D12Resource* a, UINT64 ao, ID3D12Resource* c, UINT64 co) { PerfOnList(cl); if (!UiProbeEI(cl, sg, n, a)) return; if (PerfSkipCall(cl)) return; g_origExecInd(cl, sg, n, a, ao, c, co); }
// From hud.cpp's hook install, with the list vtable. Only when the marker probe is armed (vrlab_pix.txt).
void PerfInstallListHooks(void** lv) {
  if (g_origDispatch || !PerfVerOk()) return;   // build 49: always (pass-through unless a skip is on), so the Block Debug tab can skip a pass
  UiRegisterDetour(14, (void*)&HookDispatch);
  MH_STATUS a = MH_CreateHook(lv[14], (void*)&HookDispatch, (void**)&g_origDispatch);
  MH_STATUS b = MH_CreateHook(lv[59], (void*)&HookExecInd, (void**)&g_origExecInd);
  if (a == MH_OK) a = MH_EnableHook(lv[14]);
  if (b == MH_OK) b = MH_EnableHook(lv[59]);
  Log("MARKER skip hooks Dispatch %s ExecuteIndirect %s", MH_StatusToString(a), MH_StatusToString(b));
}
// Build 49 (Block Debug tab, 2026-12-13): turn one engine pass off from the menu. text empty = off; nth 0 both
// eyes, 1 first eye, 2 second eye. Arms the marker probe the first time (no PIX needed: the events are plain D3D12 ones).
bool PerfSkipReady() { return g_markWant && g_listOff.load() >= 0 && !g_patched.empty(); }
unsigned PerfSkipDropped() { return g_skipDropped.load(); }
void PerfSkipSet(const char* text, int nth) {
  if (!PerfVerOk()) { Log("BLOCKDEBUG skip not available on this game version"); return; }
  g_markWant = true;
  { std::lock_guard<std::mutex> g(g_skipLock); g_skipText = text ? std::string(text) : std::string(); g_skipMatch.clear(); g_skipNth = nth; g_skipOnA = g_skipText.empty() ? 0 : 1; }
  Log("BLOCKDEBUG skip '%s' eye %d (dropped before this %u calls in %u passes)", text ? text : "", nth, g_skipDropped.exchange(0), g_skipHits.exchange(0));
}
void PerfMarkersInit() {
  if (!PerfVerOk()) return;
  g_markEvents = GetFileAttributesA((g_gameDir + "/vrlab_pix.txt").c_str()) != INVALID_FILE_ATTRIBUTES;
  g_markWant = g_markEvents;  // build 67: no menu tab uses it any more, so it is armed by the first skippass / passcount command
  Log("MARKER probe %s%s", g_markWant ? "armed at start" : "off until a lab command asks for it", g_markEvents ? ", vrlab_pix.txt present: markers also sent to D3D12 as events" : "");
}

// ---------------- 3. settings ----------------
struct SetReq { std::string key; double value; };
static std::mutex g_setLock;
static std::vector<SetReq> g_setQueue;
static std::atomic<int> g_setListWant{0};


static const char* Sso(const uint8_t* s) { return s[0xF] ? *(const char**)s : (const char*)s; }
template <typename F> static void ForEachSetting(F fn) {
  uint8_t* mgr = *(uint8_t**)(g_base + SetMgrRva());
  if (!mgr) { Log("SET settings registry not there yet"); return; }
  for (int mi = 0; mi < 2; mi++) {
    uint8_t* map = mgr + 0x80 + mi * 24;
    uint8_t* ents = *(uint8_t**)(map + 8); uint32_t count = *(uint32_t*)(map + 0x10), cap = *(uint32_t*)(map + 0x14);
    if (!ents || count > cap || cap > 4096) { Log("SET map %d looks wrong (entries %p count %u cap %u), skipped", mi, ents, count, cap); continue; }
    for (uint32_t i = 0; i < count; i++) {
      uint8_t* e = ents + (size_t)i * 24; uint8_t* w = *(uint8_t**)(e + 0x10);
      if (!w) continue;
      fn(mi, Sso(e), w);
    }
  }
}
static int SetKind(uint8_t* w) { uint32_t vt = (uint32_t)(*(uint8_t**)w - g_base); return vt == SetVt(0) ? 0 : vt == SetVt(1) ? 1 : vt == SetVt(2) ? 2 : -1; }
static void SetDescribe(int mi, const char* key, uint8_t* w, FILE* out) {
  uint8_t* inner = *(uint8_t**)(w + 0x28); int k = SetKind(w); char line[1024]; int n = 0;
  if (!inner || k < 0) n = snprintf(line, sizeof line, "SETTING map %d | %s | kind ? (vtable exe+%llX)", mi, key, (unsigned long long)(*(uint8_t**)w - g_base));
  else if (k == 0) n = snprintf(line, sizeof line, "SETTING map %d | %s | bool | %d", mi, key, (int)*(uint8_t*)(inner + 0xA8));
  else if (k == 1) { uint8_t* lim = *(uint8_t**)(w + 0x30); n = snprintf(line, sizeof line, "SETTING map %d | %s | float | %g | min %g max %g", mi, key, *(float*)(inner + 0xA8), lim ? *(float*)(lim + 0x18) : 0.f, lim ? *(float*)(lim + 0x1C) : 0.f); }
  else {
    int idx = *(int*)(inner + 0x168); uint32_t cnt = *(uint32_t*)(inner + 0x118); uint8_t* arr = *(uint8_t**)(inner + 0x110);
    n = snprintf(line, sizeof line, "SETTING map %d | %s | enum | %d | of %u:", mi, key, idx, cnt);
    for (uint32_t i = 0; arr && i < cnt && i < 16 && n < 900; i++) n += snprintf(line + n, sizeof line - n, " [%u] %s", i, Sso(arr + (size_t)i * 16));
  }
  if (out) fprintf(out, "%s\n", line); else Log("%s", line);
}
static void SetListNow() {
  CreateDirectoryA(LAB_DIR "/evidence/RaymanRetoldVR", nullptr);
  FILE* out = fopen(LAB_DIR "/evidence/RaymanRetoldVR/setlist.txt", "w"); int n = 0;
  __try { ForEachSetting([&](int mi, const char* key, uint8_t* w) { SetDescribe(mi, key, w, out); n++; }); }
  __except (EXCEPTION_EXECUTE_HANDLER) { Log("SET list: read fault after %d settings", n); }
  if (out) fclose(out);
  Log("SET list: %d settings written to " LAB_DIR "/evidence/RaymanRetoldVR/setlist.txt", n);
}
static void SetApply(const SetReq& r) {
  uint8_t* found = nullptr;
  ForEachSetting([&](int, const char* key, uint8_t* w) { if (!found && !_stricmp(key, r.key.c_str())) found = w; });
  if (!found) { Log("SET '%s': no such setting", r.key.c_str()); return; }
  uint8_t* w = found; uint8_t* inner = *(uint8_t**)(w + 0x28); int k = SetKind(w);
  if (!inner || k < 0) { Log("SET '%s': unknown kind, not changed", r.key.c_str()); return; }
  void** ivt = *(void***)inner; void** wvt = *(void***)w;
  using InnerSet = void(__fastcall*)(void*, void*, int, void*);
  using Changed = void(__fastcall*)(void*);
  if (k == 0) {
    uint8_t before = *(uint8_t*)(inner + 0xA8), v = r.value != 0;
    ((InnerSet)ivt[0x1A0 / 8])(inner, &v, -1, nullptr); ((Changed)wvt[0x38 / 8])(w);
    Log("SET '%s' bool %d -> %d (reads back %d)", r.key.c_str(), (int)before, (int)v, (int)*(uint8_t*)(inner + 0xA8));
  } else if (k == 1) {
    float before = *(float*)(inner + 0xA8), v = (float)r.value; uint8_t* lim = *(uint8_t**)(w + 0x30);
    if (lim) { float lo = *(float*)(lim + 0x18), hi = *(float*)(lim + 0x1C); if (hi >= lo) v = v < lo ? lo : v > hi ? hi : v; }
    ((InnerSet)ivt[0x1E0 / 8])(inner, &v, -1, nullptr); ((Changed)wvt[0x38 / 8])(w);
    Log("SET '%s' float %g -> %g (reads back %g)", r.key.c_str(), before, v, *(float*)(inner + 0xA8));
  } else {
    static const uint8_t kHead[] = {0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00, 0x89, 0xD6};
    uint8_t* fn = g_base + SetEnumFn();
    if (memcmp(fn, kHead, sizeof kHead) != 0) { Log("SET '%s': enum setter exe+%X bytes differ, not changed", r.key.c_str(), SetEnumFn()); return; }
    int before = *(int*)(inner + 0x168);
    ((void(__fastcall*)(void*, int))fn)(w, (int)r.value); ((Changed)wvt[0x38 / 8])(w);
    Log("SET '%s' enum %d -> %d (reads back %d)", r.key.c_str(), before, (int)r.value, *(int*)(inner + 0x168));
  }
}
static void SetApplyGuarded(const SetReq& r) {
  __try { SetApply(r); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("SET '%s': fault 0x%08lX while applying", r.key.c_str(), GetExceptionCode()); }
}
// Game main thread, once a frame (frame hook).
static void PerfRowsFrame();
void PerfFrame() {
  if (g_countDone) {
    std::lock_guard<std::mutex> g(g_skipLock); g_countDone = false;
    unsigned frames = g_countLast - g_countFirst; if (!frames) frames = 1;
    { std::lock_guard<std::mutex> ml(g_markLock); MarkNamesLoad(); }
    FILE* f = fopen(LAB_DIR "/evidence/RaymanRetoldVR/passcount.txt", "w");
    for (int i = 0; i < 4096; i++) if (g_countBegins[i]) {
      const char* nm = i < (int)g_markName.size() && !g_markName[i].empty() ? g_markName[i].c_str() : "?";
      if (f) fprintf(f, "PASSCOUNT %.2f per frame | %s\n", (double)g_countBegins[i] / frames, nm);
    }
    if (f) fclose(f);
    Log("PASSCOUNT written to evidence passcount.txt over %u render frames", frames);
  }
  PerfRowsFrame();
  if (g_setListWant.exchange(0)) SetListNow();
  std::vector<SetReq> q;
  { std::lock_guard<std::mutex> g(g_setLock); q.swap(g_setQueue); }
  for (auto& r : q) SetApplyGuarded(r);
}

// Lab commands. Returns true when the command was one of ours.
bool PerfCommand(const std::string& c, const std::string& line) {
  if (c == "setlist") { if (!PerfSetOk()) { Log("CMD setlist: this exe version is not supported"); return true; } g_setListWant = 1; return true; }
  if (c == "set") {   // set <value> <key, may hold spaces>
    if (!PerfSetOk()) { Log("CMD set: this exe version is not supported"); return true; }
    double v = 0; int pos = 0;
    if (sscanf(line.c_str(), "%*s %lf %n", &v, &pos) < 1 || pos <= 0 || (size_t)pos >= line.size()) { Log("CMD set: use set <value> <key>"); return true; }
    std::string key = line.substr(pos); while (!key.empty() && (key.back() == '\r' || key.back() == '\n' || key.back() == ' ')) key.pop_back();
    { std::lock_guard<std::mutex> g(g_setLock); g_setQueue.push_back({key, v}); }
    return true;
  }
  if (c == "skippass") {   // skippass <text> [n] | skippass off
    g_markWant = true;
    char t[200] = {}; int n = 0; sscanf(line.c_str(), "%*s %199s %d", t, &n);
    { std::lock_guard<std::mutex> g(g_skipLock); g_skipText = (strcmp(t, "off") == 0 || !t[0]) ? std::string() : std::string(t); g_skipMatch.clear(); g_skipNth = n; g_skipOnA = g_skipText.empty() ? 0 : 1; }
    Log("CMD skippass '%s' occurrence %d (dropped before this %u calls in %u passes)", t, n, g_skipDropped.exchange(0), g_skipHits.exchange(0));
    return true;
  }
  if (c == "passcount") {
    g_markWant = true;
    int n = 60; sscanf(line.c_str(), "%*s %d", &n);
    std::lock_guard<std::mutex> g(g_skipLock); memset(g_countBegins, 0, sizeof g_countBegins); g_countFirst = 0; g_countLast = 0; g_countDone = false; g_countFrames = n;
    Log("CMD passcount over %d frames", n); return true;
  }
  if (c == "listoff") { int v = -1; sscanf(line.c_str(), "%*s %x", &v); g_listOff2 = -1; g_listOff = v; Log("CMD listoff 0x%X", v); return true; }
  if (c == "markers") { int v = 1; sscanf(line.c_str(), "%*s %d", &v); g_markOn = v; Log("CMD markers %d", v); return true; }
  if (c == "perfstat") {
    Log("PERFSTAT markers armed %d on %d | list offset 0x%X (second 0x%X) | begin %u end %u no-list %u | vtables seen %zu | names %zu | option reads %u",
        (int)g_markWant, g_markOn.load(), g_listOff.load(), g_listOff2.load(), g_markBegin.load(), g_markEnd.load(), g_markNoList.load(), g_patched.size(), g_markName.size(), g_optCalls.load());
    return true;
  }
  return false;
}

// ---------------- 5. Mod menu performance rows (build 20, 2026-12-08) ----------------
// Each row sets one of the game's own settings through SetApply (main thread). The game's own value is read before the
// first change and kept in the mod's ini ([GameOriginal]), because the change may be saved in the game's settings; a
// row back at "Game's" puts that value back. Rows: 0 Post Effects Render Resolution Scale (DLSS output size), 1 shadow
// quality2, 2 fog, 3 reflection probes, 4 water quality.
struct PerfRow { const char* key; const char* ini; double want = -1; double orig = -1; bool applied = false; double last = -1; };
static PerfRow g_prow[5] = {{"Post Effects Render Resolution Scale", "PostScale"}, {"shadow quality2", "Shadows"},
                            {"fog", "Fog"}, {"reflection probes", "ReflectionProbes"}, {"water quality", "Water"}};
static std::mutex g_prowLock;
static std::atomic<int> g_prowLoaded{0};
static std::atomic<int> g_presetWant{0}, g_presetNudge{0};
static std::string PerfIni() { return g_gameDir + "/RaymanRetoldVR.ini"; }
static bool SetRead(const char* key, double* out) {
  bool ok = false;
  __try {
    ForEachSetting([&](int, const char* k, uint8_t* w) {
      if (ok || _stricmp(k, key)) return;
      uint8_t* inner = *(uint8_t**)(w + 0x28); int kind = SetKind(w);
      if (!inner || kind < 0) return;
      *out = kind == 0 ? (double)*(uint8_t*)(inner + 0xA8) : kind == 1 ? (double)*(float*)(inner + 0xA8) : (double)*(int*)(inner + 0x168);
      ok = true;
    });
  } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
  return ok;
}
void PerfRowWant(int i, double v) { if (i < 0 || i > 4) return; std::lock_guard<std::mutex> g(g_prowLock); g_prow[i].want = v; }
void PerfPresetWant(int p) { if (g_presetWant.exchange(p) != p) g_presetNudge = 1; }
static void PerfRowsFrame() {
  extern int g_v2off; if ((g_v2off & 16) || !PerfSetOk() || !*(uint8_t**)(g_base + SetMgrRva())) return;
  if (!g_prowLoaded.exchange(1)) {
    for (auto& r : g_prow) { char b[64]; GetPrivateProfileStringA("GameOriginal", r.ini, "", b, sizeof b, PerfIni().c_str()); if (b[0]) r.orig = atof(b); }
  }
  // DLSS model: the eyes get the preset when the game next sends its DLSS options, so nudge the output size by one
  // step and back to make it send them now.
  extern void SlPreset(int);
  int pw = g_presetWant.load(); SlPreset(pw);
  int nudge = g_presetNudge.load();
  if (nudge) {
    double cur = 0.875;
    if (SetRead(g_prow[0].key, &cur)) {
      if (nudge == 1 && g_prow[0].orig < 0 && !g_prow[0].applied) { std::lock_guard<std::mutex> g(g_prowLock); g_prow[0].orig = cur; char b[32]; snprintf(b, sizeof b, "%g", cur); WritePrivateProfileStringA("GameOriginal", g_prow[0].ini, b, PerfIni().c_str()); }
      if (nudge == 1) { SetApplyGuarded({g_prow[0].key, cur > 0.6 ? cur - 0.05 : cur + 0.05}); g_prow[0].last = -2; g_presetNudge = 2; Log("PERFROW DLSS model %d: options resend nudge", pw); return; }
    }
    g_presetNudge = 0;
  }
  std::lock_guard<std::mutex> g(g_prowLock);
  for (auto& r : g_prow) {
    if (r.want >= 0 && (!r.applied || r.last != r.want)) {
      if (r.orig < 0) {
        double v; if (!SetRead(r.key, &v)) continue;
        r.orig = v; char b[32]; snprintf(b, sizeof b, "%g", v); WritePrivateProfileStringA("GameOriginal", r.ini, b, PerfIni().c_str());
        Log("PERFROW %s: game's own value %g kept", r.key, v);
      }
      SetApplyGuarded({r.key, r.want}); r.applied = true; r.last = r.want;
    } else if (r.want < 0 && r.applied) {
      if (r.orig >= 0) SetApplyGuarded({r.key, r.orig});
      r.applied = false; r.last = -1;
    } else if (r.want < 0 && r.last == -2 && r.orig >= 0) {  // after a nudge with the row at "Game's"
      SetApplyGuarded({r.key, r.orig}); r.last = -1;
    } else if (r.want < 0 && r.last == -2) {
      r.last = -1;
    }
  }
}
