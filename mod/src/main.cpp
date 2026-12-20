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
// Build 62: the camera the eyes are built from, for the CAMFOLLOW log line (does it follow Rayman in every stereo mode).
static std::atomic<float> g_basePos[3]; static std::atomic<uint32_t> g_baseN{0};
static std::atomic<uint32_t> g_srcRestores{0}, g_srcGameWrote{0}, g_srcKept{0};
static std::atomic<int> g_followLog{0}; static std::atomic<uint32_t> g_sideSkips{0};
#include <mutex>
#include <unordered_map>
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

void SlInstall(); void SlEyeResetFix(int on); void SlViewportOverride(uint32_t vp); int SlSetOptionsFor(uint32_t vp, const void* options, void* fn); void SlDetail(int n); void SlMatLog(int n); void SlStats(unsigned frames);  // sl.cpp: Streamline probe
static void DlssStat();
#ifdef RRVR_RELEASE
#include "rrvr_version.h"
static const char* kBuild = RRVR_VERSION;  // player build: no lab commands, no lab probes
#else
static const char* kBuild = "build 100 lab, HUD panel every frame in Rebuilt";
#endif
bool AltInstall(uint8_t* e1, uint8_t* e2); void AltSet(int mode); int AltMode(); int AltDrawEye(); void AltStats(char* out, size_t n); int AltPickEye(); void AltTwinFrame(int eye); void AltTwinStats(char* out, size_t n); void AltBeat(); void AltWatchdog(uint8_t* base, size_t size); void AltSuspend(bool on); int AltChosen(); extern std::atomic<int> g_altSuspendOn;
bool RbRebuiltOk(); bool RbCommand(const std::string& c, const std::string& line); void RbSlEye(int engineEye); void RbNoteCams(int v, const float* out, const float cams[2][16]); void RbSetCap(int on); void RbDumpStart(const char* path); void RbStats(char* out, size_t n);
void PerfEarly(); void PerfMarkersInit(); void PerfFrame(); bool PerfCommand(const std::string& c, const std::string& line);

