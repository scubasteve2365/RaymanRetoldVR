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
//       snap <name>    copy the game's back buffer at the next Present to C:\VRLab\evidence\RaymanRetoldVR\snaps\<name>.bmp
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
#include "capture.h"
#include "xr.h"

extern "C" uintptr_t g_realVersion[17] = {};
static const char* kVersionNames[] = {
#include "version_names.inc"
};

static const char* kBuild = "build 1 groundwork A (2026-12-03)";
static HMODULE g_self;
static uint8_t* g_base;
static size_t g_imageSize;
static std::string g_gameDir;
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
static std::atomic<int> g_stereoWrite{-1};
static std::atomic<int> g_eyeWriteOn{0};  static std::atomic<float> g_eyeWrite{0};
static std::atomic<int> g_scrWriteOn{0};  static std::atomic<float> g_scrWrite{0};
static std::atomic<int> g_stateReq{0};
static std::atomic<int> g_vrOn{0};
static std::atomic<float> g_fakeHz{0};  // lab: RigB's null headset runs at 144, so pace the game as if the headset ran at this rate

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

static uint64_t __fastcall FrameHook(void* appv, void* a2, void* a3, void* a4) {
  uint8_t* app = (uint8_t*)appv;
  LARGE_INTEGER now; QueryPerformanceCounter(&now);
  // Before the frame: the main loop reads the limit globals inside this call, so writes here apply this frame.
  if (g_fpsOverrideOn && g_limitMin && g_limitMax) { float v = g_fpsOverride; *g_limitMin = v; *g_limitMax = v; }
  // VR: the game's frame limit follows the headset's display rate (Steve, 2026-12-03), and the engine draws both eyes (mode 4).
  if (g_vrOn && g_limitMin && g_limitMax && !g_fpsOverrideOn) {
    float hz = g_fakeHz > 0 ? (float)g_fakeHz : (float)XrDisplayHz();
    if (hz > 0) { *g_limitMin = hz; *g_limitMax = hz; }
  }
  if (g_vrOn && g_stereoMode) *g_stereoMode = 4;
  if (g_focusSleepOff && app) app[0x64B] = 0;
  int sw = g_stereoWrite; if (sw >= 0 && g_stereoMode) *g_stereoMode = sw;
  if (g_eyeWriteOn && g_eyeDist) *g_eyeDist = g_eyeWrite;
  if (g_scrWriteOn && g_screenSize) *g_screenSize = g_scrWrite;
  ApplyPokes();

  uint64_t r = g_origFrame(appv, a2, a3, a4);

  g_totalFrames++;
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
    if (g_vrOn) {
      unsigned long long pairs = 0, missing = 0; CaptureEyeStats(&pairs, &missing);
      Log("EYESTAT pairs %llu frames without both eyes %llu (totals) | limit %.2f", pairs, missing, g_limitMin ? *g_limitMin : -1.f);
      XrStats();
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

// ---------------- VR start ----------------
static void SubmitEyes(void* l, void* r) { XrSubmit(l, r); }
static DWORD WINAPI VrStartThread(void*) {
  if (!CaptureReady()) { Log("VR capture not ready yet"); return 0; }
  std::wstring dir(g_gameDir.begin(), g_gameDir.end());
  if (!XrInit(dir.c_str())) { Log("VR OpenXR not available, flat game continues"); return 0; }
  g_vrOn = 1;
  CaptureEyes(true, SubmitEyes);
  int w = 0, h = 0, f = 0;
  for (int i = 0; i < 100 && !CaptureEyeInfo(&w, &h, &f); i++) Sleep(50);
  if (!w) { Log("VR no eye images seen in 5 s (is Stereo3D mode 4 drawing?)"); return 0; }
  bool ok = XrStartSession(CaptureGameDevice(), CaptureGameQueue(), w, h, f);
  Log("VR session %s, eyes %dx%d format %d", ok ? "started" : "FAILED", w, h, f);
  return 0;
}

// ---------------- commands ----------------
static void HandleCommand(const std::string& line) {
  char cmd[64] = {}, arg[64] = {};
  if (sscanf(line.c_str(), "%63s %63s", cmd, arg) < 1) return;
  std::string c = cmd, a = arg;
  if (c == "fps") {
    if (a == "off") { g_fpsOverrideOn = 0; Log("CMD fps override off"); }
    else { float v = (float)atof(arg); if (v <= 0) v = -1.f; g_fpsOverride = v; g_fpsOverrideOn = 1; Log("CMD fps limit globals -> %.2f every frame", v); }
  } else if (c == "focussleep") { g_focusSleepOff = atoi(arg) == 0; Log("CMD focus sleep flag cleared every frame: %d", (int)g_focusSleepOff); }
  else if (c == "stereo") { g_stereoWrite = atoi(arg); Log("CMD Stereo3D global -> %d every frame", atoi(arg)); }
  else if (c == "eyedist") { g_eyeWrite = (float)atof(arg); g_eyeWriteOn = 1; Log("CMD eye distance -> %.4f every frame", (float)atof(arg)); }
  else if (c == "screensize") { g_scrWrite = (float)atof(arg); g_scrWriteOn = 1; Log("CMD screen size -> %.4f every frame", (float)atof(arg)); }
  else if (c == "state") { g_stateReq = 1; }
  else if (c == "vr") {
    if (a == "off") { g_vrOn = 0; CaptureEyes(false, nullptr); if (g_stereoMode) *g_stereoMode = 0; Log("CMD vr off (session stays open)"); }
    else CreateThread(nullptr, 0, VrStartThread, nullptr, 0, nullptr);
  }
  else if (c == "fakehz") { g_fakeHz = (float)atof(arg); Log("CMD fake headset rate %.1f (0 = the runtime's)", (float)g_fakeHz); }
  else if (c == "screen") { float dd = 2.5f, ww = 3.2f; sscanf(line.c_str(), "%*s %f %f", &dd, &ww); XrSetScreen(dd, ww); Log("CMD screen %.2f m away, %.2f m wide", dd, ww); }
  else if (c == "recenter") { XrRecenter(); Log("CMD recenter"); }
  else if (c == "snap") {
    std::string dir = "C:/VRLab/evidence/RaymanRetoldVR/snaps";
    CreateDirectoryA("C:/VRLab/evidence/RaymanRetoldVR", nullptr); CreateDirectoryA(dir.c_str(), nullptr);
    std::string path = dir + "\\" + (a.empty() ? std::string("snap") : a) + ".bmp";
    std::wstring w(path.begin(), path.end());
    if (!CaptureReady()) Log("CMD snap: capture not ready yet");
    else { CaptureSnap(w.c_str()); Log("CMD snap -> %s", path.c_str()); }
  }
  else if (c == "trace") { CaptureTrace(atoi(arg) > 0 ? atoi(arg) : 1); Log("CMD trace copies for %d frames", atoi(arg) > 0 ? atoi(arg) : 1); }
  else if (c == "grabeyes") {
    std::string path = std::string("C:/VRLab/evidence/RaymanRetoldVR/snaps/") + (a.empty() ? std::string("eyes") : a);
    std::wstring w(path.begin(), path.end());
    CaptureGrabEyes(w.c_str()); Log("CMD grab both eyes of the next frame -> %s_0/_1.bmp", path.c_str());
  }
  else if (c == "grabcopy") {
    char ns[64] = {}; int k = 0;
    sscanf(line.c_str(), "%*s %d %63s", &k, ns);
    std::string path = std::string("C:/VRLab/evidence/RaymanRetoldVR/snaps/") + (ns[0] ? ns : "grab") + ".bmp";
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
  QueryPerformanceFrequency(&g_qpf);
  MODULEINFO mi{}; GetModuleInformation(GetCurrentProcess(), (HMODULE)g_base, &mi, sizeof mi);
  g_imageSize = mi.SizeOfImage;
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
    g_fwSingleton = (uint8_t**)(g_base + 0x87E70C0);
    Log("GLOBAL framework singleton at static exe+87E70C0 (no signature yet; trusted only because the signatures above sit at their HOOK_MAP addresses) now %p", *g_fwSingleton);
  }
  uint8_t* pFrame = FindOnce(sFrame);
  if (pFrame) {
    void* old = nullptr;
    bool ok = PatchCallSite(pFrame + 3, (void*)&FrameHook, &old);
    g_origFrame = (FrameFn)old;
    Log("HOOK frame call at exe+%X -> frame function exe+%X: %s", (unsigned)(pFrame + 3 - g_base),
        old ? (unsigned)((uint8_t*)old - g_base) : 0, ok ? "in place" : "FAILED");
  } else Log("HOOK frame call NOT FOUND: no tick log this run");
  CaptureStart();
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
