// Rayman Legends Retold VR: feasibility probe (version.dll proxy).
//
// Probe 1 of the feasibility evening. It renders nothing and adds no VR. It:
//   - forwards every version.dll export to the system DLL, and chain-loads version_chain.dll if present
//   - finds its hooks by signature (HOOK_MAP.md) and logs found / not found for each
//   - wraps the main loop's per-frame call at its call site (FRAME_CALL_AND_FOCUS_SLEEP) to count frames
//   - logs the UbiArt framework tick every 2 s: frames, logic steps, game speed, step mode, interpolation
//   - takes live commands from vrlab_command.txt in the game folder:
//       fps <n>        write the game's frame limit globals (min and max) to n every frame; fps 0 = no limit (-1)
//       fps off        stop overriding (the game's own 60 comes back on its next init only, so use fps 60 to restore)
//       focussleep <0|1>  0 clears the app's sleep-when-unfocused flag every frame (default 0)
//       stereo <n>     write the engine's Stereo3D mode global (0 off, 1 on, 2 left/right, 3 top/bottom, 4 red/green)
//       eyedist <m>    write the engine's stereo eye distance global (metres)
//       screensize <m> write the engine's stereo screen size global (metres)
//       state          log the current values of every global the probe knows
//   probe 2 adds:
//       snap <name>    copy the game's back buffer at the next Present to C:\VRLab\evidence\RaymanRetoldVR\<date>\<name>.bmp
//       poke <rva> <b|i|f> <value>   write exe+rva every frame (bisecting engine settings); unpoke <rva|all>
//       peek <rva> <b|i|f>           log the value at exe+rva
//   and takes the screen size global from eye distance + 4 (probe 1 decoded the wrong operand)
//
// MIT licence, scubasteve2365. Written for the RaymanRetoldVR project, 2026-12-03.
#include <windows.h>
#include <psapi.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cmath>
#include <string>
#include <vector>
#include <atomic>
#include <mutex>
#include <algorithm>
#include <wincodec.h>
#include <intrin.h>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#include <MinHook.h>
#include "capture.h"
#include "hud.h"
#include "xr.h"

extern "C" uintptr_t g_realVersion[17] = {};
static const char* kVersionNames[] = {
#include "version_names.inc"
};

void SlInstall(); void SlEyeResetFix(int on); void SlViewportOverride(uint32_t vp); int SlSetOptionsFor(uint32_t vp, const void* options, void* fn); void SlDetail(int n); void SlStats(unsigned frames);  // sl.cpp: Streamline probe
static void DlssStat();
static const char* kBuild = "build 26 (2026-12-10, motion cadence strips)";
bool AltInstall(uint8_t* e1, uint8_t* e2); void AltSet(int mode); int AltMode(); int AltDrawEye(); void AltStats(char* out, size_t n); int AltPickEye(); void AltBeat(); void AltWatchdog(uint8_t* base, size_t size);
bool RbRebuiltOk(); bool RbCommand(const std::string& c, const std::string& line); void RbSlEye(int engineEye); void RbNoteCams(int v, const float* out, const float cams[2][16]); void RbSetCap(int on); void RbDumpStart(const char* path); void RbStats(char* out, size_t n);
void PerfEarly(); void PerfMarkersInit(); void PerfFrame(); bool PerfCommand(const std::string& c, const std::string& line);

// Build 16: addresses per game version. The code keeps the RVAs of buildid 26720422 (image size 0x1B224000); RV() gives
// the same place in the running version: buildid 26941194 (image 0x1B9A2000, patched 2026-12-07) from re\port_pair.py,
// re\port_settings.py and static checks (RE_NOTES "Port to 26941194"). Unknown version: RV() returns 0 and the
// features that write game memory or hook by fixed address stay off.
static int g_ver = -1;  // 0 = 26720422, 1 = 26941194, -1 = unknown
struct RvPair { uint32_t a, b; };
static const RvPair kRv[] = {
  {0x3933BB0, 0x394E7C0},
  {0x6062D40, 0x60843C0},
  {0x3933150, 0x394DD60},
  {0x3BCCD30, 0x3BE7C20},
  {0x4072770, 0x408BE40},
  {0x40C1C90, 0x40DB370},
  {0x40C1D86, 0x40DB466},
  {0x3C21340, 0x3C3C2B0},
  {0x3BC399A, 0x3BDE88A},
  {0x3FB9216, 0x3FD28E6},
  {0xC76764, 0xC79354},
  {0x4130A36, 0x4149FC6},
  {0x4130990, 0x4149F20},
  {0x6651B68, 0x6673208},
  {0x8460ED0, 0x8487AD0},  // Raytracing Enabled (byte), RE_NOTES "Lighting settings cost"
  {0x87E70C0, 0x880EEC0},
  {0x8A385B0, 0x8A60410},
  {0x87CA6BC, 0x87F24FC},
  {0x87CA6F0, 0x87F2530},
  {0x87CA6E8, 0x87F2528},
  {0x86E09E8, 0x8707668},
  {0x8D65780, 0x8D8D5C0},
  {0x8AA26A8, 0x8ACA508},
  {0x8AA2738, 0x8ACA598},
  {0x8CAA180, 0x8CD1FC0},
  {0x8469A04, 0x8490624},
  {0x8469A08, 0x8490628},
  {0x8CAE4B8, 0x8CD62F8},
  {0x8A81B81, 0x8AA99E1},
  {0x8452850, 0x8479450},
  {0x848AFF9, 0x84B1C19},
  {0x8CA6899, 0x8CCE6F9},
  {0x8CA69C0, 0x8CCE820},
  {0x8455FC8, 0x847CBC8},
  {0x8455F90, 0x847CB90},
  {0x8CA6B80, 0x8CCE9E0},
  {0x836223C, 0x8388E3C},
  {0x8CA6750, 0x8CCE5B0},
  {0x845C63E, 0x848323E},
  {0x8D1CED8, 0x8D44D18},
  {0x8D1CEF8, 0x8D44D38},
  {0x8D1CCB0, 0x8D44AF0},
  {0x8D1CF08, 0x8D44D48},
  {0x8D1CF18, 0x8D44D58},
  {0x8D1CF78, 0x8D44DB8},
  {0x8D1CF88, 0x8D44DC8},
  {0x8D1CF68, 0x8D44DA8},
  {0x8D1CF98, 0x8D44DD8},
  {0x8D1CEB8, 0x8D44CF8},
  {0x8D1CFA8, 0x8D44DE8},
  {0x8D1CFB8, 0x8D44DF8},
  {0x8D1CF28, 0x8D44D68},
  {0x8D1CFC8, 0x8D44E08},
  {0x8D1CFD8, 0x8D44E18},
  {0x8D1CCA0, 0x8D44AE0},
  {0x8D1CF38, 0x8D44D78},
  {0x8D1CF48, 0x8D44D88},
  {0x8D1CF58, 0x8D44D98},
  {0x8D1CFE8, 0x8D44E28}
};
static uint32_t RV(uint32_t old) {
  if (g_ver == 0) return old;
  if (g_ver == 1) for (const auto& p : kRv) if (p.a == old) return p.b;
  return 0;
}
static HMODULE g_self;
uint8_t* g_base;
size_t g_imageSize;
std::string g_gameDir;
static FILE* g_log;
static CRITICAL_SECTION g_logLock;

void Log(const char* fmt, ...) {
  if (!g_log) return;
  SYSTEMTIME st; GetLocalTime(&st);
  char buf[2048];
  va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
  EnterCriticalSection(&g_logLock);
  fprintf(g_log, "%02d:%02d:%02d.%03d %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
  fflush(g_log);
  LeaveCriticalSection(&g_logLock);
}

// ---------------- signatures ----------------
struct Sig { const char* name; const char* pattern; uint32_t expectRva; };
static std::vector<int> ParsePattern(const char* p) {
  std::vector<int> out;
  while (*p) {
    while (*p == ' ') p++;
    if (!*p) break;
    if (p[0] == '?') { out.push_back(-1); p += (p[1] == '?') ? 2 : 1; continue; }
    out.push_back((int)strtoul(std::string(p, 2).c_str(), nullptr, 16)); p += 2;
  }
  return out;
}

struct Range { uint8_t* lo; size_t len; };
static std::vector<Range> CodeRanges() {
  std::vector<Range> r;
  auto dos = (IMAGE_DOS_HEADER*)g_base;
  auto nt = (IMAGE_NT_HEADERS64*)(g_base + dos->e_lfanew);
  auto sec = IMAGE_FIRST_SECTION(nt);
  for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++)
    if (sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)
      r.push_back({g_base + sec->VirtualAddress, (size_t)sec->Misc.VirtualSize});
  return r;
}

// Returns the match address when the pattern matches exactly once, else nullptr. Logs the result.
static uint8_t* FindOnce(const Sig& s) {
  auto pat = ParsePattern(s.pattern);
  int count = 0; uint8_t* hit = nullptr;
  int first = pat[0];
  for (auto& rg : CodeRanges()) {
    // Skip pages we cannot read.
    uint8_t* p = rg.lo; uint8_t* end = rg.lo + rg.len;
    while (p < end) {
      MEMORY_BASIC_INFORMATION mbi{};
      if (!VirtualQuery(p, &mbi, sizeof mbi)) break;
      uint8_t* regEnd = (uint8_t*)mbi.BaseAddress + mbi.RegionSize;
      if (regEnd > end) regEnd = end;
      bool readable = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
      if (readable && regEnd - p >= (ptrdiff_t)pat.size()) {
        uint8_t* last = regEnd - pat.size();
        for (uint8_t* q = p; q <= last; q++) {
          if (first >= 0 && *q != first) continue;
          size_t k = 1;
          for (; k < pat.size(); k++) if (pat[k] >= 0 && q[k] != pat[k]) break;
          if (k == pat.size()) { count++; hit = q; }
        }
      }
      p = regEnd;
    }
  }
  uint32_t rva = hit ? (uint32_t)(hit - g_base) : 0;
  bool atExpected = count == 1 && rva == s.expectRva;
  Log("SIG %-28s matches %d at exe+%X%s", s.name, count, rva,
      count == 1 ? (atExpected ? " (as in HOOK_MAP)" : " (MOVED from HOOK_MAP address)") : " NOT USABLE");
  return count == 1 ? hit : nullptr;
}

static uint8_t* RipTarget(uint8_t* dispAt, uint8_t* nextIp) { return nextIp + *(int32_t*)dispAt; }

// ---------------- what the probe found ----------------
static float* g_limitMin;     // game min fps global (HOOK_MAP 0x8362230)
static float* g_limitMax;     // game max fps global (0x8362234)
static int32_t* g_stereoMode; // Stereo3D global (0x8CFFB64)
static float* g_eyeDist;      // 0x848AFD4
static float* g_screenSize;   // 0x848AFD8
static uint8_t** g_fwSingleton; // UbiArt framework singleton pointer (static RVA 0x87E70C0, no signature yet)

// live settings
static std::atomic<int> g_fpsOverrideOn{0};
static std::atomic<float> g_fpsOverride{-1.f};
static std::atomic<int> g_focusSleepOff{1};
static std::atomic<int> g_focusKeep{1};  // VR: keep the app's focus byte (app+0x64A) at 1 while VR is on. Unfocused, the game steps logic once per frame (1.2x at 72) and pauses play (measured 2026-12-03).
static std::atomic<int> g_stereoWrite{-1};
static std::atomic<int> g_eyeWriteOn{0};  static std::atomic<float> g_eyeWrite{0};
static std::atomic<int> g_scrWriteOn{0};  static std::atomic<float> g_scrWrite{0};
static std::atomic<int> g_stateReq{0};
static std::atomic<int> g_vrOn{0};
static std::atomic<float> g_fakeHz{0};
static std::atomic<int> g_camOverride{1};   // 1: full 3D view, eyes from the headset (default, Steve 2026-12-04), 2: diorama stage (lab only)
// Screen: the game's picture flat on a panel fixed in the room, seen whole (menus, videos, splash screens; Steve
// 2026-12-04, STANDARDS.md "Phase 1: build 1" item 12). Both eyes from the game's own camera with no eye distance.
static std::atomic<int> g_panelMode{0};   // menu choice: 0 Auto, 1 World, 2 Screen
static std::atomic<int> g_panelAuto{0};
static std::atomic<int> g_camTrace{0}, g_camLock{0}, g_camLockGrab{1};
static std::atomic<float> g_tickHz{0}, g_tickInterp{-1};
static std::atomic<int> g_tickFix{0}, g_tickFixLog{0};
// Lab `tickhz n [interp]` (build 22 probe): the framework's step scheduler is called from the framework update at a call
// site (TICK_UPDATE_CALLS_SCHEDULER, HOOK_MAP); after it runs, the step count is set to 1 and the step length to 1/n, so
// the game ticks once per headset frame. interp >= 0 also sets the blend factor (fw+0xD8). 0 = the game's own schedule.
typedef uint64_t(__fastcall* SchedFn)(uint8_t*);
static SchedFn g_origSched;
static std::atomic<uint64_t> g_schedCalls{0};
// Lab `stepfill n` (build 26, buildid 26941194 live rvas only): on a frame with 0 logic steps while the game runs, the
// framework update skips the per-step hand-off phases (1A6D150 x3, 191E510, 1A707C0) that the paused path and every
// step run, so the renderer gets no new moving things and Rayman freezes one frame in six at 72 Hz. 1: after the
// framework's own post-step virtual (+0x28, called after the blend apply 1A673F0), run that hand-off on 0-step frames.
static std::atomic<int> g_stepFill{0}, g_stepFillLog{0};
static std::atomic<uint64_t> g_stepFillRuns{0};
typedef int(__fastcall* FwV28Fn)(uint8_t*);
static FwV28Fn g_origFwV28;
static bool StepFillCheck() {
  static int ok = -1;
  if (ok < 0) {
    uint8_t* c = g_base + 0x24DE5ED;  // call 1A707C0 at the end of the step body
    ok = (c[0] == 0xE8 && (int64_t)(c + 5 + *(int32_t*)(c + 1) - g_base) == 0x1A707C0) ? 1 : 0;
    Log("STEPFILL code check %s", ok ? "ok" : "FAILED (other game version): off");
  }
  return ok == 1;
}
static int __fastcall FwV28Hook(uint8_t* fw) {
  int r = g_origFwV28(fw);
  if (g_stepFill.load() && fw && *(int*)(fw + 0xC0) == 0) {
    uint8_t* b = g_base;
    void* runner = *(void**)(b + 0x872AB40);
    bool running = false;
    if (runner) { auto f = (int(__fastcall*)(void*))(*(void***)runner)[6]; running = f(runner) != 0; }
    if (running && r == 0) {
      void* ph = *(void**)(b + 0x87EC708);
      auto phase = (void(__fastcall*)(void*, int))(b + 0x1A6D150);
      auto mid = (void(__fastcall*)(void*))(b + 0x191E510);
      auto fin = (void(__fastcall*)(void*))(b + 0x1A707C0);
      if (ph) {
        phase(ph, *(int*)(b + 0x8161E38));
        if (g_stepFill.load() != 2) { if (void* m = *(void**)(b + 0x872E530)) mid(m); }
        phase(ph, *(int*)(b + 0x8165278));
        phase(ph, *(int*)(b + 0x8161E34));
        fin(ph);
        g_stepFillRuns++;
        if (g_stepFillLog > 0) { g_stepFillLog--; Log("STEPFILL ran hand-off on a 0-step frame (D8 %.3f)", *(float*)(fw + 0xD8)); }
      }
    }
  }
  return r;
}
static void StepFillInstall(uint8_t* fw) {
  if (g_origFwV28 || !fw || !StepFillCheck()) return;
  void** vt = *(void***)fw; DWORD old;
  if (VirtualProtect(&vt[5], sizeof(void*), PAGE_READWRITE, &old)) {
    g_origFwV28 = (FwV28Fn)vt[5]; vt[5] = (void*)&FwV28Hook; VirtualProtect(&vt[5], sizeof(void*), old, &old);
    Log("STEPFILL framework vtable slot +0x28 hooked (was exe+%llX)", (unsigned long long)((uint8_t*)g_origFwV28 - g_base));
  }
}
static uint64_t __fastcall SchedHook(uint8_t* fw) {
  uint64_t r = g_origSched(fw);
  g_schedCalls++;
  if (g_stepFill.load() && !g_origFwV28) StepFillInstall(fw);
  float hz = g_tickHz.load();
  if (hz > 0 && fw) { *(int*)(fw + 0xC0) = 1; *(float*)(fw + 0xCC) = 1.f / hz; if (g_tickInterp.load() >= 0) *(float*)(fw + 0xD8) = g_tickInterp.load(); }
  // Lab `tickfix n` (2026-12-09): the game's blend factor is D8 = clamp(D8 + dt/step + 0.05 - steps, 0, 1) (scheduler
  // 0x24DE720, constant 0.05 at 53BD144). At 60 fps it sits at 1; at 72 the +0.05 makes it hit 1 every 6 frames, so the
  // shown time moves 0.883 ticks on 5 frames and 0.583 on the no-step frame (a 12 Hz hitch). 1: our own unbiased factor
  // (shown time moves dt/step every frame, kept within one tick of the newest), 2: D8 = 1 always (no blend, lab only).
  int fix = g_tickFix.load();
  if (fix && fw && hz <= 0) {
    int steps = *(int*)(fw + 0xC0); float dt = *(float*)(fw + 0xC8), step = 1.f / 60.f;
    static double lag = 0;  // newest tick minus shown time, in ticks; D8 = 1 - lag
    float d8;
    static int alt = 0;
    if (fix == 2) d8 = 1.f;
    else if (fix == 3) d8 = 0.f;                    // lab: always one tick behind
    else if (fix == 4) d8 = (alt ^= 1) ? 1.f : 0.f;  // lab: one tick back and forth every frame (shows what uses the blend)
    else if (fix == 5) {
      // Build 26: things are drawn from the logic state one scheduler call behind (Rayman stalls on the frame after a
      // no-step frame), so the blend must follow the step count of that state, not this call's.
      static int prev = 1; static double lag5 = 0;
      lag5 += prev - dt / step; prev = steps;
      if (lag5 < 0) lag5 = 0; if (lag5 > 1) lag5 = 1;
      d8 = (float)(1.0 - lag5);
    }
    else {
      lag += steps - dt / step;
      if (lag < 0) lag = 0; if (lag > 1) lag = 1;
      d8 = (float)(1.0 - lag);
    }
    *(float*)(fw + 0xD8) = d8; *(float*)(fw + 0xDC) = 1.f - d8;
    if (g_tickFixLog > 0) { g_tickFixLog--; Log("TICKFIX steps %d dt %.5f D8 %.4f", steps, dt, d8); }
  }
  return r;
}
static std::atomic<float> g_sharpen{-1.f};
static std::atomic<int> g_rtLight{-1};  // ray traced lighting in VR: -1 the game's, 0 off, 1 on (menu row, Steve 2026-12-08)
static std::atomic<uint32_t> g_gameFrameNo{0};  // FrameHook calls (game frames)
static std::atomic<int> g_orderLog{0};
// Pose pairing (build 8): each picture goes to the headset with the head pose it was drawn with. The eye cameras of a
// frame are kept in a ring by camera sequence; when the right eye's copy is recorded, the sequence it was drawn with
// (newest minus g_pairLag) is noted, and the submit at that frame's Present sends that pair. Without it, a game that
// runs ahead of its Present (GPU bound, below the headset rate) sent the next frame's pose with a picture (2026-12-05).
struct DrawnPair { float pose[2][7]; float tan[2][4]; int testSign; int eye; float cam[2][16]; float opose[7]; int64_t target, qpc; uint32_t headSeq; };  // cam: both eyes' camera-to-world this tick; opose: the other eye's pose (Rebuilt Stereo)  // eye: 0 both drawn, 1 / 2 only that engine eye (alternate eye)
static DrawnPair g_pairRing[16], g_pairPending;
static std::atomic<uint32_t> g_camSeq{0}, g_copySeq{0};
static std::atomic<int> g_pairMode{1}, g_pairLag{0};
static std::mutex g_pairLock;          // lab: log the order of head read, camera, eye copy and submit for n submits
static std::atomic<int> g_hud3d{0};       // 0: the game's HUD is hidden while you play in the 3D world (it would follow your head), 1: shown
static std::atomic<int> g_stateScreen{1}; // the current gameplay state is a menu, loading or video state (from the table below)   // what Auto picks now (1 = screen), set by the detector
static std::atomic<int> g_panelNow{0};    // this frame
static float g_savedEyeDist = -1;
static std::atomic<int> g_autoVr{1};        // start VR by itself about 2 s after the first frame
static bool g_vrStarted;
static DWORD WINAPI VrStartThread(void*);
static std::atomic<bool> g_menuOpen{false};  // mod menu (menu.inc)
static std::atomic<uint32_t> g_padCalls{0}, g_padBlocked{0}, g_rawKeys{0}, g_rawBlocked{0};
static std::atomic<uint32_t> g_wgiCalls{0}, g_wgiRawCalls{0}, g_wgiBlocked{0};
static void HeadForFrame();  // lab: RigB's null headset runs at 144, so pace the game as if the headset ran at this rate