// Build 16: addresses per game version. The code keeps the RVAs of buildid 26720422 (image size 0x1B224000); RV() gives
// the same place in the running version: buildid 26941194 (image 0x1B9A2000, patched 2026-12-07) from re\port_pair.py,
// re\port_settings.py and static checks (RE_NOTES "Port to 26941194"). Unknown version: RV() returns 0 and the
// features that write game memory or hook by fixed address stay off.
int g_v2off = 0;  // lab bisect switch (vrlab_v2off.txt): 1 DLSS per eye, 2 UI hooks, 4 motion timing hooks, 8 sharpen/RT writes, 16 Performance rows
static int g_ver = -1;  // 0 = 26720422, 1 = 26941194, 2 = 27387622 (patched 2026-12-18), -1 = unknown
extern std::string g_gameDir; extern size_t g_imageSize; void Log(const char* fmt, ...);
struct RvPair { uint32_t a, b, c; };  // a 26720422, b 26941194, c 27387622 (0 = not ported: reads off, never written)
static const RvPair kRv[] = {
  {0x3933BB0, 0x394E7C0, 0x3957BE0},
  {0x6062D40, 0x60843C0, 0x6091180},
  {0x3933150, 0x394DD60, 0x3957180},
  {0x3BCCD30, 0x3BE7C20, 0x3BF12B0},
  {0x4072770, 0x408BE40, 0x40956E0},
  {0x40C1C90, 0x40DB370, 0x40E4C20},
  {0x40C1D86, 0x40DB466, 0x40E4D16},
  {0x3C21340, 0x3C3C2B0, 0x3C45A00},
  {0x3BC399A, 0x3BDE88A, 0x3BE7F1A},
  {0x3FB9216, 0x3FD28E6, 0x3FDC186},
  {0xC76764, 0xC79354, 0xC7A734},
  {0x4130A36, 0x4149FC6, 0x4153876},
  {0x4130990, 0x4149F20, 0x41537D0},
  {0x6651B68, 0x6673208, 0x6680368},
  {0x8460ED0, 0x8487AD0, 0x8495450},  // Raytracing Enabled (byte), RE_NOTES "Lighting settings cost"
  {0x87E70C0, 0x880EEC0, 0x0},  // 27387622: no static pointer found (881CA28 was wrong: steps 0); FwNow uses the scheduler's
  {0x8A385B0, 0x8A60410, 0x8A6DF70},
  {0x87CA6BC, 0x87F24FC, 0x880002C},
  {0x87CA6F0, 0x87F2530, 0x8800060},
  {0x87CA6E8, 0x87F2528, 0x8800058},
  {0x86E09E8, 0x8707668, 0x8715068},
  {0x8D65780, 0x8D8D5C0, 0x8D9B140},
  {0x8AA26A8, 0x8ACA508, 0x8AD8068},
  {0x8AA2738, 0x8ACA598, 0x8AD80F8},
  {0x8CAA180, 0x8CD1FC0, 0x8CDFB40},
  {0x8469A04, 0x8490624, 0x849DFA4},
  {0x8469A08, 0x8490628, 0x849DFA8},
  {0x8CAE4B8, 0x8CD62F8, 0x0},
  {0x8A81B81, 0x8AA99E1, 0x0},
  {0x8452850, 0x8479450, 0x0},
  {0x848AFF9, 0x84B1C19, 0x84BF599},
  {0x8CA6899, 0x8CCE6F9, 0x8CDC259},
  {0x8CA69C0, 0x8CCE820, 0x8CDC380},
  {0x8455FC8, 0x847CBC8, 0x848A548},
  {0x8455F90, 0x847CB90, 0x848A510},
  {0x8CA6B80, 0x8CCE9E0, 0x8CDC540},
  {0x836223C, 0x8388E3C, 0x0},
  {0x8CA6750, 0x8CCE5B0, 0x8CDC110},
  {0x845C63E, 0x848323E, 0x0},
  {0x8D1CED8, 0x8D44D18, 0x8D52898},
  {0x8D1CEF8, 0x8D44D38, 0x8D528B8},
  {0x8D1CCB0, 0x8D44AF0, 0x8D52670},
  {0x8D1CF08, 0x8D44D48, 0x8D528C8},
  {0x8D1CF18, 0x8D44D58, 0x8D528D8},
  {0x8D1CF78, 0x8D44DB8, 0x8D52948},
  {0x8D1CF88, 0x8D44DC8, 0x8D52958},
  {0x8D1CF68, 0x8D44DA8, 0x8D52938},
  {0x8D1CF98, 0x8D44DD8, 0x8D52968},
  {0x8D1CEB8, 0x8D44CF8, 0x8D52878},
  {0x8D1CFA8, 0x8D44DE8, 0x8D52978},
  {0x8D1CFB8, 0x8D44DF8, 0x8D52988},
  {0x8D1CF28, 0x8D44D68, 0x8D528E8},
  {0x8D1CFC8, 0x8D44E08, 0x8D52998},
  {0x8D1CFD8, 0x8D44E18, 0x8D529A8},
  {0x8D1CCA0, 0x8D44AE0, 0x8D52660},
  {0x8D1CF38, 0x8D44D78, 0x8D528F8},
  {0x8D1CF48, 0x8D44D88, 0x8D52918},
  {0x8D1CF58, 0x8D44D98, 0x8D52928},
  {0x8D1CFE8, 0x8D44E28, 0x8D529B8},
  {0xFFFF0001, 0, 0x8D52908},  // PreIntraLevelTransition: a gameplay state new in 27387622 (no older address)
};
int GameVer() { return g_ver; }  // perf.cpp: its own fixed addresses need buildid 26941194
static int DetectGameVer() {
  int v = g_imageSize == 0x1B224000 ? 0 : g_imageSize == 0x1B9A2000 ? 1 : g_imageSize == 0x1B521000 ? 2 : -1;
#ifndef RRVR_RELEASE
  // Lab only: vrlab_unknownver.txt in the game folder makes the mod treat the game as an unknown (updated) version,
  // so the update path can be tested without a game update (release list item 8).
  if (FILE* bf = fopen((g_gameDir + "/vrlab_v2off.txt").c_str(), "r")) { if (fscanf(bf, "%d", &g_v2off) != 1) g_v2off = 0; fclose(bf); Log("VERSION lab switch vrlab_v2off.txt: off mask %d", g_v2off); }
  if (v >= 0 && GetFileAttributesA((g_gameDir + "/vrlab_unknownver.txt").c_str()) != INVALID_FILE_ATTRIBUTES) { v = -1; Log("VERSION lab switch vrlab_unknownver.txt: treated as an unknown game version"); }
#endif
  return v;
}
#ifndef RRVR_RELEASE
// Lab only (vrlab_crashlog.txt): log access violations and other fatal first-chance exceptions with the module and
// offset of the faulting instruction and the return addresses found on the stack, to find a crash with no dump.
static std::atomic<int> g_vehLeft{40};
static void VehWhere(uint64_t a, char* out, size_t n) {
  HMODULE m = nullptr; char name[MAX_PATH] = "?";
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m) && m) {
    GetModuleFileNameA(m, name, MAX_PATH); const char* b = strrchr(name, 92); snprintf(out, n, "%s+%llX", b ? b + 1 : name, (unsigned long long)(a - (uint64_t)m));
  } else snprintf(out, n, "%llX", (unsigned long long)a);
}
static bool VehRead(const uint64_t* p, uint64_t* v) { __try { *v = *p; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static LONG CALLBACK CrashVeh(EXCEPTION_POINTERS* e) {
  DWORD c = e->ExceptionRecord->ExceptionCode;
  if (c != EXCEPTION_ACCESS_VIOLATION && c != EXCEPTION_ILLEGAL_INSTRUCTION && c != EXCEPTION_STACK_OVERFLOW && c != EXCEPTION_INT_DIVIDE_BY_ZERO && c != 0xC0000409) return EXCEPTION_CONTINUE_SEARCH;
  if (g_vehLeft.fetch_sub(1) <= 0) return EXCEPTION_CONTINUE_SEARCH;
  char w[160]; VehWhere(e->ContextRecord->Rip, w, sizeof w);
  ULONG_PTR info1 = e->ExceptionRecord->NumberParameters > 1 ? e->ExceptionRecord->ExceptionInformation[1] : 0;
  ULONG_PTR info0 = e->ExceptionRecord->NumberParameters > 0 ? e->ExceptionRecord->ExceptionInformation[0] : 0;
  char st[1800] = ""; size_t sl = 0; const uint64_t* sp = (const uint64_t*)e->ContextRecord->Rsp; int found = 0;
  for (int i = 0; i < 256 && found < 10; i++) {
    uint64_t v = 0; if (!VehRead(sp + i, &v)) break;
    HMODULE m = nullptr;
    if (v > 0x10000 && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)v, &m) && m) { char s2[160]; VehWhere(v, s2, sizeof s2); sl += snprintf(st + sl, sizeof st - sl, " %s", s2); if (sl >= sizeof st) break; found++; }
  }
  Log("CRASHLOG code %08lX at %s (%s %llX) thread %lu rax %llX rcx %llX rdx %llX | stack:%s", c, w, info0 == 1 ? "write" : info0 == 8 ? "exec" : "read",
      (unsigned long long)info1, GetCurrentThreadId(), e->ContextRecord->Rax, e->ContextRecord->Rcx, e->ContextRecord->Rdx, st);
  return EXCEPTION_CONTINUE_SEARCH;
}
#endif
static uint32_t RV(uint32_t old) {
  if (g_ver == 0) return old;
  if (g_ver == 1) for (const auto& p : kRv) if (p.a == old) return p.b;
  if (g_ver == 2) for (const auto& p : kRv) if (p.a == old) return p.c;
  return 0;
}
// Addresses written as their buildid 26941194 value (motion timing hooks): the same place in 27387622 (RE_NOTES
// "Port to 27387622"), else unchanged; each use checks the bytes there, so a wrong version only turns the feature off.
static uint32_t V1(uint32_t a) {
  static const uint32_t k[][2] = {{0x24DE5ED, 0x24E74DD}, {0x1A707C0, 0x1A74D20}, {0x24DE674, 0x24E7564}, {0x1A673F0, 0x1A6B7F0},
    {0x8728DF0, 0x87367F0}, {0x1A47550, 0x1A4B850}, {0x1A01378, 0x1A05888}, {0xC87390, 0xC88860}, {0xC873AB, 0xC888D2}};
  if (g_ver == 2) { for (auto& p : k) if (p[0] == a) return p[1]; return 0; }
  return a;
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
// Screen with depth (Steve, 2026-12-14): in Screen mode during play the screen becomes Ori VR's stage, a window onto the
// game with real 3D behind and in front of it (StageEye), instead of a flat picture. Menus, loading and videos stay flat.
// Lab `screen3d 0` turns it off (flat Screen as before); Depth 0 is the zero-difference control.
static std::atomic<int> g_screen3d{1};
static std::atomic<bool> g_stageNow{false};
// Build 56: stage eyes with equal left/right halves and a per-eye crop on the screen quad (lab stagesym 0 = the record's
// sideways offset, as camvr 2 did before; that offset bends depth in levels, RigB 2026-12-14).
static std::atomic<int> g_stageSym{1};
void XrSetQuadCrop(int eye, float u0, float u1); void XrQuadCropOn(bool on); void XrSetQuadWindow(float hOverW); void XrSetLetter(bool on);
// Build 59 (Steve, build 58 headset): the depth screen was the headset eye's shape (about square). The stage window now
// has the game's 16:9 shape (stageaspect, 0 = the record's), and with stageletter 1 (default) the game's viewport goes
// back to its 16:9 preset while the screen has depth, so it draws only a 16:9 band of the eye picture (fewer pixels,
// and the HUD is laid out for 16:9 as on a monitor).
static std::atomic<float> g_stageAspect{16.f / 9.f};
std::atomic<int> g_stageLetter{0};  // build 90: 0 by default (Silhouette fix row), the menu sets it
static std::atomic<float> g_popOut{0.f};   // build 62: Screen view Pop-out, 0..1 (menu 0..100%)
static std::atomic<int> g_stageLog{0};
// Screen log (2026-12-16, for Steve's run: Rayman left the Screen view on a climb). While Screen view is on, every 0.5 s
// one SCRLOG line: the game camera as the game built it, our window and the head offset. The last 20 s (40 lines) are
// written again when the mod menu opens and with every mod snapshot (Steve: by the snapshot Rayman is back in view). Lab `scrlog 0` turns it off.
struct ScrLogWin { bool valid; float d, W, H, k, tL, tR, tU, tD, T, offy, keep, cropL, cropR, px, py, pz; };
static ScrLogWin g_scrWin{};
static std::atomic<int> g_scrLogOn{1};
static uint64_t g_scrLogNext = 0;
static char g_scrRing[40][400];
static int g_scrRingN = 0;
static SRWLOCK g_scrLock = SRWLOCK_INIT;
static std::atomic<int> g_stageFlag{0};
static std::atomic<int> g_stageVFix{1};
static std::atomic<float> g_stageOffK{1.f};   // build 64: keep the game's up/down lens shift in the stage view (lab stageoffy 0/1)   // build 63: correct the engine's letterbox up/down view (lab stagevfix 0/1)   // lab stageflag: 0 leave the record's aspect-by-hand byte, 1 set it, 2 clear it    // lab stagelog n: log the next n stage eye records
static void StageSwitch(bool on);  // after the stage globals
static std::atomic<int> g_panelAuto{0};
static std::atomic<int> g_camTrace{0}, g_camLock{0}, g_camLockGrab{1};
static std::atomic<float> g_tickHz{0}, g_tickInterp{-1};
static std::atomic<int> g_tickFix{0}, g_tickFixLog{0};
// Own Stereo (2026-12-10, Steve: "roll our own stereo"): the engine draws plain mono and the mod makes the pair. Two game
// frames per headset frame: frame A moves the game on and is drawn for the left eye, frame B is frozen (the scheduler is
// not run: 0 logic steps, frame time 0, same blend; the mod gives it frame A's game camera and head pose) and is drawn
// for the right eye. Both eyes show the same game moment. g_twinFrozen is set by the frame hook for the frame it starts.
static std::atomic<int> g_twinFrozen{0}, g_twinDlss{0}, g_twinLog{0};  // DLSS: one shared history as in the game's flat mode (measured cleaner than one per eye, RE_NOTES "Own Stereo")
// Lab: twinsame 1 draws frame B with frame A's eye camera too (both pictures should then be the same: what still differs
// is what frame B did not freeze). twinraw 1 also gives frame B an engine frame time of 0 (and frame A the whole time).
static std::atomic<int> g_twinSame{0}, g_twinRaw{0};
static std::atomic<uint32_t> g_twinA{0}, g_twinB{0}, g_twinCamSame{0}, g_twinCamDiff{0};
// Which camera a finished picture was drawn with. The cameras are set on the game thread, which can be a frame ahead of
// the render thread (ORDER log 2026-12-10 17:19), so "the newest camera" at Present can be the next frame's, which in Own
// Stereo is the other eye. The render thread gives Streamline each frame's camera position (slSetConstants, +376) before
// it presents that frame: it is matched here against the positions the mod set, and the copy at Present uses that one.
struct TwinCam { float pos[3]; uint32_t seq; };
static TwinCam g_twinCams[8]; static std::mutex g_twinCamLock;
static std::atomic<uint32_t> g_twinSeenSeq{0}, g_twinMatch{0}, g_twinNoMatch{0};
static std::atomic<uint64_t> g_twinSeenTick{0};
static std::atomic<int> g_tagFifoOn{1}, g_tagRb{1}, g_tagLog{0};  // tagrb 1: Rebuilt Stereo takes the tag too (build 28 used the newest camera sequence; tagrb 0)
static uint32_t g_tagFifo[8], g_tagFifoHead = 0, g_tagFifoN = 0, g_tagOver = 0;  // under g_twinCamLock
static uint32_t g_tagDeep = 0, g_tagHeal = 0; static std::atomic<int> g_tagHealOn{1};  // under g_twinCamLock (tagheal 0 = build 34)
static uint32_t g_tagDepth[4], g_tagDiff, g_tagSame, g_tagEmpty, g_tagCamAhead, g_tagCamSame;  // under g_twinCamLock
void TwinNoteConst(const void* c) {
  if (!g_twinFrozen.load() && g_twinSeenTick.load() == 0 && g_twinA.load() == 0) { /* cheap when Own Stereo never ran */ }
  const float* f = (const float*)c;
  std::lock_guard<std::mutex> l(g_twinCamLock);
  uint32_t best = 0; bool found = false;
  for (const TwinCam& t : g_twinCams) {
    if (!t.seq) continue;
    if (fabsf(t.pos[0] - f[94]) < 2e-4f && fabsf(t.pos[1] - f[95]) < 2e-4f && fabsf(t.pos[2] - f[96]) < 2e-4f && (!found || (int32_t)(t.seq - best) > 0)) { best = t.seq; found = true; }
  }
  if (found) { g_twinSeenSeq = best; g_twinSeenTick = GetTickCount64(); g_twinMatch++;
    if (g_tagFifoN < 8) { g_tagFifo[(g_tagFifoHead + g_tagFifoN) & 7] = best; g_tagFifoN++; } else { g_tagFifoHead++; g_tagFifo[(g_tagFifoHead + 7) & 7] = best; g_tagOver++; }
  } else g_twinNoMatch++;
}
// Build 29 (2026-12-11): Steve's RigA snapshots showed Own Stereo's eyes swapped and Rebuilt's eyes identical, never seen
// on RigB. Suspect: the render thread gives Streamline the NEXT frame's camera before the present thread copies this
// frame's picture, so "the newest camera seen" is the other eye. Each matched camera is queued here in render order and
// each picture at Present takes the oldest (pictures are presented in the order they were drawn). `tagfifo 0` = build 28.
// TAGSTAT logs how many cameras were queued at each Present and how often the oldest differs from the newest.
uint32_t TagTake(uint32_t newest, bool* ok) {
  std::lock_guard<std::mutex> l(g_twinCamLock);
  // Build 35 (2026-12-12, Steve's build 34 RigA log): after Own -> Native -> Rebuilt in quick succession one camera was
  // queued and never taken, so from then on every picture took the camera one frame old (queue depth 2 at every Present
  // for the rest of the run) and Rebuilt showed the eyes swapped. Normal depth is 1 in both modes on both rigs. Fix:
  // empty the queue when the stereo mode changes, and if it holds 2 or more at 8 Presents in a row, drop the stale ones.
  { static int lastMode = -1; int m = AltMode();
    if (m != lastMode) { lastMode = m; if (g_tagFifoN > 1) { g_tagFifoHead += g_tagFifoN - 1; g_tagFifoN = 1; g_tagHeal++; } g_tagDeep = 0; } }
  if (g_tagFifoN >= 2) { if (++g_tagDeep >= 8 && g_tagHealOn.load()) { g_tagFifoHead += g_tagFifoN - 1; g_tagFifoN = 1; g_tagHeal++; g_tagDeep = 0; } } else g_tagDeep = 0;
  g_tagDepth[g_tagFifoN > 3 ? 3 : g_tagFifoN]++;
  if (!g_tagFifoN) { g_tagEmpty++; *ok = false; return newest; }
  uint32_t q = g_tagFifo[g_tagFifoHead & 7]; g_tagFifoHead++; g_tagFifoN--;
  if (q != newest) g_tagDiff++; else g_tagSame++;
  *ok = true; return q;
}
void TagStats(char* out, size_t n) {
  std::lock_guard<std::mutex> l(g_twinCamLock);
  snprintf(out, n, "queued cameras at Present 0:%u 1:%u 2:%u 3+:%u | oldest vs newest: differ %u same %u | empty %u overflow %u stale dropped %u (total) | using %s | newest camera set vs picture's camera: ahead %u same %u (Rebuilt %s)",
    g_tagDepth[0], g_tagDepth[1], g_tagDepth[2], g_tagDepth[3], g_tagDiff, g_tagSame, g_tagEmpty, g_tagOver, g_tagHeal, g_tagFifoOn.load() ? "oldest (tagfifo 1)" : "newest (tagfifo 0, build 28)",
    g_tagCamAhead, g_tagCamSame, g_tagRb.load() ? "uses the picture's camera, tagrb 1" : "uses the newest camera set, tagrb 0 = build 28");
  memset(g_tagDepth, 0, sizeof g_tagDepth); g_tagDiff = g_tagSame = g_tagEmpty = g_tagOver = g_tagCamAhead = g_tagCamSame = 0;
}
void TagLogArm(int n) { g_tagLog = n; }
static void TagReset() { std::lock_guard<std::mutex> l(g_twinCamLock); g_tagFifoN = 0; }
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
    uint8_t* c = g_base + V1(0x24DE5ED);  // call 1A707C0 at the end of the step body
    ok = (c[0] == 0xE8 && (int64_t)(c + 5 + *(int32_t*)(c + 1) - g_base) == V1(0x1A707C0)) ? 1 : 0;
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
// Build 27: every moving thing (actors and friezes, "pickables") gets its drawn position from one list, World+0x220
// (m_pickablesToUpdate), which an object joins only when its logic step runs (registerForBridge 0x1A47550). The blend
// call at 0x24DE674 (0x1A673F0(W, D8)) walks only that list, so on a frame with 0 logic steps nothing moves: the whole
// scene's moving parts freeze one frame in six at 72 Hz (Fable pass FABLE_ANIM_CLOCK.md, HOOK_MAP section 10).
// Fix (`blendall`): the call goes to our function, which calls the game's blend and then blends (and registers for the
// Snowdrop bridge) every interpolated pickable of World+0xBF0 that is not on the list yet. 1 = on 0-step frames only,
// 2 = every frame. `blendlog n` logs list sizes per frame (probe P1).
static bool PatchCallSite(uint8_t* callInsn, void* newTarget, void** oldTarget);
typedef void(__fastcall* BlendApplyFn)(uint8_t* W, float t);
static BlendApplyFn g_origBlendApply;
static std::atomic<int> g_blendAll{0}, g_blendLog{0};
static std::atomic<uint8_t*> g_lastFw{nullptr};
// The framework object: the static pointer where known, else (27387622) the one the scheduler call last got.
static uint8_t* FwNow() { if (g_fwSingleton) return *g_fwSingleton; return g_lastFw.load(); }
static std::atomic<uint64_t> g_blendExtra{0}, g_blendFrames{0};
static std::atomic<uint32_t> g_logicTick{0};  // logic steps run so far (build 30 rotation blend)
static uint8_t* PickableFromHandle(uint32_t h) {
  if (!h) return nullptr;
  uint8_t* tab = *(uint8_t**)(g_base + V1(0x8728DF0));
  if (!tab) return nullptr;
  uint8_t* pool = *(uint8_t**)(tab + (h & 0xF) * 0x60 + 0x48);
  if (!pool) return nullptr;
  uint32_t off = h & 0xFFFFF0;
  if (*(uint32_t*)(pool + off) != (h >> 24)) return nullptr;
  return *(uint8_t**)(pool + off + 8);
}
static void __fastcall BlendApplyHook(uint8_t* W, float t) {
  uint8_t* fw = g_lastFw.load();
  int steps = fw ? *(int*)(fw + 0xC0) : -1;
  // 27387622 (build 85, static read of 1A6B7F0 / 1A6B740 / 1A4B850): the blend apply ignores its argument and takes the
  // world from the global 8736E28; the world layout moved by 0x20: list W+0x240/+0x248 (was 0x220), pending W+0x2A0,
  // interpolated list W+0xC10/+0xC18 (was 0xBF0/0xBF8). Build 81 crashed reading the old 0xBF8 slot.
  uint8_t* Wl = W; size_t d = 0;
  if (g_ver == 2) { Wl = *(uint8_t**)(g_base + 0x8736E28); d = 0x20; }
  uint64_t before = Wl ? *(uint64_t*)(Wl + 0x220 + d) : 0, pend = Wl ? *(uint64_t*)(Wl + 0x280 + d) : 0;
  uint32_t nInterp = Wl ? *(uint32_t*)(Wl + 0xBF0 + d) : 0;
  if (steps > 0) g_logicTick += (uint32_t)steps;
  g_origBlendApply(W, t);
  int mode = g_blendAll.load();
  int extra = 0;
  if (Wl && mode && !g_twinFrozen.load() && (mode == 2 || steps == 0)) {
    auto reg = (void(__fastcall*)(uint8_t*, uint8_t*, int))(g_base + V1(0x1A47550));
    uint32_t* hs = *(uint32_t**)(Wl + 0xBF8 + d);
    for (uint32_t i = 0; hs && i < nInterp; i++) {
      uint8_t* p = PickableFromHandle(hs[i]);
      if (!p) continue;
      void** vt = *(void***)p;
      if (!((bool(__fastcall*)(uint8_t*, uint32_t))vt[1])(p, 0x2371CC09)) continue;
      if (*(int*)(p + 0x198) != 0) continue;  // already on the list: blended by the game above
      reg(Wl, p, 1);  // 27387622: third argument 1 = also append to the list, as the game's own callers pass (garbage before)
      ((void(__fastcall*)(uint8_t*, float))vt[8])(p, t);
      extra++;
    }
    g_blendExtra += extra;
  }
  g_blendFrames++;
  if (g_blendLog > 0) {
    g_blendLog--;
    Log("BLENDP steps %d t %.3f list %llu pending %llu interp %u extra %d thread %u", steps, t, (unsigned long long)before,
        (unsigned long long)pend, nInterp, extra, GetCurrentThreadId());
  }
}
static void BlendHookInstall() {
  if (g_v2off & 4) return;
  static bool tried = false;
  if (tried) return;
  tried = true;
  uint8_t* c = g_base + V1(0x24DE674);
  if (c[0] != 0xE8 || (int64_t)(c + 5 + *(int32_t*)(c + 1) - g_base) != V1(0x1A673F0)) { Log("BLENDALL call site check FAILED (other game version): off"); return; }
  void* o = nullptr;
  if (PatchCallSite(c, (void*)&BlendApplyHook, &o)) { g_origBlendApply = (BlendApplyFn)o; Log("BLENDALL blend call at exe+%X hooked", V1(0x24DE674)); }
  else Log("BLENDALL patch failed");
  extern void RotBlendInstallFwd(); RotBlendInstallFwd();
}
// Build 30 (2026-12-11, Steve: "make sure nothing is 60 Hz fighting the headset"): the game blends only the POSITION of
// moving things between its 60 Hz ticks. Each Snowdrop bridge component's blend (exe+C87390, called per component at
// exe+1A01378 from the pickable blend 1A012D0) does pos = prev(+0x3D0) + t * (cur(+0x410) - prev) with a teleport guard,
// but copies the current rotation and scale rows (+0x3E0, +0x3F0, +0x400) to the drawn ones (+0x420..) as they are, so
// every turning, spinning or scaling thing moves in 60 Hz steps. `blendrot 1` (on with Motion timing Smooth): the mod
// keeps each component's rows from its previous tick and hands the blend the rows lerped by the same t (snapped when a
// row turns more than about 25 degrees or flips, e.g. Rayman turning round), then puts the real rows back.
typedef void(__fastcall* CompBlendFn)(uint8_t* c, float t);
static CompBlendFn g_origCompBlend;
static std::atomic<int> g_blendRot{1};
static std::atomic<uint64_t> g_rotBlended{0}, g_rotSnapped{0}, g_rotStill{0};
struct RotRec { float last[12]; float prev[12]; uint32_t tick; };
static std::unordered_map<uint8_t*, RotRec> g_rotRecs; static std::mutex g_rotLock;
// Far steps (2026-12-11, from the Nexus "Uncap FPS + High-FPS Physics/Anim Fix" by the RLR Mod Loader authors, MIT,
// RE_NOTES "Nexus ... compared"): the game's blend snaps anything that moved over 0.316 units in one 60 Hz tick
// (distance squared 0.1 at 53B2AD4), so fast things step at 60 Hz. Up to `farstep` units (default 4, as that mod)
// the position is blended too. Done after the game's blend, at our call-site hook, never in the game's code.
static std::atomic<float> g_farStepSq{16.f}; static std::atomic<uint32_t> g_farBlended{0}, g_farSnapped{0};
static void CompBlendInner(uint8_t* c, float t);
static void __fastcall CompBlendHook(uint8_t* c, float t) {
  CompBlendInner(c, t);
  if (!c || !g_blendAll.load() || g_twinFrozen.load()) return;
  const float* pv = (const float*)(c + 0x3D0); const float* cu = (const float*)(c + 0x410);
  float dx = cu[0] - pv[0], dy = cu[1] - pv[1], dz = cu[2] - pv[2], d2 = dx * dx + dy * dy + dz * dz;
  if (d2 < 0.1f) return;
  if (d2 >= g_farStepSq.load()) { g_farSnapped++; return; }
  float a = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
  float* o = (float*)(c + 0x450); o[0] = pv[0] + a * dx; o[1] = pv[1] + a * dy; o[2] = pv[2] + a * dz;
  g_farBlended++;
}
static void CompBlendInner(uint8_t* c, float t) {
  if (!g_blendRot.load() || !g_blendAll.load() || g_twinFrozen.load() || !c) { g_origCompBlend(c, t); return; }
  float* rows = (float*)(c + 0x3E0);
  float cur[12]; memcpy(cur, rows, sizeof cur);
  float prev[12]; bool have = false;
  {
    std::lock_guard<std::mutex> l(g_rotLock);
    uint32_t tick = g_logicTick.load();
    auto it = g_rotRecs.find(c);
    if (it == g_rotRecs.end()) { RotRec r; memcpy(r.last, cur, sizeof cur); memcpy(r.prev, cur, sizeof cur); r.tick = tick; g_rotRecs.emplace(c, r); if (g_rotRecs.size() > 20000) g_rotRecs.clear(); }
    else {
      RotRec& r = it->second;
      if (r.tick != tick) { memcpy(r.prev, r.last, sizeof cur); memcpy(r.last, cur, sizeof cur); r.tick = tick; }
      else if (memcmp(r.last, cur, sizeof cur) != 0) { memcpy(r.last, cur, sizeof cur); }  // changed without a tick we saw: take it as current
      memcpy(prev, r.prev, sizeof prev); have = true;
    }
  }
  if (!have || memcmp(prev, cur, sizeof cur) == 0) { g_rotStill++; g_origCompBlend(c, t); return; }
  bool snap = false;
  for (int r = 0; r < 3 && !snap; r++) {
    const float* a = prev + 4 * r; const float* b = cur + 4 * r;
    float la = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]), lb = sqrtf(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
    if (la < 1e-6f || lb < 1e-6f) { snap = true; break; }
    float cs = (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / (la * lb);
    if (cs < 0.9f || la / lb > 1.5f || lb / la > 1.5f) snap = true;
  }
  if (snap) { g_rotSnapped++; g_origCompBlend(c, t); return; }
  float mix[12]; for (int i = 0; i < 12; i++) mix[i] = prev[i] + t * (cur[i] - prev[i]);
  memcpy(rows, mix, sizeof mix);
  g_origCompBlend(c, t);
  memcpy(rows, cur, sizeof cur);
  g_rotBlended++;
}
static void RotBlendInstall() {
  static bool tried = false;
  if (tried) return;
  tried = true;
  uint8_t* c = g_base + V1(0x1A01378);
  if (g_ver < 1 || c[0] != 0xE8 || (int64_t)(c + 5 + *(int32_t*)(c + 1) - g_base) != V1(0xC87390)) { Log("BLENDROT call site check FAILED (other game version): off"); return; }
  const uint8_t* f = g_base + V1(0xC873AB);  // lea r8,[rcx+0x3E0] / lea rdx,[rcx+0x3F0]: the rows the blend copies
  if (!(f[0] == 0x4C && f[1] == 0x8D && f[2] == 0x81 && *(const uint32_t*)(f + 3) == 0x3E0)) { Log("BLENDROT blend body check FAILED: off"); return; }
  void* o = nullptr;
  if (PatchCallSite(c, (void*)&CompBlendHook, &o)) { g_origCompBlend = (CompBlendFn)o; Log("BLENDROT component blend call at exe+%X hooked", V1(0x1A01378)); }
  else Log("BLENDROT patch failed");
}
void RotBlendInstallFwd() { RotBlendInstall(); }
static uint64_t __fastcall SchedHook(uint8_t* fw) {
  // The scheduler starts by reading the engine's raw frame time: `vmovss xmm0, [rip+x]` then `vmovss [rcx+0xC4], xmm0`
  // (26941194: 0x24DE733). Found by its bytes, so it holds for both game versions or Own Stereo stays off.
  static float* rawDt = nullptr; static bool rawTried = false; static float held = 0;
  if (!rawTried) {
    rawTried = true;
    const uint8_t* f = (const uint8_t*)g_origSched;
    for (int o = 0; o < 0x30; o++) if (f[o] == 0xC5 && f[o + 1] == 0xFA && f[o + 2] == 0x10 && f[o + 3] == 0x05 && f[o + 8] == 0xC5 && f[o + 9] == 0xFA && f[o + 10] == 0x11 && f[o + 11] == 0x81 && *(const uint32_t*)(f + o + 12) == 0xC4) { rawDt = (float*)(f + o + 8 + *(const int32_t*)(f + o + 4)); break; }
    Log("TWIN raw frame time global %s (exe+%llX)", rawDt ? "found" : "NOT found: Own Stereo frames are not frozen", rawDt ? (unsigned long long)((uint8_t*)rawDt - g_base) : 0ull);
  }
  if (g_twinFrozen.load() && fw && rawDt) {
    // Frame B: the same game moment again. Its real time is kept and given to the next frame A.
    held += *rawDt;
    if (g_twinRaw.load()) *rawDt = 0;
    *(int*)(fw + 0xC0) = 0; *(float*)(fw + 0xC4) = 0; *(float*)(fw + 0xC8) = 0;
    g_schedCalls++; g_lastFw = fw; g_twinB++;
    return 0;
  }
  // The scheduler lets the step count change by one a call from the last count it left at fw+0xC0, so frame A gets the
  // count of the frame A before it back (frame B wrote 0; without this the game ran at 0.68 speed at 41 pairs a second).
  static int stepsA = -1;
  float savedRaw = 0; bool addHeld = rawDt && held > 0;
  if (addHeld) { savedRaw = *rawDt; *rawDt = savedRaw + held; held = 0; g_twinA++; if (fw && stepsA >= 0) *(int*)(fw + 0xC0) = stepsA; }
  uint64_t r = g_origSched(fw);
  if (addHeld && !g_twinRaw.load()) *rawDt = savedRaw;
  if (fw) stepsA = *(int*)(fw + 0xC0);
  g_schedCalls++;
  if (g_stepFill.load() && !g_origFwV28) StepFillInstall(fw);
  g_lastFw = fw;
  if (g_blendAll.load() && !g_origBlendApply) BlendHookInstall();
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
static void CullWiden();
static std::atomic<int> g_cullWide{0};  /* build 54: off, replaced by srcwide 7 + viewcam 2 (no memory scan) */ static std::atomic<float> g_cullFovVal{0};
std::atomic<uint32_t> g_gameFrameNo{0};  // FrameHook calls (game frames)
static std::atomic<int> g_orderLog{0};
// Pose pairing (build 8): each picture goes to the headset with the head pose it was drawn with. The eye cameras of a
// frame are kept in a ring by camera sequence; when the right eye's copy is recorded, the sequence it was drawn with
// (newest minus g_pairLag) is noted, and the submit at that frame's Present sends that pair. Without it, a game that
// runs ahead of its Present (GPU bound, below the headset rate) sent the next frame's pose with a picture (2026-12-05).
struct DrawnPair { float pose[2][7]; float tan[2][4]; int testSign; int eye; int twin; float cam[2][16]; float opose[7]; int64_t target, qpc; uint32_t headSeq; };  // cam: both eyes' camera-to-world this tick; opose: the other eye's pose (Rebuilt Stereo)  // eye: 0 both drawn, 1 / 2 only that engine eye (alternate eye)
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
  uint8_t* fw = FwNow();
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
  {"LoadingRequested", 0x8D1CFE8, 1}, {"PreIntraLevelTransition", 0xFFFF0001, 0}};  // last: 27387622 only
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
  for (auto& s : kStates) { uint32_t r = RV(s.rva); if (r && *(int32_t*)(g_base + r + 8) == idx) return &s; }
  return nullptr;
}
static std::atomic<int> g_aspFix{1}, g_aspSim{-1};  // build 71: force 16:9 for the screen; lab: set the game's own preset
static std::atomic<bool> g_flatVideoNow{false};  // build 73: a full-screen video is on its own panel now
static std::atomic<int> g_videoPanelOn{1};   // build 71: full-screen videos on their own 16:9 panel, black around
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
  // Build 42: the main menu (state PortalAnimation) is a 3D scene drawn in the eyes with a WebM in it, not a video
  // (Steve's build 41 run: it showed as a flat screen in the black room; his motion capture at 20:58:39 shows the 3D menu).
  if (d && d->rva == 0x8D1CFC8) video = false;
  // Build 86 (Steve, build 85 on 27387622: main menu for a second, then black with only the HUD): on the new game the
  // boot menu reads as state MainMenu (index 12, the old PortalAnimation index), so Auto took it as a flat screen with a
  // video and put the black room up. Same rule as build 42: on 27387622 MainMenu is the 3D menu scene, never a video.
  bool menu3d = d && g_ver == 2 && d->rva == 0x8D1CFB8;
  if (menu3d) video = false;
  int want = video ? 1 : menu3d ? 0 : d ? d->screen : 1;  // unknown or unreadable (title, start-up): flat screen
  g_stateScreen = want;
  if (st != g_stateLast) { g_stateLast = st; Log("STATE gameplay state %d %s", st, d ? d->name : "(unknown)"); }
  static int lastWant = -1; static bool lastVideo;
  if (want != lastWant || video != lastVideo) { lastWant = want; lastVideo = video; Log("AUTO picture %s (state %s, video %s)", want ? "Screen" : "3D world", d ? d->name : "unknown", video ? "playing" : "no"); }
  // Build 62: the world map and popups flip between states every few frames; switching the picture, the stage view and
  // the 16:9 viewport each time made the picture flicker and resize (Steve, build 61). The flat / play choice now has to
  // hold for half a second (36 frames) before it is taken.
  static int s_held = -1, s_pend = -1, s_cnt = 0;
  if (want == s_held) s_cnt = 0;
  else { if (want != s_pend) { s_pend = want; s_cnt = 0; } if (++s_cnt >= 36 || s_held < 0) { s_held = want; s_cnt = 0; Log("AUTO held picture %s", want ? "Screen" : "3D world"); } }
  g_panelAuto = s_held;
  // Build 40: black behind the panel only at start-up, before the first play state. Build 39 also blacked out every later
  // "video playing" state, and those are in-engine cutscenes drawn in the eyes (Steve: cutscenes black, subtitles shown).
  static bool s_played = false;
  if (d && d->rva == 0x87CA6E8) s_played = true;
  // Build 71 (Steve, build 70 run: the opening story video sat small on a square screen, the game's sky around it): a
  // full-screen video (state GenericNoInput for the opening story, Loading, or no state yet) plays on its own 16:9 panel
  // as wide as the screen, with black all around, in every picture mode. In-engine cutscenes (NPCInteraction,
  // LoadingSequence, IntraLevelTransition) are drawn in the eyes and keep the old way (build 40). Lab `videopanel 0`: old way.
  bool flatVideo = video && (st < 0 || !d || d->rva == 0x8D1CF68 || d->rva == 0x8D1CED8) && g_videoPanelOn.load();
  g_flatVideoNow = flatVideo;
  { extern void XrSetVideoPanel(int); XrSetVideoPanel(flatVideo ? 1 : 0); }
  { extern void XrSetBlackBehind(int); XrSetBlackBehind(flatVideo || (!s_played && (video || st < 0) && g_panelMode != 2) ? 1 : 0); }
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
  if (g_ver < 0) return nullptr;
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
// Build 65: in the world map (Popup state) the right eye picture carried the map's UI as well as the panel (Steve, build
// 63: "duplicated HUD glued to the headset"). The eye of a drawer call was taken from the call count's parity. UIEYE
// stats say how many drawer calls a frame gets and whether parity agrees with the view's own eye number.
static std::atomic<int> g_uiEyeSrc{1};
static int UiPickEye(int parityEye, void* a1, void* a2, int which) {
  static std::atomic<int> calls[2], agree[2], unknown[2], perFrame[2][5]; static thread_local uint64_t lastF[2]; static thread_local int inF[2];
  int ve = UiEye(a1, a2);
  uint64_t f = CapturePresentCount();
  if (f != lastF[which]) { if (lastF[which]) perFrame[which][std::min(inF[which], 4)]++; lastF[which] = f; inF[which] = 0; }
  int idx = inF[which]++;
  calls[which]++; if (ve == 1 || ve == 2) { if (ve == parityEye) agree[which]++; } else unknown[which]++;
  if (which == 0 && calls[0].load() >= 480) {
    Log("UIEYE menus calls %d: parity = view eye %d, view eye unknown %d, calls a frame 1:%d 2:%d 3:%d 4+:%d | HUD calls %d: agree %d, unknown %d, a frame 1:%d 2:%d 3:%d 4+:%d | eye from %d",
        calls[0].exchange(0), agree[0].exchange(0), unknown[0].exchange(0), perFrame[0][1].exchange(0), perFrame[0][2].exchange(0), perFrame[0][3].exchange(0), perFrame[0][4].exchange(0),
        calls[1].exchange(0), agree[1].exchange(0), unknown[1].exchange(0), perFrame[1][1].exchange(0), perFrame[1][2].exchange(0), perFrame[1][3].exchange(0), perFrame[1][4].exchange(0), g_uiEyeSrc.load());
  }
  int src = g_uiEyeSrc.load();
  if (src == 1 && (ve == 1 || ve == 2)) return ve;
  if (src == 2) return idx == 0 ? 1 : 2;
  return parityEye;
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
// Build 56: in Screen with depth each eye is cropped differently, so a HUD drawn into the eye pictures would sit far
// behind the screen (doubled). The HUD goes on the UI panel at the screen instead, never hidden there.
static bool UiOnStage() { return g_vrOn && g_stageNow.load(); }
// Build 73: a full-screen video on its own panel (build 71) needs the UI on its own target in every picture mode. On the
// flat screen with quads (Steve's Pimax run, build 71: "VIDEOPANEL ... UI 0") the UI was drawn into the eye pictures,
// so the panel had nothing to show and the video stayed the old way.
static bool UiOnVideo() { return g_vrOn && g_flatVideoNow.load(); }
static void __fastcall HookOnDrawUI(void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
  int eye = (t_menuCalls++ & 1) ? 2 : 1;  // measured: first call of each pair draws the left eye
  eye = UiPickEye(eye, a1, a2, 0);
  int sfo = g_slotFindOff.exchange(-1);
  if (sfo >= 0) { uint8_t* slot = UiSlot((uint8_t*)a2); if (slot) { int se = *(int*)(slot + 0x4B5E0);
      uint64_t* q = (uint64_t*)(slot + se * 0x7570 + sfo); Log("UISLOT raw %llx %llx %llx %llx %llx %llx %llx %llx", q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7]);
      for (int k = 0; k < 6; k++) { uint8_t* o = (uint8_t*)q[k]; if (Readable(o, 0x40)) { uint64_t* r = (uint64_t*)o; Log("UISLOT  [%d] %p: %llx %llx %llx %llx %llx %llx %llx %llx", k, o, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]); } } Log("UISLOT eye %d slot %p, scanning slot+eye*0x7570+0x%X", se, slot, sfo); CaptureFindRt(slot + se * 0x7570 + sfo, g_slotFindDepth); } }
  if (g_uiLog > 0) { g_uiLog--; Log("UI menus/video drawer a1 %p a2 %p a3 %p eye %d (view+0x1AF0 says %d) thread %lu", a1, a2, a3, eye, UiEye(a1, a2), GetCurrentThreadId()); }
  if (UiSkip(g_uiSkipMenu, eye) || t_skipEyeUi) return;
  int how = HudEnter(eye, UiOnPanel3D() || UiOnStage() || UiOnVideo(), !g_stateScreen && !UiOnStage(), "menus");
  if (how) g_origOnDrawUI(a1, a2, a3, a4, a5, a6);
  HudLeave(how, "menus");
}
static void __fastcall HookSbDrawUI(void* a1, void* a2, void* a3, void* a4, void* a5, void* a6) {
  int eye = (t_hudCalls++ & 1) ? 2 : 1;
  eye = UiPickEye(eye, a1, a2, 1);
  if (g_uiLog > 0) { g_uiLog--; Log("UI HUD drawer a1 %p a2 %p a3 %p eye %d (view+0x1AF0) thread %lu", a1, a2, a3, eye, GetCurrentThreadId()); }
  if (UiSkip(g_uiSkipHud, eye) || t_skipEyeUi) return;
  int how = HudEnter(eye, UiOnPanel3D() || UiOnStage() || UiOnVideo(), !g_stateScreen && !UiOnStage(), "HUD");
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
    if (hz > 0 && AltMode() == 5) hz *= 4;  // Own Stereo: two game frames per headset frame, paced on the headset below
    if (hz > 0) { *g_limitMin = hz; *g_limitMax = hz; }
  }
  // Alternate eye (Rebuilt Stereo): the engine draws one view per tick (mono) and the mod points it at each eye in turn.
  // Menus, loading and videos on the screen panel keep both eyes.
  if (g_vrOn && g_stereoMode) *g_stereoMode = (AltChosen() && !g_panelNow) ? 0 : 4;
  if (g_vrOn) { LARGE_INTEGER a0, a1; QueryPerformanceCounter(&a0); UpdateAuto(); QueryPerformanceCounter(&a1); g_autoTicks += a1.QuadPart - a0.QuadPart; }
  if (g_vrOn) {
    int pm = g_panelMode, want = pm == 2 ? 1 : pm == 1 ? 0 : (int)g_panelAuto;
    if (want != g_panelNow) {
      g_panelNow = want;
      XrSetProjection(!want && g_camOverride == 1);
      Log("SCREEN %s (%s)", want ? "game picture on the fixed screen" : "full 3D world", pm == 0 ? "Auto" : pm == 1 ? "World" : "Screen");
    }
    AltSuspend(want != 0);
    bool stg = want && pm == 2 && !g_panelAuto && g_screen3d.load();
    if (stg != g_stageNow.load()) StageSwitch(stg);
    XrQuadCropOn(g_vrOn && (g_stageNow.load() || (!want && g_camOverride == 2)) && g_stageSym.load());
    if (g_eyeDist) {
      if (want) { if (g_savedEyeDist < 0) g_savedEyeDist = *g_eyeDist; *g_eyeDist = 0.0001f; }  // 0 made the game exit (a GPU reset once): 0.1 mm
      else if (g_savedEyeDist >= 0) { *g_eyeDist = g_savedEyeDist; g_savedEyeDist = -1; }
    }
  }
  // Own Stereo: which half of the pair this game frame is (0 = A, left eye, the game moves on; 1 = B, right eye, frozen).
  static int twinPhase = 1;
  bool twin = g_vrOn && AltMode() == 5 && !g_panelNow && g_camOverride == 1;
  if (twin) twinPhase ^= 1; else twinPhase = 1;
  int frozen = twin ? twinPhase : 0;
  g_twinFrozen = frozen; AltTwinFrame(frozen ? 2 : 1);
  if (g_vrOn && !frozen) XrPaceWait();
  if (!(g_v2off & 8) && g_vrOn && g_base && g_ver >= 0 && g_sharpen >= 0) *(float*)(g_base + RV(0x8CA6750)) = g_sharpen;
  CullWiden();
  if (!(g_v2off & 8) && g_vrOn && g_base && g_ver >= 0 && g_rtLight >= 0 && RV(0x8460ED0)) *(uint8_t*)(g_base + RV(0x8460ED0)) = (uint8_t)g_rtLight;
  ++g_gameFrameNo;
  { static bool t; if (!t) { t = true; Log("THREAD frame hook (head pose read) on thread %u", GetCurrentThreadId()); } }
  if (g_vrOn && ((g_camOverride && !g_panelNow) || g_stageNow) && !frozen) HeadForFrame();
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
  static int64_t twT[2], twWait; static int twN[2];
  if (twin) { twT[frozen] += post.QuadPart - pre.QuadPart; twN[frozen]++; twWait += pre.QuadPart - now.QuadPart; }

  g_totalFrames++;
  if (g_autoVr && !g_vrStarted && g_totalFrames == 120) { g_vrStarted = true; Log("VR starting by itself"); CreateThread(nullptr, 0, VrStartThread, nullptr, 0, nullptr); }
  TickStats& s = g_ts;
  if (!s.t0) s.t0 = now.QuadPart;
  if (s.last) { double dt = double(now.QuadPart - s.last) / g_qpf.QuadPart; if (dt > s.dtMax) s.dtMax = dt; }
  s.last = now.QuadPart;
  s.frames++;
  uint8_t* fw = FwNow();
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
    { static float lp[3]; float np[3] = {g_basePos[0].load(), g_basePos[1].load(), g_basePos[2].load()};
      Log("CAMFOLLOW eye base camera %.3f %.3f %.3f, moved %.3f %.3f %.3f since the last line (%u eye setups) | mono source camera: put back %u, game had written a new camera %u, had not %u | side views left alone %u",
          np[0], np[1], np[2], np[0] - lp[0], np[1] - lp[1], np[2] - lp[2], g_baseN.exchange(0), g_srcRestores.exchange(0), g_srcGameWrote.exchange(0), g_srcKept.exchange(0), g_sideSkips.exchange(0));
      memcpy(lp, np, sizeof lp); }
    Log("TICK frames %lld in %.3f s = %.2f fps, frame max %.2f ms | steps %lld (%.3f per frame, hist 0:%d 1:%d 2:%d 3+:%d) | game speed %.4f | mode %d (changes %d) step %.6f timescale %.3f | raw dt avg %.2f max %.2f ms | interp %.3f..%.3f | app limit %.1f..%.1f | total frames %lld",
        s.frames, el, s.frames / el, s.dtMax * 1000, s.steps, s.frames ? double(s.steps) / s.frames : 0,
        s.hist[0], s.hist[1], s.hist[2], s.hist[3], speed, s.modeSeen, s.modeChanges, step, ts,
        s.frames ? s.rawSum / s.frames * 1000 : 0, s.rawMax * 1000, s.interpMin, s.interpMax,
        app ? *(float*)(app + 0x4A8) : -99.f, app ? *(float*)(app + 0x4B0) : -99.f, g_totalFrames);
    SlStats((unsigned)s.frames);
    DlssStat();
    { char rb[200]; AltStats(rb, sizeof rb); Log("REBUILD %s", rb); }
    if (AltMode() == 5) { char rb[120]; AltTwinStats(rb, sizeof rb); unsigned tp = 0, to = 0; CaptureTwinStats(&tp, &to);
      Log("TWINTIME game frame A %.2f ms, B %.2f ms, frame hook before the frame (pace wait) %.2f ms per frame", twN[0] ? twT[0] * 1000.0 / g_qpf.QuadPart / twN[0] : 0, twN[1] ? twT[1] * 1000.0 / g_qpf.QuadPart / twN[1] : 0, (twN[0] + twN[1]) ? twWait * 1000.0 / g_qpf.QuadPart / (twN[0] + twN[1]) : 0); twT[0] = twT[1] = twWait = 0; twN[0] = twN[1] = 0;
      Log("TWIN frames A %u B %u | %s | pairs sent %u, not a pair %u | frame B game camera same as A %u, differs %u (A's is used) | pictures matched to their camera %u, not matched %u | DLSS history %s", g_twinA.exchange(0), g_twinB.exchange(0), rb, tp, to, g_twinCamSame.exchange(0), g_twinCamDiff.exchange(0), g_twinMatch.exchange(0), g_twinNoMatch.exchange(0), g_twinDlss.load() ? "per eye" : "shared"); }
    if (AltMode() == 5 || AltMode() == 2) { char tb[300]; TagStats(tb, sizeof tb); Log("TAGSTAT %s", tb); }
    if (g_blendAll.load()) Log("SMOOTH positions blended extra %llu over %llu frames | rotations blended %llu, snapped %llu, not turning %llu (blendrot %d) | far steps blended %u, snapped %u", g_blendExtra.exchange(0), g_blendFrames.exchange(0), g_rotBlended.exchange(0), g_rotSnapped.exchange(0), g_rotStill.exchange(0), g_blendRot.load(), g_farBlended.exchange(0), g_farSnapped.exchange(0));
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
      { unsigned eh[4], eo = 0; CaptureEyeHist(eh, &eo); Log("EYESTAT eye copies per frame 0:%u 1:%u 2:%u 3+:%u | other full copies ignored %u (2 s)", eh[0], eh[1], eh[2], eh[3], eo); }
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
// Build 43 (FABLE_CULLING.md, HOOK_MAP section 11): in mono the engine builds the main-view culling frustum (type 6) at
// the call exe+4087708 from view+0x640, a copy of the game camera taken before our eye override, so Rebuilt and Own Stereo
// culled with the game's 73 degree view in levels. The call now gets a private copy widened to the headset view.
// Nothing of the game's is written. cull2: 0 off, 1 copy unchanged (zero-difference control), 2 widened (default).
using FrustFn = void*(__fastcall*)(void*, uint32_t, uint8_t*, uint32_t, uint8_t*);
static FrustFn g_origFrust;
static std::atomic<int> g_cull2{3}, g_cullProbe{0};
// Build 54 (Steve's build 53 pairs: head turned left, the left half of the hub gone in Rebuilt): the widened copy kept
// the GAME camera's position and direction, so it only covered the headset view while looking where the game looks.
// cull2 3 also places the copy between the eyes and turns it with the head (HeadCentreCam), as the engine's own
// stereo branch does with the eye union.
static bool HeadCentreCam(float* m, float* th, float* tv);
static std::atomic<float> g_cullMargin{1.10f};
static std::atomic<uint32_t> g_frustHead{0};
static std::atomic<float> g_cullTanH{0}, g_cullTanV{0};
static std::atomic<uint32_t> g_frustCalls{0}, g_frustWide{0}, g_frustSame{0}, g_frustDiff{0};
int AltMode();
static bool PtrOk(const void* p, size_t n);
static void HeadCamInto(uint8_t* rec, bool byHand = true);
static std::atomic<int> g_keepFov{0}, g_headLog{0};
static std::atomic<int> g_slotCam{0}; static std::atomic<uint32_t> g_slotCamN{0};
static void* __fastcall FrustHook(void* out, uint32_t idx, uint8_t* view, uint32_t type, uint8_t* rec) {
  g_frustCalls++;
  int stereo = *(int*)(view + 0x19F8);
  if (int sc = g_slotCam.load(); sc && !stereo && idx == 0 && g_vrOn && AltMode() && rec == view + 0x640) {  // lab: the frame slot's own view data (game camera) = headset centre
    uint8_t* slot = *(uint8_t**)(view + 0xFCB0) + (uint64_t)*(uint32_t*)(view + 0xFCC4) * 0x4B6D0;
    if (PtrOk(slot + 0x20, 0x520)) { if (sc & 1) HeadCamInto(slot + 0x20); if (sc & 2) HeadCamInto(slot + 0x420); if (sc & 4) *(uint32_t*)(slot + 0x20 + 0x3F4) = 1; g_slotCamN++; }
  }
  if (g_cullProbe.load() > 0) {
    g_cullProbe--;
    float* f = (float*)rec;
    Log("CULLPROBE idx %u type %u view %p stereo %d freeze %u | fov %.6f aspect %.4f near %.3f far %.1f pos %.2f %.2f %.2f | flags %02X %02X %02X %02X dirty %u | rec %s view+0x640",
        idx, type, view, stereo, (unsigned)view[0xCF0], f[0x100 / 4], f[0x104 / 4], f[0xF8 / 4], f[0xFC / 4], f[0x30 / 4], f[0x34 / 4], f[0x38 / 4],
        rec[0x11C], rec[0x11D], rec[0x11E], rec[0x11F], *(uint32_t*)(rec + 0xE0), rec == view + 0x640 ? "==" : "!=");
  }
  int mode = g_cull2.load();
  if (type != 6 || stereo != 0 || mode == 0 || !g_vrOn || !AltMode()) return g_origFrust(out, idx, view, type, rec);
  alignas(16) uint8_t tmp[0x120]; memcpy(tmp, rec, 0x120);
  float th = g_cullTanH.load(), tv = g_cullTanV.load();
  if (mode >= 2 && th > 0.1f && tv > 0.1f) {
    alignas(16) float m[16]; float th2 = 0, tv2 = 0;
    if (mode == 3 && g_camSetTransform && HeadCentreCam(m, &th2, &tv2)) {
      if (g_headLog.load() > 0) { g_headLog--; const float* o = (const float*)rec;
        Log("HEADCAM idx %u game pos %.2f %.2f %.2f back %.3f %.3f %.3f right %.3f %.3f %.3f fov %.4f | head pos %.2f %.2f %.2f back %.3f %.3f %.3f right %.3f %.3f %.3f tan %.3f %.3f | w %.2f %.2f %.2f %.2f / %.2f %.2f %.2f %.2f",
            idx, o[12], o[13], o[14], o[8], o[9], o[10], o[0], o[1], o[2], o[0x40], m[12], m[13], m[14], m[8], m[9], m[10], m[0], m[1], m[2], th2, tv2, o[3], o[7], o[11], o[15], m[3], m[7], m[11], m[15]); }
      g_camSetTransform(tmp, m); th = th2; tv = tv2; g_frustHead++; }
    float fov = 2.f * atanf(th);
    if (*(float*)(rec + 0x100) > 3.2f) fov *= 57.29578f;  // the record keeps degrees
    g_camSetFov(tmp, fov); g_camSetAspect(tmp, th / tv);
    alignas(16) float off[4] = {0, 0, 0, 0}; g_camSetOffset(tmp, off);
    g_frustWide++;
  }
  *(uint32_t*)(tmp + 0xE0) = 1;
  void* r = g_origFrust(out, idx, view, type, tmp);
  if (g_keepFov.load() & 1) *(float*)((uint8_t*)out + 0x2D0) = *(float*)(rec + 0x100);  // lab: detail level (entry+0x2D0) from the game's own angle, as Native has it
  if (mode == 1 && *(uint32_t*)(rec + 0xE0) == 0) { if (memcmp(tmp + 0x80, rec + 0x80, 0x60) == 0) g_frustSame++; else g_frustDiff++; }
  return r;
}
// Build 43 H2 (FABLE_CULLING.md "Shadows"): in mono the shadow cascade slices take their corners from the game camera's
// derived record ([view+0x10]+0x400) at exe+408FBDD (near split) and exe+408FBF1 (far split), so cascades did not cover
// what the headset sees outside the game's view. Both calls get the same widened private copy. Mono only by the
// engine's own branch. cullshadow 0/1.
using CornersFn = void*(__fastcall*)(uint8_t*, float, void*);
static CornersFn g_origCornersN, g_origCornersF;
static std::atomic<int> g_cullShadow{2}; static std::atomic<uint32_t> g_shadowWide{0};
static void* CornersWide(CornersFn orig, uint8_t* rec, float depth, void* out) {
  float th = g_cullTanH.load(), tv = g_cullTanV.load();
  if (!g_cullShadow.load() || !g_vrOn || !AltMode() || th < 0.1f || tv < 0.1f) return orig(rec, depth, out);
  alignas(16) uint8_t tmp[0x120]; memcpy(tmp, rec, 0x120);
  { alignas(16) float m[16]; float th2 = 0, tv2 = 0;   // build 54: cullshadow 2 also turns the copy with the head
    if (g_cullShadow.load() == 2 && g_camSetTransform && HeadCentreCam(m, &th2, &tv2)) { g_camSetTransform(tmp, m); th = th2; tv = tv2; } }
  float fov = 2.f * atanf(th); if (*(float*)(rec + 0x100) > 3.2f) fov *= 57.29578f;
  g_camSetFov(tmp, fov); g_camSetAspect(tmp, th / tv);
  alignas(16) float off[4] = {0, 0, 0, 0}; g_camSetOffset(tmp, off);
  *(uint32_t*)(tmp + 0xE0) = 1; g_shadowWide++;
  return orig(tmp, depth, out);
}
static void* __fastcall CornersNearHook(uint8_t* rec, float depth, void* out) { return CornersWide(g_origCornersN, rec, depth, out); }
static void* __fastcall CornersFarHook(uint8_t* rec, float depth, void* out) { return CornersWide(g_origCornersF, rec, depth, out); }
// Build 49 (RE_NOTES "Shadow blocks, cascade fit"): the sun shadow cascade fit (exe+4086D40, call at exe+40871A9 to
// exe+3E98FC0) takes a stack copy of the game camera's derived record in r9 in every mode, so the cascades cover the
// game's own view, not where the headset looks (looking down or to the side). Outside them the resolved shadow pass
// shows dark squares. The call now gets a private copy placed between the eyes, turned with the head and widened to
// cover both eyes. Nothing of the game's is written. cullfit: 0 off, 1 copy unchanged (zero-difference control),
// 2 headset view (default).
static bool PtrOk(const void* p, size_t n);
// Build 53 (RE_NOTES "Shadow blocks, cause and fix", 2026-12-13): the dark 16 px squares that move with the head.
// The per-eye light list builder (exe+3A9D330, eye index in its r8d, kept at rsp+0x2C) builds its cull query at
// exe+3A9D834 with exe+3824A60. Query +0x10 is the depth plane of the frame slot's own view data (slot+0x20): the
// GAME camera's back axis and position. The per-light worker (exe+3A9F650) measures every light's nearest and
// farthest depth along that plane (entry +0x0C, +0x10); the tile and depth-bin light lists are built from those.
// The engine's own stereo eyes are parallel to the game camera, so the game camera's depth is right for them.
// Headset eyes are turned (and moved), so a light's depth range no longer matches the eye's depth buffer and
// screen tiles lose lights: dark squares, more of them the further the head is turned from the game's direction.
// The query now gets the eye's own depth plane, built the same way: (back axis, -dot(back axis, position)).
// Nothing of the game's is written: the query is a stack object of that one call.
// lightz bits: 2 depth plane (the fix, default), 1 query +0x58 view+0x240 -> eye view data (depth range helpers
// exe+3A94FF0 / exe+3AA0D80; no visible change, off), 4 query +0x48 -> eye view data (untested, off); 0 off.
// Never call engine functions from this hook: it runs on worker threads (a view data update from here hung the game).
using LightQFn = void*(__fastcall*)(uint8_t*, uint8_t*, uint8_t);
static LightQFn g_origLightQ;
static std::atomic<int> g_lightZ{2}; static std::atomic<int> g_lightZLog{2}; static std::atomic<uint32_t> g_lightZN{0};
// Build 87 (Steve, 2026-12-18): the green light cone of the underwater spy cameras differed per eye (one eye
// right, the other a frozen old copy: always on, always off, or pointing an old way). The cone is the game's "shadow
// zones" light mask (DrawShadowZonesLightMask, shader shadow_zones_clipped_mesh). Its renderer (one object, vtable
// slot +0x60, exe+C7D3F0 on 27387622) keeps two light lists at +0x180 / +0x188: the game fills the back one
// (+0x188) once a frame under the lock at +0x190, and every render call swaps them and draws the front. The engine's
// stereo draws two views a frame, so the lists are swapped twice: one eye always gets the fresh list, the other the
// list from when stereo started. Fix: on the second call in the same render frame the lists are swapped back first
// (under the game's lock), so the game's own swap gives the second view the same list as the first. One render a
// frame (flat, Rebuilt, Own Stereo) never takes that path. Lab `szfix 0` turns it off.
using SzRenderFn = void(__fastcall*)(void*, void*, void*, void*);
using SzLockFn = void(__fastcall*)(void*);
static SzRenderFn g_origSzRender; static SzLockFn g_szLock, g_szUnlock;
static std::atomic<int> g_szFix{1}; static std::atomic<uint32_t> g_szCalls{0}, g_szPre{0};
static uint32_t g_szFrame = 0xFFFFFFFF; static void* g_szSelf; static std::atomic<int> g_szLog{6};
static void __fastcall SzRenderHook(void* self, void* a2, void* view, void* a4) {
  g_szCalls++;
  uint32_t f = *(volatile uint32_t*)(g_base + RV(0x86E09E8));
  bool second = f == g_szFrame && self == g_szSelf;
  g_szFrame = f; g_szSelf = self;
  if (second && g_szFix.load()) {
    uint8_t* o = (uint8_t*)self;
    g_szLock(o + 0x190); void* t = *(void**)(o + 0x180); *(void**)(o + 0x180) = *(void**)(o + 0x188); *(void**)(o + 0x188) = t; g_szUnlock(o + 0x190);
    g_szPre++;
  }
  if (g_szLog.load() > 0) { g_szLog--; Log("SZONE render frame %u self %p view %p second %d fix %d thread %lu", f, self, view, (int)second, g_szFix.load(), GetCurrentThreadId()); }
  g_origSzRender(self, a2, view, a4);
}
static void SzInstall() {
  if (g_ver != 2) { Log("HOOK shadow zones per-eye list NOT installed (only mapped for 27387622)"); return; }
  Sig s{"SZONE_RENDER", "41 56 56 57 53 48 83 EC 48 4C 89 C6 48 89 CF 48 8D 99 90 01 00 00 48 89 D9 E8 ?? ?? ?? ?? C4 E3 79 04 87 80 01 00 00 4E", 0xC7D3F0};
  uint8_t* fn = FindOnce(s);
  if (!fn || fn[0x33] != 0xE8) { Log("HOOK shadow zones per-eye list NOT installed (function not found)"); return; }
  g_szLock = (SzLockFn)(fn + 0x1E + *(int32_t*)(fn + 0x1A)); g_szUnlock = (SzLockFn)(fn + 0x38 + *(int32_t*)(fn + 0x34));
  // The vtable slot that holds the function: a pointer to it in a readable, non-executable section.
  auto dos = (IMAGE_DOS_HEADER*)g_base; auto nt = (IMAGE_NT_HEADERS64*)(g_base + dos->e_lfanew); auto sec = IMAGE_FIRST_SECTION(nt);
  void** slot = nullptr; int hits = 0;
  for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
    if ((sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) || !(sec->Characteristics & IMAGE_SCN_MEM_READ)) continue;
    uint8_t* p = g_base + sec->VirtualAddress; uint8_t* end = p + (sec->Misc.VirtualSize & ~7u);
    while (p < end) {
      MEMORY_BASIC_INFORMATION mbi{}; if (!VirtualQuery(p, &mbi, sizeof mbi)) break;
      uint8_t* re = (uint8_t*)mbi.BaseAddress + mbi.RegionSize; if (re > end) re = end;
      if (mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        for (uint8_t* q = p; q + 8 <= re; q += 8) if (*(uint8_t**)q == fn) { slot = (void**)q; hits++; }
      p = re;
    }
  }
  DWORD old;
  if (hits != 1 || !VirtualProtect(slot, 8, PAGE_READWRITE, &old)) { Log("HOOK shadow zones per-eye list NOT installed (%d vtable slots)", hits); return; }
  g_origSzRender = (SzRenderFn)*slot; *slot = (void*)&SzRenderHook; VirtualProtect(slot, 8, old, &old);
  Log("HOOK shadow zones per-eye list: vtable slot exe+%X now the hook (function exe+%X, lock exe+%X, unlock exe+%X)",
      (unsigned)((uint8_t*)slot - g_base), (unsigned)(fn - g_base), (unsigned)((uint8_t*)g_szLock - g_base), (unsigned)((uint8_t*)g_szUnlock - g_base));
}
static void* __fastcall LightQHook(uint8_t* q, uint8_t* view, uint8_t idx) {
  uint8_t* ra = (uint8_t*)_AddressOfReturnAddress();
  void* r = g_origLightQ(q, view, idx);
  int mode = g_lightZ.load();
  if (!mode || !view) return r;
  int eye = *(int*)(ra + 8 + 0x2C);
  if (eye < 0 || eye > 2) return r;
  uint8_t* slot = *(uint8_t**)(view + 0xFCB0) + (uint64_t)*(uint32_t*)(view + 0xFCC4) * 0x4B6D0;
  uint8_t* vd = slot + 0x355B0 + (int64_t)eye * 0x7570;
  if (!PtrOk(vd, 0x420) || *(uint8_t**)(q + 0x58) != view + 0x240) return r;
  if (g_lightZLog.load() > 0) { g_lightZLog--; const float* o = (const float*)(view + 0x240); const float* n = (const float*)vd;
    Log("LIGHTZ eye %d mode %d | game cam pos %.2f %.2f %.2f back %.3f %.3f %.3f | eye pos %.2f %.2f %.2f back %.3f %.3f %.3f | thread %u", eye, mode,
        o[12], o[13], o[14], o[8], o[9], o[10], n[12], n[13], n[14], n[8], n[9], n[10], GetCurrentThreadId()); }
  if (mode & 1) *(uint8_t**)(q + 0x58) = vd;   // the camera the depth range helpers use
  if (mode & 2) {                               // the depth plane: (back axis, -dot(back axis, position)), as the game camera's is built
    const float* m = (const float*)vd; alignas(16) float pl[4] = {m[8], m[9], m[10], -(m[8] * m[12] + m[9] * m[13] + m[10] * m[14])};
    if (g_lightZLog.load() > 0) { const float* o = (const float*)(q + 0x10); Log("LIGHTZ eye %d plane game %.4f %.4f %.4f %.3f -> eye %.4f %.4f %.4f %.3f", eye, o[0], o[1], o[2], o[3], pl[0], pl[1], pl[2], pl[3]); }
    memcpy(q + 0x10, pl, 16);
  }
  if (mode & 4) *(uint8_t**)(q + 0x48) = vd;   // the slot's own view data pointer
  g_lightZN++;
  return r;
}
using FitFn = void*(__fastcall*)(void*, void*, void*, uint8_t*, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
static FitFn g_origFit;
static std::atomic<int> g_cullFit{0};  // build 50: off by default (no visible effect on the blocks, suspected GPU cost)
static std::atomic<uint32_t> g_fitCalls{0}, g_fitWide{0};
static std::mutex g_fitLock; static float g_fitEye[2][16], g_fitTan[2][4]; static uint32_t g_fitSeen = 0;
static void FitNoteEye(int v, const float* m, const float* t) {
  if (v < 0 || v > 1) return;
  std::lock_guard<std::mutex> g(g_fitLock); memcpy(g_fitEye[v], m, sizeof g_fitEye[v]); memcpy(g_fitTan[v], t, sizeof g_fitTan[v]); g_fitSeen |= 1u << v;
}
// The headset view as one camera: between the eyes, the two eyes' axes averaged and made square again, tangents wide
// enough for both eyes (plus half the angle between them when they are turned inward) times the margin.
static bool HeadCentreCam(float* m, float* pth, float* ptv) {
  float eye[2][16], tn[2][4]; bool ok;
  { std::lock_guard<std::mutex> lk(g_fitLock); ok = g_fitSeen == 3; memcpy(eye, g_fitEye, sizeof eye); memcpy(tn, g_fitTan, sizeof tn); }
  if (!ok) return false;
  {
    float r[3], u[3], bk[3];
    for (int k = 0; k < 3; k++) { r[k] = eye[0][k] + eye[1][k]; u[k] = eye[0][4 + k] + eye[1][4 + k]; bk[k] = eye[0][8 + k] + eye[1][8 + k]; }
    auto nrm = [](float* v) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 1e-6f) for (int k = 0; k < 3; k++) v[k] /= l; };
    nrm(bk); float d = r[0] * bk[0] + r[1] * bk[1] + r[2] * bk[2]; for (int k = 0; k < 3; k++) r[k] -= d * bk[k]; nrm(r);
    float dot = 0, ls = 0;
    for (int k = 0; k < 3; k++) { float f0 = eye[0][8 + k], f1 = eye[1][8 + k]; dot += f0 * f1; ls += f0 * f0; }
    float lu = r[0] * u[0] + r[1] * u[1] + r[2] * u[2], ub = bk[0] * u[0] + bk[1] * u[1] + bk[2] * u[2];
    for (int k = 0; k < 3; k++) u[k] -= lu * r[k] + ub * bk[k]; nrm(u);
    float sl = sqrtf(std::max(ls, 1e-12f));
    float cant = 0.5f * acosf(std::min(1.f, std::max(-1.f, dot / (sl * sl))));  // half the angle between the eyes
    for (int k = 0; k < 3; k++) {
      m[0 + k] = r[k] * sqrtf(eye[0][0] * eye[0][0] + eye[0][1] * eye[0][1] + eye[0][2] * eye[0][2]);
      m[4 + k] = u[k] * sqrtf(eye[0][4] * eye[0][4] + eye[0][5] * eye[0][5] + eye[0][6] * eye[0][6]);
      m[8 + k] = bk[k] * sl;
      m[12 + k] = 0.5f * (eye[0][12 + k] + eye[1][12 + k]);
    }
    m[3] = eye[0][3]; m[7] = eye[0][7]; m[11] = eye[0][11]; m[15] = eye[0][15];
    float th = 0, tv = 0;
    for (int v = 0; v < 2; v++) { th = std::max(th, std::max(tn[v][0], tn[v][1])); tv = std::max(tv, std::max(tn[v][2], tn[v][3])); }
    float mg = g_cullMargin.load();
    *pth = tanf(std::min(1.45f, atanf(th) + cant)) * mg; *ptv = tanf(std::min(1.45f, atanf(tv) + cant)) * mg;
  }
  return true;
}
// Both eye cameras of this tick in mono (only one eye is drawn a tick there).
static void CullNoteCams(const float cams[2][16], const float* t) {
  std::lock_guard<std::mutex> g(g_fitLock); memcpy(g_fitEye, cams, sizeof g_fitEye); memcpy(g_fitTan[0], t, sizeof g_fitTan[0]); memcpy(g_fitTan[1], t, sizeof g_fitTan[1]); g_fitSeen = 3;
}
static void* __fastcall FitHook(void* a, void* b, void* c, uint8_t* rec, uint64_t e, uint64_t f, uint64_t g7, uint64_t h, uint64_t i, uint64_t j) {
  g_fitCalls++;
  int mode = g_cullFit.load();
  if (mode == 0 || !g_vrOn || !g_camSetTransform || !g_camSetFov || !PtrOk(rec, 0x120)) return g_origFit(a, b, c, rec, e, f, g7, h, i, j);
  alignas(16) uint8_t tmp[0x120]; memcpy(tmp, rec, 0x120);
  if (mode == 2) {
    alignas(16) float m[16]; float th = 0, tv = 0;
    if (HeadCentreCam(m, &th, &tv)) {
    g_camSetTransform(tmp, m);
    float fov = 2.f * atanf(th); if (*(float*)(rec + 0x100) > 3.2f) fov *= 57.29578f;
    g_camSetFov(tmp, fov); g_camSetAspect(tmp, th / tv);
    alignas(16) float off[4] = {0, 0, 0, 0}; g_camSetOffset(tmp, off);
    g_fitWide++; }
  }
  *(uint32_t*)(tmp + 0xE0) = 1;
  return g_origFit(a, b, c, tmp, e, f, g7, h, i, j);
}
static thread_local int t_eye = -1;
// Lab srccam (2026-12-13, shadow blocks): after the engine has made both eye records, write the headset centre camera
// into the view's source camera ([view+0x10]) so later readers of it (light lists?) see where the eyes look; the game's
// own values are put back before the next eye setup. 0 off.
static std::atomic<int> g_srcCam{0}; static float g_lastOut[2][16]; static std::atomic<uint32_t> g_srcCamWrites{0};
static uint8_t* g_srcCamPtr; static float g_srcCamSave[16]; static bool g_srcCamSaved;
static std::atomic<int> g_camLog{0};        // log the next n eye camera records
static std::atomic<float> g_worldScale{4.0f};  // game units per metre of head movement and eye distance (menu World size = 100 / this)
static std::atomic<int> g_backSign{-1};     // +1: row 2 of the camera matrix points back (OpenXR +Z); -1: it points forward (measured: camera at z -13 looks at the z 0 play plane with row 2 z +0.99)
static std::atomic<int> g_toldLog{0};
static std::atomic<int> g_monoVFix{2}; static std::atomic<float> g_monoAspect{0}; static std::atomic<int> g_monoOffY{0};  // build 44: keep the record's up/down offset in mono (lab monooffy 1)  // mono up/down view fix (lab monovfix n [aspect])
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
// Build 56: where the screen plane sits in front of the game camera when Plane is auto (game units). World z 0 is not
// the play plane in this game's 3D levels; Rayman stood about 17 units from the camera in the hub (RigB 2026-12-14).
static std::atomic<float> g_planeAuto{17.f};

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
// Camera pixel snap (2026-12-11, RigB CAMTRACE while running): the game moves its camera along its right axis in whole
// steps of about 5 mm (it snaps the camera to the flat screen's pixel grid), so a steady pan moves 70.7 or 75.7 mm a
// frame, a 7 % speed wobble that reads as judder in the headset. `unsnap h` (default 3 mm in game units, 0 off):
// each game frame the camera's position along its right and up axes is predicted from its smoothed speed and kept
// within h of the snapped position, so it moves evenly but never drifts more than h from where the game put it.
static std::atomic<float> g_unsnap{0.005f}, g_unsnapK{0.2f}, g_unsnapA{0.3f}; static std::atomic<uint32_t> g_unsnapN{0}, g_unsnapReset{0}; static std::atomic<float> g_unsnapMax{0}; static std::atomic<int> g_unsnapLog{0};
static float UnsnapAxis(float s, float& sm, float& vel, bool reset, float h) {
  if (reset) { sm = s; vel = 0; return 0; }
  float pred = sm + vel, k = g_unsnapK.load(), a = g_unsnapA.load();
  pred += k * (s - pred);  // pull toward the game's position so the band stays centred
  float n = pred < s - h ? s - h : pred > s + h ? s + h : pred;
  vel = (1 - a) * vel + a * (n - sm);
  sm = n;
  return n - s;
}
// Build 64: shared by OverrideEye (3D world) and StageEye (Screen with depth, `stageunsnap 0` = without).
static std::atomic<int> g_stageUnsnap{1};
static void UnsnapApply(float C[3], const float R[3], const float U[3], bool apply = true) {  // camera pixel snap: one correction per game frame, the same for both eyes
    static uint32_t frameSeen = 0xFFFFFFFF; static float corr[3] = {0, 0, 0}; static float smR, vR, smU, vU, lastR[3]; static uint32_t lastFrame;
    float h = g_unsnap.load(); uint32_t fr = g_gameFrameNo.load();
    if (h <= 0) { corr[0] = corr[1] = corr[2] = 0; }
    else if (fr != frameSeen) {
      frameSeen = fr;
      float sR = C[0] * R[0] + C[1] * R[1] + C[2] * R[2], sU = C[0] * U[0] + C[1] * U[1] + C[2] * U[2];
      float turn = R[0] * lastR[0] + R[1] * lastR[1] + R[2] * lastR[2];
      bool reset = fr != lastFrame + 1 || turn < 0.9999f || fabsf(sR - smR) > 50 * h || fabsf(sU - smU) > 50 * h;
      if (reset) g_unsnapReset++;
      float cr = UnsnapAxis(sR, smR, vR, reset, h), cu = UnsnapAxis(sU, smU, vU, reset, h);
      for (int i = 0; i < 3; i++) corr[i] = R[i] * cr + U[i] * cu;
      memcpy(lastR, R, sizeof lastR); lastFrame = fr; g_unsnapN++;
      if (g_unsnapLog > 0) { g_unsnapLog--; Log("UNSNAP frame %u right %.5f -> %.5f up %.5f -> %.5f%s", fr, sR, sR + cr, sU, sU + cu, reset ? " reset" : ""); }
      float mag = fabsf(cr) > fabsf(cu) ? fabsf(cr) : fabsf(cu); if (mag > g_unsnapMax.load()) g_unsnapMax = mag;
    }
    if (apply) for (int i = 0; i < 3; i++) C[i] += corr[i];
}
// Lab (shadow blocks, 2026-12-13): which parts of the eye record the override writes: 1 transform, 2 fov, 4 aspect, 8 offset,
// 16 position only, 32 rotation only (when bit 1 is clear). 15 = all (normal).
static std::atomic<int> g_ovMask{15};
static std::atomic<uint8_t*> g_lastSlot{nullptr};
// Build 54: while the source camera holds the headset centre camera (srcwide), the eye record the engine hands over is
// already turned with the head; the game's own camera, saved before that write, is the base for the eye maths.
static thread_local const float* t_baseCam;
// Build 62: every few seconds the engine sets up a second mono view (a camera 256 units straight above the player, whole
// number position: some top-down capture). In Rebuilt / Own the mod treated it like the main view: wrote the headset camera
// into its source and turned it into an eye. Native leaves it alone; now Rebuilt and Own do too. A view counts as the main
// one when it comes round every few frames (score with decay); `sideview 0` = as before.
static thread_local bool t_sideView; static std::atomic<int> g_sideView{1};
static bool SideViewNote(void* view) {
  static void* vw[4]; static float sc[4]; int slot = -1, low = 0;
  for (int i = 0; i < 4; i++) { sc[i] *= 0.9f; if (vw[i] == view) slot = i; if (sc[i] < sc[low]) low = i; }
  if (slot < 0) { slot = low; vw[slot] = view; sc[slot] = 0; }
  sc[slot] += 1.f;
  return sc[slot] < 3.f;
}
static void OverrideEye(int eye, uint8_t* rec) {
  int srcEye = eye;  // the engine's own eye: 0 is the centre (mono), 1 and 2 carry the engine's sideways offset
  if (eye == 0 && AltMode()) eye = AltPickEye();  // alternate eye: the one view is the left eye on one tick, the right on the next
  int v = eye - 1;  // OpenXR view 0 = left = engine eye 1
  if (v < 0 || v > 1 || !g_headValid) return;
  // One head pose per camera pair, copied under the lock: the frame hook writes the pose on the game thread while the
  // cameras run on the render thread, so reading the globals directly could tear a pose or mix two frames' poses.
  static thread_local float hp[2][7], ht[2][4]; static thread_local int64_t hTarget, hQpc; static thread_local uint32_t hSeq;
  const bool twin = srcEye == 0 && AltMode() == 5;
  static float twHp[2][7], twHt[2][4], twCam[12]; static int64_t twTarget, twQpc; static uint32_t twSeq; static bool twHave; static std::mutex twLock;
  if (twin && v == 1 && twHave) { std::lock_guard<std::mutex> tl(twLock); memcpy(hp, twHp, sizeof hp); memcpy(ht, twHt, sizeof ht); hTarget = twTarget; hQpc = twQpc; hSeq = twSeq; }  // frame B: frame A's head pose
  else if (v == 0 || !g_headSeqSeen || srcEye == 0) { std::lock_guard<std::mutex> hl(g_headLock); memcpy(hp, g_headPose, sizeof hp); memcpy(ht, g_headTan, sizeof ht); g_headSeqSeen = g_headSeq; hTarget = g_headTarget; hQpc = g_headQpc; hSeq = g_headSeq; }
  if (v == 1) { g_ovCalls++; g_ovFrame = g_gameFrameNo.load(); g_ovTid = GetCurrentThreadId(); }
  if (g_orderLog > 0) Log("ORDER camera eye %d, game frame %u, thread %u", v, g_gameFrameNo.load(), GetCurrentThreadId());
  const float* m = (srcEye == 0 && t_baseCam) ? t_baseCam : (const float*)rec;
  float R[3] = {m[0], m[1], m[2]}, U[3] = {m[4], m[5], m[6]}, B[3] = {m[8] * g_backSign, m[9] * g_backSign, m[10] * g_backSign};
  // Centre of the engine's two eyes = the game camera: undo the engine's own sideways eye offset.
  float half = (srcEye == 1 ? 1.f : srcEye == 2 ? -1.f : 0.f) * (g_eyeDist ? *g_eyeDist : 0.f) * 0.5f;
  float C[3] = {m[12] + R[0] * half, m[13] + R[1] * half, m[14] + R[2] * half};
  if (srcEye != 2) { for (int i = 0; i < 3; i++) g_basePos[i] = C[i]; g_baseN++;
    if (g_followLog.load() > 0) { g_followLog--; Log("FOLLOW frame %u engine eye %d base camera %.4f %.4f %.4f%s", g_gameFrameNo.load(), srcEye, C[0], C[1], C[2], (srcEye == 0 && t_baseCam) ? " (saved game camera)" : ""); } }
  if (twin) {  // frame B is drawn from frame A's game camera, whatever the game did with its own in between
    std::lock_guard<std::mutex> tl(twLock);
    if (v == 0) { memcpy(twHp, hp, sizeof hp); memcpy(twHt, ht, sizeof ht); twTarget = hTarget; twQpc = hQpc; twSeq = hSeq; memcpy(twCam, R, 12); memcpy(twCam + 3, U, 12); memcpy(twCam + 6, B, 12); memcpy(twCam + 9, C, 12); twHave = true; }
    else if (twHave) {
      float dd = 0; for (int i = 0; i < 3; i++) dd = std::max(dd, std::max(fabsf(C[i] - twCam[9 + i]), fabsf(R[i] - twCam[i])));
      if (dd > 1e-6f) g_twinCamDiff++; else g_twinCamSame++;
      if (g_twinLog > 0) { g_twinLog--; Log("TWINCAM frame B game camera vs A: max difference %.6f (C %.4f %.4f %.4f vs %.4f %.4f %.4f)", dd, C[0], C[1], C[2], twCam[9], twCam[10], twCam[11]); }
      memcpy(R, twCam, 12); memcpy(U, twCam + 3, 12); memcpy(B, twCam + 6, 12); memcpy(C, twCam + 9, 12);
    }
  }
  if (v == 0 && g_camTrace > 0) {
    g_camTrace--;
    LARGE_INTEGER tq; QueryPerformanceCounter(&tq);
    uint8_t* fw = FwNow();
    Log("CAMTRACE t %.3f frame %u steps %d interp %.3f | C %.4f %.4f %.4f | R %.5f %.5f %.5f | U %.5f %.5f %.5f | B %.5f %.5f %.5f",
        tq.QuadPart * 1000.0 / g_qpf.QuadPart, g_gameFrameNo.load(), fw ? *(int*)(fw + 0xC0) : -1, fw ? *(float*)(fw + 0xD8) : -1.f,
        C[0], C[1], C[2], R[0], R[1], R[2], U[0], U[1], U[2], B[0], B[1], B[2]);
  }
  UnsnapApply(C, R, U);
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
  memcpy(g_lastOut[v], out, sizeof out);
  FitNoteEye(v, out, t);
  if (twin) { static float twOut[16]; if (v == 0) memcpy(twOut, out, sizeof twOut); else if (g_twinSame.load()) memcpy(out, twOut, sizeof twOut); }
  if (g_ovMask.load() & 1) g_camSetTransform(rec, out);
  else if (g_ovMask.load() & 16) { float o2[16]; memcpy(o2, m, sizeof o2); for (int c = 0; c < 3; c++) o2[12 + c] = out[12 + c]; g_camSetTransform(rec, o2); }   // position only
  else if (g_ovMask.load() & 32) { float o2[16]; memcpy(o2, out, sizeof o2); for (int c = 0; c < 3; c++) o2[12 + c] = m[12 + c]; g_camSetTransform(rec, o2); }   // rotation only
  // The game draws its HUD, menus and videos at the same pixels in both eyes, so the views above put those pixels
  // at HUD distance (build 3 on the Pimax had them crossed). The world is drawn for exactly these views and the
  // runtime is told them, so it stays right.
  float fov = g_fovHorizontal ? 2 * atanf((t[0] + t[1]) / 2) : 2 * atanf((t[2] + t[3]) / 2);
  if (*(float*)(rec + 0x100) > 3.2f) fov *= 57.29578f;  // the record keeps degrees
  if (g_ovMask.load() & 2) g_camSetFov(rec, fov);
  if (srcEye == 0) {  // mono: the game camera's own view angle must cover the headset view (CullWiden)
    float th = std::max(t[0], t[1]), tv = std::max(t[2], t[3]);
    float need = std::max(th, tv * 1.7778f) * 1.10f;
    g_cullFovVal = 2.f * atanf(need);
    g_cullTanH = th * 1.10f; g_cullTanV = tv * 1.10f;  // build 43: main-view culling copy (FrustHook)
    if (g_poseTestMode.load() || g_fakeHead[0] != 0 || g_fakeHead[1] != 0 || g_fakeHead[2] != 0) { float c2[2][16]; memcpy(c2[0], out, sizeof c2[0]); memcpy(c2[1], out, sizeof c2[1]); CullNoteCams(c2, t); }  // lab poses are not in cams
    else CullNoteCams(cams, t);                              // build 54: both eye cameras for the head-turned copy
  }
  if (g_ovMask.load() & 4) g_camSetAspect(rec, (t[0] + t[1]) / (t[2] + t[3]));
  alignas(16) float off[4] = {g_symX ? 0.f : g_offSignX * (t[1] - t[0]) / (t[0] + t[1]), g_offSignY * (t[2] - t[3]) / (t[2] + t[3]), 0, 0};  // signs measured in stage mode
  if (g_ovMask.load() & 8) g_camSetOffset(rec, off);
  // 2026-12-10 (RE_NOTES "Engine stereo vs plain mono"): with the engine in mono (Rebuilt Stereo, alternate eye) it
  // ignores the record's up/down view and draws it from the sideways one at the picture's own shape, so the picture
  // was about 13 % narrower up/down than the headset was told (the world bent when tilting). Tell the headset the view
  // that is really drawn: symmetric up/down, sideways half / (eye width / eye height).
  if (srcEye == 0 && g_monoVFix.load()) {
    int ew = 0, eh = 0, ef = 0;
    // Build 60: since build 54 the source camera carries "aspect set by hand" (+0x11F) while it holds the headset centre
    // camera, the eye record inherits it, and the engine then draws the record's own up/down view instead of the
    // picture-shape one. The told view above was still the picture-shape one, about 10 % taller on the Pimax, so
    // Rebuilt and Own looked stretched up/down (Steve, build 58). Mode 2 (default) makes that explicit: the record's
    // aspect gives a centred up/down view as tall as the headset's larger half, the flag is set here, and the headset
    // is told exactly that. Mode 1 is the build 24 way (flag cleared, picture-shape view drawn and told).
    if (g_monoVFix.load() >= 2) {
      float vm = std::max(t[2], t[3]);
      g_camSetAspect(rec, (t[0] + t[1]) / (2.f * vm)); rec[0x11F] = 1; *(uint32_t*)(rec + 0xE0) = 1;
      t[2] = t[3] = vm;
    } else if (CaptureEyeInfo(&ew, &eh, &ef) && eh > 0) {
      float a = g_monoAspect.load() > 0 ? g_monoAspect.load() : (float)ew / (float)eh;
      if (g_monoVFix.load() == 1) { rec[0x11F] = 0; *(uint32_t*)(rec + 0xE0) = 1; }   // lab mode -1: builds 54 to 58 as they were (flag left as inherited)
      t[2] = t[3] = (t[0] + t[1]) * 0.5f / a;
    }
    // build 44 (Steve's Quest 3 run 2026-12-13): the Quest's eyes look more down than up (0.966 / 1.428), so the up/down
    // offset above was 0.19, never seen on the Pimax (symmetric up/down). The headset is told a centred view here, and
    // in mono the engine does not shift cleanly by the offset (RE_NOTES 2026-12-10), so the picture and the told view
    // disagreed: the world swam with head motion. Keep the drawn view centred to match (lab monooffy 1 = old way).
    if (!g_monoOffY.load()) { alignas(16) float z[4] = {0, 0, 0, 0}; g_camSetOffset(rec, z); }
    if (g_toldLog.load() > 0) { g_toldLog--; Log("TOLD mono eye %d mode %d: told tangents %.4f %.4f %.4f %.4f | record fov %.4f aspect %.4f by-hand flag %u | eye picture %dx%d", v, g_monoVFix.load(), t[0], t[1], t[2], t[3], *(float*)(rec + 0x100), *(float*)(rec + 0x104), (unsigned)rec[0x11F], ew, eh); }
  }
  float drawn[7] = {qe[0], qe[1], qe[2], qe[3], hp[v][4], hp[v][5], hp[v][6]};
  if (!g_pairMode) { XrSetDrawnView(v, drawn, t); return; }
  std::lock_guard<std::mutex> pl(g_pairLock);
  memcpy(g_pairPending.pose[v], drawn, sizeof drawn); memcpy(g_pairPending.tan[v], t, sizeof t);
  memcpy(g_pairPending.cam, cams, sizeof cams); memcpy(g_pairPending.opose, opose, sizeof opose);
  g_pairPending.target = hTarget; g_pairPending.qpc = hQpc; g_pairPending.headSeq = hSeq;
  g_pairPending.twin = twin ? 1 : 0;
  if (srcEye == 0) { g_pairPending.eye = eye; uint32_t q = g_camSeq.load() + 1; g_pairRing[q & 15] = g_pairPending; g_camSeq = q;  // one eye a tick
    if (twin || AltMode() == 2) { std::lock_guard<std::mutex> tl(g_twinCamLock); TwinCam& t = g_twinCams[q & 7]; t.pos[0] = out[12]; t.pos[1] = out[13]; t.pos[2] = out[14]; t.seq = q; } }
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
  UnsnapApply(C, R, U, g_stageUnsnap.load() != 0);  // build 64: Screen had the game's raw 5 mm camera snap (pan judder, Steve build 63)
  float d = g_planeD;
  if (d <= 0) {
    if (g_planeAuto.load() > 0) g_lastPlaneD = g_planeAuto.load();   // build 56: fixed distance (world z 0 is no play plane here)
    else if (F[2] > 0.2f || F[2] < -0.2f) { float t = -C[2] / F[2]; if (t > 0.5f && t < 1000.f) g_lastPlaneD = t; }
    d = g_lastPlaneD;
  }
  // Build 62, Pop-out (Ori VR's PopOut, Steve 2026-12-15): the screen plane goes deeper into the game world, so more of
  // the world is in front of the screen and comes out toward you. The window grows with it (W follows d), so the
  // picture on the screen keeps its framing and the eye offsets grow with it.
  d *= 1.f + g_popOut.load();
  const float fov0 = *(float*)(rec + 0x100), asp0 = *(float*)(rec + 0x104), ox00 = *(float*)(rec + 0x108), oy00 = *(float*)(rec + 0x10C);  // build 69 lab: as the game built it
  float fov = *(float*)(rec + 0x100);
  bool deg = fov > 3.2f;
  if (deg) fov /= 57.29578f;
  float a = *(float*)(rec + 0x104);
  if (a < 0.1f) a = 16.f / 9.f;
  if (g_stageAspect.load() > 0.1f) a = g_stageAspect.load();   // build 59: the window is 16:9, the game's own fov across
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
  XrSetQuadWindow((tU + tD) / (tL + tR));
  if (g_stageSym.load()) {
    float T = tL > tR ? tL : tR;   // equal halves, wide enough for both sides; the quad shows [-tL, tR] of [-T, T]
    float nf = 2 * atanf(T);
    g_camSetFov(rec, deg ? nf * 57.29578f : nf);
    // Build 63: with the 16:9 letterbox the engine's view rect is rows y0..y0+band of the eye, and the engine draws the
    // up/down view as if the rect were y0+band tall (cam rect 0 642 4208 3010 on RigB: drawn 2368 / 3010 = 0.787 of the
    // asked height, measured 1.27 too tall against the flat picture, Steve build 61). Asking for a lower aspect by that
    // much gives the right shape (stageaspect 1.4 test: 1.0015).
    float vfix = 1.f;
    if (g_stageVFix.load() && g_stageLetter.load()) { int ew = 0, eh = 0, ef = 0;
      if (CaptureEyeInfo(&ew, &eh, &ef) && ew > 0) { int bnd = (int)lroundf(ew * 9.f / 16.f); if (bnd > 16 && bnd < eh) vfix = (float)bnd / (float)((eh - bnd) / 2 + bnd); } }
    g_camSetAspect(rec, 2 * T / (tU + tD) * vfix);
    // Build 64: the game's own camera has an up/down lens shift (record +0x10C) that the game's prompts and HUD use;
    // dropping it moved the 3D picture about 300 px against the prompts on RigB (prompts too high, Steve build 63).
    float oy0 = *(float*)(rec + 0x10C), ox0 = *(float*)(rec + 0x108);
    float keep = 0.f;  // the game's own shift measured 0 in the hub; the letterbox rect puts the engine's view centre at
    // (y0 + band) / 2 instead of the band's middle, so the picture sat y0 / 2 rows off against the prompts (13 % of the band
    // on RigB, Steve build 63). Shift it back: y0 / (y0 + band) in the record's offset units, sign from lab stageoffy.
    if (g_stageLetter.load()) { int ew = 0, eh = 0, ef = 0; if (CaptureEyeInfo(&ew, &eh, &ef) && ew > 0) { int bnd = (int)lroundf(ew * 9.f / 16.f);
      if (bnd > 16 && bnd < eh) { int y0 = (eh - bnd) / 2; keep = g_stageOffK.load() * (float)y0 / (float)(y0 + bnd); } } }
    alignas(16) float off[4] = {0, g_offSignY * (tU - tD) / (tU + tD) + keep, 0, 0};
    if (g_stageLog.load() > 0) Log("STAGELOG eye %d game camera as built: fov %.4f aspect %.4f lens shift x %.4f y %.4f | after ours: lens shift x %.4f y %.4f, kept %.4f | pos %.3f %.3f %.3f fwd %.3f %.3f %.3f", eye, fov0, asp0, ox00, oy00, ox0, oy0, keep, m[12], m[13], m[14], F[0], F[1], F[2]);
    g_camSetOffset(rec, off);
    XrSetQuadCrop(v, (T - tL) / (2 * T), (T + tR) / (2 * T));
    if (eye == 1) g_scrWin = {true, d, W, H, k, tL, tR, tU, tD, T, off[1], keep, (T - tL) / (2 * T), (T + tR) / (2 * T), p[0], p[1], p[2]};
    int sf = g_stageFlag.load(); if (sf == 1) { rec[0x11F] = 1; *(uint32_t*)(rec + 0xE0) = 1; } else if (sf == 2) { rec[0x11F] = 0; *(uint32_t*)(rec + 0xE0) = 1; }
    if (g_stageLog.load() > 0) { g_stageLog--; int ew = 0, eh = 0, ef = 0; CaptureEyeInfo(&ew, &eh, &ef);
      Log("STAGELOG eye %d: tL %.4f tR %.4f tU %.4f tD %.4f T %.4f | quad h/w %.4f | record fov %.4f aspect %.4f by-hand %u e0 %u | d %.2f W %.2f H %.2f k %.3f | eye %dx%d letter %d", eye, tL, tR, tU, tD, T,
          (tU + tD) / (tL + tR), *(float*)(rec + 0x100), *(float*)(rec + 0x104), (unsigned)rec[0x11F], *(uint32_t*)(rec + 0xE0), d, W, H, k, ew, eh, g_stageLetter.load()); }
    return;
  }
  XrSetQuadCrop(v, 0.f, 1.f);
  if (eye == 1) g_scrWin = {true, d, W, H, k, tL, tR, tU, tD, 0.f, g_offSignY * (tU - tD) / (tU + tD), 0.f, 0.f, 1.f, p[0], p[1], p[2]};
  float nf = 2 * atanf((tL + tR) / 2);
  g_camSetFov(rec, deg ? nf * 57.29578f : nf);
  g_camSetAspect(rec, (tL + tR) / (tU + tD));
  alignas(16) float off[4] = {g_offSignX * (tR - tL) / (tL + tR), g_offSignY * (tU - tD) / (tU + tD), 0, 0};
  g_camSetOffset(rec, off);
}


