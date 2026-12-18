// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
//
// Rebuilt Stereo (standards REBUILT_STEREO.md). Step 1: one eye per game tick.
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cstdio>

extern void Log(const char* fmt, ...);

// The drawing itself is in exe+408AE20 (26941194): view+0x1AF0 = 1, slot eye = 1, call A (exe+4088DB0) and B
// (exe+408A620) with (view, rdx, r8); shared jobs; view+0x1AF0 = 2, slot eye = 2, A and B again. The first loop at
// exe+4085CE9 only prepares (skipping there did not change the GPU work and hung in alternation). Here the four
// E8 calls are moved to the hooks below (call sites only); a skipped eye's A and B are not called.
using DrawFn = void(__fastcall*)(void* view, void* a, void* b);
static DrawFn g_origA, g_origB;
static std::atomic<int> g_alt{0};          // 0 native (both eyes per tick), 1 plain alternate eye (lab), 2 Rebuilt Stereo, 3 / 4 lab: left / right only
static std::atomic<int> g_drawEye{0};      // engine eye drawn this tick in alternate modes (1 left, 2 right), 0 native
static std::atomic<int> g_curEye{0};       // engine eye being drawn now (render thread), 0 outside
static std::atomic<uint32_t> g_altTick{0};
static std::atomic<uint32_t> g_draws[3], g_skips[3];
static bool g_installed;

static bool Skip(void* view, bool first) {
  int eye = *(int*)((uint8_t*)view + 0x1AF0);
  int mode = g_alt.load();
  // Lab modes 3 / 4 skip one eye's draw in the stereo path: the game then waits forever on that eye's jobs (RE_NOTES).
  if ((mode == 3 || mode == 4) && (eye == 1 || eye == 2) && eye != mode - 2) { if (first) g_skips[eye]++; return true; }
  if (first && eye >= 0 && eye < 3) g_draws[eye]++;
  return false;
}
static void __fastcall HookA(void* view, void* a, void* b) {
  if (Skip(view, true)) return;
  g_curEye = *(int*)((uint8_t*)view + 0x1AF0);
  g_origA(view, a, b);
}
static void __fastcall HookB(void* view, void* a, void* b) {
  if (Skip(view, false)) return;
  g_curEye = *(int*)((uint8_t*)view + 0x1AF0);
  g_origB(view, a, b);
  g_curEye = 0;
}