// ---------------- pokes ----------------
struct Poke { uint32_t rva; char type; double value; };
static std::mutex g_pokeLock;
static std::vector<Poke> g_pokes;
static void ApplyPokes() {
  std::lock_guard<std::mutex> l(g_pokeLock);
  for (auto& p : g_pokes) {
    uint8_t* a = g_base + p.rva;
    if (p.type == 'b') *a = (uint8_t)(int)p.value;
    else if (p.type == 'i') *(int32_t*)a = (int32_t)p.value;
    else *(float*)a = (float)p.value;
  }
}
static bool RvaOk(uint32_t rva) {
  // Only the image's writable data, never code.
  if (rva >= g_imageSize) return false;
  MEMORY_BASIC_INFORMATION mbi{};
  if (!VirtualQuery(g_base + rva, &mbi, sizeof mbi)) return false;
  return mbi.State == MEM_COMMIT && (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) != 0;
}

// ---------------- frame wrapper ----------------
using FrameFn = uint64_t(__fastcall*)(void*, void*, void*, void*);
static FrameFn g_origFrame;
static LARGE_INTEGER g_qpf;

struct TickStats {
  int64_t frames = 0, steps = 0;
  int hist[4] = {};
  double dtMax = 0, rawSum = 0, rawMax = 0;
  float interpMin = 9, interpMax = -9;
  int64_t t0 = 0, last = 0;
  int modeSeen = -1, modeChanges = 0;
};
static TickStats g_ts;
static int64_t g_totalFrames;

static void LogState(uint8_t* app) {
  uint8_t* fw = g_fwSingleton ? *g_fwSingleton : nullptr;
  Log("STATE limit globals min %.2f max %.2f | app min %.2f max %.2f nolimit %d/%d focus %d sleepflag %d | stereo %d eyedist %.4f screensize %.4f | fw %p",
      g_limitMin ? *g_limitMin : -99.f, g_limitMax ? *g_limitMax : -99.f,
      app ? *(float*)(app + 0x4A8) : -99.f, app ? *(float*)(app + 0x4B0) : -99.f,
      app ? app[0x4A4] : -1, app ? app[0x4A5] : -1, app ? app[0x64A] : -1, app ? app[0x64B] : -1,
      g_stereoMode ? *g_stereoMode : -99, g_eyeDist ? *g_eyeDist : -99.f, g_screenSize ? *g_screenSize : -99.f, fw);
  if (fw)
    Log("STATE fw mode %d maxdt %.5f interpflag %d timescale %.4f steps %d raw %.5f scaled %.5f step %.6f acc %.5f interp %.4f/%.4f",
        *(int*)(fw + 0xA8), *(float*)(fw + 0xAC), fw[0xB4], *(float*)(fw + 0xB8), *(int*)(fw + 0xC0),
        *(float*)(fw + 0xC4), *(float*)(fw + 0xC8), *(float*)(fw + 0xCC), *(float*)(fw + 0xD0),
        *(float*)(fw + 0xD8), *(float*)(fw + 0xDC));
}


// ---------------- gameplay state (HOOK_MAP section 8): which screen the game is on ----------------
// GameplayState singleton component: comp+0x28 is the current state index. Indexes are given out by name at start-up,
// so each state's index is read from its global + 8. Static addresses, trusted only when the section 8 signatures
// sit at their map addresses (checked at start).
static bool g_stateOk;
struct StateDef { const char* name; uint32_t rva; int screen; };  // screen: 1 = flat screen in Auto, 0 = 3D world
static const StateDef kStates[] = {
  {"Default", 0x87CA6E8, 0}, {"Loading", 0x8D1CED8, 1}, {"Sequence", 0x8D1CEF8, 0}, {"CinematicSequence", 0x8D1CCB0, 0},
  {"LevelSequence", 0x8D1CF08, 0}, {"ProgressionExecution", 0x8D1CF18, 1}, {"QuickNavigation", 0x8D1CF78, 1}, {"Shop", 0x8D1CF88, 1},
  {"GenericNoInput", 0x8D1CF68, 0}, {"GenericUI", 0x8D1CF98, 1}, {"GenericUIandPause", 0x8D1CEB8, 1}, {"Popup", 0x8D1CFA8, 1},
  {"MainMenu", 0x8D1CFB8, 1}, {"PostLoading", 0x8D1CF28, 0}, {"PortalAnimation", 0x8D1CFC8, 0}, {"NPCInteraction", 0x8D1CFD8, 0},
  {"PauseMenu", 0x8D1CCA0, 1}, {"8bitMenu", 0x8D1CF38, 1}, {"IntraLevelTransition", 0x8D1CF48, 0}, {"LoadingSequence", 0x8D1CF58, 1},
  {"LoadingRequested", 0x8D1CFE8, 1}};
static bool Readable(const void* p, size_t n) {
  if (!p || (uintptr_t)p < 0x10000) return false;
  MEMORY_BASIC_INFORMATION mbi{};
  if (!VirtualQuery(p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
  return (uint8_t*)p + n <= (uint8_t*)mbi.BaseAddress + mbi.RegionSize;
}
// Returns the current state index, or -1 when it cannot be read (before the world exists).
static int ReadGameplayState() {
  if (!g_stateOk) return -1;
  uint8_t* P = *(uint8_t**)(g_base + RV(0x8A385B0));
  if (!Readable(P + 0xA8, 8)) return -1;
  uint8_t* M = *(uint8_t**)(P + 0xA8);
  if (!Readable(M, 16)) return -1;
  uint32_t key = *(uint32_t*)(g_base + RV(0x87CA6BC));
  if (key == 0xFFFFFFFF) return -1;
  uint32_t n = *(uint32_t*)(M + 0x0C);
  uint8_t* entries = *(uint8_t**)M;
  if (!n || n > 100000 || !Readable(entries, (size_t)n * 24 + n * 4 + (2 * n - 1) * 4)) return -1;
  uint32_t* next = (uint32_t*)(entries + (size_t)n * 24);
  uint32_t* buckets = next + n;
  uint64_t p = (uint64_t)key * 0x9E3779B97F4A7C19ull;
  uint32_t hsh = (uint32_t)(p >> 32) ^ (uint32_t)p;
  uint32_t idx = buckets[hsh % (2 * n - 1)];
  for (int guard = 0; guard < 64 && idx < n; guard++) {
    if (*(uint32_t*)(entries + (size_t)idx * 24) == key) {
      uint8_t* comp = *(uint8_t**)(entries + (size_t)idx * 24 + 8);
      if (!Readable(comp + 0x28, 4)) return -1;
      return *(int32_t*)(comp + 0x28);
    }
    idx = next[idx];
  }
  return -1;
}
static const StateDef* StateByIndex(int idx) {
  if (idx < 0) return nullptr;
  for (auto& s : kStates) if (*(int32_t*)(g_base + RV(s.rva) + 8) == idx) return &s;
  return nullptr;
}
static std::atomic<int> g_videoFrames{0};   // WebM frame uploads, counted by the hook below
static int g_stateLast = -2, g_videoQuiet = 1000;
// Every frame while VR is on: sets g_panelAuto from the gameplay state and whether a video is playing.
static void UpdateAuto() {
  // The state read walks a hash map with VirtualQuery guards (0.3 ms); every 6th frame is plenty (12 times a second at 72 Hz).
  static int tick, st = -1;
  if (tick++ % 6 == 0) st = ReadGameplayState();
  int vf = g_videoFrames.exchange(0);
  g_videoQuiet = vf > 0 ? 0 : std::min(g_videoQuiet + 1, 1000);
  bool video = g_videoQuiet < 36;  // a video frame uploaded in about the last half second
  const StateDef* d = StateByIndex(st);
  // Measured 2026-12-05: in play (state Default) a WebM widget of the HUD uploads frames all the time (the animated
  // portrait), so a playing video only counts outside Default; full-screen videos run in their own states (LoadingSequence).
  if (d && d->rva == 0x87CA6E8) video = false;
  int want = video ? 1 : d ? d->screen : 1;  // unknown or unreadable (title, start-up): flat screen
  g_stateScreen = want;
  if (st != g_stateLast) { g_stateLast = st; Log("STATE gameplay state %d %s", st, d ? d->name : "(unknown)"); }
  static int lastWant = -1; static bool lastVideo;
  if (want != lastWant || video != lastVideo) { lastWant = want; lastVideo = video; Log("AUTO picture %s (state %s, video %s)", want ? "Screen" : "3D world", d ? d->name : "unknown", video ? "playing" : "no"); }
  g_panelAuto = want;
}

// ---------------- 2D UI drawers (HOOK_MAP section 8) ----------------
// Gfx_UINodeRenderer::Internal::OnDrawUI (menus, title text, videos) and SB::OnDrawUI (the game's HUD) run once per eye
// inside Gfx_ViewHelper::RenderUI. Lab: skip them per eye to see what each draws.
using DrawUiFn = void(__fastcall*)(void*, void*, void*, void*, void*, void*);
static DrawUiFn g_origOnDrawUI, g_origSbDrawUI;
using WebmFn = void(__fastcall*)(void*);
static WebmFn g_origWebm;
static std::atomic<int> g_uiSkipMenu{0}, g_uiSkipHud{0};  // 0 draw, 1 skip left, 2 skip right, 3 skip both eyes, 4 skip always
static std::atomic<int> g_uiLog{0};
static std::atomic<int> g_uiTarget{0};   // lab: write slot+0x3466E = 1 so RenderUI picks the global UI target (HOOK_MAP 8 probe 4)
static thread_local int t_menuCalls, t_hudCalls;
static thread_local bool t_skipEyeUi;
static std::atomic<int> g_slotFindOff{-1}, g_slotFindDepth{2};
extern int g_findSpan;
static uint8_t* UiSlot(uint8_t* view) {
  // slot = *(view+0xFCB0) + frameSlot*0x4B6D0, frameSlot = *(int*)(view + 0xFCC4 + tls[0x1B1]*4), tls from gs:[0x58][*(exe+0x8D65780)]
  if (!Readable(view + 0xFCB0, 0x20)) return nullptr;
  uint8_t** tlsArr = (uint8_t**)__readgsqword(0x58);
  uint32_t ti = *(uint32_t*)(g_base + RV(0x8D65780));
  if (!tlsArr || ti > 4096) return nullptr;
  uint8_t* tls = tlsArr[ti];
  if (!Readable(tls + 0x1B1, 1)) return nullptr;
  int fs = *(int*)(view + 0xFCC4 + tls[0x1B1] * 4);
  uint8_t* slot = *(uint8_t**)(view + 0xFCB0) + (int64_t)fs * 0x4B6D0;
  return Readable(slot + 0x4B5E0, 4) ? slot : nullptr;
}
static int UiEye(void* a1, void* a2) {
  void* args[2] = {a1, a2};
  for (void* a : args) if (Readable((uint8_t*)a + 0x1AF0, 4)) { int e = *(int*)((uint8_t*)a + 0x1AF0); if (e >= 0 && e <= 2) return e; }
  return -1;
}
static bool UiSkip(int mode, int eye) { return mode == 4 || (mode == 3 && eye > 0) || (mode == 1 && eye == 1) || (mode == 2 && eye == 2); }
// Steve, 2026-12-05: nothing may follow the headset. In the 3D world the game draws its HUD into each eye at screen depth,
// so it rides along with your head; hide it there unless the player turns it on. Menus and pause go to the fixed screen (Auto).
// In a menu state with the picture forced to 3D world the UI still draws, or the menu could not be used.
static bool UiHide3D() { return g_vrOn && !g_panelNow && !g_hud3d && !g_stateScreen; }
// Steve, 2026-12-05 (build 7 test): in the 3D world every piece of the game's UI goes on the fixed panel (HUD, pause and
// other menus, loading screens, videos), never on the head, and nothing switches to the flat screen. True while the
// 3D world is shown and the HUD is not set to follow the head.
static bool UiOnPanel3D() { return g_vrOn && !g_panelNow && !g_hud3d; }
static void __fastcall HookOnDrawUI(void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
  int eye = (t_menuCalls++ & 1) ? 2 : 1;  // measured: first call of each pair draws the left eye
  int sfo = g_slotFindOff.exchange(-1);
  if (sfo >= 0) { uint8_t* slot = UiSlot((uint8_t*)a2); if (slot) { int se = *(int*)(slot + 0x4B5E0);
      uint64_t* q = (uint64_t*)(slot + se * 0x7570 + sfo); Log("UISLOT raw %llx %llx %llx %llx %llx %llx %llx %llx", q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7]);
      for (int k = 0; k < 6; k++) { uint8_t* o = (uint8_t*)q[k]; if (Readable(o, 0x40)) { uint64_t* r = (uint64_t*)o; Log("UISLOT  [%d] %p: %llx %llx %llx %llx %llx %llx %llx %llx", k, o, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]); } } Log("UISLOT eye %d slot %p, scanning slot+eye*0x7570+0x%X", se, slot, sfo); CaptureFindRt(slot + se * 0x7570 + sfo, g_slotFindDepth); } }
  if (g_uiLog > 0) { g_uiLog--; Log("UI menus/video drawer a1 %p a2 %p a3 %p eye %d (view+0x1AF0) thread %lu", a1, a2, a3, eye, GetCurrentThreadId()); }
  if (UiSkip(g_uiSkipMenu, eye) || t_skipEyeUi) return;
  int how = HudEnter(eye, UiOnPanel3D(), !g_stateScreen, "menus");
  if (how) g_origOnDrawUI(a1, a2, a3, a4, a5, a6);
  HudLeave(how, "menus");
}
static void __fastcall HookSbDrawUI(void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
  int eye = (t_hudCalls++ & 1) ? 2 : 1;
  if (g_uiLog > 0) { g_uiLog--; Log("UI HUD drawer a1 %p a2 %p a3 %p eye %d (view+0x1AF0) thread %lu", a1, a2, a3, eye, GetCurrentThreadId()); }
  if (UiSkip(g_uiSkipHud, eye) || t_skipEyeUi) return;
  int how = HudEnter(eye, UiOnPanel3D(), !g_stateScreen, "HUD");
  if (how) g_origSbDrawUI(a1, a2, a3, a4, a5, a6);
  HudLeave(how, "HUD");
}
static std::atomic<void*> g_webmLast{nullptr};
static std::atomic<int> g_webmWidgets{0}, g_webmUploads{0};
// Gfx_ViewHelper::RenderUI (0x40C1C90), once per eye: picks the UI's target (0x4072770) before any drawer runs.
// slot+0x3466E == 1 makes it pick the engine's global UI target instead of the eye picture (HOOK_MAP 8, probe 4).
using RenderUiFn = void(__fastcall*)(void*);
static RenderUiFn g_origRenderUI;
static thread_local int t_renderUiCalls;
static void __fastcall HookRenderUI(void* job) {
  int mode = g_uiTarget;  // 1: both eyes to the global target, 2: left eye only (right eye draws no UI)
  int eye = (t_renderUiCalls++ & 1) ? 2 : 1;
  uint8_t* view = Readable((uint8_t*)job + 8, 8) ? *(uint8_t**)((uint8_t*)job + 8) : nullptr;
  uint8_t* slot = (mode && view) ? UiSlot(view) : nullptr;
  uint8_t old = 0;
  if (slot) {
    int se = *(int*)(slot + 0x4B5E0); if (se == 1 || se == 2) eye = se;
    old = slot[0x3466E]; slot[0x3466E] = 1;
    static int told; if (told++ < 6) Log("UI RenderUI job %p view %p slot %p eye %d flag was %d, slot+0x140 %p", job, view, slot, eye, old, *(void**)(slot + 0x140));
  }
  t_skipEyeUi = (mode == 2 && eye == 2);
  g_origRenderUI(job);
  t_skipEyeUi = false;
  if (slot) slot[0x3466E] = old;
}
// Gfx_PostEffectUI::RenderLate (0x3C21340): the UI blur and combine in post. The game draws its UI early (byte 0x845C63E == 1,
// RenderUIEarly) into its own target and joins it to the picture in post. Lab: find that target in its arguments, or skip it.
static DrawUiFn g_origRenderLate;
static std::atomic<int> g_lateFind{0}, g_lateSkip{0};
static void __fastcall HookRenderLate(void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
  if (g_lateFind > 0) { g_lateFind--; Log("UILATE call a1 %p view %p res %p tex %p", a1, a2, a3, a4); CaptureFindRt(a3, 2); CaptureFindRt(a4, 2); }
  if (g_lateSkip) return;
  g_origRenderLate(a1, a2, a3, a4, a5, a6);
}
static void __fastcall HookWebm(void* impl) {
  ++g_videoFrames; ++g_webmUploads;
  if (g_webmLast.exchange(impl) != impl) ++g_webmWidgets;  // changes of uploader: about 0 with one widget, high with several
  g_origWebm(impl);
}