static void StageSwitch(bool on) {
  g_stageNow = on;
  { void PromptFixScreen(int); PromptFixScreen(on ? 1 : 0); }
  Log("SCREEN depth %s (Depth %.2f, plane %s)", on ? "on: stage view, eyes look through the screen" : "off: flat picture", (float)g_depth,
      g_planeD > 0 ? "set" : "auto");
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

// Rebuilt and Own Stereo (2026-12-11, RE_NOTES "Rebuilt / Own Stereo culling"): in mono the engine decides what to draw
// from the game camera's own live view angle (73 deg for a 16:9 screen), not from the view we draw, so near things at the
// sides and bottom of the headset view were missing (brown wedges). The live angle sits at +0x650 of the game camera
// object, [[[world]+0x208]+0xC00]+0x270, world = [exe+0x8729428], on buildid 26941194 (pointer scan from the world, two
// sessions; verified live: widening it fills the
// view). In mono it is written every frame (game thread and before each view setup) wide enough to cover the headset
// view; Native leaves it alone (the engine culls each eye with its own view there).
static std::atomic<uint32_t> g_cullWrites{0}, g_cullBad{0};
// Finding the game camera (buildid 26941194). Pointer paths from exe globals held for one session only, so the mod
// finds it by value: the game's own view angle (as it appears in the view record, before our override) followed by
// near and far at +0x18 and +0x1C, scanned once on a worker thread over the game's read-write memory. Each candidate is
// then written and kept only if it is proven live: the angle we write shows up in the game's own view record. The scan
// runs again when the proven camera stops being live (level change).
static std::atomic<float> g_cullGameFov{0}, g_cullNear{0}, g_cullFar{0};
static std::atomic<int> g_cullScan{0};          // 0 idle, 1 running, 2 done
// Build 42: candidates carry how the angle is stored (form) and where near and far sit, so the level camera can be
// hunted in other layouts (see CullHuntThread). Form 0 = horizontal radians, near +0x18, far +0x1C (the hub camera).
static uint8_t* g_cullCand[64]; static int g_cullForm[64], g_cullNearOff[64], g_cullFarOff[64]; static float g_cullOrig[64];
static std::atomic<int> g_cullHunt{0};          // lab: after a value set fails twice, hunt once in other layouts (build 42 RigB: the level copy it finds moves the view record, not the culling; off)
static std::atomic<int> g_cullHuntNow{0};       // the scan in flight is a hunt
static const char* kCullForm[] = {"horizontal rad", "vertical rad", "vertical deg", "horizontal deg", "tan half vertical", "tan half horizontal", "half vertical rad"};
static float CullFormVal(int form, float h) {  // h = horizontal angle in radians; the game's screen is 16:9
  float v = 2.f * atanf(tanf(h * 0.5f) * 9.f / 16.f);
  switch (form) { case 1: return v; case 2: return v * 57.2957795f; case 3: return h * 57.2957795f; case 4: return tanf(v * 0.5f);
    case 5: return tanf(h * 0.5f); case 6: return v * 0.5f; default: return h; }
}
static std::atomic<int> g_cullCandN{0}, g_cullCandK{0}, g_cullProven{0}, g_cullTries{0};
static std::atomic<uint32_t> g_cullScans{0}; static std::atomic<int> g_cullSteady{0};
// Build 42: failed camera values, remembered per value set (game thread only). Steve's build 41 run: the build 35 hold
// remembered one set only, so another view passing by (a loading screen camera) released it and level scans ran every
// 4 s for minutes. A set that failed twice in a row is held for 60 s, then tried once more.
struct CullFail { float fov, nearV, farV; int n; ULONGLONG t; };
static CullFail g_cullFails[8]; static int g_cullFailNext = 0;
static CullFail* CullFailFind(bool add) {
  float f = g_cullGameFov.load(), nv = g_cullNear.load(), fa = g_cullFar.load();
  for (auto& e : g_cullFails) if (e.n && e.fov == f && e.nearV == nv && e.farV == fa) return &e;
  if (!add) return nullptr;
  CullFail& e = g_cullFails[g_cullFailNext++ % 8]; e = {f, nv, fa, 0, 0}; return &e;
}
static int CullScanRegion(const uint8_t* b, size_t n, uint32_t fovBits, float nearV, float farV, uint8_t** out, int have) {
  __try {
    const uint32_t* u = (const uint32_t*)b; size_t cnt = n / 4;
    for (size_t i = 0; i + 8 < cnt && have < 16; i++) {
      if (u[i] != fovBits) continue;
      const float* f = (const float*)(u + i);
      if (fabsf(f[6] - nearV) < 1e-5f && fabsf(f[7] - farV) < 1e-2f) out[have++] = (uint8_t*)(u + i);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {}
  return have;
}
static DWORD WINAPI CullScanThread(void*) {
  float fv = g_cullGameFov.load(); uint32_t bits; memcpy(&bits, &fv, 4);
  float nv = g_cullNear.load(), fa = g_cullFar.load();
  LARGE_INTEGER t0, t1; QueryPerformanceCounter(&t0);
  uint8_t* found[16]; int have = 0; size_t scanned = 0;
  MEMORY_BASIC_INFORMATION mi; uint8_t* a = nullptr;
  while (have < 16 && VirtualQuery(a, &mi, sizeof mi)) {
    uint8_t* rb = (uint8_t*)mi.BaseAddress; size_t rs = mi.RegionSize;
    if (mi.State == MEM_COMMIT && mi.Type == MEM_PRIVATE && mi.Protect == PAGE_READWRITE && rs < ((size_t)1 << 30)) {
      have = CullScanRegion(rb, rs, bits, nv, fa, found, have); scanned += rs;
    }
    a = rb + rs; if ((uintptr_t)a >= 0x7FFFFFFF0000ull) break;
  }
  QueryPerformanceCounter(&t1);
  for (int k = 0; k < have; k++) { g_cullCand[k] = found[k]; g_cullForm[k] = 0; g_cullNearOff[k] = 0x18; g_cullFarOff[k] = 0x1C; g_cullOrig[k] = fv; }
  g_cullCandN = have; g_cullCandK = 0; g_cullTries = 0; g_cullScans++;
  Log("CULL scan for the game camera (view angle %.6f near %.3f far %.1f): %d found in %.0f MB, %.0f ms", fv, nv, fa, have, scanned / 1048576.0, (t1.QuadPart - t0.QuadPart) * 1000.0 / g_qpf.QuadPart);
  g_cullScan = 2;
  return 0;
}
// Build 42 hunt: in levels the game camera is set by a vertical pi/4 and the horizontal angle we scan for is a copy
// computed every frame (RE_NOTES "Build 35 on RigB"). Look around every near value (exact) for far (exact) within 0x80
// bytes and the angle in any of the forms above within 0x80 bytes of near; test each like the plain candidates, putting
// the old value back after a failed test.
static int CullHuntRegion(const uint8_t* rb, size_t rs, uint32_t nb, float fa, const float* want, int have, size_t* nearHits) {
  __try {
    const uint32_t* u = (const uint32_t*)rb; const float* f = (const float*)rb; size_t cnt = rs / 4;
    for (size_t i = 32; i + 32 < cnt && have < 64; i++) {
      if (u[i] != nb) continue;
      (*nearHits)++;
      int farJ = 0; for (int j = -32; j <= 32; j++) if (j && fabsf(f[i + j] - fa) < 1e-2f) { farJ = j; break; }
      if (!farJ) continue;
      for (int j = -32; j <= 32 && have < 64; j++) {
        if (j == 0 || j == farJ) continue;
        float x = f[i + j];
        for (int fm = 0; fm < 7; fm++) if (fabsf(x - want[fm]) <= 2e-6f * fabsf(want[fm]) + 1e-7f) {
          g_cullCand[have] = (uint8_t*)(u + i + j); g_cullForm[have] = fm; g_cullNearOff[have] = -j * 4; g_cullFarOff[have] = (farJ - j) * 4; g_cullOrig[have] = x; have++; break; }
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {}
  return have;
}
static DWORD WINAPI CullHuntThread(void*) {
  float h = g_cullGameFov.load(), nv = g_cullNear.load(), fa = g_cullFar.load(); uint32_t nb; memcpy(&nb, &nv, 4);
  float want[7]; for (int i = 0; i < 7; i++) want[i] = CullFormVal(i, h);
  LARGE_INTEGER t0, t1; QueryPerformanceCounter(&t0);
  int have = 0; size_t scanned = 0, nearHits = 0;
  MEMORY_BASIC_INFORMATION mi; uint8_t* a = nullptr;
  while (have < 64 && VirtualQuery(a, &mi, sizeof mi)) {
    uint8_t* rb = (uint8_t*)mi.BaseAddress; size_t rs = mi.RegionSize;
    if (mi.State == MEM_COMMIT && mi.Type == MEM_PRIVATE && mi.Protect == PAGE_READWRITE && rs < ((size_t)1 << 30)) {
      have = CullHuntRegion(rb, rs, nb, fa, want, have, &nearHits); scanned += rs;
    }
    a = rb + rs; if ((uintptr_t)a >= 0x7FFFFFFF0000ull) break;
  }
  QueryPerformanceCounter(&t1);
  g_cullCandN = have; g_cullCandK = 0; g_cullTries = 0; g_cullScans++;
  Log("CULL hunt in other layouts (view angle %.6f near %.3f far %.1f): %d found around %zu near values in %.0f MB, %.0f ms", h, nv, fa, have, nearHits, scanned / 1048576.0, (t1.QuadPart - t0.QuadPart) * 1000.0 / g_qpf.QuadPart);
  for (int k = 0; k < have; k++) Log("CULL hunt candidate %d: %s %.6f, near at %+d, far at %+d", k, kCullForm[g_cullForm[k]], g_cullOrig[k], g_cullNearOff[k], g_cullFarOff[k]);
  g_cullScan = 2;
  return 0;
}
static void CullNextCand(const char* why) {
  { int k = g_cullCandK.load(); if (k >= 0 && k < g_cullCandN.load() && g_cullForm[k] != 0 && PtrOk(g_cullCand[k], 4) && !g_cullProven.load()) *(float*)g_cullCand[k] = g_cullOrig[k]; }
  Log("CULL candidate %d of %d %s", g_cullCandK.load(), g_cullCandN.load(), why);
  g_cullCandK++; g_cullTries = 0;
}
// From ViewDataHook: the mono view's own record before our override.
static void CullCheckRecord(const uint8_t* rec) {
  float recFov = *(const float*)(rec + 0x100);
  if (g_cullScan.load() == 0) {  // before a scan: take the game's own angle once it is steady (not easing back from our writes)
    static float last = 0; if (recFov == last) g_cullSteady++; else g_cullSteady = 0; last = recFov;
    g_cullGameFov = recFov; g_cullNear = *(const float*)(rec + 0xF8); g_cullFar = *(const float*)(rec + 0xFC);
    return;
  }
  if (g_cullFovVal.load() <= 0 || g_cullTries.load() < 3) return;
  bool live = recFov > 0.5f * (g_cullFovVal.load() + g_cullGameFov.load());  // the game eases toward its own angle: past halfway means our write is live
  if (live) { if (!g_cullProven.exchange(1)) { int k = g_cullCandK.load() & 63; Log("CULL candidate %d proven live: the game view angle is now %.4f (was %.4f), %s, near at %+d, far at %+d", k, recFov, g_cullGameFov.load(), kCullForm[g_cullForm[k]], g_cullNearOff[k], g_cullFarOff[k]); } g_cullTries = 3; }
  else if (g_cullProven.load()) { if (g_cullTries.load() > 30) { g_cullProven = 0; g_cullScan = 0; g_cullCandN = 0; Log("CULL camera no longer live: scanning again"); } }
  else if (g_cullTries.load() > 30) CullNextCand("written but not live, next");
}
static void CullWiden() {
  if (!g_cullWide.load() || !g_base || !g_vrOn || !AltMode() || g_camOverride != 1 || g_cullFovVal.load() <= 0) return;
  if (g_cullScan.load() == 0) {
    // Build 35: in Steve's build 34 levels (far 155) no candidate was ever live and the scan ran every 4 s for minutes
    // (0.7 s of memory reads each). After 2 failed scans of the same camera values, wait until those values change.
    if (CullFail* e = CullFailFind(false); e && e->n == 2 && g_cullHunt.load() && g_cullSteady.load() >= 10) {
      e->n = 3; e->t = GetTickCount64(); g_cullSteady = 0; g_cullHuntNow = 1; g_cullScan = 1;
      HANDLE th = CreateThread(nullptr, 0, CullHuntThread, nullptr, 0, nullptr); if (th) CloseHandle(th); else g_cullScan = 0;
      return; }
    if (CullFail* e = CullFailFind(false); e && e->n >= 2 && GetTickCount64() - e->t < 60000) {
      static uint32_t held = 0; if (held != g_cullScans.load()) { held = g_cullScans.load(); Log("CULL no live camera for these values twice: holding the scan for 60 s (or until the values change)"); }
      return; }
    if (g_cullSteady.load() >= 10 && g_cullGameFov.load() > 0.3f && g_cullFar.load() > 1.f) { g_cullSteady = 0; g_cullHuntNow = 0; g_cullScan = 1; HANDLE th = CreateThread(nullptr, 0, CullScanThread, nullptr, 0, nullptr); if (th) CloseHandle(th); else g_cullScan = 0; }
    return;
  }
  if (g_cullScan.load() != 2) return;
  int k = g_cullCandK.load();
  if (k >= g_cullCandN.load()) {  // none left (the camera is rebuilt on a level change): look again, at most every 3 s
    g_cullBad++; static uint32_t lastScanLog = 0; static ULONGLONG lastFail = 0;
    if (g_cullScans.load() != lastScanLog) { lastScanLog = g_cullScans.load(); lastFail = GetTickCount64(); Log("CULL no live game camera among %d candidates: looking again", g_cullCandN.load());
      CullFail* e = CullFailFind(true); if (g_cullHuntNow.load()) e->n = 3; else e->n++; e->t = GetTickCount64(); }
    if (GetTickCount64() - lastFail > 3000) { g_cullProven = 0; g_cullCandN = 0; g_cullSteady = 0; g_cullScan = 0; }
    return;
  }
  uint8_t* c = g_cullCand[k];
  if (!PtrOk(c, 0x20)) { g_cullBad++; CullNextCand("gone"); return; }
  float* f = (float*)c; int no = g_cullNearOff[k], fo = g_cullFarOff[k];
  if (!PtrOk(c + std::min(0, std::min(no, fo)), 4) || !PtrOk(c + std::max(no, fo), 4)) { g_cullBad++; CullNextCand("gone"); return; }
  float nearNow = *(float*)(c + no), farNow = *(float*)(c + fo);
  bool keep = fabsf(nearNow - g_cullNear.load()) < 1e-5f && fabsf(farNow - g_cullFar.load()) < 1e-2f;
  if (g_cullForm[k] == 0) keep = keep && f[0] > 0.3f && f[0] < 3.2f;
  else keep = keep && f[0] > 0.f && f[0] < 200.f;
  if (!keep) { g_cullBad++; g_cullProven = 0; CullNextCand("not a camera any more"); return; }
  f[0] = CullFormVal(g_cullForm[k], g_cullFovVal.load()); g_cullWrites++; if (g_cullTries.load() < 1000) g_cullTries++;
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
  if (eye == 0 && AltMode() && g_vrOn && (AltMode() != 5 || g_twinDlss.load())) eye = AltDrawEye();  // one view a tick: DLSS keeps one history per eye (viewport 8 left, 40 right)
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
  if (eye == 0 && r && AltMode() == 5 && g_vrOn) g_dlssEyesOkTick = GetTickCount64();  // Own Stereo with one shared DLSS history: DLSS runs, so the game's render scale stays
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
  if (g_ver >= 0) { void** pp = (void**)(g_base + RV(0x8AA26A8)); void* cur = *pp;
    if (cur && cur != (void*)&OptHook) { g_origOpt = (OptFn)cur; *pp = (void*)&OptHook; Log("DLSSOPT pointer exe+8AA26A8 %p swapped for the probe", cur); } }
  if (view) g_lastSlot = view;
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
  if (out && g_vrOn.load() && g_dlssEyes.load() && g_dynFix.load() && g_ver >= 0 && *(int*)(g_base + RV(0x8469A08)) == 2) {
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
    bool stage169 = g_freeAspect && g_stageNow.load() && g_stageLetter.load();  // build 59: 16:9 while the screen has depth
    XrSetLetter(stage169);
    // Build 71: the screen's 16:9 is forced (preset 1), not "the game's own preset back". With Free Aspect chosen in the
    // game's own settings (Steve's RigA: no ASPECT preset line in his build 70 log, game camera aspect 0.9333 in Screen)
    // the engine kept drawing the tall headset shape while the mod cropped a 16:9 band from it and shifted it for a
    // letterbox that was not there: stretched, biased to the bottom, too zoomed in. Lab `aspfix 0`: the old way.
    int target = !g_freeAspect ? -1 : !stage169 ? 0 : (g_aspFix.load() ? 1 : -1);
    if (target >= 0 && *preset != target) { int was = *preset; if (g_aspOld < 0) g_aspOld = was; *preset = target; apply = true; Log("ASPECT preset %d -> %d (%s)", was, target, target ? "16:9 for the screen" : "Free Aspect"); }
    if (target < 0 && g_aspOld >= 0) { *preset = g_aspOld; Log("ASPECT preset back to %d", g_aspOld); g_aspOld = -1; apply = true; }
    { int sp = g_aspSim.exchange(-1); if (sp >= 0) { *preset = sp; g_aspOld = -1; apply = true; Log("ASPECT lab: preset set to %d as if chosen in the game", sp); } }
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
static void ScrLogDump(int snap);
#include "menu.inc"

// Called for eye 1 before StageEye changes the record: the game camera as built, plus the window StageEye made last frame.
static void ScrLogTick(const uint8_t* rec) {
  uint64_t now = GetTickCount64();
  if (now < g_scrLogNext) return;
  g_scrLogNext = now + 500;
  const float* m = (const float*)rec;
  ScrLogWin w = g_scrWin;
  char line[400];
  SYSTEMTIME st; GetLocalTime(&st);  // own time, so the copies dumped later still say when
  int n = sprintf_s(line, "SCRLOG %02d:%02d:%02d.%03d depth %d pop %.2f | game pos %.2f %.2f %.2f fwd %.3f %.3f %.3f fov %.4f asp %.4f shift %.4f %.4f | frame %u", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
      g_stageNow.load() ? 1 : 0, (float)g_popOut.load(), m[12], m[13], m[14], -m[8] * g_backSign, -m[9] * g_backSign, -m[10] * g_backSign,
      *(const float*)(rec + 0x100), *(const float*)(rec + 0x104), *(const float*)(rec + 0x108), *(const float*)(rec + 0x10C), g_gameFrameNo.load());
  if (g_stageNow.load() && w.valid && n > 0)
    sprintf_s(line + n, sizeof(line) - n, " | win d %.2f W %.2f H %.2f k %.2f t L %.3f R %.3f U %.3f D %.3f T %.3f shift y %.4f kept %.4f crop %.3f %.3f | head %.3f %.3f %.3f",
        w.d, w.W, w.H, w.k, w.tL, w.tR, w.tU, w.tD, w.T, w.offy, w.keep, w.cropL, w.cropR, w.px, w.py, w.pz);
  Log("%s", line);
  AcquireSRWLockExclusive(&g_scrLock);
  strcpy_s(g_scrRing[g_scrRingN % 40], line); g_scrRingN++;
  ReleaseSRWLockExclusive(&g_scrLock);
}
static void ScrLogDump(int snap) {  // snap 0: the mod menu just opened
  AcquireSRWLockShared(&g_scrLock);
  int n = g_scrRingN, first = n > 40 ? n - 40 : 0;
  const char* tag = snap ? "SNAP" : "MENUOPEN";
  if (n > first) Log("%s %d screen log, last %d lines (0.5 s apart):", tag, snap, n - first);
  for (int i = first; i < n; i++) Log("%s %d %s", tag, snap, g_scrRing[i % 40]);
  ReleaseSRWLockShared(&g_scrLock);
}

static std::atomic<int> g_vdAll{0};  // lab (mono culling, 2026-12-11): log every view-data call, eye or not
static void* __fastcall ViewDataHook(void* view, void* rec, void* out) {
  int eye = t_eye;
  if (g_vdAll.load() > 0) { g_vdAll--; const float* m = (const float*)rec;
    Log("VDALL eye %d view %p rec %p caller %p | pos %.3f %.3f %.3f fwd %.3f %.3f %.3f | fov %.6f aspect %.4f | frame %u thread %u", eye, view, rec, _ReturnAddress(),
        m[12], m[13], m[14], m[8], m[9], m[10], *(float*)((uint8_t*)rec + 0x100), *(float*)((uint8_t*)rec + 0x104), g_gameFrameNo.load(), GetCurrentThreadId()); }
  if (eye == 0 && AltMode() && g_cullWide.load()) CullCheckRecord((const uint8_t*)rec);
  if (eye >= 0) {
    if (eye == 1 && g_panelNow && g_vrOn && g_scrLogOn.load()) ScrLogTick((const uint8_t*)rec);
    if (g_panelNow) { if (g_stageNow && g_vrOn) StageEye(eye, (uint8_t*)rec); }  // screen: the game's own camera, or the stage with depth
    else if (g_camOverride == 1 && g_vrOn) { if (!(eye == 0 && t_sideView)) OverrideEye(eye, (uint8_t*)rec); }
    else if (g_camOverride == 2 && g_vrOn) StageEye(eye, (uint8_t*)rec);
    if (g_camLog > 0) { g_camLog--; LogRecord(g_camOverride ? "after" : "engine", eye, (const uint8_t*)rec); }
  }
  return g_origViewData(view, rec, out);
}

// Jitter per eye (2026-12-12, FABLE_JITTER.md, HOOK_MAP JITTER_*): in one-eye-a-tick modes the eyes take turns, so with
// the engine's jitter index stepping every frame each eye's DLSS saw only half of the Halton pattern (x >= 0 in one eye,
// x < 0 in the other). The engine has a force-jitter-index int (-1 off) read in the same view setup after EyeSetupHook;
// the mod writes k = floor(F / 2) mod N there so each eye walks the whole pattern. Native writes -1 (engine's own).
// Lab `jitfix 0` off, `1` on, `2` zero-difference control (writes the index the engine would use anyway).
static int32_t* g_jitForce; static std::atomic<int> g_jitFix{1}; static std::atomic<uint32_t> g_jitWrites{0};
extern int SlJitterPhases(); extern void SlJitterForcing(bool on);
static void JitterForce(void* view, int eye) {
  if (!g_jitForce) return;
  int mode = AltMode(), fix = g_jitFix.load(); int32_t v = -1;
  if (fix && g_vrOn && eye == 0 && (mode == 2 || mode == 5)) {
    int n = SlJitterPhases();
    if (n > 0) {
      if (fix == 2) { int cur = PtrOk((uint8_t*)view + 0x5B84, 4) ? *(int*)((uint8_t*)view + 0x5B84) : -1; v = cur >= 0 ? (cur + 1) % n : -1; }
      else v = (int32_t)((g_gameFrameNo.load() / 2) % (uint32_t)n);
    }
  }
  SlJitterForcing(v >= 0);
  if (*g_jitForce != v) { *g_jitForce = v; g_jitWrites++; }
}
// Lab build 54 probes for the second mono cull (RE_NOTES "Rebuilt culling, build 54"):
// occl 0: the occlusion gate (exe+3B59ED0, called at exe+408599E, result kept at slot+0x34664) answers "off".
// viewcam 1: after the view's own copy of the game camera (exe+40845E4, view+0x240) the copy gets the headset centre
//   camera and view (one frame old). Everything in the view that reads view+0x240 then follows the head.
// srcwide 1: after the mono eye setup the view's source camera ([view+0x10]) gets the same, put back before the next
//   eye setup. Lab only: the game thread writes that record too.
using OcclFn = uint64_t(__fastcall*)(void*, uint8_t*);
static OcclFn g_origOccl; static std::atomic<int> g_occl{1}; static std::atomic<uint32_t> g_occlCalls{0}, g_occlOn{0};
static uint64_t __fastcall OcclHook(void* obj, uint8_t* vd) {
  uint64_t r = g_origOccl(obj, vd); g_occlCalls++; if (r & 0xFF) g_occlOn++;
  if (!g_occl.load() && g_vrOn) return 0;
  return r;
}
static void HeadCamInto(uint8_t* rec, bool byHand) {
  alignas(16) float m[16]; float th = 0, tv = 0;
  if (!g_camSetTransform || !g_camSetFov || !HeadCentreCam(m, &th, &tv)) return;
  g_camSetTransform(rec, m);
  if (!byHand) {
    // Build 65: the game thread writes its own camera (73 deg, 16:9) into the source record during the frame, but not
    // the "aspect set by hand" byte. With the byte left set by the mod, the UI read the game's 16:9 as a hand-set aspect
    // and drew world prompts 16:9 / picture shape = 1.54 times too tall in Rebuilt (Steve, build 63). Without the byte
    // the engine uses the picture's own shape, as in Native. The sideways angle is widened where needed so the up/down
    // view that follows from the picture shape still covers the headset's.
    int ew = 0, eh = 0, ef = 0; float a = (CaptureEyeInfo(&ew, &eh, &ef) && eh > 0) ? (float)ew / (float)eh : th / tv;
    float thw = std::max(th, tv * a);
    float fov = 2.f * atanf(thw); if (*(float*)(rec + 0x100) > 3.2f) fov *= 57.29578f;
    g_camSetFov(rec, fov); g_camSetAspect(rec, a);
    alignas(16) float off[4] = {0, 0, 0, 0}; g_camSetOffset(rec, off);
    rec[0x11F] = 0; *(uint32_t*)(rec + 0xE0) = 1; return;
  }
  if (g_keepFov.load() & 2) { *(uint32_t*)(rec + 0xE0) = 1; return; }   // lab: turn only, keep the game's angle
  float fov = 2.f * atanf(th); if (*(float*)(rec + 0x100) > 3.2f) fov *= 57.29578f;
  g_camSetFov(rec, fov); g_camSetAspect(rec, th / tv);
  alignas(16) float off[4] = {0, 0, 0, 0}; g_camSetOffset(rec, off);
  rec[0x11F] = 1;                       // aspect set by hand: the derived record keeps it
  *(uint32_t*)(rec + 0xE0) = 1;
}
using ViewCopyFn = void*(__fastcall*)(uint8_t*, uint8_t*);
static ViewCopyFn g_origViewCopy; static std::atomic<int> g_viewCam{2}; static std::atomic<uint32_t> g_viewCamN{0};
static void* __fastcall ViewCopyHook(uint8_t* dst, uint8_t* src) {
  void* r = g_origViewCopy(dst, src);
  if (g_viewCam.load() && g_vrOn && AltMode() && g_camOverride == 1 && *(int*)(dst - 0x240 + 0x19F8) == 0) { HeadCamInto(dst); if (g_viewCam.load() >= 2) HeadCamInto(dst + 0x400); *(uint32_t*)(dst + 0x3F4) = 1; g_viewCamN++; }
  return r;
}
static std::atomic<int> g_srcWide{23}; static std::atomic<uint32_t> g_srcWideN{0};   // 16 (build 62): keep what the game wrote since the mod's write
alignas(16) static uint8_t g_srcWideWrote[0x520];
static std::atomic<int> g_srcFlag{0};   // build 65: 0 = source camera written without the aspect-by-hand byte (default), 1 = builds 54 to 63
static uint8_t* g_srcWidePtr; alignas(16) static uint8_t g_srcWideSave[0x520]; static bool g_srcWideSaved;
static std::atomic<float> g_srcFov{0}; static std::atomic<int> g_srcFovMode{3};  // lab (mono culling, 2026-12-11): write this fov into the game camera before the view is set up
static void* __fastcall EyeSetupHook(void* view, void* out, void* src, uint64_t eye) {
  t_eye = (int)(eye & 0xFFFFFFFF);
  if (g_srcFov.load() > 0) {
    for (int w = 0; w < 2; w++) {
      if (!(g_srcFovMode.load() & (1 << w))) continue;
      uint8_t* sc = (uint8_t*)(w ? src : out);
      if (!PtrOk(sc + 0x100, 8)) continue;
      static int lg = 0; if (lg < 6) { lg++; Log("SRCFOV eye %d %s %p fov %.6f aspect %.4f -> %.4f", t_eye, w ? "src" : "out", sc, *(float*)(sc + 0x100), *(float*)(sc + 0x104), g_srcFov.load()); }
      *(float*)(sc + 0x100) = g_srcFov.load();
    }
  }
  CullWiden();
  JitterForce(view, t_eye);
  // Build 62: a camera far from the last one on the centre / left eye path is worth one log line (a second view through this hook,
  // or a cut): rare, rate limited.
  if (t_eye != 2 && g_vrOn && PtrOk((uint8_t*)src, 0x120)) {
    static float lastP[3]; static bool have; static int logged; const float* sp = (const float*)src;
    float d = have ? std::max(fabsf(sp[12] - lastP[0]), std::max(fabsf(sp[13] - lastP[1]), fabsf(sp[14] - lastP[2]))) : 0.f;
    if (d > 20.f && logged < 200) { logged++; Log("CAMJUMP frame %u eye %d view %p source %p stereo mode %d: source camera %.2f %.2f %.2f, last %.2f %.2f %.2f, source saved %d", g_gameFrameNo.load(), t_eye, view, src, PtrOk((uint8_t*)view + 0x19F8, 4) ? *(int*)((uint8_t*)view + 0x19F8) : -1, sp[12], sp[13], sp[14], lastP[0], lastP[1], lastP[2], (int)g_srcWideSaved); }
    lastP[0] = sp[12]; lastP[1] = sp[13]; lastP[2] = sp[14]; have = true;
  }
  if (t_eye == 0 && g_srcCamSaved) { if (PtrOk(g_srcCamPtr, 64)) memcpy(g_srcCamPtr, g_srcCamSave, 64); g_srcCamSaved = false; }
  if (g_srcWideSaved) {
    if (PtrOk(g_srcWidePtr, 0x520)) {
      g_srcRestores++;
      if (g_srcWide.load() & 16) {
        // Build 62: the game thread writes its new camera into this record between two eye setups. Putting the whole
        // saved record back threw that away, so the saved "game camera" never moved again: in Rebuilt and Own Stereo
        // the view stopped following Rayman (builds 54 to 61). Now only the words that still hold the mod's own write
        // go back to the saved value; whatever the game wrote since stays.
        bool gameWrote = false;
        for (int part = 0; part < 2; part++) {
          uint32_t* cur = (uint32_t*)(g_srcWidePtr + part * 0x400); const uint32_t* mine = (const uint32_t*)(g_srcWideWrote + part * 0x400), *sv = (const uint32_t*)(g_srcWideSave + part * 0x400);
          for (int i = 0; i < 0x120 / 4; i++) { if (cur[i] == mine[i]) cur[i] = sv[i]; else if (i < 16) gameWrote = true; }
        }
        if (gameWrote) g_srcGameWrote++; else g_srcKept++;
      } else { memcpy(g_srcWidePtr, g_srcWideSave, 0x120); memcpy(g_srcWidePtr + 0x400, g_srcWideSave + 0x400, 0x120); }
      *(uint32_t*)(g_srcWidePtr + 0xE0) = 1; *(uint32_t*)(g_srcWidePtr + 0x3F4) = 1;
    }
    g_srcWideSaved = false;
  }
  // lab srcwide bits: 1 on, 2 also the derived record (+0x400) in place, 4 write before the engine's eye 0 setup (else after), 8 never put back,
  // 16 put back only the words the game has not written since (default; without it the camera freezes, builds 54 to 61)
  auto srcWrite = [&]() { int sw = g_srcWide.load(); uint8_t* sp = (uint8_t*)src;
    if (!(sw & 8)) { memcpy(g_srcWideSave, sp, 0x120); memcpy(g_srcWideSave + 0x400, sp + 0x400, 0x120); g_srcWidePtr = sp; g_srcWideSaved = true; }
    bool bh = g_srcFlag.load() != 0; HeadCamInto(sp, bh); if (sw & 2) HeadCamInto(sp + 0x400, bh); *(uint32_t*)(sp + 0x3F4) = 1; g_srcWideN++;
    memcpy(g_srcWideWrote, sp, 0x120); memcpy(g_srcWideWrote + 0x400, sp + 0x400, 0x120); };
  t_sideView = false;
  if (t_eye == 0 && g_vrOn && AltMode()) { bool side = SideViewNote(view); if (side && g_sideView.load()) { t_sideView = true; g_sideSkips++; } }
  bool srcOn = t_eye == 0 && !t_sideView && (g_srcWide.load() & 1) && g_vrOn && g_camOverride == 1 && AltMode() && PtrOk((uint8_t*)src, 0x520);
  if (srcOn && (g_srcWide.load() & 4)) { srcWrite(); if (g_srcWideSaved) t_baseCam = (const float*)g_srcWideSave; }
  void* r = g_origEyeSetup(view, out, src, eye);
  t_baseCam = nullptr;
  if (srcOn && !(g_srcWide.load() & 4)) srcWrite();
  if (t_eye == 2 && g_srcCam.load() && g_vrOn && g_camOverride == 1 && !AltMode() && PtrOk((uint8_t*)src, 64)) {
    float* d = (float*)src; float c[16];
    for (int i = 0; i < 16; i++) c[i] = 0.5f * (g_lastOut[0][i] + g_lastOut[1][i]);
    for (int a = 0; a < 3; a++) { float* r3 = c + 4 * a; float n = sqrtf(r3[0] * r3[0] + r3[1] * r3[1] + r3[2] * r3[2]); if (n > 1e-4f) for (int k = 0; k < 3; k++) r3[k] /= n; }
    memcpy(g_srcCamSave, d, 64); g_srcCamPtr = (uint8_t*)src; g_srcCamSaved = true;
    for (int i = 0; i < 15; i++) if (i != 3 && i != 7 && i != 11) d[i] = c[i];
    if (g_srcCam.load() == 2) for (int i = 12; i < 15; i++) d[i] = g_srcCamSave[i];  // rotation only
    if ((g_srcCamWrites++ % 2000) == 0) Log("SRCCAM write %u: fwd %.3f %.3f %.3f (game %.3f %.3f %.3f)", g_srcCamWrites.load(), -c[8], -c[9], -c[10], -g_srcCamSave[8], -g_srcCamSave[9], -g_srcCamSave[10]);
  }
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
  if (eye == 1) { uint32_t q = g_camSeq.load() - (uint32_t)g_pairLag.load();
    if ((AltMode() == 5 || AltMode() == 2) && GetTickCount64() - g_twinSeenTick.load() < 500) {  // the camera this picture was really drawn with
      uint32_t nq = g_twinSeenSeq.load(); bool ok = false; uint32_t fq = TagTake(nq, &ok);
      { std::lock_guard<std::mutex> tl(g_twinCamLock); uint32_t pic = (g_tagFifoOn.load() && ok) ? fq : nq; if (q != pic) g_tagCamAhead++; else g_tagCamSame++; }
      if (AltMode() == 5 || g_tagRb.load()) q = (g_tagFifoOn.load() && ok) ? fq : nq;
      if (g_tagLog > 0) { g_tagLog--; Log("TAG present: newest %u (eye %d) oldest %u (eye %d) camSeq %u -> %u", nq, g_pairRing[nq & 15].eye, fq, g_pairRing[fq & 15].eye, g_camSeq.load(), q); }
    }
    g_copySeq = q; std::lock_guard<std::mutex> pl(g_pairLock); pe = g_pairRing[q & 15].eye; }
  if (g_orderLog > 0) Log("ORDER eye copy %d recorded, game frame %u, thread %u, pair eye %d", eye, g_gameFrameNo.load(), GetCurrentThreadId(), pe);
  return pe;
}
static void SubmitEyes(void* l, void* r) {
  if (g_orderLog > 0) { g_orderLog--; Log("ORDER submit, game frame %u, thread %u, pair %u of %u", g_gameFrameNo.load(), GetCurrentThreadId(), g_copySeq.load(), g_camSeq.load()); }
  if (g_pairMode) {
    DrawnPair d; { std::lock_guard<std::mutex> pl(g_pairLock); d = g_pairRing[g_copySeq.load() & 15]; }
    // Alternate eye: the eye not drawn this tick keeps the picture and the pose it was last drawn with.
    static float heldPose[2][7], heldTan[2][4]; static bool held[2];
    int de = d.twin ? 0 : d.eye;  // Own Stereo: the pair's entry (frame B) carries both eyes' poses, from one head pose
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
#ifndef RRVR_RELEASE
  { // Lab only: vrlab_xrjson.txt holds a runtime json path for this process (an empty or missing file = no runtime), to test
    // the no-headset start (release list item 9) without changing the PC's OpenXR setting.
    FILE* f = fopen((g_gameDir + "/vrlab_xrjson.txt").c_str(), "rb");
    if (f) { char b[MAX_PATH] = {}; size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); while (n && (b[n-1] == '\r' || b[n-1] == '\n' || b[n-1] == ' ')) b[--n] = 0;
      const char* j = n ? b : "C:/VRLab/no_such_runtime.json";
      SetEnvironmentVariableA("XR_RUNTIME_JSON", j); Log("VR lab switch vrlab_xrjson.txt: XR_RUNTIME_JSON = %s", j); } }
#endif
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
  if (c == "hudeye") { extern std::atomic<int> g_hudAnyEye; g_hudAnyEye = atoi(arg); Log("CMD HUD panel from the drawn eye in one eye a tick: %d", atoi(arg)); return; }
  if (c == "rbtest") { g_rbTest = std::max(0, std::min(kRbTestN - 1, atoi(arg))); RbTestApply(); return; }  // build 97 test: same as the menu row
  // Build 42: outside the chain below (the compiler limits how deep an if/else chain may nest).
  if (c == "ovmask") { g_ovMask = atoi(arg); Log("CMD eye record override mask %d (1 transform 2 fov 4 aspect 8 offset 16 position only 32 rotation only; 15 normal)", g_ovMask.load()); return; }
  if (c == "sp") {   // lab: sp <eye|-1> <hex off> <count> [f|i|x]: values at the frame slot (eye -1) or at the eye block
    int e = -1, n = 16; char os[32] = {}, ts[8] = "f"; sscanf(line.c_str(), "%*s %d %31s %d %7s", &e, os, &n, ts);
    uint8_t* sl = g_lastSlot.load(); uint64_t off = strtoull(os, nullptr, 16); if (n > 64) n = 64;
    uint8_t* p0 = sl ? sl + (e >= 0 ? 0x35590 + (int64_t)e * 0x7570 : 0) + off : nullptr;
    if (!p0 || !PtrOk(p0, n * 4)) { Log("SP no slot or bad range"); return; }
    std::string o; char b[48];
    for (int i = 0; i < n; i++) { if (ts[0] == 'f') snprintf(b, sizeof b, " %.5g", *(float*)(p0 + i * 4)); else if (ts[0] == 'i') snprintf(b, sizeof b, " %d", *(int*)(p0 + i * 4)); else snprintf(b, sizeof b, " %08x", *(uint32_t*)(p0 + i * 4)); o += b; }
    Log("SP eye %d +%llX n %d:%s", e, (unsigned long long)off, n, o.c_str());
    return;
  }
  if (c == "stageaspect") { g_stageAspect = (float)atof(arg); Log("CMD stage window aspect %.3f (0 = the game's record)", g_stageAspect.load()); return; }
  if (c == "smallquad") { void XrSetSmallQuad(int); XrSetSmallQuad(atoi(arg)); return; }
  if (c == "popout") { g_popOut = (float)atof(arg); Log("CMD Pop-out %.2f", g_popOut.load()); return; }
  if (c == "uiseq") {  // build 64 lab: uiseq <n> [name]: the UI panel copy on n grabs in a row (each as soon as the last is written), for prompt flicker
    static std::string s_base; static int s_n; int n = 24; char nm[64] = "uiseq"; sscanf(line.c_str(), "%*s %d %63s", &n, nm); s_n = n; s_base = SnapDir() + "/" + nm;
    CreateThread(nullptr, 0, [](void*) -> DWORD { for (int i = 0; i < s_n; i++) { char b[400]; snprintf(b, sizeof b, "%s_%03d.bmp", s_base.c_str(), i); std::string p = b; std::wstring w(p.begin(), p.end());
      CaptureGrabUi(w.c_str()); for (int k = 0; k < 100 && GetFileAttributesW(w.c_str()) == INVALID_FILE_ATTRIBUTES; k++) Sleep(2); }
      Log("CMD uiseq %d grabs written (%s_*.bmp)", s_n, s_base.c_str()); return 0; }, nullptr, 0, nullptr);  return; }
  if (c == "stageoffy") { g_stageOffK = (float)atof(arg); Log("CMD stage letterbox centre shift factor %.3f", g_stageOffK.load()); return; }
  if (c == "uinudge") { extern void XrSetUiNudge(float); XrSetUiNudge((float)atof(arg)); return; }  // build 77
  if (c == "xrsequi") { extern void XrSeqUi(int); XrSeqUi(atoi(arg)); Log("CMD xrseq takes the UI panel %d", atoi(arg)); return; }
  if (c == "stageunsnap") { g_stageUnsnap = atoi(arg); Log("CMD Screen depth camera snap smoothing %d", g_stageUnsnap.load()); return; }
  if (c == "stagevfix") { g_stageVFix = atoi(arg); Log("CMD stage up/down fix %d", g_stageVFix.load()); return; }
  if (c == "stagelog") { g_stageLog = atoi(arg); return; }
  if (c == "aspfix") { g_aspFix = atoi(arg); Log("CMD screen forces 16:9 %d", g_aspFix.load()); return; }
  if (c == "aspsim") { g_aspSim = atoi(arg); return; }
  if (c == "videopanel") { g_videoPanelOn = atoi(arg); Log("CMD video panel %d", g_videoPanelOn.load()); return; }
  if (c == "videoscale") { extern void XrSetVideoScale(float); XrSetVideoScale((float)atof(arg)); return; }
  if (c == "scrlog") { g_scrLogOn = atoi(arg); Log("CMD scrlog %d", g_scrLogOn.load()); return; }
  if (c == "stageflag") { g_stageFlag = atoi(arg); Log("CMD stage aspect-by-hand byte %d (0 leave, 1 set, 2 clear)", g_stageFlag.load()); return; }
  if (c == "voidgreen") { extern void XrSetVoidGreen(int); XrSetVoidGreen(atoi(arg)); return; }
  if (c == "stageletter") { g_stageLetter = atoi(arg); Log("CMD 16:9 letterbox on the depth screen %d", g_stageLetter.load()); return; }
  if (c == "altsus") { g_altSuspendOn = atoi(arg); Log("CMD stereo choice suspended on the screen %d", g_altSuspendOn.load()); return; }
  if (c == "stagesym") { g_stageSym = atoi(arg); Log("CMD stage eyes with equal halves and quad crop %d", g_stageSym.load()); return; }
  if (c == "planeauto") { g_planeAuto = (float)atof(arg); Log("CMD stage auto plane distance %.2f (0 = where the view meets world z 0)", g_planeAuto.load()); return; }
  if (c == "screen3d") { g_screen3d = atoi(arg); Log("CMD screen with depth %d", (int)g_screen3d); return; }  // build 56: outside the chain
  if (c == "uiprobe") { void UiProbeLog(int); UiProbeLog(arg[0] ? atoi(arg) : 1); return; }
  if (c == "uidepth") { void UiDepthFix(int, float); int on = 1; float v = 0; sscanf(line.c_str(), "%*s %d %f", &on, &v); UiDepthFix(on, v); return; }
  if (c == "promptmask") { void PromptFixMask(int); PromptFixMask((int)strtol(arg, nullptr, 0)); return; }
  if (c == "promptscreen") { void PromptFixScreenMask(int); PromptFixScreenMask((int)strtol(arg, nullptr, 0)); return; }
  if (c == "promptfix") { void PromptFixSet(int); PromptFixSet(atoi(arg)); return; }
  if (c == "hudsess") { void HudSessLog(int); HudSessLog(arg[0] ? atoi(arg) : 6); return; }
  if (c == "uitex") { void UiTex(int); UiTex(atoi(arg)); return; }
  if (c == "uiswapc") { void UiSwapClass(unsigned, unsigned, int, float); unsigned w = 0, h = 0; int f = 0; float v = 0; sscanf(line.c_str(), "%*s %u %u %d %f", &w, &h, &f, &v); UiSwapClass(w, h, f, v); return; }
  if (c == "uiswap") { void UiSwap(unsigned long long, float); unsigned long long r = 0; float v = 0; sscanf(line.c_str(), "%*s %llx %f", &r, &v); UiSwap(r, v); return; }
  if (c == "uiskip") { void UiProbeSkip(int, int); int dd = 0, nn = -1; sscanf(line.c_str(), "%*s %d %d", &dd, &nn); UiProbeSkip(dd, nn); return; }
  if (c == "szfix") { g_szFix = atoi(arg); Log("CMD shadow zones second-eye list fix %d | calls %u, second-view swaps %u", g_szFix.load(), g_szCalls.exchange(0), g_szPre.exchange(0)); return; }
  if (c == "lightz") { g_lightZ = atoi(arg); g_lightZLog = 6; Log("CMD light depth camera %d (bits: 1 depth range camera, 2 depth plane, 4 slot view data; 0 off); calls so far %u", g_lightZ.load(), g_lightZN.exchange(0)); return; }
  if (c == "rects") {   // lab: the frame slot's per-eye rects (render rect +0x284, second rect +0xD34) and light tile fields
    uint8_t* sl = g_lastSlot.load();
    if (!sl || !PtrOk(sl + 0x35590 + 2 * 0x7570 + 0x6000, 8)) Log("RECTS no slot yet");
    else for (int e = 0; e < 3; e++) { uint8_t* b = sl + 0x35590 + (int64_t)e * 0x7570; const int* a = (const int*)(b + 0x264); const int* d = (const int*)(b + 0xD14); const float* f = (const float*)(b + 0x5F50);
      Log("RECTS slot %p eye %d cur %d | +264: %d %d %d %d | %d %d %d %d | %d %d %d %d | +D14: %d %d %d %d | %d %d %d %d | %d %d %d %d | +5F50 %.1f %.1f %.1f | fov %.4f asp %.4f off %.4f %.4f flags %02x %02x %02x %02x",
          sl, e, *(int*)(sl + 0x4B5E0), a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11], d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], d[8], d[9], d[10], d[11], f[0], f[1], f[2],
          *(float*)(b + 0x20 + 0x100), *(float*)(b + 0x20 + 0x104), *(float*)(b + 0x20 + 0x108), *(float*)(b + 0x20 + 0x10C), b[0x20 + 0x11C], b[0x20 + 0x11D], b[0x20 + 0x11E], b[0x20 + 0x11F]); }
    return;
  }
  if (c == "srccam") { g_srcCam = atoi(arg); Log("CMD source camera = headset centre after eye setup: %d (1 full, 2 rotation only), writes %u", atoi(arg), g_srcCamWrites.load()); return; }
  if (c == "cull2") { g_cull2 = atoi(arg); Log("CMD main-view culling copy %d (0 off, 1 unchanged copy, 2 widened, 3 widened and turned with the head: %u so far) | calls %u widened %u, control planes same %u differ %u", atoi(arg), g_frustHead.load(), g_frustCalls.load(), g_frustWide.load(), g_frustSame.load(), g_frustDiff.load()); return; }
  if (c == "eyestrict") { CaptureEyeStrict(atoi(arg)); return; }
  if (c == "monooffy") { g_monoOffY = atoi(arg); Log("CMD mono up/down offset kept %d", g_monoOffY.load()); return; }
  if (c == "cullfit") { g_cullFit = atoi(arg); Log("CMD shadow cascade fit view %d (0 off, 1 unchanged copy, 2 headset) | calls %u widened %u", atoi(arg), g_fitCalls.load(), g_fitWide.load()); return; }
  if (c == "cullshadow") { g_cullShadow = atoi(arg); Log("CMD shadow slice corners widened %d (so far %u)", atoi(arg), g_shadowWide.load()); return; }
  if (c == "occl") { g_occl = atoi(arg); Log("CMD occlusion gate %d (0 = answers off) | calls %u, engine said on %u", atoi(arg), g_occlCalls.load(), g_occlOn.load()); return; }
  if (c == "keepfov") { g_keepFov = atoi(arg); Log("CMD keep the game's view angle: %d (1 in the culling entry's detail level, 2 in headset centre camera writes)", atoi(arg)); return; }
  if (c == "headlog") { g_headLog = atoi(arg); return; }
  if (c == "slotcam") { g_slotCam = atoi(arg); Log("CMD frame slot's own camera = headset centre: %d (1 record, 2 derived, 4 dirty; writes %u)", atoi(arg), g_slotCamN.load()); return; }
  if (c == "viewcam") { g_viewCam = atoi(arg); Log("CMD view's own camera copy = headset centre: %d (writes %u)", atoi(arg), g_viewCamN.load()); return; }
  if (c == "srcflag") { g_srcFlag = atoi(arg); Log("CMD mono source camera written with the aspect-by-hand byte: %d", atoi(arg)); return; }
  if (c == "uiwatch") { HudWatchSize(atoi(arg)); return; }
  if (c == "uieye") { g_uiEyeSrc = atoi(arg); Log("CMD UI drawer eye from: %d (0 call parity, 1 the view's eye when it reads 1 or 2, 2 first call of each frame is the left eye)", atoi(arg)); return; }
  if (c == "sideview") { g_sideView = atoi(arg); Log("CMD leave side mono views alone in Rebuilt / Own: %d", atoi(arg)); return; }
  if (c == "followlog") { g_followLog = atoi(arg); Log("CMD follow log %d lines", atoi(arg)); return; }
  if (c == "srcwide") { g_srcWide = atoi(arg); Log("CMD mono source camera = headset centre after eye setup: %d (writes %u)", atoi(arg), g_srcWideN.load()); return; }
  if (c == "toldlog") { g_toldLog = arg[0] ? atoi(arg) : 2; return; }
  if (c == "cullmargin") { float v = (float)atof(arg); if (v >= 1.f && v < 3.f) g_cullMargin = v; Log("CMD culling margin %.2f", g_cullMargin.load()); return; }
  if (c == "cullprobe") { g_cullProbe = atoi(arg); Log("CMD culling probe: log the next %d frustum calls", atoi(arg)); return; }
  if (c == "cullhunt") { g_cullHunt = atoi(arg); Log("CMD culling hunt in other layouts %d", atoi(arg)); return; }
  if (c == "cullforget") { for (auto& e : g_cullFails) e.n = 0; Log("CMD culling: failed value sets forgotten"); return; }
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
    std::lock_guard<std::mutex> l(g_menuMu);
    int t = -1, r = 0; char nm[64] = {}; sscanf(line.c_str(), "%*s %63s %d %d", nm, &t, &r);  // optional tab and row (README shots)
    if (t >= 0 && t < (int)g_tabs.size()) { g_tab = t; g_row = (r >= 0 && r < (int)g_tabs[t].rows.size()) ? r : 0; }
    MenuDraw();
    std::string p = SnapDir() + "/" + (nm[0] ? std::string(nm) : std::string("menu")) + ".bmp";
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
  else if (c == "tagfifo") { g_tagFifoOn = atoi(arg); TagReset(); Log("CMD picture tag from the oldest queued camera: %d", g_tagFifoOn.load()); }
  else if (c == "tagheal") { g_tagHealOn = atoi(arg); Log("CMD drop stale queued cameras: %d", g_tagHealOn.load()); }
  else if (c == "tagrb") { g_tagRb = atoi(arg); TagReset(); Log("CMD Rebuilt Stereo picture tag from Streamline's camera: %d", g_tagRb.load()); }
  else if (c == "taglog") { g_tagLog = atoi(arg); }
  else if (c == "blendrot") { RotBlendInstall(); g_blendRot = atoi(arg); Log("CMD blendrot %d (blended %llu, snapped %llu, still %llu so far)", atoi(arg), g_rotBlended.load(), g_rotSnapped.load(), g_rotStill.load()); }
  else if (c == "monoq") { extern void CaptureMonoQueue(int); CaptureMonoQueue(atoi(arg)); }
  else if (c == "rbdiag") { extern std::atomic<int> g_rbDiag; g_rbDiag = atoi(arg) > 0 ? atoi(arg) : 4; }
  else if (c == "pair") { int a1 = 1, b1 = 0; sscanf(line.c_str(), "%*s %d %d", &a1, &b1); g_pairMode = a1; g_pairLag = b1; Log("CMD pose pairing %d, lag %d", a1, b1); }
  else if (c == "hud3d") { g_hud3d = atoi(arg); Log("CMD HUD in the 3D world %s", g_hud3d ? "shown" : "hidden"); }
  else if (c == "camtrace") { g_camTrace = atoi(arg); }
  else if (c == "monovfix") { int n = 1; float a = 0; sscanf(arg, "%d %f", &n, &a); g_monoVFix = n; g_monoAspect = a; Log("CMD mono up/down view fix %d (0 off, 1 picture-shape view as build 24, 2 headset up/down view by record aspect) aspect %.4f (0 = eye picture shape)", n, a); }
  else if (c == "blackvoid") { extern void XrSetBlackVoid(int); XrSetBlackVoid(atoi(arg)); }
  else if (c == "headsway") { float a = 0, h = 0.5f, sl = 0; sscanf(line.c_str(), "%*s %f %f %f", &a, &h, &sl); extern void XrHeadSway(float, float, float); XrHeadSway(a, h, sl); }
  else if (c == "xrseq") { int n = 48, x = 1700, y = 1500, w = 800, h = 500; char nm[64] = "xrseq"; sscanf(line.c_str(), "%*s %d %d %d %d %d %63s", &n, &x, &y, &w, &h, nm);
    extern void XrSeqArm(int, int, int, int, int, const char*); std::string p = SnapDir() + "/" + nm; XrSeqArm(n, x, y, w, h, p.c_str()); }
  else if (c == "tracklog") { XrTrackLog(atoi(arg) > 0 ? atoi(arg) : 144); }
  else if (c == "blendall") { BlendHookInstall(); g_blendAll = atoi(arg); g_blendLog = 8; Log("CMD blendall %d (extra blended so far %llu over %llu frames)", atoi(arg), g_blendExtra.load(), g_blendFrames.load()); }
  else if (c == "blendlog") { BlendHookInstall(); g_blendLog = atoi(arg); }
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
  else if (c == "srcfov") { float v = 0; int md = 3; sscanf(arg, "%f %d", &v, &md); g_srcFov = v; g_srcFovMode = md; Log("CMD game camera fov written before view setup: %.4f (0 off), where %d (1 out, 2 src, 3 both)", v, md); }
  else if (c == "unsnaplog") { g_unsnapLog = atoi(arg) > 0 ? atoi(arg) : 60; }
  else if (c == "jitfix") { g_jitFix = atoi(arg); Log("CMD jitter per eye %d (0 off, 1 on, 2 control) | phases %d | force now %d | writes %u", g_jitFix.load(), SlJitterPhases(), g_jitForce ? *g_jitForce : -99, g_jitWrites.exchange(0)); }
  else if (c == "altorder") { extern std::atomic<int> g_altOrder; g_altOrder = atoi(arg); Log("CMD eye order %s", g_altOrder.load() ? "L R R L" : "L R L R"); }
  else if (c == "unsnapk") { float k = 0, a = 0; if (sscanf(arg, "%f %f", &k, &a) == 2) { g_unsnapK = k; g_unsnapA = a; } Log("CMD unsnap pull %.3f speed blend %.3f", (float)g_unsnapK, (float)g_unsnapA); }
  else if (c == "unsnap") { g_unsnap = (float)atof(arg); Log("CMD camera pixel snap smoothing within %.4f units (0 off) | frames %u resets %u largest correction %.4f", (float)g_unsnap, g_unsnapN.exchange(0), g_unsnapReset.exchange(0), g_unsnapMax.exchange(0)); }
  else if (c == "farstep") { float v = (float)atof(arg); g_farStepSq = v * v; Log("CMD far steps blended up to %.2f units per tick (0.316 = the game's own; so far blended %u, snapped %u)", v, g_farBlended.load(), g_farSnapped.load()); }
  else if (c == "cullwide") { g_cullWide = atoi(arg); Log("CMD mono culling widen %d (writes %u, failed checks %u, candidate %d of %d proven %d)", atoi(arg), g_cullWrites.load(), g_cullBad.load(), g_cullCandK.load(), g_cullCandN.load(), g_cullProven.load()); }
  else if (c == "vdall") { g_vdAll = atoi(arg) > 0 ? atoi(arg) : 20; Log("CMD log every view-data call"); }
  else if (c == "slmat") { SlMatLog(atoi(arg) > 0 ? atoi(arg) : 40); Log("CMD log Streamline camera matrices"); }
  else if (c == "sllog") { SlDetail(atoi(arg) > 0 ? atoi(arg) : 12); Log("CMD log the next Streamline calls"); }
  else if (c == "freeaspect") { g_freeAspect = atoi(arg); Log("CMD free aspect %d", (int)g_freeAspect); }
  else if (c == "alteye") { AltSet(atoi(arg)); }
  else if (c == "twindlss") { g_twinDlss = atoi(arg); Log("CMD Own Stereo DLSS history: %s", atoi(arg) ? "per eye (own viewport each, motion vector fix)" : "shared (as the game's mono)"); }
  else if (c == "twinsame") { g_twinSame = atoi(arg); Log("CMD Own Stereo control: frame B drawn with %s", atoi(arg) ? "frame A's eye camera (pictures should match)" : "the right eye's camera"); }
  else if (c == "twinraw") { g_twinRaw = atoi(arg); Log("CMD Own Stereo: engine frame time on frame B %s", atoi(arg) ? "0" : "left as measured"); }
  else if (c == "twinlog") { g_twinLog = atoi(arg) > 0 ? atoi(arg) : 8; }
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
#ifdef RRVR_RELEASE
  return 0;  // player build: the lab command file is never read
#endif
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
  { MODULEINFO mi0{}; GetModuleInformation(GetCurrentProcess(), (HMODULE)g_base, &mi0, sizeof mi0); g_imageSize = mi0.SizeOfImage; g_ver = DetectGameVer(); if (g_v2off & 1) g_dlssEyes = 0; }
#ifndef RRVR_RELEASE
  PerfEarly();        // lab only: forced engine options (vrlab_opts.txt), must be in place before the engine reads them
  PerfMarkersInit();  // lab only: engine GPU markers for PIX (vrlab_pix.txt)
  // Lab only (RigB): PIX's GPU capture layer must be in the process before the game makes its D3D12 device.
  // On when the game folder holds vrlab_pix.txt (Rift Apart VR's method, its RE_NOTES "PIX on RigB").
  if (GetFileAttributesA((g_gameDir + "/vrlab_pix.txt").c_str()) != INVALID_FILE_ATTRIBUTES) {
    HMODULE pix = LoadLibraryW(L"C:/VRLab/bin/pix/Microsoft PIX/2603.25/WinPixGpuCapturer.dll");
    Log("PIX capturer %s", pix ? "loaded" : "not loaded");
  }
#endif
  QueryPerformanceFrequency(&g_qpf);
  MODULEINFO mi{}; GetModuleInformation(GetCurrentProcess(), (HMODULE)g_base, &mi, sizeof mi);
  g_imageSize = mi.SizeOfImage;
  Log("VERSION image size 0x%zX: %s", g_imageSize, g_ver == 0 ? "buildid 26720422 (addresses as in HOOK_MAP)" : g_ver == 1 ? "buildid 26941194 (ported addresses, RE_NOTES 'Port to 26941194')" : g_ver == 2 ? "buildid 27387622 (ported addresses, RE_NOTES 'Port to 27387622')" : "UNKNOWN: fixed-address features off");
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
  { Sig sJit{"JITTER_INDEX_STEP", "8B B6 84 5B 00 00 49 83 FF 01 83 D6 00 8B 05 ?? ?? ?? ?? 85 C0 0F 49 F0 3B 74 24 38 72 02 31 F6", 0x40853BE};
    uint8_t* pJ = FindOnce(sJit);
    if (pJ) { g_jitForce = (int32_t*)RipTarget(pJ + 15, pJ + 19); Log("GLOBAL force jitter index exe+%X (HOOK_MAP 8482F70) now %d", (unsigned)((uint8_t*)g_jitForce - g_base), *g_jitForce); } }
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
  if (pTick && pLimit && pStereo && g_ver >= 0 && RV(0x87E70C0)) {  // unknown version: no fixed address (it would read the exe header as a pointer)
    g_fwSingleton = (uint8_t**)(g_base + RV(0x87E70C0));
    Log("GLOBAL framework singleton at static exe+%X (no signature yet; per-version address) now %p", RV(0x87E70C0), *g_fwSingleton);
  }
  {
    Sig sUv{"GCLIENT_UPDATEVIEW_CALL", "48 89 D9 48 89 FA 49 89 F0 E8 ?? ?? ?? ?? 48 89 F9 48 89 F2", 0x4392C40};
    Sig sAp{"VIEWPORT_ASPECT_APPLY", "56 57 53 48 83 EC 30 48 8B 41 40 48 8B B0 90 00 00 00 48 85 F6 0F 84 ?? ?? ?? ??", 0x45574C0};
    uint8_t* uv = FindOnce(sUv); uint8_t* ap = FindOnce(sAp);
    g_ctrlVtbl = g_ver >= 0 ? g_base + RV(0x6651B68) : nullptr;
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
    Sig sFr{"CULL_MAIN_FRUSTUM_CALL", "48 8D 83 10 04 00 00 4C 8B 03 48 89 44 24 20 4C 89 F1 89 F2 41 B9 06 00 00 00 E8 ?? ?? ?? ??", 0x40876EE};
    uint8_t* pF = FindOnce(sFr);
    if (pF && g_camSetFov && g_camSetAspect && g_camSetOffset) {
      void* o = nullptr; bool ok = PatchCallSite(pF + 26, (void*)&FrustHook, &o); g_origFrust = (FrustFn)o;
      Log("HOOK main-view culling frustum call at exe+%X %s (-> exe+%X)", (unsigned)(pF + 26 - g_base), ok ? "in place" : "FAILED", o ? (unsigned)((uint8_t*)o - g_base) : 0);
    } else Log("HOOK main-view culling frustum call NOT installed");
    Sig sOc{"OCCLUSION_GATE_CALL", "48 8D 93 40 02 00 00 E8 ?? ?? ?? ?? EB 02 31 C0 88 87 64 46 03 00", 0x4085997};
    uint8_t* pOc = FindOnce(sOc);
    if (pOc) { void* o = nullptr; bool ok = PatchCallSite(pOc + 7, (void*)&OcclHook, &o); g_origOccl = (OcclFn)o; Log("HOOK occlusion gate call at exe+%X %s (-> exe+%X)", (unsigned)(pOc + 7 - g_base), ok ? "in place" : "FAILED", o ? (unsigned)((uint8_t*)o - g_base) : 0); }
    else Log("HOOK occlusion gate call NOT installed");
    Sig sVc{"VIEW_OWN_COPY", "49 8B 57 10 49 8D 8F 40 02 00 00 E8 ?? ?? ?? ?? 31 C0 41 83 BF F8 19 00 00 00", 0x40845D9};
    uint8_t* pVc = FindOnce(sVc);
    if (pVc) { void* o = nullptr; bool ok = PatchCallSite(pVc + 11, (void*)&ViewCopyHook, &o); g_origViewCopy = (ViewCopyFn)o; Log("HOOK view own camera copy call at exe+%X %s (-> exe+%X)", (unsigned)(pVc + 11 - g_base), ok ? "in place" : "FAILED", o ? (unsigned)((uint8_t*)o - g_base) : 0); }
    else Log("HOOK view own camera copy call NOT installed");
    Sig sN{"SHADOW_SLICE_NEAR", "4C 8D 44 24 70 48 89 D9 C5 F8 28 CE E8 ?? ?? ?? ??", 0x408FBD1};
    Sig sF{"SHADOW_SLICE_FAR", "4C 8D 84 24 A0 00 00 00 48 89 D9 C5 F8 28 CF E8 ?? ?? ?? ??", 0x408FBE2};
    uint8_t* pN = FindOnce(sN); uint8_t* pFa = FindOnce(sF);
    if (pN && pFa && g_camSetFov) {
      void* o1 = nullptr; void* o2 = nullptr;
      bool a = PatchCallSite(pN + 12, (void*)&CornersNearHook, &o1); bool b = PatchCallSite(pFa + 15, (void*)&CornersFarHook, &o2);
      g_origCornersN = (CornersFn)o1; g_origCornersF = (CornersFn)o2;
      Log("HOOK shadow slice corner calls at exe+%X %s, exe+%X %s (-> exe+%X)", (unsigned)(pN + 12 - g_base), a ? "in place" : "FAILED", (unsigned)(pFa + 15 - g_base), b ? "in place" : "FAILED", o1 ? (unsigned)((uint8_t*)o1 - g_base) : 0);
    } else Log("HOOK shadow slice corner calls NOT installed");
    Sig sLq{"LIGHT_QUERY_CALL", "48 8B 54 24 68 48 8D 8C 24 40 01 00 00 41 B0 01 E8 ?? ?? ?? ??", 0x3A9D824};
    uint8_t* pLq = FindOnce(sLq);
    if (pLq) {
      void* o = nullptr; bool ok = PatchCallSite(pLq + 16, (void*)&LightQHook, &o); g_origLightQ = (LightQFn)o;
      Log("HOOK light list cull query call at exe+%X %s (-> exe+%X)", (unsigned)(pLq + 16 - g_base), ok ? "in place" : "FAILED", o ? (unsigned)((uint8_t*)o - g_base) : 0);
    } else Log("HOOK light list cull query call NOT installed");
    SzInstall();
    Sig sFit{"SHADOW_FIT_ARGS", "49 8D 87 88 12 00 00 49 8B 0F 48 8B 91 B8 01 00 00 C5 FA 11 44 24 30 48 8B 8C 24 98 00 00 00 89 4C 24 28 48 89 44 24 20 4C 8D 8C 24 F0 00 00 00 48 89 D9", 0x4087173};
    uint8_t* pFit = FindOnce(sFit);
    if (pFit && pFit[0x36] == 0xE8 && g_camSetFov && g_camSetAspect && g_camSetOffset) {
      void* o = nullptr; bool ok = PatchCallSite(pFit + 0x36, (void*)&FitHook, &o); g_origFit = (FitFn)o;
      Log("HOOK shadow cascade fit call at exe+%X %s (-> exe+%X)", (unsigned)(pFit + 0x36 - g_base), ok ? "in place" : "FAILED", o ? (unsigned)((uint8_t*)o - g_base) : 0);
    } else Log("HOOK shadow cascade fit call NOT installed");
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
    uint8_t* ru = (g_v2off & 2) ? nullptr : FindOnce(sRu);
    if (ru && ru - g_base == RV(0x40C1D86) && RipTarget(ru + 29, ru + 33) == g_base + RV(0x4072770)) { void* f = g_base + RV(0x40C1C90); MH_STATUS c1 = MH_CreateHook(f, (void*)&HookRenderUI, (void**)&g_origRenderUI); Log("HOOK RenderUI exe+40C1C90: %s %s", MH_StatusToString(c1), MH_StatusToString(MH_EnableHook(f))); }
    Sig sRl{"UI_RENDER_LATE_CALL", "F6 D3 4C 8B 8C 24 70 0A 00 00 4C 8D 84 24 78 0D 00 00 80 E3 01 88 5C 24 28 48 8B 84 24 90 00 00 00 48 89 44 24 20 48 8B 8C 24 88 00 00 00 48 89 FA", 0x3BC399A};
    uint8_t* rl = (g_v2off & 2) ? nullptr : FindOnce(sRl);
    if (rl && rl - g_base == RV(0x3BC399A) && RipTarget(rl + 0x32, rl + 0x36) == g_base + RV(0x3C21340)) { void* f = g_base + RV(0x3C21340); MH_STATUS c1 = MH_CreateHook(f, (void*)&HookRenderLate, (void**)&g_origRenderLate); Log("HOOK RenderLate exe+3C21340: %s %s", MH_StatusToString(c1), MH_StatusToString(MH_EnableHook(f))); }
    else Log("HOOK RenderLate not hooked (signature or call target moved)");
    uint8_t* u = (g_v2off & 2) ? nullptr : FindOnce(sUi); uint8_t* s = (g_v2off & 2) ? nullptr : FindOnce(sSb); uint8_t* w = (g_v2off & 2) ? nullptr : FindOnce(sWb);
    if (u && u - g_base == RV(0x3FB9216)) { void* f = u - 0xA6; MH_STATUS c1 = MH_CreateHook(f, (void*)&HookOnDrawUI, (void**)&g_origOnDrawUI); Log("HOOK menus/video drawer exe+%X: %s %s", (unsigned)((uint8_t*)f - g_base), MH_StatusToString(c1), MH_StatusToString(MH_EnableHook(f))); }
    if (s && s - g_base == RV(0xC76764)) { void* f = s - 0xD4; MH_STATUS c1 = MH_CreateHook(f, (void*)&HookSbDrawUI, (void**)&g_origSbDrawUI); Log("HOOK HUD drawer exe+%X: %s %s", (unsigned)((uint8_t*)f - g_base), MH_StatusToString(c1), MH_StatusToString(MH_EnableHook(f))); }
    if (w && w - g_base == RV(0x4130A36)) { void* f = g_base + RV(0x4130990); MH_STATUS c1 = MH_CreateHook(f, (void*)&HookWebm, (void**)&g_origWebm); Log("HOOK video frame upload exe+4130990: %s %s", MH_StatusToString(c1), MH_StatusToString(MH_EnableHook(f))); }
  }
#ifndef RRVR_RELEASE
  if (GetFileAttributesA((g_gameDir + "/vrlab_crashlog.txt").c_str()) != INVALID_FILE_ATTRIBUTES) { AddVectoredExceptionHandler(0, CrashVeh); Log("CRASHLOG armed (vrlab_crashlog.txt)"); }
#endif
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
  {  // build 45: keep the last two runs' logs (a hang run's log was lost when the game was started again)
    std::string lg = g_gameDir + "\\RaymanRetoldVR.log", p1 = g_gameDir + "\\RaymanRetoldVR_prev1.log", p2 = g_gameDir + "\\RaymanRetoldVR_prev2.log";
    MoveFileExA(p1.c_str(), p2.c_str(), MOVEFILE_REPLACE_EXISTING);
    MoveFileExA(lg.c_str(), p1.c_str(), MOVEFILE_REPLACE_EXISTING);
  }
  g_log = fopen((g_gameDir + "\\RaymanRetoldVR.log").c_str(), "w");
  LoadReal();
  Log("RaymanRetoldVR %s loaded as version.dll, real version.dll %s", kBuild, g_realVersion[0] ? "loaded" : "MISSING");
  // Chain-load another version.dll mod if the player has one (TECHNIQUES.md "Every proxy DLL chain-loads").
  HMODULE chain = LoadLibraryA((g_gameDir + "\\version_chain.dll").c_str());
  Log("CHAIN version_chain.dll %s", chain ? "loaded" : "not present");
  CreateThread(nullptr, 0, StartThread, nullptr, 0, nullptr);
  return TRUE;
}