extern bool PatchCall(uint8_t* callInsn, void* newTarget, void** oldTarget);
// e1: signature start at `C7 86 F0 1A 00 00 01 00 00 00 48 69 E8` (exe+408AE57); e2: at `C7 86 F0 1A 00 00 02 ..` (exe+408B081).
bool AltInstall(uint8_t* e1, uint8_t* e2) {
  if (!e1 || !e2) { Log("REBUILD drawing loop not found: Rebuilt Stereo off"); return false; }
  void *a1 = nullptr, *b1 = nullptr, *a2 = nullptr, *b2 = nullptr;
  bool ok = PatchCall(e1 + 42, (void*)&HookA, &a1) && PatchCall(e1 + 56, (void*)&HookB, &b1) &&
            PatchCall(e2 + 27, (void*)&HookA, &a2) && PatchCall(e2 + 41, (void*)&HookB, &b2);
  ok = ok && a1 == a2 && b1 == b2;
  g_origA = (DrawFn)a1; g_origB = (DrawFn)b1;
  g_installed = ok;
  Log("REBUILD eye draw calls %s (A %p, B %p)", ok ? "hooked" : "FAILED", a1, b1);
  return ok;
}
bool AltInstalled() { return g_installed; }
void AltSet(int mode) { g_alt = g_installed ? mode : 0; Log("REBUILD mode %d (0 native, 1 plain alternate eye, 2 Rebuilt Stereo, 3/4 lab left/right only, 5 Own Stereo)%s", g_alt.load(), g_installed ? "" : ": hooks missing"); }
// Build 59 (Steve's build 58 headset run, 2026-12-15): while the game picture is on the screen (Screen mode, menus,
// videos) the engine draws both eyes itself (stereo mode 4), but every AltMode() check (eye pick, jitter per eye, DLSS
// eye, rebuilt eye, mono copy, culling copies) still saw Rebuilt or Own Stereo and worked on a stereo frame as if it
// were one eye a tick: suspected cause of the flicker in Screen mode. AltSuspend makes AltMode() 0 there.
static std::atomic<int> g_altSuspend{0};
std::atomic<int> g_altSuspendOn{1};  // lab altsus 0: old behaviour
void AltSuspend(bool on) { int v = on && g_altSuspendOn.load() ? 1 : 0; if (g_altSuspend.exchange(v) != v) Log("REBUILD %s while the picture is on the screen (stereo choice %d)", v ? "suspended, native" : "back on", g_alt.load()); }
int AltMode() { return g_altSuspend.load() ? 0 : g_alt.load(); }
int AltChosen() { return g_alt.load(); }
int AltDrawEye() { return g_drawEye.load(); }
// Alternate eye in engine mono: called at the one view's camera setup each tick, picks the eye for this tick.
// Own Stereo (mode 5, 2026-12-10): the game runs two frames per headset frame. Frame A moves the game on and is drawn
// for the left eye; frame B is the same game moment again (no logic step, same blend, same game camera, same head pose)
// drawn for the right eye. The frame hook (game thread) says which eye the frame it starts is for; cameras take it here.
static std::atomic<int> g_twinEye{1};
std::atomic<int> g_altOrder{0};  // lab 2026-12-12: 0 L R L R, 1 L R R L (jitter parity test)
static std::atomic<uint32_t> g_twinCalls[3];
void AltTwinFrame(int eye) { g_twinEye = eye; }
void AltTwinStats(char* out, size_t n) { snprintf(out, n, "camera calls left %u right %u", g_twinCalls[1].exchange(0), g_twinCalls[2].exchange(0)); }
int AltPickEye() {
  int e;
  if (g_alt.load() == 5) { e = g_twinEye.load(); g_twinCalls[e]++; }
  else if (g_altOrder.load() == 1) { uint32_t k = g_altTick++ & 3; e = (k == 1 || k == 2) ? 2 : 1; }  // lab: L R R L, each eye on both jitter parities
  else e = (g_altTick++ & 1) ? 2 : 1;
  g_drawEye = e; return e;
}
int AltCurEye() { return g_curEye.load(); }
void AltStats(char* out, size_t n) {
  uint32_t j1 = g_draws[1].exchange(0), j2 = g_draws[2].exchange(0), j0 = g_draws[0].exchange(0), s1 = g_skips[1].exchange(0), s2 = g_skips[2].exchange(0);
  extern std::atomic<int> g_altCopyCur;
  snprintf(out, n, "copies inside the eye draw %d | mode %d | eye draws mono %u left %u right %u | skipped left %u right %u", g_altCopyCur.exchange(0), g_alt.load(), j0, j1, j2, s1, s2);
}

// ---- lab: hang watchdog. When the game's frame hook has not run for 4 s, log every other thread's instruction
// pointer and the return addresses into the exe found on its stack (own process, threads suspended a moment). ----
#include <tlhelp32.h>
static std::atomic<uint32_t> g_frameBeat{0};
void AltBeat() { g_frameBeat++; }
static uint8_t* g_wdBase; static size_t g_wdSize;
static DWORD WINAPI Watchdog(void*) {
  uint32_t last = 0; int still = 0; bool dumped = false;
  for (;;) {
    Sleep(500);
    uint32_t b = g_frameBeat.load();
    if (b != last || b == 0) { last = b; still = 0; dumped = false; continue; }
    if (++still < 8 || dumped) continue;
    dumped = true;
    Log("HANG no game frame for 4 s: thread stacks follow (exe base %p)", g_wdBase);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te{sizeof te};
    DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
      if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
      HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
      if (!t) continue;
      if (SuspendThread(t) == (DWORD)-1) { CloseHandle(t); continue; }
      CONTEXT c{}; c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
      char line[1024]; int n = 0;
      if (GetThreadContext(t, &c)) {
        n += snprintf(line + n, sizeof line - n, "HANG tid %lu rip %p", te.th32ThreadID, (void*)c.Rip);
        uint64_t* sp = (uint64_t*)c.Rsp; int found = 0;
        for (int i = 0; i < 4096 && found < 14; i++) {
          MEMORY_BASIC_INFORMATION mi{};
          if ((i & 511) == 0 && (!VirtualQuery(sp + i, &mi, sizeof mi) || mi.State != MEM_COMMIT)) break;
          uint64_t v = sp[i];
          if (v > (uint64_t)g_wdBase && v < (uint64_t)g_wdBase + g_wdSize) { n += snprintf(line + n, sizeof line - n, " exe+%llX", v - (uint64_t)g_wdBase); found++; }
        }
      }
      ResumeThread(t); CloseHandle(t);
      if (n) Log("%s", line);
    }
    CloseHandle(snap);
  }
}
void AltWatchdog(uint8_t* base, size_t size) { g_wdBase = base; g_wdSize = size; CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr); }