static std::atomic<int> g_submitOn{1};  // lab: 0 skips the copy to the headset (eyes still copied out)
static int64_t g_modTicks, g_autoTicks;                // the mod's own time in FrameHook, this tick window
static void LogGameSettingsIfChanged();
static uint64_t __fastcall FrameHook(void* appv, void* a2, void* a3, void* a4) {
  AltBeat();
  uint8_t* app = (uint8_t*)appv;
  LARGE_INTEGER now; QueryPerformanceCounter(&now);
  // Before the frame: the main loop reads the limit globals inside this call, so writes here apply this frame.
  if (g_fpsOverrideOn && g_limitMin && g_limitMax) { float v = g_fpsOverride; *g_limitMin = v; *g_limitMax = v; }
  // VR: the game's frame limit follows the headset's display rate (Steve, 2026-12-03), and the engine draws both eyes (mode 4).
  if (g_vrOn && g_limitMin && g_limitMax && !g_fpsOverrideOn) {
    float hz = g_fakeHz > 0 ? (float)g_fakeHz : (float)XrDisplayHz();
    if (hz > 0) { *g_limitMin = hz; *g_limitMax = hz; }
  }
  // Alternate eye (Rebuilt Stereo): the engine draws one view per tick (mono) and the mod points it at each eye in turn.
  // Menus, loading and videos on the screen panel keep both eyes.
  if (g_vrOn && g_stereoMode) *g_stereoMode = (AltMode() && !g_panelNow) ? 0 : 4;
  if (g_vrOn) { LARGE_INTEGER a0, a1; QueryPerformanceCounter(&a0); UpdateAuto(); QueryPerformanceCounter(&a1); g_autoTicks += a1.QuadPart - a0.QuadPart; }
  if (g_vrOn) {
    int pm = g_panelMode, want = pm == 2 ? 1 : pm == 1 ? 0 : (int)g_panelAuto;
    if (want != g_panelNow) {
      g_panelNow = want;
      XrSetProjection(!want && g_camOverride == 1);
      Log("SCREEN %s (%s)", want ? "game picture on the fixed screen" : "full 3D world", pm == 0 ? "Auto" : pm == 1 ? "World" : "Screen");
    }
    if (g_eyeDist) {
      if (want) { if (g_savedEyeDist < 0) g_savedEyeDist = *g_eyeDist; *g_eyeDist = 0.0001f; }  // 0 made the game exit (a GPU reset once): 0.1 mm
      else if (g_savedEyeDist >= 0) { *g_eyeDist = g_savedEyeDist; g_savedEyeDist = -1; }
    }
  }
  if (g_vrOn) XrPaceWait();
  if (g_vrOn && g_base && g_ver >= 0 && g_sharpen >= 0) *(float*)(g_base + RV(0x8CA6750)) = g_sharpen;
  if (g_vrOn && g_base && g_ver >= 0 && g_rtLight >= 0 && RV(0x8460ED0)) *(uint8_t*)(g_base + RV(0x8460ED0)) = (uint8_t)g_rtLight;
  ++g_gameFrameNo;
  { static bool t; if (!t) { t = true; Log("THREAD frame hook (head pose read) on thread %u", GetCurrentThreadId()); } }
  if (g_vrOn && g_camOverride && !g_panelNow) HeadForFrame();
  if (g_orderLog > 0) Log("ORDER head pose read, game frame %u, thread %u", g_gameFrameNo.load(), GetCurrentThreadId());
  if (g_focusSleepOff && app) app[0x64B] = 0;
  if (g_focusKeep && g_vrOn && app) app[0x64A] = 1;
  int sw = g_stereoWrite; if (sw >= 0 && g_stereoMode) *g_stereoMode = sw;
  if (g_eyeWriteOn && g_eyeDist) *g_eyeDist = g_eyeWrite;
  if (g_scrWriteOn && g_screenSize) *g_screenSize = g_scrWrite;
  ApplyPokes();
  PerfFrame();
  LARGE_INTEGER pre; QueryPerformanceCounter(&pre); g_modTicks += pre.QuadPart - now.QuadPart;

  // Lab `tickhz n` (build 22 probe): the framework's fixed logic step (fw+0xCC, 1/60) set to 1/n before each frame, so the
  // game could tick once per headset frame. 0 leaves the game's own step. Game speed must be checked by a timed run.
  uint64_t r = g_origFrame(appv, a2, a3, a4);
  LARGE_INTEGER post; QueryPerformanceCounter(&post);

  g_totalFrames++;
  if (g_autoVr && !g_vrStarted && g_totalFrames == 120) { g_vrStarted = true; Log("VR starting by itself"); CreateThread(nullptr, 0, VrStartThread, nullptr, 0, nullptr); }
  TickStats& s = g_ts;
  if (!s.t0) s.t0 = now.QuadPart;
  if (s.last) { double dt = double(now.QuadPart - s.last) / g_qpf.QuadPart; if (dt > s.dtMax) s.dtMax = dt; }
  s.last = now.QuadPart;
  s.frames++;
  uint8_t* fw = g_fwSingleton ? *g_fwSingleton : nullptr;
  if (fw) {
    int steps = *(int*)(fw + 0xC0);
    int mode = *(int*)(fw + 0xA8);
    float raw = *(float*)(fw + 0xC4), interp = *(float*)(fw + 0xD8);
    s.steps += steps; s.hist[steps < 0 ? 0 : (steps > 3 ? 3 : steps)]++;
    s.rawSum += raw; if (raw > s.rawMax) s.rawMax = raw;
    if (interp < s.interpMin) s.interpMin = interp;
    if (interp > s.interpMax) s.interpMax = interp;
    if (s.modeSeen != mode) { if (s.modeSeen >= 0) s.modeChanges++; s.modeSeen = mode; }
  }
  double el = double(now.QuadPart - s.t0) / g_qpf.QuadPart;
  if (el >= 2.0) {
    float step = fw ? *(float*)(fw + 0xCC) : 0.f, ts = fw ? *(float*)(fw + 0xB8) : 0.f;
    double speed = el > 0 ? s.steps * (double)step / el : 0;
    Log("TICK frames %lld in %.3f s = %.2f fps, frame max %.2f ms | steps %lld (%.3f per frame, hist 0:%d 1:%d 2:%d 3+:%d) | game speed %.4f | mode %d (changes %d) step %.6f timescale %.3f | raw dt avg %.2f max %.2f ms | interp %.3f..%.3f | app limit %.1f..%.1f | total frames %lld",
        s.frames, el, s.frames / el, s.dtMax * 1000, s.steps, s.frames ? double(s.steps) / s.frames : 0,
        s.hist[0], s.hist[1], s.hist[2], s.hist[3], speed, s.modeSeen, s.modeChanges, step, ts,
        s.frames ? s.rawSum / s.frames * 1000 : 0, s.rawMax * 1000, s.interpMin, s.interpMax,
        app ? *(float*)(app + 0x4A8) : -99.f, app ? *(float*)(app + 0x4B0) : -99.f, g_totalFrames);
    SlStats((unsigned)s.frames);
    DlssStat();
    { char rb[200]; AltStats(rb, sizeof rb); Log("REBUILD %s", rb); }
    { void StereoPoll(); StereoPoll(); }
    { char rb[256]; RbStats(rb, sizeof rb); Log("RBCAP %s", rb); }
    { extern void RbCamStats(char*, size_t); char rb[400]; RbCamStats(rb, sizeof rb); Log("RBCAM %s", rb); }
    { extern void RbGpuStats(char*, size_t); char rb[300]; RbGpuStats(rb, sizeof rb); Log("RBGPU %s", rb); }
    {
      LARGE_INTEGER end; QueryPerformanceCounter(&end); g_modTicks += end.QuadPart - post.QuadPart;
      double subMs = 0, waitMs = 0; int subN = 0; XrSubmitCost(&subMs, &waitMs, &subN);
      char stg[200]; XrSubmitStages(stg, sizeof stg, subN);
      Log("MODCOST submit stages ms: %s | xrEndFrame %.3f ms per submit (on the XR thread unless endworker 0) | auto %.3f ms per frame", stg, subN ? XrEndFrameMs() / subN : XrEndFrameMs() * 0, s.frames ? g_autoTicks * 1000.0 / g_qpf.QuadPart / s.frames : 0); g_autoTicks = 0;
      Log("MODCOST per frame: frame hook %.3f ms, headset submit %.3f ms (of it waiting %.3f ms) over %d submits | game frame %.2f ms",
          s.frames ? g_modTicks * 1000.0 / g_qpf.QuadPart / s.frames : 0, subN ? subMs / subN : 0, subN ? waitMs / subN : 0, subN,
          s.frames ? el * 1000.0 / s.frames : 0);
      g_modTicks = 0;
      { int up = g_webmUploads.exchange(0), sw = g_webmWidgets.exchange(0); if (up) Log("VIDEO WebM frame uploads %d, uploader changes %d (2 s)", up, sw); }
      LogGameSettingsIfChanged();
    }
    if (g_vrOn) {
      unsigned long long pairs = 0, missing = 0; CaptureEyeStats(&pairs, &missing);
      Log("EYESTAT pairs %llu frames without both eyes %llu (totals) | limit %.2f", pairs, missing, g_limitMin ? *g_limitMin : -1.f);
      XrStats();
      { int sy = 0, fl = 0; CapturePresentInfo(&sy, &fl); Log("PRESENT game asks sync interval %d flags %#x, sent with 0", sy, fl); }
      Log("INPUT wgi reads %u raw %u (blocked %u), xinput reads %u (blocked %u), raw keys %u (blocked %u), menu %s", g_wgiCalls.load(), g_wgiRawCalls.load(), g_wgiBlocked.load(), g_padCalls.load(), g_padBlocked.load(), g_rawKeys.load(), g_rawBlocked.load(), g_menuOpen.load() ? "open" : "closed");
    }
    int mode = s.modeSeen;
    s = TickStats(); s.t0 = now.QuadPart; s.last = now.QuadPart; s.modeSeen = mode;
  }
  if (g_stateReq.exchange(0)) LogState(app);
  return r;
}

static void* AllocNear(uint8_t* target) {
  SYSTEM_INFO si; GetSystemInfo(&si);
  uintptr_t gran = si.dwAllocationGranularity;
  uintptr_t start = ((uintptr_t)g_base + g_imageSize + gran) & ~(gran - 1);
  for (uintptr_t a = start; a < (uintptr_t)target + 0x70000000ull; a += gran) {
    void* p = VirtualAlloc((void*)a, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (p) return p;
  }
  return nullptr;
}

static bool PatchCallSite(uint8_t* callInsn, void* newTarget, void** oldTarget) {
  if (callInsn[0] != 0xE8) return false;
  uint8_t* next = callInsn + 5;
  *oldTarget = next + *(int32_t*)(callInsn + 1);
  uint8_t* stub = (uint8_t*)AllocNear(callInsn);
  if (!stub) return false;
  stub[0] = 0xFF; stub[1] = 0x25; *(int32_t*)(stub + 2) = 0; *(void**)(stub + 6) = newTarget;
  FlushInstructionCache(GetCurrentProcess(), stub, 14);
  int64_t rel = (int64_t)(stub - next);
  if (rel > INT32_MAX || rel < INT32_MIN) return false;
  DWORD old;
  if (!VirtualProtect(callInsn + 1, 4, PAGE_EXECUTE_READWRITE, &old)) return false;
  InterlockedExchange((volatile LONG*)(callInsn + 1), (LONG)rel);
  VirtualProtect(callInsn + 1, 4, old, &old);
  FlushInstructionCache(GetCurrentProcess(), callInsn, 5);
  return true;
}
bool PatchCall(uint8_t* callInsn, void* newTarget, void** oldTarget) { return PatchCallSite(callInsn, newTarget, oldTarget); }

// ---------------- eye cameras ----------------
// EYE_SETUP_CALL (exe+406AF8D): the loop calls the per-eye setup (this = view, out, source camera, eye 0 centre / 1 left / 2 right).
// VIEWDATA_IN_EYE (exe+406D197): inside it, the finished eye camera record goes into the view data. Both are call sites in
// .tls, not protected bodies. The wrapper of the inner one may replace the eye camera with one driven by the headset.
using EyeSetupFn = void*(__fastcall*)(void*, void*, void*, uint64_t);
using ViewDataFn = void*(__fastcall*)(void*, void*, void*);
using SetMatFn = void(__fastcall*)(void*, const float*);
using SetFloatFn = void(__fastcall*)(void*, float);
using SetVec2Fn = void(__fastcall*)(void*, const float*);
static EyeSetupFn g_origEyeSetup;
static ViewDataFn g_origViewData;
static SetMatFn g_camSetTransform;
static SetFloatFn g_camSetFov, g_camSetAspect;
static SetVec2Fn g_camSetOffset;
static thread_local int t_eye = -1;
static std::atomic<int> g_camLog{0};        // log the next n eye camera records
static std::atomic<float> g_worldScale{4.0f};  // game units per metre of head movement and eye distance (menu World size = 100 / this)
static std::atomic<int> g_backSign{-1};     // +1: row 2 of the camera matrix points back (OpenXR +Z); -1: it points forward (measured: camera at z -13 looks at the z 0 play plane with row 2 z +0.99)
static std::atomic<int> g_monoVFix{1}; static std::atomic<float> g_monoAspect{0};  // mono up/down view fix (lab monovfix n [aspect])
static std::atomic<int> g_fovHorizontal{1}; // the record's field of view is horizontal (1) or vertical (0); horizontal measured 2026-12-03 (object sizes vs a 90 x 90 view)
static std::atomic<float> g_depth{1.0f};    // stage mode: eye offsets x Depth (Ori VR's Depth)
static std::atomic<float> g_planeD{0.0f};   // stage mode: distance from the camera to the stage plane in game units (0 = where the view meets world z 0)
// The record's sideways projection offset is not a plain frustum shift in this engine: it moves near and far things
// by different amounts (measured 2026-12-04, buildid 26720422: tangents 1.5/0.5 moved a far object left and Rayman right).
// So the full 3D view never uses it (g_symX 1): each eye is drawn with equal left and right halves, turned by an angle
// the runtime is told. The up/down offset is a plain shift (measured: exactly 0.25 of the height for tangents 1.5/0.5).
static std::atomic<int> g_symX{1};
static std::atomic<int> g_offSignX{-1}, g_offSignY{-1};  // sign of the record's projection offset against (tanR - tanL) and (tanU - tanD)
static float g_fakeHead[3];                 // lab: added to both eyes' offsets (metres, x right, y up, z back)
static float g_lastPlaneD = 10.f;
static std::atomic<int> g_recenterHead{1};
static float g_headPose[2][7], g_headTan[2][4];
static bool g_headValid;
static std::mutex g_headLock;
static uint32_t g_headSeq;
static int64_t g_headTarget, g_headQpc;  // build 25: display time the head pose was predicted for, and when it was read
static thread_local uint32_t g_headSeqSeen;
static float g_origin[3], g_originYaw;

static void QRot(const float q[4], const float v[3], float out[3]) {
  // v' = q v q*
  float x = q[0], y = q[1], z = q[2], w = q[3];
  float tx = 2 * (y * v[2] - z * v[1]), ty = 2 * (z * v[0] - x * v[2]), tz = 2 * (x * v[1] - y * v[0]);
  out[0] = v[0] + w * tx + (y * tz - z * ty);
  out[1] = v[1] + w * ty + (z * tx - x * tz);
  out[2] = v[2] + w * tz + (x * ty - y * tx);
}

static std::atomic<float> g_hudDist{2.0f};  // metres: where the game's own HUD, menus and videos appear (0 = the headset's own eye views)
static float g_fakeTan[4];  // lab: left right up down tangents for both eyes (0 = the headset's own)
// Render size apart from the window. The engine takes its render size from GetWindowRect, called from its own code
// at exe+0x2CA4E4D when the window gets WM_WINDOWPOSCHANGED (probe 2026-12-04, buildid 26720422; WM_SIZE,
// GetClientRect and the WINDOWPOS size are not used). So the game's own calls see the window grown by the forced
// client size less the real one, and the game draws each eye at the forced size while the desktop window stays small.
using GetWindowRectFn = BOOL(WINAPI*)(HWND, LPRECT);
static GetWindowRectFn g_origGetWindowRect;
static std::atomic<int> g_clientW{0}, g_clientH{0};
static std::atomic<HWND> g_gameWnd{nullptr};
static BOOL WINAPI HookGetWindowRect(HWND h, LPRECT r) {
  BOOL ok = g_origGetWindowRect(h, r);
  if (ok && r && g_clientW > 0 && h == g_gameWnd.load() && g_base) {
    uintptr_t ra = (uintptr_t)_ReturnAddress();
    if (ra >= (uintptr_t)g_base && ra < (uintptr_t)g_base + g_imageSize) {
      RECT cr{}; GetClientRect(h, &cr);
      r->right += g_clientW - cr.right; r->bottom += g_clientH - cr.bottom;
    }
  }
  return ok;
}
// w x h: the size the game draws at (0 = its window's own). Takes effect at the game's next window size change.
static void ForceClientSize(HWND wnd, int w, int h) {
  static bool hooked;
  if (!hooked) {
    hooked = true;
    void* p = (void*)GetProcAddress(GetModuleHandleA("user32.dll"), "GetWindowRect");
    MH_CreateHook(p, (void*)&HookGetWindowRect, (void**)&g_origGetWindowRect);
    Log("RES GetWindowRect hook %s", MH_StatusToString(MH_EnableHook(p)));
  }
  g_gameWnd = wnd;
  g_clientW = w; g_clientH = h;
  Log("RES game draws at %dx%d (0 = its window's size)", w, h);
}

// GAMESET: the engine's graphics settings that cost the most, read from their globals (HOOK_MAP section 5).
static void LogGameSettings() {
  if (!g_base) return;
  auto I = [](uint32_t rva) { return RV(rva) ? *(int32_t*)(g_base + RV(rva)) : -999; };
  auto B = [](uint32_t rva) { return RV(rva) ? (int)*(uint8_t*)(g_base + RV(rva)) : -999; };
  Log("GAMESET upscaler quality %d mode %d (upscaler type not read: its global is not the one in the map) | framegen %d | ray reconstruction %d | reflection probes %d | AO %d | DOF %d | motion blur %d | chromatic aberration %d | bloom %d | vignette %d | vsync %d",
      I(0x8469A04), I(0x8469A08), I(0x8CAE4B8), B(0x8A81B81), I(0x8452850), B(0x848AFF9), B(0x8CA6899), B(0x8CA69C0), B(0x8455FC8), I(0x8455F90), B(0x8CA6B80), I(0x836223C));
}
// Phase 1 item 4: the VR-unfriendly effects off at VR start, by writing the engine setting globals (HOOK_MAP section 5).
// Players can turn motion blur back on in the game's menu. SSR: global not resolved. Film grain: not an engine setting.
static void EffectsOff() {
  if (!g_base || g_ver < 0) { Log("FX not changed: unknown game version"); return; }
  uint8_t* mb = (uint8_t*)(g_base + RV(0x8CA69C0)); uint8_t* ca = (uint8_t*)(g_base + RV(0x8455FC8));
  int32_t* bl = (int32_t*)(g_base + RV(0x8455F90)); uint8_t* ao = (uint8_t*)(g_base + RV(0x848AFF9));
  uint8_t* vg = (uint8_t*)(g_base + RV(0x8CA6B80)); uint8_t* dof = (uint8_t*)(g_base + RV(0x8CA6899));
  Log("FX vignette %d -> 0, depth of field %d -> 0, sharpening global reads %d / %.3f", *vg, *dof, *(int32_t*)(g_base + RV(0x8CA6750)), *(float*)(g_base + RV(0x8CA6750)));
  *vg = 0; *dof = 0;
  Log("FX VR-unfriendly effects off: motion blur %d -> 0, chromatic aberration %d -> 0, bloom %d -> 0, ambient occlusion %d -> 0 (SSR global not found, film grain not in this game)",
      *mb, *ca, *bl, *ao);
  *mb = 0; *ca = 0; *bl = 0; *ao = 0;
}
// Build 15: every engine setting's global (re\settings_globals.txt), logged once and then on change, so a RigA run
// shows exactly which graphics settings Steve has and RigB can be set to match.
#include "settings_table.inc"
static void LogAllSettings() {
  if (!g_base) return;
  constexpr int N = (int)(sizeof kSettings / sizeof kSettings[0]);
  static uint32_t last[N]; static bool have;
  std::string line; int changed = 0;
  for (int i = 0; i < N; i++) {
    const uint32_t rva = g_ver == 1 ? kSettings[i].rva2 : g_ver == 0 ? kSettings[i].rva : 0;
    if (!rva) continue;
    uint32_t v = *(uint32_t*)(g_base + rva);
    if (have && v == last[i]) continue;
    char b[160]; float f; memcpy(&f, &v, 4);
    snprintf(b, sizeof b, "%s%s=%u/%.3g", line.empty() ? "" : " | ", kSettings[i].name, v, f);
    if (have) { char o[64]; snprintf(o, sizeof o, " (was %u)", last[i]); strncat(b, o, sizeof b - strlen(b) - 1); }
    line += b; last[i] = v; changed++;
    if (line.size() > 900) { Log("SETALL %s", line.c_str()); line.clear(); }
  }
  if (!line.empty()) Log("SETALL %s", line.c_str());
  if (!have) Log("SETALL %d settings logged (value as dword / float; bytes show in the low 8 bits)", N);
  have = true; (void)changed;
}
static void LogGameSettingsIfChanged() {
  LogAllSettings();
  if (!g_base) return;
  static int32_t last[12]; static bool have;
  const uint32_t rv[12] = {0x8469A04, 0x8469A08, 0x8CAE4B8, 0x8A81B81, 0x8452850, 0x848AFF9, 0x8CA6899, 0x8CA69C0, 0x8455FC8, 0x8455F90, 0x8CA6B80, 0x836223C};
  const bool byte_[12] = {0, 0, 0, 1, 0, 1, 1, 1, 1, 0, 1, 0};
  int32_t now[12];
  for (int i = 0; i < 12; i++) { uint32_t r = RV(rv[i]); now[i] = !r ? -999 : byte_[i] ? *(uint8_t*)(g_base + r) : *(int32_t*)(g_base + r); }
  if (have && !memcmp(now, last, sizeof now)) return;
  bool first = !have; have = true; memcpy(last, now, sizeof now);
  if (!first) LogGameSettings();
}
static void HeadForFrame() {
  float np[2][7], nt[2][4];
  bool ok = XrLocateEyes(np, nt);
  if (ok) { int64_t tg, tq; XrLastLocate(&tg, &tq); std::lock_guard<std::mutex> hl(g_headLock); memcpy(g_headPose, np, sizeof np); memcpy(g_headTan, nt, sizeof nt); ++g_headSeq; g_headTarget = tg; g_headQpc = tq; }
  g_headValid = ok;
  if (!g_headValid) return;
  if (g_fakeTan[0] > 0) for (int e = 0; e < 2; e++) {  // the right eye gets the left eye's view mirrored, as in real headsets
    g_headTan[e][0] = g_fakeTan[e ? 1 : 0]; g_headTan[e][1] = g_fakeTan[e ? 0 : 1]; g_headTan[e][2] = g_fakeTan[2]; g_headTan[e][3] = g_fakeTan[3];
  }
  static bool told;
  if (!told) {
    told = true;
    for (int e = 0; e < 2; e++)
      Log("CAM headset eye %d tangents left %.3f right %.3f up %.3f down %.3f (%.1f x %.1f deg) orientation %.3f %.3f %.3f %.3f position %.3f %.3f %.3f", e,
          g_headTan[e][0], g_headTan[e][1], g_headTan[e][2], g_headTan[e][3],
          (atanf(g_headTan[e][0]) + atanf(g_headTan[e][1])) * 57.2958f, (atanf(g_headTan[e][2]) + atanf(g_headTan[e][3])) * 57.2958f,
          g_headPose[e][0], g_headPose[e][1], g_headPose[e][2], g_headPose[e][3], g_headPose[e][4], g_headPose[e][5], g_headPose[e][6]);
  }
  static int seenRecenter = -1;
  int rc = XrRecenterCount();
  if (rc != seenRecenter) { seenRecenter = rc; g_recenterHead = 1; }
  if (g_recenterHead.load()) g_camLockGrab = 1;
  if (g_recenterHead.exchange(0)) {
    for (int i = 0; i < 3; i++) g_origin[i] = (g_headPose[0][4 + i] + g_headPose[1][4 + i]) * 0.5f;
    float f[3], fw[3] = {0, 0, -1}; QRot(g_headPose[0], fw, f);
    g_originYaw = atan2f(-f[0], -f[2]);
    Log("CAM head origin %.3f %.3f %.3f yaw %.1f deg", g_origin[0], g_origin[1], g_origin[2], g_originYaw * 57.2958f);
  }
}

static void LogRecord(const char* tag, int eye, const uint8_t* r) {
  const float* m = (const float*)r;
  Log("CAM %s eye %d row0 %.3f %.3f %.3f %.3f | row1 %.3f %.3f %.3f %.3f | row2 %.3f %.3f %.3f %.3f | pos %.3f %.3f %.3f | near %.3f far %.1f fov %.4f aspect %.4f offset %.4f %.4f",
      tag, eye, m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14],
      *(float*)(r + 0xF8), *(float*)(r + 0xFC), *(float*)(r + 0x100), *(float*)(r + 0x104), *(float*)(r + 0x108), *(float*)(r + 0x10C));
  const float* p = (const float*)(r + 0x80);  // third matrix (projection?) as last built: its diagonal gives the drawn view
  Log("CAM %s eye %d m80 diag %.4f %.4f %.4f %.4f | [2] %.4f %.4f | [8] %.4f %.4f %.4f %.4f", tag, eye, p[0], p[5], p[10], p[15], p[2], p[6], p[8], p[9], p[10], p[11]);
}

// Lab pose-lag test (posetest d mode): extra world yaw on the head, +d (mode 1), -d (mode 2) or alternating each game
// frame (mode 3). Each eye picture is then compared with the pose the runtime was told for it.
static std::atomic<float> g_poseTestDeg{0};
static std::atomic<int> g_poseTestMode{0}, g_poseTestLog{0};
static std::atomic<int> g_drawnSign{0};

// Lab, Steve 2026-12-05 "the world weaves and flows": camtrace n logs the game camera for n frames (position, axes,
// logic steps, interpolation); camlock 1 keeps the game camera's rotation fixed (taken when turned on or at recenter),
// so only its position follows Rayman and the world can no longer turn around you.
static float g_lockR[3], g_lockU[3], g_lockB[3];
static std::atomic<int> g_ovCalls{0}; static std::atomic<uint32_t> g_ovFrame{0}; static std::atomic<uint32_t> g_ovTid{0};
static void OverrideEye(int eye, uint8_t* rec) {
  int srcEye = eye;  // the engine's own eye: 0 is the centre (mono), 1 and 2 carry the engine's sideways offset
  if (eye == 0 && AltMode()) eye = AltPickEye();  // alternate eye: the one view is the left eye on one tick, the right on the next
  int v = eye - 1;  // OpenXR view 0 = left = engine eye 1
  if (v < 0 || v > 1 || !g_headValid) return;
  // One head pose per camera pair, copied under the lock: the frame hook writes the pose on the game thread while the
  // cameras run on the render thread, so reading the globals directly could tear a pose or mix two frames' poses.
  static thread_local float hp[2][7], ht[2][4]; static thread_local int64_t hTarget, hQpc; static thread_local uint32_t hSeq;
  if (v == 0 || !g_headSeqSeen || srcEye == 0) { std::lock_guard<std::mutex> hl(g_headLock); memcpy(hp, g_headPose, sizeof hp); memcpy(ht, g_headTan, sizeof ht); g_headSeqSeen = g_headSeq; hTarget = g_headTarget; hQpc = g_headQpc; hSeq = g_headSeq; }
  if (v == 1) { g_ovCalls++; g_ovFrame = g_gameFrameNo.load(); g_ovTid = GetCurrentThreadId(); }
  if (g_orderLog > 0) Log("ORDER camera eye %d, game frame %u, thread %u", v, g_gameFrameNo.load(), GetCurrentThreadId());
  const float* m = (const float*)rec;
  float R[3] = {m[0], m[1], m[2]}, U[3] = {m[4], m[5], m[6]}, B[3] = {m[8] * g_backSign, m[9] * g_backSign, m[10] * g_backSign};
  // Centre of the engine's two eyes = the game camera: undo the engine's own sideways eye offset.
  float half = (srcEye == 1 ? 1.f : srcEye == 2 ? -1.f : 0.f) * (g_eyeDist ? *g_eyeDist : 0.f) * 0.5f;
  float C[3] = {m[12] + R[0] * half, m[13] + R[1] * half, m[14] + R[2] * half};
  if (v == 0 && g_camTrace > 0) {
    g_camTrace--;
    LARGE_INTEGER tq; QueryPerformanceCounter(&tq);
    uint8_t* fw = g_fwSingleton ? *g_fwSingleton : nullptr;
    Log("CAMTRACE t %.3f frame %u steps %d interp %.3f | C %.4f %.4f %.4f | R %.5f %.5f %.5f | U %.5f %.5f %.5f | B %.5f %.5f %.5f",
        tq.QuadPart * 1000.0 / g_qpf.QuadPart, g_gameFrameNo.load(), fw ? *(int*)(fw + 0xC0) : -1, fw ? *(float*)(fw + 0xD8) : -1.f,
        C[0], C[1], C[2], R[0], R[1], R[2], U[0], U[1], U[2], B[0], B[1], B[2]);
  }
  if (g_camLock) {
    if (g_camLockGrab.exchange(0)) { memcpy(g_lockR, R, sizeof R); memcpy(g_lockU, U, sizeof U); memcpy(g_lockB, B, sizeof B); Log("CAM rotation locked"); }
    memcpy(R, g_lockR, sizeof R); memcpy(U, g_lockU, sizeof U); memcpy(B, g_lockB, sizeof B);
  }
  // Head pose relative to the recentred origin, yaw removed.
  float cy = cosf(-g_originYaw), sy = sinf(-g_originYaw);
  float d[3] = {hp[v][4] - g_origin[0], hp[v][5] - g_origin[1], hp[v][6] - g_origin[2]};
  float p[3] = {cy * d[0] + sy * d[2] + g_fakeHead[0], d[1] + g_fakeHead[1], -sy * d[0] + cy * d[2] + g_fakeHead[2]};  // fakehead: lab only
  float qy[4] = {0, sinf(-g_originYaw / 2), 0, cosf(-g_originYaw / 2)};
  float qtest[4];
  const float* q = hp[v];
  if (g_poseTestMode) {
    int md = g_poseTestMode, pitch = md >= 4;  // 4, 5, 6: as 1, 2, 3 but pitch (about the head's right axis)
    if (pitch) md -= 3;
    int sgn = md == 1 ? 1 : md == 2 ? -1 : ((g_gameFrameNo.load() & 1) ? 1 : -1);
    float h = sgn * g_poseTestDeg * 0.0087266f;  // half angle in radians
    float qa[4] = {0, sinf(h), 0, cosf(h)};      // world yaw first: qa * q
    if (pitch) {                                 // q * rotX: pitch in the head's own frame
      float qx[4] = {sinf(h), 0, 0, cosf(h)};
      qa[0] = q[3] * qx[0] + q[0] * qx[3] + q[1] * qx[2] - q[2] * qx[1];
      qa[1] = q[3] * qx[1] - q[0] * qx[2] + q[1] * qx[3] + q[2] * qx[0];
      qa[2] = q[3] * qx[2] + q[0] * qx[1] - q[1] * qx[0] + q[2] * qx[3];
      qa[3] = q[3] * qx[3] - q[0] * qx[0] - q[1] * qx[1] - q[2] * qx[2];
      for (int i = 0; i < 4; i++) qtest[i] = qa[i];
      q = qtest; qa[0] = qa[1] = qa[2] = 0; qa[3] = 1;  // the product below then leaves it as is
    }
    float qq[4] = {q[0], q[1], q[2], q[3]}; q = qq;
    qtest[0] = qa[3] * q[0] + qa[0] * q[3] + qa[1] * q[2] - qa[2] * q[1];
    qtest[1] = qa[3] * q[1] - qa[0] * q[2] + qa[1] * q[3] + qa[2] * q[0];
    qtest[2] = qa[3] * q[2] + qa[0] * q[1] - qa[1] * q[0] + qa[2] * q[3];
    qtest[3] = qa[3] * q[3] - qa[0] * q[0] - qa[1] * q[1] - qa[2] * q[2];
    q = qtest;
    if (v == 1) g_drawnSign = sgn;
  }
  // q' = qy * q
  float qr[4] = {qy[3] * q[0] + qy[0] * q[3] + qy[1] * q[2] - qy[2] * q[1],
                 qy[3] * q[1] - qy[0] * q[2] + qy[1] * q[3] + qy[2] * q[0],
                 qy[3] * q[2] + qy[0] * q[1] - qy[1] * q[0] + qy[2] * q[3],
                 qy[3] * q[3] - qy[0] * q[0] - qy[1] * q[1] - qy[2] * q[2]};
  // The views: HUD convergence (see below) and, with g_symX, equal left and right halves plus a turn about the eye's up axis.
  float t[4], turn = 0;
  {
    float ipd = 0;
    for (int i = 4; i < 7; i++) { float dd = hp[1][i] - hp[0][i]; ipd += dd * dd; }
    ipd = sqrtf(ipd);
    float hc = g_hudDist > 0.1f ? (ipd * 0.5f) / g_hudDist : 0.f;
    if (g_symX) {
      // Each eye turned inward by atan(hc), so the pixels the game puts at the same place in both eyes (HUD, menus,
      // videos) meet at HUD distance. Half width H covers the headset's own view of either eye after the turn.
      float a = atanf(hc), H = 0;
      for (int e = 0; e < 2; e++) {
        float ae = e == 0 ? a : -a;  // left eye turned right
        H = std::max(H, std::max(atanf(ht[e][0]) + ae, atanf(ht[e][1]) - ae));
      }
      t[0] = t[1] = tanf(H);
      turn = v == 0 ? -a : a;  // rotation about up (+ turns left): left eye turns right
    } else {
      float cE = v == 0 ? hc : -hc;
      float T = 0;
      for (int e = 0; e < 2; e++) {
        float ce = e == 0 ? hc : -hc;
        T = std::max(T, std::max(ht[e][0] + ce, ht[e][1] - ce));
      }
      t[0] = T - cE; t[1] = T + cE;
    }
    t[2] = std::max(ht[0][2], ht[1][2]); t[3] = std::max(ht[0][3], ht[1][3]);
  }
  // The eye's orientation with the turn applied in its own frame: qe = q * rotY(turn).
  float qt[4] = {0, sinf(turn / 2), 0, cosf(turn / 2)};
  float qe[4] = {q[3] * qt[0] + q[0] * qt[3] + q[1] * qt[2] - q[2] * qt[1],
                 q[3] * qt[1] - q[0] * qt[2] + q[1] * qt[3] + q[2] * qt[0],
                 q[3] * qt[2] + q[0] * qt[1] - q[1] * qt[0] + q[2] * qt[3],
                 q[3] * qt[3] - q[0] * qt[0] - q[1] * qt[1] - q[2] * qt[2]};
  float qr2[4] = {qy[3] * qe[0] + qy[0] * qe[3] + qy[1] * qe[2] - qy[2] * qe[1],
                  qy[3] * qe[1] - qy[0] * qe[2] + qy[1] * qe[3] + qy[2] * qe[0],
                  qy[3] * qe[2] + qy[0] * qe[1] - qy[1] * qe[0] + qy[2] * qe[3],
                  qy[3] * qe[3] - qy[0] * qe[0] - qy[1] * qe[1] - qy[2] * qe[2]};
  for (int i = 0; i < 4; i++) qr[i] = qr2[i];
  float ax[3][3]; const float unit[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  for (int i = 0; i < 3; i++) QRot(qr, unit[i], ax[i]);
  alignas(16) float out[16] = {};
  float k = g_worldScale;
  for (int c = 0; c < 3; c++) {
    out[0 + c] = ax[0][0] * R[c] + ax[0][1] * U[c] + ax[0][2] * B[c];
    out[4 + c] = ax[1][0] * R[c] + ax[1][1] * U[c] + ax[1][2] * B[c];
    float back = ax[2][0] * R[c] + ax[2][1] * U[c] + ax[2][2] * B[c];
    out[8 + c] = back * g_backSign;
    out[12 + c] = C[c] + k * (p[0] * R[c] + p[1] * U[c] + p[2] * B[c]);
  }
  out[3] = m[3]; out[7] = m[7]; out[11] = m[11]; out[15] = m[15];
  // Rebuilt Stereo step 3: both eyes' cameras for this tick, the one drawn and the one that will be rebuilt, from the same
  // head pose and game camera (pose test and fake head left out: lab only). The drawn eye's own result is checked
  // against `out` (RBCAM self check) and, in native stereo, the other eye's against its real camera on its own call.
  float cams[2][16], opose[7] = {};
  for (int vv = 0; vv < 2; vv++) {
    float dv[3] = {hp[vv][4] - g_origin[0], hp[vv][5] - g_origin[1], hp[vv][6] - g_origin[2]};
    float pv[3] = {cy * dv[0] + sy * dv[2], dv[1], -sy * dv[0] + cy * dv[2]};
    float tv = 0;
    if (g_symX) { float ipd = 0; for (int i = 4; i < 7; i++) { float dd = hp[1][i] - hp[0][i]; ipd += dd * dd; } ipd = sqrtf(ipd);
      float a = atanf(g_hudDist > 0.1f ? (ipd * 0.5f) / g_hudDist : 0.f); tv = vv == 0 ? -a : a; }
    const float* qv = hp[vv];
    float qtv[4] = {0, sinf(tv / 2), 0, cosf(tv / 2)};
    float qev[4] = {qv[3] * qtv[0] + qv[0] * qtv[3] + qv[1] * qtv[2] - qv[2] * qtv[1], qv[3] * qtv[1] - qv[0] * qtv[2] + qv[1] * qtv[3] + qv[2] * qtv[0],
                    qv[3] * qtv[2] + qv[0] * qtv[1] - qv[1] * qtv[0] + qv[2] * qtv[3], qv[3] * qtv[3] - qv[0] * qtv[0] - qv[1] * qtv[1] - qv[2] * qtv[2]};
    float qrv[4] = {qy[3] * qev[0] + qy[0] * qev[3] + qy[1] * qev[2] - qy[2] * qev[1], qy[3] * qev[1] - qy[0] * qev[2] + qy[1] * qev[3] + qy[2] * qev[0],
                    qy[3] * qev[2] + qy[0] * qev[1] - qy[1] * qev[0] + qy[2] * qev[3], qy[3] * qev[3] - qy[0] * qev[0] - qy[1] * qev[1] - qy[2] * qev[2]};
    float axv[3][3]; for (int i = 0; i < 3; i++) QRot(qrv, unit[i], axv[i]);
    for (int c = 0; c < 3; c++) {
      cams[vv][0 + c] = axv[0][0] * R[c] + axv[0][1] * U[c] + axv[0][2] * B[c];
      cams[vv][4 + c] = axv[1][0] * R[c] + axv[1][1] * U[c] + axv[1][2] * B[c];
      cams[vv][8 + c] = (axv[2][0] * R[c] + axv[2][1] * U[c] + axv[2][2] * B[c]) * g_backSign;
      cams[vv][12 + c] = C[c] + k * (pv[0] * R[c] + pv[1] * U[c] + pv[2] * B[c]);
    }
    cams[vv][3] = m[3]; cams[vv][7] = m[7]; cams[vv][11] = m[11]; cams[vv][15] = m[15];
    if (vv != v) { opose[0] = qev[0]; opose[1] = qev[1]; opose[2] = qev[2]; opose[3] = qev[3]; opose[4] = hp[vv][4]; opose[5] = hp[vv][5]; opose[6] = hp[vv][6]; }
  }
  RbNoteCams(v, out, cams);
  g_camSetTransform(rec, out);
  // The game draws its HUD, menus and videos at the same pixels in both eyes, so the views above put those pixels
  // at HUD distance (build 3 on the Pimax had them crossed). The world is drawn for exactly these views and the
  // runtime is told them, so it stays right.
  float fov = g_fovHorizontal ? 2 * atanf((t[0] + t[1]) / 2) : 2 * atanf((t[2] + t[3]) / 2);
  if (*(float*)(rec + 0x100) > 3.2f) fov *= 57.29578f;  // the record keeps degrees
  g_camSetFov(rec, fov);
  g_camSetAspect(rec, (t[0] + t[1]) / (t[2] + t[3]));
  alignas(16) float off[4] = {g_symX ? 0.f : g_offSignX * (t[1] - t[0]) / (t[0] + t[1]), g_offSignY * (t[2] - t[3]) / (t[2] + t[3]), 0, 0};  // signs measured in stage mode
  g_camSetOffset(rec, off);
  // 2026-12-10 (RE_NOTES "Engine stereo vs plain mono"): with the engine in mono (Rebuilt Stereo, alternate eye) it
  // ignores the record's up/down view and draws it from the sideways one at the picture's own shape, so the picture
  // was about 13 % narrower up/down than the headset was told (the world bent when tilting). Tell the headset the view
  // that is really drawn: symmetric up/down, sideways half / (eye width / eye height).
  if (srcEye == 0 && g_monoVFix.load()) {
    int ew = 0, eh = 0, ef = 0;
    if (CaptureEyeInfo(&ew, &eh, &ef) && eh > 0) {
      float a = g_monoAspect.load() > 0 ? g_monoAspect.load() : (float)ew / (float)eh;
      t[2] = t[3] = (t[0] + t[1]) * 0.5f / a;
    }
  }
  float drawn[7] = {qe[0], qe[1], qe[2], qe[3], hp[v][4], hp[v][5], hp[v][6]};
  if (!g_pairMode) { XrSetDrawnView(v, drawn, t); return; }
  std::lock_guard<std::mutex> pl(g_pairLock);
  memcpy(g_pairPending.pose[v], drawn, sizeof drawn); memcpy(g_pairPending.tan[v], t, sizeof t);
  memcpy(g_pairPending.cam, cams, sizeof cams); memcpy(g_pairPending.opose, opose, sizeof opose);
  g_pairPending.target = hTarget; g_pairPending.qpc = hQpc; g_pairPending.headSeq = hSeq;
  if (srcEye == 0) { g_pairPending.eye = eye; uint32_t q = g_camSeq.load() + 1; g_pairRing[q & 15] = g_pairPending; g_camSeq = q; }  // one eye a tick
  else if (v == 1) { g_pairPending.eye = 0; g_pairPending.testSign = g_drawnSign; uint32_t q = g_camSeq.load() + 1; g_pairRing[q & 15] = g_pairPending; g_camSeq = q; }
}


// Stage mode (camvr 2): the game's own view through a fixed window, as in Ori VR. The window is the slice of the
// game's frustum at the play plane (distance d), shown in the room as the stage quad. Each eye looks through that
// window from the game camera plus its head offset (metres x game units per metre of stage x Depth): off-axis.
// Rotation stays the game's, the plane stays put, aspect stays the game's, so the game's 16:9 view is kept.
static void StageEye(int eye, uint8_t* rec) {
  int v = eye - 1;
  if (v < 0 || v > 1 || !g_headValid) return;
  const float* m = (const float*)rec;
  float R[3] = {m[0], m[1], m[2]}, U[3] = {m[4], m[5], m[6]};
  float F[3] = {-m[8] * g_backSign, -m[9] * g_backSign, -m[10] * g_backSign};
  float half = (eye == 1 ? 1.f : -1.f) * (g_eyeDist ? *g_eyeDist : 0.f) * 0.5f;
  float C[3] = {m[12] + R[0] * half, m[13] + R[1] * half, m[14] + R[2] * half};
  float d = g_planeD;
  if (d <= 0) {
    if (F[2] > 0.2f || F[2] < -0.2f) { float t = -C[2] / F[2]; if (t > 0.5f && t < 1000.f) g_lastPlaneD = t; }
    d = g_lastPlaneD;
  }
  float fov = *(float*)(rec + 0x100);
  bool deg = fov > 3.2f;
  if (deg) fov /= 57.29578f;
  float a = *(float*)(rec + 0x104);
  if (a < 0.1f) a = 16.f / 9.f;
  float W = 2 * d * tanf(fov / 2), H = W / a;
  float k = W / XrScreenWidth() * g_depth;
  // Eye offset from the recentred head, yaw removed: x right, y up, z back (metres).
  float cy = cosf(-g_originYaw), sy = sinf(-g_originYaw);
  float dd[3] = {g_headPose[v][4] - g_origin[0], g_headPose[v][5] - g_origin[1], g_headPose[v][6] - g_origin[2]};
  float p[3] = {cy * dd[0] + sy * dd[2] + g_fakeHead[0], dd[1] + g_fakeHead[1], -sy * dd[0] + cy * dd[2] + g_fakeHead[2]};
  float g[3] = {k * p[0], k * p[1], k * p[2]};
  float Dz = d + g[2];
  if (Dz < 0.05f * d) Dz = 0.05f * d;
  float tL = (W / 2 + g[0]) / Dz, tR = (W / 2 - g[0]) / Dz, tU = (H / 2 - g[1]) / Dz, tD = (H / 2 + g[1]) / Dz;
  alignas(16) float out[16];
  for (int i = 0; i < 16; i++) out[i] = m[i];
  for (int c = 0; c < 3; c++) out[12 + c] = C[c] + g[0] * R[c] + g[1] * U[c] - g[2] * F[c];
  g_camSetTransform(rec, out);
  float nf = 2 * atanf((tL + tR) / 2);
  g_camSetFov(rec, deg ? nf * 57.29578f : nf);
  g_camSetAspect(rec, (tL + tR) / (tU + tD));
  alignas(16) float off[4] = {g_offSignX * (tR - tL) / (tL + tR), g_offSignY * (tU - tD) / (tU + tD), 0, 0};
  g_camSetOffset(rec, off);
}


// ---------------- eye shape (HOOK_MAP section 9) ----------------
// The game fits its picture into the window with an aspect preset on the viewport controller (+0xC: 0 Free Aspect,
// 1 16:9). With 16:9 a headset-shaped eye gets black bars. GCLIENT_UPDATEVIEW_CALL (exe+4392C49, a call site in .tls)
// runs every frame with rdx = render callback, r8 = camera: the probe reads the chain there, and freeaspect writes 0
// (the game's own menu does the same through VIEWPORT_ASPECT_SET). The old value goes back on freeaspect 0 and at exit.
using UpdViewFn = uint64_t(__fastcall*)(void*, void*, void*, void*);
static UpdViewFn g_origUpdView;
using AspApplyFn = void(__fastcall*)(void*);
static AspApplyFn g_aspApply;
static uint8_t* g_ctrlVtbl;
static std::atomic<int> g_freeAspect{0}, g_aspProbe{0}, g_aspApplyReq{0};
static std::atomic<void*> g_aspCtrl{nullptr};
static int g_aspOld = -1;
static bool PtrOk(const void* p, size_t n) {
  MEMORY_BASIC_INFORMATION mbi{};
  if (!p || !VirtualQuery(p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
  return (const uint8_t*)p + n <= (const uint8_t*)mbi.BaseAddress + mbi.RegionSize;
}
static void* AspCtrl(void* cb) {
  uint8_t* rv = PtrOk((uint8_t*)cb + 0x88, 8) ? *(uint8_t**)((uint8_t*)cb + 0x88) : nullptr;
  uint8_t* ctrl = rv && PtrOk(rv + 0x138, 8) ? *(uint8_t**)(rv + 0x138) : nullptr;
  if (!ctrl || !PtrOk(ctrl, 0x50) || *(uint8_t**)ctrl != g_ctrlVtbl) return nullptr;
  return ctrl;
}
// Depth of field set by the level (Env_DepthOfFieldEnabled), which the game's DOF option (0x8CA6899) does not stop
// (Steve's RigA snapshot 2026-12-06 11:01, bokeh blur in the hub). Gfx_PostEffectDepthOfField::Render (exe+3BC0F10,
// string anchor) returns at once when byte this+0x571 is not 1; at its only call (exe+3BBFCA7) we clear that byte, the
// state the engine itself uses for "no DOF". Plain game code, call-site patch.
// Lab probe: Gfx_DLSS::Upscale (exe+3933BB0, vtable exe+6062CD8 slot 13, plain code): who calls it, how often.
// In VR (Stereo3D mode 4) Streamline gets no calls at all (2026-12-06 11:47), so this finds the caller that skips it.
using DlssUpFn = uint64_t(__fastcall*)(void*, void*, void*, void*);
static DlssUpFn g_origDlssUp;
static std::atomic<int> g_dlssUpN{0}, g_upLog{0}, g_dlssEyes{40};  // build 13: DLSS per eye on by default  // g_dlssEyes: Streamline viewport id for the right eye (0 = off)
static std::atomic<uintptr_t> g_dlssUpRet{0};
static std::atomic<uint64_t> g_dlssEyesOkTick{0};  // last time the second eye's DLSS upscale succeeded
static uint64_t __fastcall DlssUpHook(void* a, void* b, void* c, void* d) {
  g_dlssUpN++; g_dlssUpRet = (uintptr_t)_ReturnAddress();
  // Which eye: the slot's current view (as exe+3933C9B..: thread-local frame index byte +0x1B1, slot+0xFCC4, slot+0xFCB0),
  // then the view's eye index at +0x4B5E0.
  int eye = -1;
  uint8_t* slot = (uint8_t*)b;
  if (slot) {
    uint32_t tlsIdx = *(uint32_t*)(g_base + RV(0x8D65780));
    uint8_t* t = ((uint8_t**)__readgsqword(0x58))[tlsIdx];
    if (t) { uint32_t vi = *(uint32_t*)(slot + 0xFCC4 + 4 * t[0x1B1]); uint8_t* views = *(uint8_t**)(slot + 0xFCB0); if (views) eye = *(int*)(views + (uint64_t)vi * 0x4B6D0 + 0x4B5E0); }
  }
  if (eye == 0 && AltMode() && g_vrOn) eye = AltDrawEye();  // one view a tick: DLSS keeps one history per eye (viewport 8 left, 40 right)
  uint64_t r;
  static uint64_t s_state28[3]; static bool s_have28[3]; static uint8_t s_rect[3][16];
  if (g_upLog.load() > 0) { uint8_t* cache = *(uint8_t**)((uint8_t*)a + 0x20); Log("DLSSUP before eye %d frame %u last %u", eye, *(uint32_t*)(g_base + RV(0x86E09E8)), *(uint32_t*)(cache + 0x250)); }
  if ((eye == 1 || eye == 2) && g_dlssEyes.load()) {
    // Both eyes: the guard's "last frame" (cache+0x250) is set to the previous count when this eye was upscaled within
    // the last few counts, so neither eye's history is reset (the counter moves more than once a frame in VR, which
    // reset the left eye every frame: SLSTAT reset 112 of 112, 16:50).
    static uint32_t s_last[3];
    uint8_t* cache = *(uint8_t**)((uint8_t*)a + 0x20);
    uint32_t frame = *(uint32_t*)(g_base + RV(0x86E09E8));
    uint32_t gap = frame - s_last[eye];
    if (s_last[eye] && gap >= 1 && gap <= 4) *(uint32_t*)(cache + 0x250) = frame - 1;
    else if (eye == 2) *(uint32_t*)(cache + 0x250) = frame - 2;  // let it through, with a reset (first frame or after a pause)
    s_last[eye] = frame;
    // Per-eye state at this+0x28: the left eye's call leaves a value there, the right eye's call leaves 0, and the
    // next left eye then resets its history (SLSTAT 17:15: reset on vp 8 every frame). Each eye gets its own copy back.
    if (s_have28[eye]) *(uint64_t*)((uint8_t*)a + 0x28) = s_state28[eye];
    // And the cache's last output rect (cache+0x234..0x243, compared at exe+3933F56 to decide a reset).
    if (s_have28[eye]) memcpy(cache + 0x234, s_rect[eye], 16);
    if (g_upLog.load() > 0) { const int* rc = (const int*)(cache + 0x234); Log("DLSSUP eye %d cache rect %d %d %d %d", eye, rc[0], rc[1], rc[2], rc[3]); }
  }
  if (eye == 2 && g_dlssEyes.load()) {  // the view index reads 1 at the left eye's call and 2 at the right eye's (log 16:20)
    // Right eye: the game's once-a-frame guard (cache+0x250 == frame counter exe+86E09E8) would refuse it and mark DLSS
    // failed. Let it through as "the next frame" (no history reset) and give it its own Streamline viewport, so DLSS
    // keeps a separate history for each eye.
    uint8_t* cache = *(uint8_t**)((uint8_t*)a + 0x20);
    uint32_t frame = *(uint32_t*)(g_base + RV(0x86E09E8));
    uint32_t oldId = *(uint32_t*)(slot + 0x20);
    *(uint32_t*)(slot + 0x20) = (uint32_t)g_dlssEyes.load();
    {
      static uint32_t s_optFrame = 0; static int s_optRc = -99;
      int rc = SlSetOptionsFor((uint32_t)g_dlssEyes.load(), cache + 0x88, *(void**)(g_base + RV(0x8AA2738)));  // game's slDLSSSetOptions pointer; options at cache+0x88 (exe+3934266)
      if (rc != s_optRc || frame - s_optFrame > 600) { Log("DLSSEYE right eye options for viewport %d: %d", g_dlssEyes.load(), rc); s_optRc = rc; s_optFrame = frame; }
    }
    SlViewportOverride((uint32_t)g_dlssEyes.load());
    RbSlEye(eye);
    r = g_origDlssUp(a, b, c, d);
    RbSlEye(0);
    SlViewportOverride(0);
    *(uint32_t*)(slot + 0x20) = oldId;
  } else { RbSlEye(eye); r = g_origDlssUp(a, b, c, d); RbSlEye(0); }
  if (eye == 2 && r && g_dlssEyes.load()) g_dlssEyesOkTick = GetTickCount64();
  if ((eye == 1 || eye == 2) && g_dlssEyes.load()) { s_state28[eye] = *(uint64_t*)((uint8_t*)a + 0x28); memcpy(s_rect[eye], *(uint8_t**)((uint8_t*)a + 0x20) + 0x234, 16); s_have28[eye] = true; }
  if (g_upLog.load() > 0) { g_upLog--; uint8_t* cache = *(uint8_t**)((uint8_t*)a + 0x20);
    Log("DLSSUP upscale eye %d frame %u last %u this+0x28 %llu -> %llu", eye, *(uint32_t*)(g_base + RV(0x86E09E8)), *(uint32_t*)(cache + 0x250), *(unsigned long long*)((uint8_t*)a + 0x28), (unsigned long long)r); }
  return r;
}
// Lab probe (build 13 dev): exe+3933150 (plain code, one caller exe+406C9AA) decides whether a view gets the slot's
// Gfx_DLSS object as its upscaler (view+0x33570). Logs calls, results and the view's index at +0x4B5E0.
// g_dlssForce 1 overrides a false result (lab only).
using DlssViewFn = bool(__fastcall*)(void*, uint8_t*);
static DlssViewFn g_origDlssView;
static std::atomic<int> g_dlssViewN{0}, g_dlssViewTrue{0}, g_dlssViewLog{0}, g_dlssForce{0};
// slDLSSGetOptimalSettings, called through the game's function pointer exe+8AA26A8 (Streamline, not game code).
// Swapped in the pointer (data) to log what DLSS answers: optimal, min and max render size for the output size.
using OptFn = int(__cdecl*)(const uint8_t*, uint8_t*);
static OptFn g_origOpt;
static std::atomic<int> g_optLog{0};
// Build 14: DLSS's optimal render width over output width per mode, learned here, used for the game's Dynamic mode.
static std::atomic<float> g_optRatio[8];
static std::atomic<int> g_optMode{0}, g_reqMode{0};  // last mode DLSS was asked about / mode the game's options ask for
static int __cdecl OptHook(const uint8_t* o, uint8_t* r) {
  int rc = g_origOpt(o, r);
  { const uint32_t* a = (const uint32_t*)(o + 32); const uint32_t* b = (const uint32_t*)(r + 32);
    if (rc == 0 && a[0] < 8 && a[1] > 0 && b[0] > 0) { g_optRatio[a[0]] = (float)b[0] / (float)a[1]; g_optMode = (int)a[0]; } }
  if (g_optLog.load() > 0) { g_optLog--; const uint32_t* a = (const uint32_t*)(o + 32); const uint32_t* b = (const uint32_t*)(r + 32);
    Log("DLSSOPT mode %u output %ux%u -> rc %d optimal %ux%u min %ux%u max %ux%u", a[0], a[1], a[2], rc, b[0], b[1], b[3], b[4], b[5], b[6]); }
  return rc;
}
static bool __fastcall DlssViewHook(void* dlss, uint8_t* view) {
  { void** pp = (void**)(g_base + RV(0x8AA26A8)); void* cur = *pp;
    if (cur && cur != (void*)&OptHook) { g_origOpt = (OptFn)cur; *pp = (void*)&OptHook; Log("DLSSOPT pointer exe+8AA26A8 %p swapped for the probe", cur); } }
  bool r = g_origDlssView(dlss, view);
  g_dlssViewN++; if (r) g_dlssViewTrue++;
  if (g_dlssViewLog.load() > 0 && view) {
    g_dlssViewLog--;
    int idx = *(int*)(view + 0x4B5E0);
    uint8_t* blk = view + (int64_t)idx * 0x7570 + 0x35590;  // as exe+3933178..
    int* rr = (int*)(blk + 0x284);                           // render rect: left, top, right, bottom
    using GetFn = uint8_t*(__fastcall*)(uint8_t*);
    uint8_t* o = ((GetFn)(g_base + RV(0x3BCCD30)))(blk);         // output owner: rect at +0x264
    int* orc = o ? (int*)(o + 0x264) : nullptr;
    Log("DLSSVIEW view %p index %d result %d | render %d,%d..%d,%d (%dx%d) | output %d,%d..%d,%d (%dx%d)", view, idx, (int)r,
        rr[0], rr[1], rr[2], rr[3], rr[2] - rr[0], rr[3] - rr[1], orc ? orc[0] : 0, orc ? orc[1] : 0, orc ? orc[2] : 0, orc ? orc[3] : 0, orc ? orc[2] - orc[0] : 0, orc ? orc[3] - orc[1] : 0);
  }
  // Build 14: a false answer is logged (6 per false stretch, then every 600) with the rects, so a failure on RigA says why.
  { static std::atomic<int> s_falseN{0};
    if (r) s_falseN = 0;
    else if (view) { int n = s_falseN++; if (n < 6 || n % 600 == 0) {
      int idx = *(int*)(view + 0x4B5E0); uint8_t* blk = view + (int64_t)idx * 0x7570 + 0x35590; int* rr = (int*)(blk + 0x284);
      using GetFn = uint8_t*(__fastcall*)(uint8_t*); uint8_t* o = ((GetFn)(g_base + RV(0x3BCCD30)))(blk); int* orc = o ? (int*)(o + 0x264) : nullptr;
      Log("DLSSFALSE #%d index %d render %dx%d output %dx%d | game upscaler quality %d mode %d | dlss mode %d", n, idx, rr[2] - rr[0], rr[3] - rr[1],
          orc ? orc[2] - orc[0] : 0, orc ? orc[3] - orc[1] : 0, *(int*)(g_base + RV(0x8469A04)), *(int*)(g_base + RV(0x8469A08)), g_reqMode.load()); } } }
  // Build 14: the answer is cached with the options (mode, output size, quality) and only asked again when they change,
  // so one false (a mode switch, a failed eye) kept DLSS off until the next settings change: Steve's Dynamic stretch
  // and RigB after dlsseyes 0/40. While DLSS per eye is on, a false answer clears the cached mode every 30 calls so the
  // game asks again (render is full size by then, inside DLSS's range).
  if (dlss) { uint8_t* cache = *(uint8_t**)((uint8_t*)dlss + 0x20);
    if (cache) { int m = *(int*)(cache + 0x100); if (m >= 0 && m < 8) g_reqMode = m;
      static std::atomic<int> s_retry{0};
      if (!r && g_dlssEyes.load() && (s_retry++ % 30) == 29) { *(int*)(cache + 0x100) = -1; static std::atomic<int> s_rlog{0}; if (s_rlog++ < 20) Log("DLSSRETRY cached DLSS answer was false: asking again"); } } }
  if (!r && g_dlssForce.load() > 0) r = true;
  if (g_dlssForce.load() < 0) r = false;   // lab: -1 answers false, the game then uses its own upscaler at the same sizes (cost of DLSS itself)
  return r;
}
static void DlssStat() { int n = g_dlssViewN.exchange(0), t = g_dlssViewTrue.exchange(0), u = g_dlssUpN.load(); Log("DLSSSTAT view check calls %d true %d | upscale calls so far %d", n, t, u); }
// Render scale of the eye picture (eye loop exe+406B3A8 calls the view's resolution scaler exe+3955E10, which
// writes x, y scale to rdx). In VR no upscaler runs (Streamline gets no calls, Gfx_DLSS::Upscale is never called:
// the eye views have no upscaler at view+0x33570), so a scale under 1 is shown blown up with no filtering, the
// blocks Steve saw. g_rscale > 0 replaces the scale (1 = draw at the eye's full size).
using ScaleFn = void*(__fastcall*)(void*, float*);
static ScaleFn g_origScale;
static std::atomic<float> g_rscale{1.f};  // build 11: full size in VR by default; 0 = the game's scale
static std::atomic<int> g_scaleCalls{0};
static std::atomic<float> g_scaleSeenX{0.f}, g_scaleSeenY{0.f};
static std::atomic<int> g_dynFix{1};  // build 14: game's Upscaler mode Dynamic in VR uses DLSS's fixed optimal scale
static void* __fastcall ScaleHook(void* scaler, float* out) {
  void* r = g_origScale(scaler, out);
  g_scaleCalls++;
  if (out && g_vrOn.load() && g_dlssEyes.load() && g_dynFix.load() && *(int*)(g_base + RV(0x8469A08)) == 2) {
    // Dynamic mode moved the eye's render size out of what DLSS takes and DLSS went off (Steve's build 13 run,
    // 19:00 to 19:02:48). Hold the size DLSS asks for at the chosen mode instead (0.5 until DLSS has answered).
    g_scaleSeenX = out[0]; g_scaleSeenY = out[1];
    const int m = g_reqMode.load(); float f = (m >= 0 && m < 8) ? g_optRatio[m].load() : 0.f;
    if (!(f > 0.2f && f <= 1.f)) f = 0.5f;
    out[0] = f; out[1] = f; return r;
  }
  if (out) { g_scaleSeenX = out[0]; g_scaleSeenY = out[1]; float f = g_rscale.load();
    // Build 13: while DLSS runs for both eyes (second eye upscaled in the last half second) the game's own scale stays
    // (DLSS brings each eye back to full size); otherwise full size as in build 11 (no upscaler, e.g. FSR or TAA chosen).
    if (f > 0.f && g_dlssEyes.load() && GetTickCount64() - g_dlssEyesOkTick.load() < 500) f = 0.f;
    if (f > 0.f && g_vrOn.load()) { out[0] = f; out[1] = f; } }
  return r;
}
using DofRenderFn = uint64_t(__fastcall*)(void*, void*, void*, void*);
static DofRenderFn g_origDofRender;
static std::atomic<int> g_dofOff{1}, g_dofSeen{0}, g_dofOnSeen{0};
static uint64_t __fastcall DofRenderHook(void* dof, void* view, void* ctx, void* ds) {
  g_dofSeen++;
  if (dof && PtrOk((uint8_t*)dof + 0x571, 1)) {
    uint8_t* en = (uint8_t*)dof + 0x571;
    if (*en == 1) { g_dofOnSeen++; if (g_dofOff.load()) *en = 0; }
  }
  return g_origDofRender(dof, view, ctx, ds);
}
static uint64_t __fastcall UpdViewHook(void* a, void* cb, void* cam, void* d) {
  void* ctrl = AspCtrl(cb);
  if (ctrl) {
    g_aspCtrl = ctrl;
    int* preset = (int*)((uint8_t*)ctrl + 0xC);
    bool apply = false;
    if (g_freeAspect && *preset != 0) { if (g_aspOld < 0) g_aspOld = *preset; *preset = 0; apply = true; Log("ASPECT preset %d -> 0 (Free Aspect)", g_aspOld); }
    if (!g_freeAspect && g_aspOld >= 0) { *preset = g_aspOld; Log("ASPECT preset back to %d", g_aspOld); g_aspOld = -1; apply = true; }
    if ((apply || g_aspApplyReq.exchange(0)) && g_aspApply) g_aspApply(ctrl);
  }
  static DWORD lastLog;
  if (g_aspProbe > 0 && GetTickCount() - lastLog > 1000) {
    lastLog = GetTickCount(); g_aspProbe--;
    uint8_t* c = (uint8_t*)cam; uint8_t* rv = PtrOk((uint8_t*)cb + 0x88, 8) ? *(uint8_t**)((uint8_t*)cb + 0x88) : nullptr;
    uint8_t* w = rv && PtrOk(rv + 0x90, 8) ? *(uint8_t**)(rv + 0x90) : nullptr;
    uint8_t* view = PtrOk((uint8_t*)cb + 0x70, 8) ? *(uint8_t**)((uint8_t*)cb + 0x70) : nullptr;
    int* m = w && PtrOk(w, 0xC0) ? (int*)w : nullptr;
    Log("ASPECT probe thread %u | ctrl %p vtbl %s preset %d | widget rect %d %d %d %d margins %d %d %d %d set %d dpi %d | cam rect %d %d %d %d full %d %d %d %d size %d %d aspect %.4f | view cache %d %d | same cam %d",
        GetCurrentThreadId(), ctrl, ctrl ? "ok" : "no", ctrl ? *(int*)((uint8_t*)ctrl + 0xC) : -99,
        m ? m[8] : -1, m ? m[9] : -1, m ? m[10] : -1, m ? m[11] : -1, m ? m[42] : -1, m ? m[43] : -1, m ? m[44] : -1, m ? m[45] : -1, m ? w[0xBC] : -1, m ? *(int*)(w + 0xB8) : -1,
        *(int*)(c + 0x264), *(int*)(c + 0x268), *(int*)(c + 0x26C), *(int*)(c + 0x270), *(int*)(c + 0x274), *(int*)(c + 0x278), *(int*)(c + 0x27C), *(int*)(c + 0x280),
        *(int*)(c + 0x284), *(int*)(c + 0x288), *(float*)(c + 0x104),
        view && PtrOk(view + 0x5BC8, 8) ? *(int*)(view + 0x5BC8) : -1, view && PtrOk(view + 0x5BC8, 8) ? *(int*)(view + 0x5BCC) : -1,
        PtrOk((uint8_t*)cb + 0x80, 8) ? (*(void**)((uint8_t*)cb + 0x80) == cam) : -1);
  }
  return g_origUpdView(a, cb, cam, d);
}
static void AspectRestoreAtExit() {
  void* ctrl = g_aspCtrl.load();
  if (ctrl && g_aspOld >= 0 && PtrOk(ctrl, 0x50) && *(uint8_t**)ctrl == g_ctrlVtbl) *(int*)((uint8_t*)ctrl + 0xC) = g_aspOld;
}
#include "menu.inc"

static void* __fastcall ViewDataHook(void* view, void* rec, void* out) {
  int eye = t_eye;
  if (eye >= 0) {
    if (g_panelNow) {}  // screen: the game's own camera
    else if (g_camOverride == 1 && g_vrOn) OverrideEye(eye, (uint8_t*)rec);
    else if (g_camOverride == 2 && g_vrOn) StageEye(eye, (uint8_t*)rec);
    if (g_camLog > 0) { g_camLog--; LogRecord(g_camOverride ? "after" : "engine", eye, (const uint8_t*)rec); }
  }
  return g_origViewData(view, rec, out);
}

static void* __fastcall EyeSetupHook(void* view, void* out, void* src, uint64_t eye) {
  t_eye = (int)(eye & 0xFFFFFFFF);
  void* r = g_origEyeSetup(view, out, src, eye);
  t_eye = -1;
  return r;
}

// ---------------- VR start ----------------
// Returns the engine eye of the pair the copy belongs to (0 = both eyes drawn).
// Rebuilt Stereo: both eyes' cameras of the pair the last eye copy belongs to.
bool EyePairCamsAny(float cams[2][16]) { std::lock_guard<std::mutex> pl(g_pairLock); memcpy(cams, g_pairRing[g_copySeq.load() & 15].cam, sizeof(float) * 32); return true; }
bool EyePairCams(float cams[2][16]) { std::lock_guard<std::mutex> pl(g_pairLock); const DrawnPair& d = g_pairRing[g_copySeq.load() & 15]; if (!d.eye) return false; memcpy(cams, d.cam, sizeof d.cam); return true; }
int EyeCopyNote(int eye) {
  int pe = 0;
  if (eye == 1) { uint32_t q = g_camSeq.load() - (uint32_t)g_pairLag.load(); g_copySeq = q; std::lock_guard<std::mutex> pl(g_pairLock); pe = g_pairRing[q & 15].eye; }
  if (g_orderLog > 0) Log("ORDER eye copy %d recorded, game frame %u, thread %u, pair eye %d", eye, g_gameFrameNo.load(), GetCurrentThreadId(), pe);
  return pe;
}
static void SubmitEyes(void* l, void* r) {
  if (g_orderLog > 0) { g_orderLog--; Log("ORDER submit, game frame %u, thread %u, pair %u of %u", g_gameFrameNo.load(), GetCurrentThreadId(), g_copySeq.load(), g_camSeq.load()); }
  if (g_pairMode) {
    DrawnPair d; { std::lock_guard<std::mutex> pl(g_pairLock); d = g_pairRing[g_copySeq.load() & 15]; }
    // Alternate eye: the eye not drawn this tick keeps the picture and the pose it was last drawn with.
    static float heldPose[2][7], heldTan[2][4]; static bool held[2];
    int de = d.eye;
    for (int e = 0; e < 2; e++) {
      if (de == 0 || de == e + 1 || !held[e]) { memcpy(heldPose[e], d.pose[e], sizeof heldPose[e]); memcpy(heldTan[e], d.tan[e], sizeof heldTan[e]); held[e] = true; }
      else if (AltMode() == 2 && RbRebuiltOk()) { memcpy(heldPose[e], d.opose, sizeof heldPose[e]); memcpy(heldTan[e], d.tan[de - 1], sizeof heldTan[e]); }  // rebuilt for this tick's pose (symmetric views: same tangents)
      XrSetDrawnView(e, heldPose[e], heldTan[e]);
    }
    XrNoteSentPose(d.target, d.qpc, d.headSeq, de);
    if (g_poseTestLog > 0) Log("POSETEST pair %u (newest %u) sent with sign %d", g_copySeq.load(), g_camSeq.load(), d.testSign);
  }
  if (g_poseTestLog > 0) { g_poseTestLog--; Log("POSETEST submit with drawn sign %d, game frame %u | right-eye camera calls since last submit %d, last at game frame %u, thread %u, submit thread %u", (int)g_drawnSign, g_gameFrameNo.load(), g_ovCalls.exchange(0), g_ovFrame.load(), g_ovTid.load(), GetCurrentThreadId()); }
  if (g_submitOn) XrSubmit(l, r);
}
static DWORD WINAPI VrStartThread(void*) {
  for (int i = 0; i < 600 && !CaptureReady(); i++) Sleep(100);
  if (!CaptureReady()) { Log("VR capture not ready after 60 s, flat game continues"); return 0; }
  std::wstring dir(g_gameDir.begin(), g_gameDir.end());
  if (!XrInit(dir.c_str())) { Log("VR OpenXR not available, flat game continues"); return 0; }
  if (ResolutionApplyAtStart()) Sleep(1500);  // let the game remake its buffers at the new size first
  SettingsApply();
  XrSetProjection(g_camOverride == 1);
  EffectsOff();
  LogGameSettings();
  g_vrOn = 1;
  CaptureForceSync0(true);
  CaptureEyes(true, SubmitEyes);
  int w = 0, h = 0, f = 0;
  for (int i = 0; i < 100 && !CaptureEyeInfo(&w, &h, &f); i++) Sleep(50);
  if (!w) { Log("VR no eye images seen in 5 s (is Stereo3D mode 4 drawing?)"); return 0; }
  bool ok = XrStartSession(CaptureGameDevice(), CaptureGameQueue(), w, h, f);
  Log("VR session %s, eyes %dx%d format %d", ok ? "started" : "FAILED", w, h, f);
  return 0;
}

// ---------------- commands ----------------
// Lab captures go in evidence\RaymanRetoldVR\<date> (RULES.md "Cleaning up evidence", Steve 2026-12-06).
static std::string SnapDir() {
  SYSTEMTIME st; GetLocalTime(&st);
  char d[96]; snprintf(d, sizeof d, "C:/VRLab/evidence/RaymanRetoldVR/%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
  CreateDirectoryA("C:/VRLab/evidence/RaymanRetoldVR", nullptr); CreateDirectoryA(d, nullptr);
  return d;
}
static void HandleCommand(const std::string& line) {
  char cmd[64] = {}, arg[64] = {};
  if (sscanf(line.c_str(), "%63s %63s", cmd, arg) < 1) return;
  std::string c = cmd, a = arg;
  if (c == "fps") {
    if (a == "off") { g_fpsOverrideOn = 0; Log("CMD fps override off"); }
    else { float v = (float)atof(arg); if (v <= 0) v = -1.f; g_fpsOverride = v; g_fpsOverrideOn = 1; Log("CMD fps limit globals -> %.2f every frame", v); }
  } else if (c == "focuskeep") { g_focusKeep = atoi(arg); Log("CMD keep focus byte while VR is on: %d", (int)g_focusKeep); }
  else if (c == "focussleep") { g_focusSleepOff = atoi(arg) == 0; Log("CMD focus sleep flag cleared every frame: %d", (int)g_focusSleepOff); }
  else if (c == "stereo") { g_stereoWrite = atoi(arg); Log("CMD Stereo3D global -> %d every frame", atoi(arg)); }
  else if (c == "eyedist") { g_eyeWrite = (float)atof(arg); g_eyeWriteOn = 1; Log("CMD eye distance -> %.4f every frame", (float)atof(arg)); }
  else if (c == "screensize") { g_scrWrite = (float)atof(arg); g_scrWriteOn = 1; Log("CMD screen size -> %.4f every frame", (float)atof(arg)); }
  else if (c == "state") { g_stateReq = 1; }
  else if (c == "vr") {
    if (a == "off") { g_freeAspect = 0; g_vrOn = 0; CaptureEyes(false, nullptr); if (g_stereoMode) *g_stereoMode = 0; Log("CMD vr off (session stays open)"); }
    else { g_vrStarted = true; CreateThread(nullptr, 0, VrStartThread, nullptr, 0, nullptr); }
  }
  else if (c == "fakehz") { g_fakeHz = (float)atof(arg); Log("CMD fake headset rate %.1f (0 = the runtime's)", (float)g_fakeHz); }
  else if (c == "screen") { float dd = 2.5f, ww = 3.2f; sscanf(line.c_str(), "%*s %f %f", &dd, &ww); XrSetScreen(dd, ww); Log("CMD screen %.2f m away, %.2f m wide", dd, ww); }
  else if (c == "recenter") { XrRecenter(); g_recenterHead = 1; Log("CMD recenter"); }
  else if (c == "menu") { if (a == "off") MenuClose(); else MenuOpen(); }
  else if (c == "menusnap") {  // lab: save the menu picture as a BMP in the snaps folder
    std::lock_guard<std::mutex> l(g_menuMu); MenuDraw();
    std::string p = SnapDir() + "/" + (a.empty() ? std::string("menu") : a) + ".bmp";
    MenuSaveBmp(p); Log("CMD menu picture -> %s", p.c_str()); }
  else if (c == "depth") { g_depth = (float)atof(arg); Log("CMD stage depth %.2f", (float)g_depth); }
  else if (c == "planed") { g_planeD = (float)atof(arg); Log("CMD stage plane distance %.2f (0 = auto, last auto %.2f)", (float)g_planeD, g_lastPlaneD); }
  else if (c == "offsign") { int sx = -1, sy = -1; sscanf(line.c_str(), "%*s %d %d", &sx, &sy); g_offSignX = sx < 0 ? -1 : 1; g_offSignY = sy < 0 ? -1 : 1; Log("CMD offset signs %d %d", (int)g_offSignX, (int)g_offSignY); }
  else if (c == "fakehead") { sscanf(line.c_str(), "%*s %f %f %f", &g_fakeHead[0], &g_fakeHead[1], &g_fakeHead[2]); Log("CMD fake head offset %.3f %.3f %.3f m", g_fakeHead[0], g_fakeHead[1], g_fakeHead[2]); }
  else if (c == "winsize") {
    int ww = 0, hh = 0; sscanf(line.c_str(), "%*s %d %d", &ww, &hh);
    struct F { DWORD pid; HWND h; } f{GetCurrentProcessId(), nullptr};
    EnumWindows([](HWND h, LPARAM l) -> BOOL { auto* f = (F*)l; DWORD p = 0; GetWindowThreadProcessId(h, &p);
      if (p == f->pid && IsWindowVisible(h) && !GetWindow(h, GW_OWNER)) { f->h = h; return FALSE; } return TRUE; }, (LPARAM)&f);
    if (!f.h || ww <= 0 || hh <= 0) { Log("CMD winsize: no window or bad size"); return; }
    RECT r{0, 0, ww, hh}; AdjustWindowRectEx(&r, (DWORD)GetWindowLongPtrW(f.h, GWL_STYLE), FALSE, (DWORD)GetWindowLongPtrW(f.h, GWL_EXSTYLE));
    SetWindowPos(f.h, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    RECT c; GetClientRect(f.h, &c); Log("CMD winsize asked %dx%d, client now %ldx%ld", ww, hh, c.right, c.bottom);
  }
  else if (c == "camlog") { g_camLog = atoi(arg) > 0 ? atoi(arg) : 6; Log("CMD log the next %d eye cameras", (int)g_camLog); }
  else if (c == "camvr") { g_camOverride = atoi(arg); g_recenterHead = 1; XrRecenter(); XrSetProjection(g_camOverride == 1); Log("CMD eye cameras from the headset: %d", (int)g_camOverride); }
  else if (c == "clientsize") { int w = 0, hh = 0; sscanf(line.c_str(), "%*s %d %d", &w, &hh); ForceClientSize(GameWindow(), w, hh); ResolutionNudge(); }
  else if (c == "rtlog") { CaptureRtLog(atoi(arg) > 0 ? atoi(arg) : 1); Log("CMD render target log for %d frames", atoi(arg) > 0 ? atoi(arg) : 1); }
  else if (c == "picture") { g_panelMode = atoi(arg); Log("CMD screen mode %d (0 Auto, 1 World, 2 Screen)", (int)g_panelMode); }
  else if (c == "uikill") { CaptureUiKill(atoi(arg)); Log("CMD ui kill %d", atoi(arg)); }
  else if (c == "huddist") { g_hudDist = (float)atof(arg); Log("CMD HUD distance %.2f m", (float)g_hudDist); }
  else if (c == "gameset") { LogGameSettings(); }
  else if (c == "uiskip") { int a1 = 0, b1 = 0; sscanf(line.c_str(), "%*s %d %d", &a1, &b1); g_uiSkipMenu = a1; g_uiSkipHud = b1; Log("CMD skip UI: menus/video %d, HUD %d (0 draw, 1 left, 2 right, 3 both eyes, 4 always)", a1, b1); }
  else if (c == "latefind") { g_lateFind = arg[0] ? atoi(arg) : 1; }
  else if (c == "lateskip") { g_lateSkip = atoi(arg); Log("CMD skip UI combine in post %d", (int)g_lateSkip); }
  else if (c == "uigrab") { std::string p = (SnapDir() + "/") + (a.empty() ? std::string("ui") : a) + ".bmp"; std::wstring w(p.begin(), p.end()); CaptureGrabUi(w.c_str()); Log("CMD grab the UI copy -> %s", p.c_str()); }
  else if (c == "uislotfind") { unsigned off = 0x375C0; int dep = 2, span = 0x200; sscanf(line.c_str(), "%*s %x %d %x", &off, &dep, &span); g_findSpan = span; g_slotFindDepth = dep; g_slotFindOff = (int)off; }
  else if (c == "clearlog") { CaptureClearLog(arg[0] ? atoi(arg) : 1); }
  else if (c == "posetest") { float d = 0; int md = 0, lg = 8; sscanf(line.c_str(), "%*s %f %d %d", &d, &md, &lg); g_poseTestDeg = d; g_poseTestMode = md; g_poseTestLog = lg; Log("CMD pose test %.1f deg mode %d", d, md); }
  else if (c == "uifind") { int dep = 2; unsigned off = 0xD98; sscanf(line.c_str(), "%*s %d %x", &dep, &off); uint8_t* g = *(uint8_t**)(g_base + RV(0x8CAA180)); if (g) CaptureFindRt(g + off, dep); else Log("UIFIND global UI owner is null"); }
  else if (c == "uisrc") { unsigned long long p = 0; int st = 4; sscanf(line.c_str(), "%*s %llx %d", &p, &st); CaptureSetUi((void*)p, st); }
  else if (c == "hudpanel") { int m = atoi(arg); HudSetMode(m); XrSetUiPanel(m ? 1 : 0, 0, 1.0f); }
  else if (c == "hudclear") { HudClearAlpha((float)atof(arg)); }
  else if (c == "hudconv") { HudConvertMode(atoi(arg)); }
  else if (c == "hudseq") { HudSeq(arg[0] ? atoi(arg) : 2); Log("CMD HUD sequence probe %s", arg); }
  else if (c == "hudprobe") { HudProbe(arg[0] ? atoi(arg) : 8); Log("CMD HUD probe %s", arg); }
  else if (c == "uipanel") { int on = 1, un = 0; float sc = 1.0f; sscanf(line.c_str(), "%*s %d %d %f", &on, &un, &sc); XrSetUiPanel(on, un, sc); Log("CMD UI panel %d unpremultiplied %d width x%.2f", on, un, sc); }
  else if (c == "uitarget") { g_uiTarget = atoi(arg); Log("CMD UI separate target probe %d", (int)g_uiTarget); }
  else if (c == "orderlog") { g_orderLog = atoi(arg); }
  else if (c == "pair") { int a1 = 1, b1 = 0; sscanf(line.c_str(), "%*s %d %d", &a1, &b1); g_pairMode = a1; g_pairLag = b1; Log("CMD pose pairing %d, lag %d", a1, b1); }
  else if (c == "hud3d") { g_hud3d = atoi(arg); Log("CMD HUD in the 3D world %s", g_hud3d ? "shown" : "hidden"); }
  else if (c == "camtrace") { g_camTrace = atoi(arg); }
  else if (c == "monovfix") { int n = 1; float a = 0; sscanf(arg, "%d %f", &n, &a); g_monoVFix = n; g_monoAspect = a; Log("CMD mono up/down view fix %d aspect %.4f (0 = eye picture shape)", n, a); }
  else if (c == "tracklog") { XrTrackLog(atoi(arg) > 0 ? atoi(arg) : 144); }
  else if (c == "stepfill") { g_stepFill = atoi(arg); g_stepFillLog = 6; Log("CMD stepfill %d (runs so far %llu)", atoi(arg), g_stepFillRuns.load()); }
  else if (c == "tickfix") { int a = 0; sscanf(arg, "%d", &a); g_tickFix = a; g_tickFixLog = 14; Log("CMD tickfix %d (0 game, 1 unbiased blend, 2 blend 1, 3 blend 0, 4 alternate)", a); }
  else if (c == "tickhz") { float a = 0, b = -1; sscanf(arg, "%f %f", &a, &b); g_tickHz = a; g_tickInterp = b; Log("CMD logic tick %s %.1f Hz, interp %.2f (scheduler calls so far %llu, hooked %d)", a > 0 ? "one step a frame at" : "game's own", a, b, (unsigned long long)g_schedCalls.load(), g_origSched != nullptr); }
  else if (c == "camlock") { g_camLock = atoi(arg); g_camLockGrab = 1; Log("CMD game camera rotation %s", g_camLock ? "locked" : "follows the game"); }
  else if (c == "predict") { XrSetPredictAdd(atoi(arg)); }
  else if (c == "sharpen") { g_sharpen = (float)atof(arg); Log("CMD sharpening %.2f", (float)g_sharpen); }
  else if (c == "vplog") { extern std::atomic<int> g_vpLog; g_vpLog = atoi(arg); Log("CMD viewport log %d", atoi(arg)); }
  else if (c == "dof") { g_dofOff = atoi(arg) ? 0 : 1; Log("CMD level depth of field %s (renders seen %d, with DOF on %d)", g_dofOff ? "off" : "as the game sets it", (int)g_dofSeen, (int)g_dofOnSeen); }
  else if (c == "dlssview") { int n = atoi(arg); if (n <= 0) n = 8; g_dlssViewLog = n; g_optLog = n; g_upLog = n; Log("CMD logging the next 8 DLSS view checks"); }
  else if (c == "dlsseyes") { g_dlssEyes = atoi(arg); SlEyeResetFix(g_dlssEyes.load() ? 1 : 0); Log("CMD DLSS right eye viewport %d (0 = off)", g_dlssEyes.load()); }
  else if (c == "dlssforce") { g_dlssForce = atoi(arg); Log("CMD DLSS view check forced true: %d", g_dlssForce.load()); }
  else if (c == "dlssup") { uintptr_t r = g_dlssUpRet.load(); Log("CMD DLSS upscale calls %d, last return exe+%llX", g_dlssUpN.exchange(0), r ? (unsigned long long)(r - (uintptr_t)g_base) : 0ull); }
  else if (c == "dynfix") { g_dynFix = atoi(arg); Log("CMD Dynamic upscaler mode uses DLSS's fixed scale %d", (int)g_dynFix); }
  else if (c == "rscale") { g_rscale = (float)atof(arg); Log("CMD render scale %.3f (0 = the game's); scaler calls %d, game asked %.3f x %.3f", (float)g_rscale, g_scaleCalls.exchange(0), (float)g_scaleSeenX, (float)g_scaleSeenY); }
  else if (c == "sllog") { SlDetail(atoi(arg) > 0 ? atoi(arg) : 12); Log("CMD log the next Streamline calls"); }
  else if (c == "freeaspect") { g_freeAspect = atoi(arg); Log("CMD free aspect %d", (int)g_freeAspect); }
  else if (c == "alteye") { AltSet(atoi(arg)); }
  else if (c == "rbcap") { RbSetCap(atoi(arg)); }
  else if (c.rfind("rb", 0) == 0 && RbCommand(c, line)) {}
  else if (c == "rbdump") { RbDumpStart(arg); }
  else if (c == "rbscore") { extern void CaptureRbScore(const char*); CaptureRbScore(arg); }  // 1: one eye a tick (engine mono, eyes in turn)
  else if (c == "aspprobe") { g_aspProbe = atoi(arg) > 0 ? atoi(arg) : 3; }
  else if (c == "aspapply") { g_aspApplyReq = 1; Log("CMD aspect apply requested"); }
  else if (c == "pace") { XrSetPace(atoi(arg)); }
  else if (c == "endworker") { XrSetEndOnWorker(atoi(arg)); }
  else if (c == "uilog") { g_uiLog = atoi(arg) > 0 ? atoi(arg) : 8; Log("CMD log the next %d UI drawer calls", (int)g_uiLog); }
  else if (c == "submit") { g_submitOn = atoi(arg); Log("CMD copy eyes to the headset: %d", (int)g_submitOn); }
  else if (c == "eyecopy") { CaptureEyes(atoi(arg) != 0, SubmitEyes); }
  else if (c == "fxoff") { EffectsOff(); }
  else if (c == "pixcapture") {  // pixcapture <frames> <name>: lab, needs vrlab_pix.txt at launch
    unsigned n = 1; char name[64] = "cap"; sscanf(line.c_str(), "%*s %u %63s", &n, name);
    HMODULE pix = GetModuleHandleW(L"WinPixGpuCapturer.dll");
    using CaptureFn = HRESULT(WINAPI*)(PCWSTR, UINT32);
    CaptureFn cap = pix ? (CaptureFn)GetProcAddress(pix, "CaptureNextFrame") : nullptr;
    wchar_t path[MAX_PATH]; swprintf(path, MAX_PATH, L"C:/VRLab/evidence/RaymanRetoldVR/%hs.wpix", name);
    HRESULT hr = cap ? cap(path, n) : E_FAIL;
    Log("PIX capture of %u frames to %ls: %08lx", n, path, (unsigned long)hr);
  }
  else if (c == "symx") { g_symX = atoi(arg); Log("CMD equal left and right view halves, eyes turned: %d", (int)g_symX); }
  else if (c == "faketan") { sscanf(line.c_str(), "%*s %f %f %f %f", &g_fakeTan[0], &g_fakeTan[1], &g_fakeTan[2], &g_fakeTan[3]); Log("CMD fake eye tangents %.3f %.3f %.3f %.3f (0 = headset)", g_fakeTan[0], g_fakeTan[1], g_fakeTan[2], g_fakeTan[3]); }
  else if (c == "snapshot") { SnapshotStart(); }
  else if (c == "scale") { g_worldScale = (float)atof(arg); Log("CMD world scale %.3f game units per metre", (float)g_worldScale); }
  else if (c == "backsign") { g_backSign = atoi(arg) < 0 ? -1 : 1; Log("CMD camera row 2 sign %d", (int)g_backSign); }
  else if (c == "fovh") { g_fovHorizontal = atoi(arg); Log("CMD record fov horizontal %d", (int)g_fovHorizontal); }
  else if (c == "snap") {
    std::string dir = SnapDir();
    CreateDirectoryA("C:/VRLab/evidence/RaymanRetoldVR", nullptr); CreateDirectoryA(dir.c_str(), nullptr);
    std::string path = dir + "\\" + (a.empty() ? std::string("snap") : a) + ".bmp";
    std::wstring w(path.begin(), path.end());
    if (!CaptureReady()) Log("CMD snap: capture not ready yet");
    else { CaptureSnap(w.c_str()); Log("CMD snap -> %s", path.c_str()); }
  }
  else if (c == "trace") { CaptureTrace(atoi(arg) > 0 ? atoi(arg) : 1); Log("CMD trace copies for %d frames", atoi(arg) > 0 ? atoi(arg) : 1); }
  else if (c == "grabseq") {  // grabseq <frames> <first row> <rows> [name]: left eye strip on consecutive frames
    int n = 60, y0 = 1500, h = 96; char nm[64] = "seq"; sscanf(line.c_str(), "%*s %d %d %d %63s", &n, &y0, &h, nm);
    std::string path = SnapDir() + "/" + nm; std::wstring w(path.begin(), path.end());
    CaptureGrabSeq(w.c_str(), n, y0, h);
  }
  else if (c == "grabeyes") {
    std::string path = (SnapDir() + "/") + (a.empty() ? std::string("eyes") : a);
    std::wstring w(path.begin(), path.end());
    CaptureGrabEyes(w.c_str()); Log("CMD grab both eyes of the next frame -> %s_0/_1.bmp", path.c_str());
  }
  else if (c == "grabcopy") {
    char ns[64] = {}; int k = 0;
    sscanf(line.c_str(), "%*s %d %63s", &k, ns);
    std::string path = (SnapDir() + "/") + (ns[0] ? ns : "grab") + ".bmp";
    std::wstring w(path.begin(), path.end());
    CaptureGrabCopy(k, w.c_str()); Log("CMD grab big copy #%d -> %s", k, path.c_str());
  }
  else if (c == "poke" || c == "peek") {
    char rs[32] = {}, ts[8] = {}, vs[32] = {};
    int n = sscanf(line.c_str(), "%*s %31s %7s %31s", rs, ts, vs);
    uint32_t rva = (uint32_t)strtoul(rs, nullptr, 16); char t = ts[0];
    if (n < 2 || (t != 'b' && t != 'i' && t != 'f') || !RvaOk(rva)) { Log("CMD %s refused: %s", cmd, line.c_str()); return; }
    uint8_t* p = g_base + rva;
    Log("CMD %s exe+%X now %s %g", cmd, rva, ts, t == 'b' ? (double)*p : t == 'i' ? (double)*(int32_t*)p : (double)*(float*)p);
    if (c == "poke" && n >= 3) {
      std::lock_guard<std::mutex> l(g_pokeLock);
      bool found = false;
      for (auto& q : g_pokes) if (q.rva == rva) { q.type = t; q.value = atof(vs); found = true; }
      if (!found) g_pokes.push_back({rva, t, atof(vs)});
      Log("CMD poke exe+%X <- %s every frame", rva, vs);
    }
  }
  else if (c == "unpoke") {
    std::lock_guard<std::mutex> l(g_pokeLock);
    if (a == "all") g_pokes.clear();
    else { uint32_t rva = (uint32_t)strtoul(arg, nullptr, 16); for (size_t i = 0; i < g_pokes.size(); i++) if (g_pokes[i].rva == rva) { g_pokes.erase(g_pokes.begin() + i); break; } }
    Log("CMD unpoke %s (%zu left)", arg, g_pokes.size());
  }
  else if (c == "stopwrites") { g_stereoWrite = -1; g_eyeWriteOn = 0; g_scrWriteOn = 0; Log("CMD stereo writes stopped"); }
  else if (c == "slskip") { extern void SlEvalSkip(int); SlEvalSkip(atoi(arg)); Log("CMD skip the DLSS upscale call: %d (lab, picture is wrong while on)", atoi(arg)); }
  else if (c == "dlsspreset") { extern void SlPreset(int); SlPreset(atoi(arg)); Log("CMD DLSS model preset for both eyes: %d (0 the game's, -1 log only; lab)", atoi(arg)); }
  else if (c == "rtlight") { g_rtLight = atoi(arg); Log("CMD rtlight %d (-1 the game's, 0 off, 1 on; lab, not saved)", (int)g_rtLight); }
  else if (PerfCommand(c, line)) {}
  else Log("CMD unknown: %s", line.c_str());
}

static DWORD WINAPI CommandThread(void*) {
  std::string path = g_gameDir + "\\vrlab_command.txt";
  for (;;) {
    Sleep(250);
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) continue;
    DWORD size = GetFileSize(h, nullptr);
    if (size && size < 65536) {
      std::string buf(size, '\0'); DWORD got = 0;
      ReadFile(h, buf.data(), size, &got, nullptr);
      SetFilePointer(h, 0, nullptr, FILE_BEGIN); SetEndOfFile(h);
      CloseHandle(h);
      size_t pos = 0;
      while (pos < got) {
        size_t e = buf.find_first_of("\r\n;", pos); if (e == std::string::npos) e = got;
        std::string ln = buf.substr(pos, e - pos);
        if (!ln.empty()) HandleCommand(ln);
        pos = e + 1;
      }
    } else CloseHandle(h);
  }
}

// ---------------- start ----------------
static std::string ReadBuildId() {
  // game dir is <library>\steamapps\common\<name>
  std::string s = g_gameDir; size_t p = s.rfind('\\'); if (p == std::string::npos) return "?";
  s = s.substr(0, p); p = s.rfind('\\'); if (p == std::string::npos) return "?";
  s = s.substr(0, p) + "\\appmanifest_4084710.acf";
  FILE* f = fopen(s.c_str(), "rb"); if (!f) return "no manifest";
  char buf[8192]; size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
  const char* b = strstr(buf, "\"buildid\""); if (!b) return "?";
  char id[32] = {}; sscanf(b + 9, " \"%31[^\"]\"", id); return id;
}

static DWORD WINAPI StartThread(void*) {
  { MODULEINFO mi0{}; GetModuleInformation(GetCurrentProcess(), (HMODULE)g_base, &mi0, sizeof mi0); g_imageSize = mi0.SizeOfImage; }
  PerfEarly();        // lab only: forced engine options (vrlab_opts.txt), must be in place before the engine reads them
  PerfMarkersInit();  // lab only: engine GPU markers for PIX (vrlab_pix.txt)
  // Lab only (RigB): PIX's GPU capture layer must be in the process before the game makes its D3D12 device.
  // On when the game folder holds vrlab_pix.txt (Rift Apart VR's method, its RE_NOTES "PIX on RigB").
  if (GetFileAttributesA((g_gameDir + "/vrlab_pix.txt").c_str()) != INVALID_FILE_ATTRIBUTES) {
    HMODULE pix = LoadLibraryW(L"C:/VRLab/bin/pix/Microsoft PIX/2603.25/WinPixGpuCapturer.dll");
    Log("PIX capturer %s", pix ? "loaded" : "not loaded");
  }
  QueryPerformanceFrequency(&g_qpf);
  MODULEINFO mi{}; GetModuleInformation(GetCurrentProcess(), (HMODULE)g_base, &mi, sizeof mi);
  g_imageSize = mi.SizeOfImage;
  g_ver = g_imageSize == 0x1B224000 ? 0 : g_imageSize == 0x1B9A2000 ? 1 : -1;
  Log("VERSION image size 0x%zX: %s", g_imageSize, g_ver == 0 ? "buildid 26720422 (addresses as in HOOK_MAP)" : g_ver == 1 ? "buildid 26941194 (ported addresses, RE_NOTES 'Port to 26941194')" : "UNKNOWN: fixed-address features off");
  char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, MAX_PATH);
  WIN32_FILE_ATTRIBUTE_DATA fa{}; GetFileAttributesExA(exe, GetFileExInfoStandard, &fa);
  Log("EXE %s size %llu base %p image size 0x%zX steam buildid %s", exe,
      ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow, g_base, g_imageSize, ReadBuildId().c_str());

  Sig sFrame{"FRAME_CALL_AND_FOCUS_SLEEP", "48 89 F1 E8 ?? ?? ?? ?? 89 C3 84 C0 0F 84 ?? ?? ?? ?? 80 BE 4A 06 00 00 00 75 1C 80 BE 4B 06 00 00 01 75 13 80 BE 4D 06 00 00 00 75 0A B9 5A 00 00 00 E8 ?? ?? ?? ??", 0x2C9AE2C};
  Sig sLimit{"LIMIT_REQUEST", "C5 FA 10 15 ?? ?? ?? ?? C5 FA 10 0D ?? ?? ?? ?? 48 8B 06 C6 44 24 20 00 48 89 F1 41 B1 01 FF 50 48", 0x2C90AB4};
  Sig s60{"LIMIT_GAME_60_WRITE", "C7 05 ?? ?? ?? ?? 00 00 70 42 C7 05 ?? ?? ?? ?? 00 00 70 42 C6 05 ?? ?? ?? ?? 00", 0x492E66B};
  Sig sTick{"TICK_UPDATE_CALLS_SCHEDULER", "48 89 F1 E8 ?? ?? ?? ?? C5 FA 10 86 C8 00 00 00 C5 FA 11 05 ?? ?? ?? ?? 85 FF", 0x24C3EF3};
  Sig sStereo{"STEREO_MODE_READ", "8B 84 24 08 01 00 00 83 F8 05 75 0D 8B 05 ?? ?? ?? ?? 89 84 24 08 01 00 00 83 F8 06", 0x4069162};
  Sig sEye{"EYE_SETUP_BODY", "C5 FA 10 0D ?? ?? ?? ?? C5 FA 10 15 ?? ?? ?? ?? C5 F2 59 C2 C5 F2 5E 0D ?? ?? ?? ?? C5 F2 59 F2 83 FF 02", 0x406D011};

  uint8_t* pLimit = FindOnce(sLimit);
  if (pLimit) {
    g_limitMin = (float*)RipTarget(pLimit + 4, pLimit + 8);
    g_limitMax = (float*)RipTarget(pLimit + 12, pLimit + 16);
    Log("GLOBAL limit min exe+%X max exe+%X (HOOK_MAP 8362230 / 8362234), now %.2f / %.2f",
        (unsigned)((uint8_t*)g_limitMin - g_base), (unsigned)((uint8_t*)g_limitMax - g_base), *g_limitMin, *g_limitMax);
  }
  FindOnce(s60);
  uint8_t* pTick = FindOnce(sTick);
  if (pTick) { extern bool PatchCall(uint8_t*, void*, void**); void* o = nullptr; if (PatchCall(pTick + 3, (void*)&SchedHook, &o)) g_origSched = (SchedFn)o; Log("TICK scheduler call %s", g_origSched ? "hooked (lab tickhz)" : "NOT hooked"); }
  uint8_t* pStereo = FindOnce(sStereo);
  if (pStereo) { g_stereoMode = (int32_t*)RipTarget(pStereo + 14, pStereo + 18); Log("GLOBAL stereo mode exe+%X (HOOK_MAP 8CFFB64) now %d", (unsigned)((uint8_t*)g_stereoMode - g_base), *g_stereoMode); }
  uint8_t* pEye = FindOnce(sEye);
  if (pEye) {
    g_eyeDist = (float*)RipTarget(pEye + 4, pEye + 8);
    float* wrong = (float*)RipTarget(pEye + 12, pEye + 16);
    g_screenSize = g_eyeDist + 1;  // SET_STEREO_SCREEN_SIZE writes 0x848AFD8, right after the eye distance
    Log("GLOBAL second operand of EYE_SETUP_BODY is exe+%X (%.4f), not the screen size: not used", (unsigned)((uint8_t*)wrong - g_base), *wrong);
    Log("GLOBAL eye distance exe+%X screen size exe+%X (HOOK_MAP 848AFD4 / 848AFD8) now %.4f / %.4f",
        (unsigned)((uint8_t*)g_eyeDist - g_base), (unsigned)((uint8_t*)g_screenSize - g_base), *g_eyeDist, *g_screenSize);
  }
  if (pTick && pLimit && pStereo) {
    g_fwSingleton = (uint8_t**)(g_base + RV(0x87E70C0));
    Log("GLOBAL framework singleton at static exe+%X (no signature yet; per-version address) now %p", RV(0x87E70C0), *g_fwSingleton);
  }
  {
    Sig sUv{"GCLIENT_UPDATEVIEW_CALL", "48 89 D9 48 89 FA 49 89 F0 E8 ?? ?? ?? ?? 48 89 F9 48 89 F2", 0x4392C40};
    Sig sAp{"VIEWPORT_ASPECT_APPLY", "56 57 53 48 83 EC 30 48 8B 41 40 48 8B B0 90 00 00 00 48 85 F6 0F 84 ?? ?? ?? ??", 0x45574C0};
    uint8_t* uv = FindOnce(sUv); uint8_t* ap = FindOnce(sAp);
    g_ctrlVtbl = g_base + RV(0x6651B68);
    if (uv && ap) {
      void* o = nullptr; bool ok = PatchCallSite(uv + 9, (void*)&UpdViewHook, &o);
      g_origUpdView = (UpdViewFn)o; g_aspApply = (AspApplyFn)ap;
      Log("HOOK viewport update call at exe+%X -> exe+%X: %s (aspect apply exe+%X)", (unsigned)(uv + 9 - g_base), o ? (unsigned)((uint8_t*)o - g_base) : 0, ok ? "in place" : "FAILED", (unsigned)(ap - g_base));
    } else Log("HOOK viewport update NOT FOUND: eye shape stays 16:9");
  }
  {
    MH_Initialize();  // harmless if already done
    static const uint8_t kUp[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x4C, 0x89, 0xCB, 0x4D, 0x89, 0xC6, 0x49, 0x89, 0xD7, 0x48, 0x89, 0xCF};
    uint8_t* p = g_base + RV(0x3933BB0);  // the bytes repeat in 3 places: checked at the vtable's address instead
    if (memcmp(p, kUp, sizeof kUp) == 0 && *(uint8_t**)(g_base + RV(0x6062D40)) == p) { int r1 = MH_CreateHook(p, (void*)&DlssUpHook, (void**)&g_origDlssUp), r2 = MH_EnableHook(p); Log("HOOK DLSS upscale probe exe+%X: %d %d", (unsigned)(p - g_base), r1, r2); } else Log("HOOK DLSS upscale probe: bytes or vtable differ, not hooked");
  }
  {
    static const uint8_t kDv[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x18, 0x01, 0x00, 0x00, 0x48, 0x89, 0xD3, 0x48, 0x89, 0xCF};
    uint8_t* p = g_base + RV(0x3933150);
    if (memcmp(p, kDv, sizeof kDv) == 0) { int r1 = MH_CreateHook(p, (void*)&DlssViewHook, (void**)&g_origDlssView), r2 = MH_EnableHook(p); g_dlssViewLog = 8; g_optLog = 8; Log("HOOK DLSS view check probe exe+%X: %d %d", (unsigned)(p - g_base), r1, r2); } else Log("HOOK DLSS view check probe: bytes differ, not hooked");
  }
  {
    Sig sSc{"EYE_RENDER_SCALE_CALL", "48 8B 8E C0 01 00 00 48 8D 94 24 E0 00 00 00 E8 ?? ?? ?? ??", 0x406B399};
    if (uint8_t* p = FindOnce(sSc)) {
      void* o = nullptr; bool ok = PatchCallSite(p + 15, (void*)&ScaleHook, &o);
      g_origScale = (ScaleFn)o;
      Log("HOOK eye render scale call at exe+%X -> exe+%X: %s", (unsigned)(p + 15 - g_base), o ? (unsigned)((uint8_t*)o - g_base) : 0, ok ? "in place" : "FAILED");
    } else Log("HOOK eye render scale call NOT FOUND");
  }
  {
    Sig sDof{"DOF_RENDER_CALL", "4C 8D 84 24 B0 0F 00 00 48 89 D9 48 89 FA 4C 8B 4C 24 68 E8 ?? ?? ?? ??", 0x3BBFC94};
    if (uint8_t* p = FindOnce(sDof)) {
      void* o = nullptr; bool ok = PatchCallSite(p + 19, (void*)&DofRenderHook, &o);
      g_origDofRender = (DofRenderFn)o;
      Log("HOOK depth of field render call at exe+%X -> exe+%X: %s", (unsigned)(p + 19 - g_base), o ? (unsigned)((uint8_t*)o - g_base) : 0, ok ? "in place" : "FAILED");
    } else Log("HOOK depth of field render call NOT FOUND: level depth of field stays");
  }
  uint8_t* pFrame = FindOnce(sFrame);
  if (pFrame) {
    void* old = nullptr;
    bool ok = PatchCallSite(pFrame + 3, (void*)&FrameHook, &old);
    g_origFrame = (FrameFn)old;
    Log("HOOK frame call at exe+%X -> frame function exe+%X: %s", (unsigned)(pFrame + 3 - g_base),
        old ? (unsigned)((uint8_t*)old - g_base) : 0, ok ? "in place" : "FAILED");
  } else Log("HOOK frame call NOT FOUND: no tick log this run");
  {
    Sig sEyeCall{"EYE_SETUP_CALL", "4D 8B 47 10 4C 89 F9 48 89 F2 41 89 D9 E8 ?? ?? ?? ?? 4A 8D 0C 37 48 81 C1 60 60 03 00", 0x406AF80};
    Sig sViewData{"VIEWDATA_IN_EYE", "4C 8D 86 20 01 00 00 48 89 F1 48 89 FA E8 ?? ?? ?? ?? 48 89 F0", 0x406D18A};
    Sig sSetTr{"CAM_SET_TRANSFORM", "C5 F8 28 02 C5 F8 C2 01 04 C4 E2 79 0E C0 75 3A C5 F8 28 42 10", 0x1BBEBE0};
    Sig sSetFov{"CAM_SET_FOV", "C5 FA 10 81 00 01 00 00 C5 F8 2E C1 75 02 7B 12", 0x1BBEA70};
    Sig sSetAsp{"CAM_SET_ASPECT", "C5 FA 10 81 04 01 00 00 C5 F8 2E C1 75 02 7B 12", 0x1BBEAE0};
    Sig sSetOff{"CAM_SET_PROJ_OFFSET", "C5 FB 10 89 08 01 00 00 C5 FB 10 02 C5 F0 C2 C8 04 C5 F0 C6 C9 50 C4 E2 79 0F C9 74 1F", 0x1BBEBA0};
    uint8_t* pE = FindOnce(sEyeCall); uint8_t* pV = FindOnce(sViewData);
    g_camSetTransform = (SetMatFn)FindOnce(sSetTr); g_camSetFov = (SetFloatFn)FindOnce(sSetFov);
    g_camSetAspect = (SetFloatFn)FindOnce(sSetAsp); g_camSetOffset = (SetVec2Fn)FindOnce(sSetOff);
    if (pE && pV && g_camSetTransform && g_camSetFov && g_camSetAspect && g_camSetOffset) {
      void* o1 = nullptr; void* o2 = nullptr;
      bool a = PatchCallSite(pE + 13, (void*)&EyeSetupHook, &o1);
      bool b = PatchCallSite(pV + 13, (void*)&ViewDataHook, &o2);
      g_origEyeSetup = (EyeSetupFn)o1; g_origViewData = (ViewDataFn)o2;
      Log("HOOK eye setup call %s (-> exe+%X), view data call %s (-> exe+%X)", a ? "in place" : "FAILED", o1 ? (unsigned)((uint8_t*)o1 - g_base) : 0,
          b ? "in place" : "FAILED", o2 ? (unsigned)((uint8_t*)o2 - g_base) : 0);
    } else Log("HOOK eye camera hooks not installed: a signature is missing");
  }
  {
    Sig sE1{"EYE_DRAW_LEFT", "C7 86 F0 1A 00 00 01 00 00 00 48 69 E8 D0 B6 04 00 48 89 4C 24 28 C7 84 29 E0 B5 04 00 01 00 00 00 48 89 F1 48 89 DA 49 89 F8 E8", 0};
    Sig sE2{"EYE_DRAW_RIGHT", "C7 86 F0 1A 00 00 02 00 00 00 41 C7 45 00 02 00 00 00 48 89 F1 48 89 DA 49 89 F8 E8", 0};
    AltWatchdog(g_base, g_imageSize);
    AltInstall(FindOnce(sE1), FindOnce(sE2));
  }
  {
    Sig sMap{"GPSTATE_MAP_GETTER", "48 8B 05 ?? ?? ?? ?? 48 8B 80 A8 00 00 00 C3", 0x3279200};
    Sig sCur{"GPSTATE_IS_CURRENT", "E8 ?? ?? ?? ?? 48 89 C1 44 8B 05 ?? ?? ?? ?? 48 BA 19 7C 4A 7F B9 79 37 9E 49 0F AF D0 48 89 D0 48 C1 E8 20 31 D0 44 8B 49 0C 46 8D 14 4D FF FF FF FF 31 D2 41 F7 F2 48 8B 01 4B 8D 0C 49 48 8D 0C C8 4E 8D 0C 89 41 8B 14 91 4C 8D 0C 52 46 3B 04 C8 74 10 0F 1F 00 8B 14 91 4C 8D 0C 52 46 3B 04 C8 75 F3 48 63 CA 48 8D 0C 49 48 8B 44 C8 08 8B 40 28 3B 46 08 0F 94 C3", 0x1CFF5F9};
    Sig sDef{"GPSTATE_IS_DEFAULT", "E8 ?? ?? ?? ?? 8B 40 08 3B 05 ?? ?? ?? ?? 0F 94 C0 48 83 C4 28 C3", 0x43BA409};
    uint8_t* a = FindOnce(sMap); uint8_t* b = FindOnce(sCur); uint8_t* c = FindOnce(sDef);
    g_stateOk = a && b && c && RipTarget(a + 3, a + 7) == g_base + RV(0x8A385B0) && RipTarget(b + 11, b + 15) == g_base + RV(0x87CA6BC) && RipTarget(c + 10, c + 14) == g_base + RV(0x87CA6F0);
    Log("STATE gameplay state reader %s", g_stateOk ? "on (globals as in HOOK_MAP section 8)" : "OFF (a signature or global moved)");
    MH_Initialize();  // CaptureStart calls it again; the second call only says already initialized
    Sig sUi{"UI_ONDRAWUI_ENTRY_AREA", "48 89 D9 31 D2 E8 ?? ?? ?? ?? 44 8B B7 70 03 00 00 4D 85 F6 74 2C", 0x3FB9216};
    Sig sSb{"SB_ONDRAWUI_BODY", "8B 84 87 C4 FC 00 00 48 8B 8F B0 FC 00 00 48 69 C0 D0 B6 04 00 48 01 C1 48 81 C1 78 45 03 00 E8 ?? ?? ?? ?? 44 8B 63 10 41 83 FC FF", 0xC76764};
    Sig sWb{"WEBM_UPDATE_FRAME", "80 BE A2 01 00 00 01 0F 85 ?? ?? ?? ?? 31 ED 83 BE 14 01 00 00 FF 74 32", 0x4130A36};
    Sig sRu{"UI_RENDERUI_GET_TARGET", "49 8B 4E 08 C6 44 24 20 00 48 8D 54 24 60 4C 8D 84 24 B0 00 00 00 41 B1 01 C5 F8 77 E8 ?? ?? ?? ??", 0x40C1D86};
    uint8_t* ru = FindOnce(sRu);
    if (ru && ru - g_base == RV(0x40C1D86) && RipTarget(ru + 29, ru + 33) == g_base + RV(0x4072770)) { void* f = g_base + RV(0x40C1C90); MH_STATUS c1 = MH_CreateHook(f, (void*)&HookRenderUI, (void**)&g_origRenderUI); Log("HOOK RenderUI exe+40C1C90: %s %s", MH_StatusToString(c1), MH_StatusToString(MH_EnableHook(f))); }
    Sig sRl{"UI_RENDER_LATE_CALL", "F6 D3 4C 8B 8C 24 70 0A 00 00 4C 8D 84 24 78 0D 00 00 80 E3 01 88 5C 24 28 48 8B 84 24 90 00 00 00 48 89 44 24 20 48 8B 8C 24 88 00 00 00 48 89 FA", 0x3BC399A};
    uint8_t* rl = FindOnce(sRl);
    if (rl && rl - g_base == RV(0x3BC399A) && RipTarget(rl + 0x32, rl + 0x36) == g_base + RV(0x3C21340)) { void* f = g_base + RV(0x3C21340); MH_STATUS c1 = MH_CreateHook(f, (void*)&HookRenderLate, (void**)&g_origRenderLate); Log("HOOK RenderLate exe+3C21340: %s %s", MH_StatusToString(c1), MH_StatusToString(MH_EnableHook(f))); }
    else Log("HOOK RenderLate not hooked (signature or call target moved)");
    uint8_t* u = FindOnce(sUi); uint8_t* s = FindOnce(sSb); uint8_t* w = FindOnce(sWb);
    if (u && u - g_base == RV(0x3FB9216)) { void* f = u - 0xA6; MH_STATUS c1 = MH_CreateHook(f, (void*)&HookOnDrawUI, (void**)&g_origOnDrawUI); Log("HOOK menus/video drawer exe+%X: %s %s", (unsigned)((uint8_t*)f - g_base), MH_StatusToString(c1), MH_StatusToString(MH_EnableHook(f))); }
    if (s && s - g_base == RV(0xC76764)) { void* f = s - 0xD4; MH_STATUS c1 = MH_CreateHook(f, (void*)&HookSbDrawUI, (void**)&g_origSbDrawUI); Log("HOOK HUD drawer exe+%X: %s %s", (unsigned)((uint8_t*)f - g_base), MH_StatusToString(c1), MH_StatusToString(MH_EnableHook(f))); }
    if (w && w - g_base == RV(0x4130A36)) { void* f = g_base + RV(0x4130990); MH_STATUS c1 = MH_CreateHook(f, (void*)&HookWebm, (void**)&g_origWebm); Log("HOOK video frame upload exe+4130990: %s %s", MH_StatusToString(c1), MH_StatusToString(MH_EnableHook(f))); }
  }
  CaptureStart();
  SettingsLoad();
  InstallInputHooks();
  CreateThread(nullptr, 0, MenuThread, nullptr, 0, nullptr);
  CreateThread(nullptr, 0, CommandThread, nullptr, 0, nullptr);
  return 0;
}

static void LoadReal() {
  char sys[MAX_PATH]; GetSystemDirectoryA(sys, MAX_PATH);
  std::string p = std::string(sys) + "\\version.dll";
  HMODULE real = LoadLibraryA(p.c_str());
  for (int i = 0; i < 17; i++) g_realVersion[i] = real ? (uintptr_t)GetProcAddress(real, kVersionNames[i]) : 0;
}

BOOL WINAPI DllMain(HMODULE h, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_DETACH) { AspectRestoreAtExit(); return TRUE; }
  if (reason != DLL_PROCESS_ATTACH) return TRUE;
  g_self = h;
  DisableThreadLibraryCalls(h);
  g_base = (uint8_t*)GetModuleHandleA(nullptr);
  char path[MAX_PATH]; GetModuleFileNameA(h, path, MAX_PATH);
  g_gameDir = path; g_gameDir = g_gameDir.substr(0, g_gameDir.rfind('\\'));
  InitializeCriticalSection(&g_logLock);
  g_log = fopen((g_gameDir + "\\RaymanRetoldVR.log").c_str(), "w");
  LoadReal();
  Log("RaymanRetoldVR %s loaded as version.dll, real version.dll %s", kBuild, g_realVersion[0] ? "loaded" : "MISSING");
  // Chain-load another version.dll mod if the player has one (TECHNIQUES.md "Every proxy DLL chain-loads").
  HMODULE chain = LoadLibraryA((g_gameDir + "\\version_chain.dll").c_str());
  Log("CHAIN version_chain.dll %s", chain ? "loaded" : "not present");
  CreateThread(nullptr, 0, StartThread, nullptr, 0, nullptr);
  return TRUE;
}
