// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
// Basic mod menu (Phase 1, build 1). Included by main.cpp after the stage globals.
// Layout and input follow RiftApartVR's GDI menu (same author, MIT): drawn on the CPU with GDI, shown on its own
// OpenXR quad on top of everything, fixed in the room where it opens.
//
// Controls: hold both sticks 0.5 s, or Insert, opens and closes. D-pad or left stick up/down picks a row,
// left/right changes it, A selects, B closes, LB/RB or LT/RT change tab. Keyboard: arrows, Enter, Esc,
// Page Up/Down. While it is open the game sees an idle pad and no keys.

void PerfRowWant(int i, double v); void PerfPresetWant(int p);
static const int kPostV[] = {0, 50, 60, 70, 75, 80, 90, 100};
static const int kShadowV[] = {-1, 0, 1, 4, 5}; static const char* kShadowN[] = {"Game's", "Off", "Low", "Medium", "High"};
static const int kFogV[] = {-1, 0, 2, 3}; static const char* kFogN[] = {"Game's", "Off", "Low", "Medium"};
static const int kReflV[] = {-1, 0, 2}; static const char* kReflN[] = {"Game's", "Off", "Ray traced"};  // never LightProbe or Baked: 11 ms more
static const int kWaterV[] = {-1, 0, 2, 3}; static const char* kWaterN[] = {"Game's", "Lowest", "Low", "Medium"};
static const char* PerfLabel(const int* v, const char** n, int c, int x) { for (int i = 0; i < c; i++) if (v[i] == x) return n[i]; return n[0]; }
static void PerfCycle(int& x, const int* v, int c, int dir) { int i = 0; for (int k = 0; k < c; k++) if (v[k] == x) i = k; i = (i + (dir > 0 ? 1 : c - 1)) % c; x = v[i]; }
// ---------------- settings (saved at once to RaymanRetoldVR.ini in the game folder) ----------------
struct Settings {
  float stageDist = 2.5f;    // m: the fixed screen for menus and videos (and the lab stage)
  float stageWidth = 2.3f;   // m: about 50 degrees wide at 2.5 m, so all four edges are in view
  float popOut = 1.0f;       // build 62: Screen view Pop-out, 0..1; build 72: 100% by default (Steve, 2026-12-16)
  int silFix = 1;            // build 90 (Steve 2026-12-18): Silhouette fix, 1 the Screen view draws the tall eye (no 16:9 letterbox), so no ghost copy of the scene in fog or haze; 0 the 16:9 letterbox (lab stageletter)
  int voidGreen = 0;         // build 62: Screen view background, 0 black, 1 green (chroma key)
  int screenMode = 1;        // build 62: 1 3D world, 2 Screen (Auto removed, Steve 2026-12-15). Was: 0 Auto (3D world in play, Screen in menus, loading and videos), 1 3D world (default, Steve 2026-12-05: the UI goes on its panel), 2 Screen
  float depth = 1.0f;        // x eye offsets
  int camLock = 1;           // 0: the world turns with the game camera, 1: the game camera's turn is locked (only its position follows)
  float sharpen = 0.4f;      // the game's own sharpening (0.4 is its default)
  int postScale = 0;         // DLSS output size, % of the eye (the game's Post Effects Render Resolution Scale); 0 = the game's (87.5)
  int dlssModel = 0;         // 0 the game's DLSS model (preset J), 1 the older model (preset F, faster)
  int shadows = -1, fog = -1, refl = -1, water = 0;  // build 86: water Lowest by default (Steve). the game's own settings, -1 = leave the game's value, else its list index
  int stereo = 0;            // 0 Native (the engine draws both eyes every tick), 1 Rebuilt Stereo (one eye a tick, the other rebuilt; comparison option, Steve 2026-12-08), 2 Own Stereo (the engine draws plain mono twice per tick, the mod makes the pair; Steve 2026-12-10)
  int rtLight = 1;           // build 70: always on in VR, as Steve has played for many runs (row removed, Steve 2026-12-16: off breaks lighting too much). -1 the game's, 0 off
  float worldSize = 10.0f;   // build 70 default 10 (Steve 2026-12-16); was 25.   // full 3D view: percent of the game world's own size (game units per metre = 100 / this)
  int eyeShape = 1;          // 1: the headset's own shape (Free Aspect on the game's viewport, default from build 10), 0: 16:9 eyes as in builds 4 to 9; next launch
  int resPct = 100;          // eye resolution (100 again from build 12, Steve: the runtime is the first resolution control), % of the headset's own (OpenXR recommended) pixel count per side; next launch
  float menuDist = 1.2f, menuWidth = 1.1f, menuDrop = 0.15f;  // m
  int hud3d = 0;             // the game's HUD in the 3D world: 0 on its own panel fixed in the room, 1 hidden, 2 in your view (follows your head)
  float hudSize = 1.0f;      // HUD panel width, x the screen's width
  int promptsWhole = 1;      // build 58: world prompts never cut by scenery (promptfix.cpp), 0 as the game draws them
  int rbFilter = 1;         // build 39: rebuilt frame filter, 1 sharp (Lanczos 2, rbfilt 5, default), 0 soft (bilinear, rbfilt 0)
  int rbMotion = 0;          // build 41: Full default (sign fixed, sparkle at Native level). build 34: Rebuilt Stereo motion for DLSS: 1 camera only (steady, default), 0 full (objects too)
  int tickBlend = 1;         // build 27: 1 Smooth = even blend (tickfix 1) and every moving thing blended every frame (blendall 1); 0 the game's own
};
static Settings g_set;
static std::string IniPath() { return g_gameDir + "\\RaymanRetoldVR.ini"; }
static float IniF(const char* k, float def) {
  char b[64]; GetPrivateProfileStringA("VR", k, "", b, sizeof b, IniPath().c_str());
  return b[0] ? (float)atof(b) : def;
}
static void IniW(const char* k, float v) { char b[64]; snprintf(b, sizeof b, "%.3f", v); WritePrivateProfileStringA("VR", k, b, IniPath().c_str()); }
static void SettingsLoad() {
  Settings d;
  g_set.stageDist = IniF("ScreenDistance", d.stageDist);
  g_set.stageWidth = IniF("ScreenWidth", d.stageWidth);
  g_set.screenMode = std::max(0, std::min(2, (int)IniF("GamePicture8", (float)d.screenMode)));
  if (g_set.screenMode == 0) g_set.screenMode = 1;  // build 62: Auto is gone; an old Auto starts as 3D world
  g_set.popOut = std::max(0.f, std::min(1.f, IniF("PopOut", d.popOut)));
  g_set.voidGreen = IniF("ScreenBackground", (float)d.voidGreen) != 0 ? 1 : 0;
  g_set.silFix = IniF("SilhouetteFix", (float)d.silFix) != 0 ? 1 : 0;
  g_set.depth = std::min(1.0f, IniF("Depth", d.depth));  // build 56: 100% at most
  g_set.worldSize = IniF("WorldSize", d.worldSize);
  g_set.eyeShape = IniF("EyeShape", (float)d.eyeShape) != 0 ? 1 : 0;
  g_set.camLock = IniF("CameraTurnLocked12", (float)d.camLock) != 0 ? 1 : 0;
  g_set.sharpen = std::max(0.f, std::min(1.5f, IniF("Sharpening", d.sharpen)));
  g_set.rtLight = d.rtLight;  // build 70: no row, always the default (old ini values ignored); lab rtlight still switches it
  g_set.stereo = std::max(0, std::min(1, (int)IniF("Stereo", (float)d.stereo)));  // build 62 (Steve): Own Stereo (2) is off the menu; an old ini with 2 comes up as Rebuilt
  g_set.postScale = (int)IniF("DlssOutputSize", (float)d.postScale); g_set.dlssModel = IniF("DlssModel", (float)d.dlssModel) != 0 ? 1 : 0;
  g_set.shadows = -1; g_set.fog = -1; g_set.refl = -1; { int w = (int)IniF("Water101", (float)d.water); g_set.water = (w == 0 || w == 2 || w == 3) ? w : -1; }  // build 84 (Steve 2026-12-18): Water row back, the game menu has no water setting. build 70: no rows, the game's own settings (old ini values ignored) g_set.tickBlend = d.tickBlend; g_set.rbMotion = d.rbMotion; g_set.rbFilter = d.rbFilter;  // build 68: no menu rows any more, so old ini values (Steve's Soft filter) are ignored; lab commands still switch them
  g_set.resPct = std::max(50, std::min(200, (int)lroundf(IniF("Resolution12", (float)d.resPct))));
  g_set.menuDist = IniF("MenuDistance", d.menuDist);
  g_set.menuWidth = IniF("MenuWidth", d.menuWidth);
  g_set.menuDrop = IniF("MenuDrop", d.menuDrop);
  g_set.hud3d = std::max(0, std::min(2, (int)IniF("HudIn3D", (float)d.hud3d)));
  g_set.hudSize = IniF("HudSize", d.hudSize);
  g_set.promptsWhole = IniF("PromptsWhole", (float)d.promptsWhole) != 0 ? 1 : 0;
  Log("SETTINGS stage %.2f m wide at %.2f m, depth %.2f, resolution %d%%, menu %.2f m wide at %.2f m, %.2f m down (%s)",
      g_set.stageWidth, g_set.stageDist, g_set.depth, g_set.resPct, g_set.menuWidth, g_set.menuDist, g_set.menuDrop, IniPath().c_str());
}
static void SettingsSave() {
  IniW("ScreenDistance", g_set.stageDist); IniW("ScreenWidth", g_set.stageWidth); IniW("GamePicture8", (float)g_set.screenMode); IniW("Depth", g_set.depth); IniW("WorldSize", g_set.worldSize); IniW("EyeShape", (float)g_set.eyeShape); IniW("CameraTurnLocked12", (float)g_set.camLock); IniW("Sharpening", g_set.sharpen); IniW("RayTracedLighting", (float)g_set.rtLight); IniW("Stereo", (float)g_set.stereo);
  IniW("DlssOutputSize", (float)g_set.postScale); IniW("DlssModel", (float)g_set.dlssModel); IniW("Shadows", (float)g_set.shadows); IniW("Fog", (float)g_set.fog); IniW("ReflectionProbes", (float)g_set.refl); IniW("Water101", (float)g_set.water); IniW("MotionTiming30", (float)g_set.tickBlend); IniW("RebuiltMotion", (float)g_set.rbMotion); IniW("RebuiltFilter", (float)g_set.rbFilter);  // build 30: new key, so Smooth is back on for everyone (Steve had Game's left from the build 27 A/B)
  IniW("Resolution12", (float)g_set.resPct);  // key renamed in build 12 so every install starts at 100
  IniW("PopOut", g_set.popOut); IniW("ScreenBackground", (float)g_set.voidGreen); IniW("SilhouetteFix", (float)g_set.silFix);
  IniW("HudIn3D", (float)g_set.hud3d); IniW("HudSize", g_set.hudSize); IniW("PromptsWhole", (float)g_set.promptsWhole);
  IniW("MenuDistance", g_set.menuDist); IniW("MenuWidth", g_set.menuWidth); IniW("MenuDrop", g_set.menuDrop);
}
// Stereo row: applied only on change (lab `alteye` stays as set). Rebuilt Stereo needs the eye textures, which are made from
// the first native stereo frame, so at start it waits until they exist (StereoPoll also runs from the 2 s TICK).
static int g_stereoApplied = -1;
void StereoPoll() {
  if (g_stereoApplied == g_set.stereo) return;
  int w = 0, h = 0, f = 0;
  if (g_set.stereo && !CaptureEyeInfo(&w, &h, &f)) return;
  g_stereoApplied = g_set.stereo; AltSet(g_set.stereo == 1 ? 2 : g_set.stereo == 2 ? 5 : 0);
}
static void RbTestApply();
static void SettingsApply() {
  XrSetScreen(g_set.stageDist, g_set.stageWidth);
  g_panelMode = g_set.screenMode;
  { extern std::atomic<int> g_rbMvFix; g_rbMvFix = g_set.rbMotion ? 2 : 1; }
  { extern std::atomic<int> g_rbFilt; g_rbFilt = g_set.rbFilter ? 5 : 0; }
  RbTestApply();
  g_tickFix = g_set.tickBlend; g_blendAll = g_set.tickBlend;  // the blend call hook goes in from the scheduler hook (code ready)
  g_hud3d = g_set.hud3d == 2;
  HudSetMode(g_set.hud3d == 0);
  { void PromptFixSet(int); PromptFixSet(g_set.promptsWhole); }
  XrSetUiPanel(g_set.hud3d != 2, 0, g_set.hudSize);
  g_depth = g_set.depth;
  g_popOut = g_set.popOut;
  { extern std::atomic<int> g_stageLetter; int want = g_set.silFix ? 0 : 1; if (g_stageLetter.load() != want) { g_stageLetter = want; Log("SILHOUETTE fix %s (16:9 letterbox in Screen view %s)", g_set.silFix ? "On" : "Off", want ? "on" : "off"); } }
  { extern void XrSetVoidGreen(int); XrSetVoidGreen(g_set.voidGreen); }
  g_worldScale = 100.f / g_set.worldSize;
  if (g_camLock != g_set.camLock) { g_camLock = g_set.camLock; g_camLockGrab = 1; }
  g_sharpen = g_set.sharpen;
  g_rtLight = g_set.rtLight;
  StereoPoll();
  PerfRowWant(0, g_set.postScale ? g_set.postScale / 100.0 : -1); PerfRowWant(1, g_set.shadows); PerfRowWant(2, g_set.fog); PerfRowWant(3, g_set.refl); PerfRowWant(4, g_set.water);
  PerfPresetWant(g_set.dlssModel ? 6 : 0);
  XrSetMenuPlace(g_set.menuDist, g_set.menuWidth, g_set.menuDrop);
}

// Eye resolution (Steve, 2026-12-04): from what the headset's OpenXR runtime asks for, never from the desktop.
// The game keeps a 16:9 picture (taller or squarer sizes get black bars), so each eye is drawn 16:9 with the same
// number of pixels the headset asks for at 100%, then spread over the headset's whole view. The desktop window
// stays a normal 1920x1080 window; the game draws at the eye size apart from it (ForceClientSize in main.cpp).
// A change while VR runs would change the eye size under the open swapchains, so it applies at the next launch.
static const int kDeskW = 1920, kDeskH = 1080;
static HWND GameWindow() {
  struct F { DWORD pid; HWND h; } f{GetCurrentProcessId(), nullptr};
  EnumWindows([](HWND h, LPARAM l) -> BOOL { auto* f = (F*)l; DWORD p = 0; GetWindowThreadProcessId(h, &p);
    if (p == f->pid && IsWindowVisible(h) && !GetWindow(h, GW_OWNER)) { f->h = h; return FALSE; } return TRUE; }, (LPARAM)&f);
  return f.h;
}
// False until OpenXR has said what the headset wants.
static bool ResolutionSize(int pct, int* w, int* h) {
  int rw, rh, mw, mh;
  if (!XrRecommendedSize(&rw, &rh, &mw, &mh)) { *w = *h = 0; return false; }
  if (g_set.eyeShape) {  // the headset's own shape and size; the game's viewport goes to Free Aspect so it fills
    int W = std::max(640, std::min((int)lround(rw * pct / 100.0 / 16.0) * 16, 8192)), H = std::max(360, std::min((int)lround(rh * pct / 100.0 / 2.0) * 2, 8192));
    *w = W; *h = H; g_freeAspect = 1;
    return true;
  }
  double side = sqrt((double)rw * rh * 16.0 / 9.0) * pct / 100.0;  // 16:9 width with the headset's pixel count
  int W = (int)lround(side / 16.0) * 16;
  W = std::max(640, std::min(W, std::min(mw > 0 ? mw : 16384, 8192)));
  W -= W % 16;
  *w = W; *h = W * 9 / 16;
  return true;
}
// Resizes the window by one pixel and back, so the game reads its size again.
static void ResolutionNudge() {
  HWND wnd = GameWindow();
  if (!wnd) return;
  RECT r; GetWindowRect(wnd, &r);
  int ww = r.right - r.left, wh = r.bottom - r.top;
  SetWindowPos(wnd, nullptr, 0, 0, ww, wh - 1, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  SetWindowPos(wnd, nullptr, 0, 0, ww, wh, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
// True when the game's size was changed.
static bool ResolutionApplyAtStart() {
  HWND wnd = GameWindow();
  if (!wnd) { Log("RES no game window yet"); return false; }
  int w, h;
  if (!ResolutionSize(g_set.resPct, &w, &h)) { Log("RES headset size not known, game keeps its window's size"); return false; }
  RECT c0; GetClientRect(wnd, &c0);
  LONG_PTR st = GetWindowLongPtrW(wnd, GWL_STYLE);
  Log("RES game window client %ldx%ld style %#llx; eyes %dx%d (%d%% of the headset's pixel count, %s)", c0.right, c0.bottom, (unsigned long long)st, w, h, g_set.resPct, g_set.eyeShape ? "headset shape, Free Aspect" : "16:9");
  if ((st & WS_POPUP) || !(st & WS_CAPTION)) {
    st = (st & ~(LONG_PTR)WS_POPUP) | WS_OVERLAPPEDWINDOW;
    SetWindowLongPtrW(wnd, GWL_STYLE, st);
    Log("RES borderless or full-screen window made a normal window");
  }
  ForceClientSize(wnd, w, h);
  RECT r{0, 0, kDeskW, kDeskH}; AdjustWindowRectEx(&r, (DWORD)st, FALSE, (DWORD)GetWindowLongPtrW(wnd, GWL_EXSTYLE));
  SetWindowPos(wnd, HWND_NOTOPMOST, 40, 40, r.right - r.left, r.bottom - r.top - 1, SWP_NOACTIVATE | SWP_FRAMECHANGED);
  SetWindowPos(wnd, HWND_NOTOPMOST, 40, 40, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_FRAMECHANGED);
  RECT c; GetClientRect(wnd, &c);
  Log("RES desktop window client now %ldx%ld", c.right, c.bottom);
  return true;
}

// Snapshot: both eyes as the game drew them, as JPEGs in the game folder's vrlab_snaps (the lab fetches them from
// RigA with riga_snaps). Taken two seconds after the button so the menu is closed.
static std::atomic<int> g_snapNumber{0};
static bool BmpToJpeg(const std::wstring& bmp, const std::wstring& jpg) {
  IWICImagingFactory* f = nullptr;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
  bool ok = false;
  IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* frame = nullptr; IWICStream* stream = nullptr;
  IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* out = nullptr; IPropertyBag2* props = nullptr;
  if (SUCCEEDED(f->CreateDecoderFromFilename(bmp.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) && SUCCEEDED(dec->GetFrame(0, &frame)) &&
      SUCCEEDED(f->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(jpg.c_str(), GENERIC_WRITE)) &&
      SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &enc)) && SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
      SUCCEEDED(enc->CreateNewFrame(&out, &props)) && SUCCEEDED(out->Initialize(props))) {
    UINT w = 0, h = 0; frame->GetSize(&w, &h);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    out->SetSize(w, h); out->SetPixelFormat(&fmt);
    IWICFormatConverter* conv = nullptr;
    if (SUCCEEDED(f->CreateFormatConverter(&conv)) && SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
      ok = SUCCEEDED(out->WriteSource(conv, nullptr)) && SUCCEEDED(out->Commit()) && SUCCEEDED(enc->Commit());
    if (conv) conv->Release();
  }
  for (IUnknown* p : std::initializer_list<IUnknown*>{props, out, enc, stream, frame, dec, f}) if (p) p->Release();
  return ok;
}
static DWORD WINAPI SnapshotThread(void*) {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  Sleep(2000);
  int n = g_snapNumber.fetch_add(1) + 1;
  std::wstring dir = std::wstring(g_gameDir.begin(), g_gameDir.end()) + L"\\vrlab_snaps\\";
  CreateDirectoryW(dir.c_str(), nullptr);
  SYSTEMTIME t; GetLocalTime(&t);
  wchar_t stamp[32]; swprintf_s(stamp, L"%02d%02d%02d_%d", t.wHour, t.wMinute, t.wSecond, n);
  std::wstring base = dir + stamp;
  int w = 0, h = 0, fr = 0; CaptureEyeInfo(&w, &h, &fr);
  Log("SNAP %d: eyes %dx%d, world size %.0f%%, headset rate %.2f Hz, frame period now %.2f Hz, tangents L %.3f %.3f %.3f %.3f R %.3f %.3f %.3f %.3f", n, w, h,
      g_set.worldSize, XrDisplayHz(), XrFramePeriodHz(), g_headTan[0][0], g_headTan[0][1], g_headTan[0][2], g_headTan[0][3],
      g_headTan[1][0], g_headTan[1][1], g_headTan[1][2], g_headTan[1][3]);
  {  // build 90: the head pose at the snapshot, so the lab can repeat it (posetest); OpenXR orientation x y z w, position m
    const float* q = g_headPose[0]; float yaw = atan2f(2 * (q[3] * q[1] + q[0] * q[2]), 1 - 2 * (q[1] * q[1] + q[0] * q[0])) * 57.2958f;
    float sp = 2 * (q[3] * q[0] - q[1] * q[2]); sp = sp > 1 ? 1 : sp < -1 ? -1 : sp; float pitch = asinf(sp) * 57.2958f;
    Log("SNAP %d head: yaw %.1f pitch %.1f deg (left eye, against the room) | left q %.4f %.4f %.4f %.4f p %.3f %.3f %.3f | right q %.4f %.4f %.4f %.4f p %.3f %.3f %.3f | origin %.3f %.3f %.3f yaw %.3f | view %s, stereo %d",
        n, yaw, pitch, q[0], q[1], q[2], q[3], q[4], q[5], q[6], g_headPose[1][0], g_headPose[1][1], g_headPose[1][2], g_headPose[1][3], g_headPose[1][4], g_headPose[1][5], g_headPose[1][6],
        g_origin[0], g_origin[1], g_origin[2], g_originYaw, g_set.screenMode == 2 ? "Screen" : "3D world", g_set.stereo);
  }
  ScrLogDump(n);
  CaptureGrabEyes(base.c_str());
  const wchar_t* side[2] = {L"_left", L"_right"};
  for (int e = 0; e < 2; e++) {
    std::wstring bmp = base + L"_" + std::to_wstring(e) + L".bmp";
    for (int k = 0; k < 100 && GetFileAttributesW(bmp.c_str()) == INVALID_FILE_ATTRIBUTES; k++) Sleep(100);
    Sleep(400);
    std::wstring name = std::wstring(stamp) + side[e] + L".jpg";
    if (BmpToJpeg(bmp, dir + name)) {
      DeleteFileW(bmp.c_str());
      FILE* idx = nullptr;
      if (_wfopen_s(&idx, (dir + L"index.txt").c_str(), L"a") == 0 && idx) { fwprintf(idx, L"%ls\n", name.c_str()); fclose(idx); }
      Log("SNAP %d saved vrlab_snaps\\%ls", n, name.c_str());
    } else Log("SNAP %d eye %d not saved", n, e);
  }
  {  // build 48 (Steve 2026-12-13): the HUD panel too (menus, prompts), when the HUD is on its own panel
    std::wstring bmp = base + L"_hud.bmp";
    CaptureGrabUi(bmp.c_str());
    for (int k = 0; k < 30 && GetFileAttributesW(bmp.c_str()) == INVALID_FILE_ATTRIBUTES; k++) Sleep(100);
    Sleep(400);
    std::wstring name = std::wstring(stamp) + L"_hud.jpg";
    if (GetFileAttributesW(bmp.c_str()) != INVALID_FILE_ATTRIBUTES && BmpToJpeg(bmp, dir + name)) {
      DeleteFileW(bmp.c_str());
      FILE* idx = nullptr;
      if (_wfopen_s(&idx, (dir + L"index.txt").c_str(), L"a") == 0 && idx) { fwprintf(idx, L"%ls\n", name.c_str()); fclose(idx); }
      Log("SNAP %d saved vrlab_snaps\\%ls", n, name.c_str());
    } else Log("SNAP %d HUD panel not saved (HUD not on its own panel?)", n);
  }
  CoUninitialize();
  return 0;
}
static void SnapshotStart() { CreateThread(nullptr, 0, SnapshotThread, nullptr, 0, nullptr); }
// Capture motion frames (build 38, REBUILT_STEREO.md "give the player a capture option"): two seconds after the button,
// a 1000x700 box at the centre of both eyes, as sent to the headset, on 16 frames in a row, saved as JPEGs to vrlab_snaps
// (riga_snaps fetches them). Move your head or Rayman while it runs: shows frame to frame what the lab cannot.
extern void XrSeqArmBmp(int n, int x, int y, int w, int h, const char* name); extern bool XrSeqDone();
static DWORD WINAPI MotionCapThread(void*) {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  Sleep(2000);
  int n = g_snapNumber.fetch_add(1) + 1;
  std::string dir = g_gameDir + "\\vrlab_snaps\\"; CreateDirectoryA(dir.c_str(), nullptr);
  SYSTEMTIME t; GetLocalTime(&t);
  char stamp[48]; sprintf_s(stamp, "%02d%02d%02d_%d_motion", t.wHour, t.wMinute, t.wSecond, n);
  int w = 0, h = 0, fr = 0; CaptureEyeInfo(&w, &h, &fr);
  int bw = std::min(1000, w), bh = std::min(700, h);
  XrSeqDone();
  XrSeqArmBmp(16, (w - bw) / 2, (h - bh) / 2, bw, bh, (dir + stamp).c_str());
  Log("SNAP %d motion capture armed: 16 frames, %dx%d box at the centre, stereo %d", n, bw, bh, g_set.stereo);
  bool done = false; for (int k = 0; k < 100 && !(done = XrSeqDone()); k++) Sleep(100);
  int saved = 0;
  if (done) for (int i = 0; i < 16; i++) for (int e = 0; e < 2; e++) {
    char b[300], j[300], nm[120]; sprintf_s(b, "%s%s_%03d_%d.bmp", dir.c_str(), stamp, i, e); sprintf_s(nm, "%s_%03d_%s.jpg", stamp, i, e ? "right" : "left"); sprintf_s(j, "%s%s", dir.c_str(), nm);
    std::wstring wb(b, b + strlen(b)), wj(j, j + strlen(j));
    if (BmpToJpeg(wb, wj)) { DeleteFileW(wb.c_str()); saved++;
      FILE* idx = nullptr; if (fopen_s(&idx, (dir + "index.txt").c_str(), "a") == 0 && idx) { fprintf(idx, "%s\n", nm); fclose(idx); } }
  }
  Log("SNAP %d motion capture: %s, %d pictures saved", n, done ? "written" : "not written (no headset frames?)", saved);
  CoUninitialize();
  return 0;
}

// ---------------- menu model ----------------
enum RowKind { kButton, kValue };
struct Row { const char* label; RowKind kind; int id; };
// Build 97 test (Steve's headset A/B for the Rebuilt smear on Rayman): each letter sets every Rebuilt knob it touches.
static const int kRbTestN = 3;
static const char* kRbTestName[kRbTestN] = {"A current", "B Rayman fix", "C Rayman fix+"};
static const char* kRbTestCmd[kRbTestN] = {
  "",
  "rbself 3;rbmove 0.001",
  "rbself 3;rbmove 0.0005"};
static int g_rbTest = 1;  // build 99: B (Rayman fix) by default, Steve 2026-12-20; row off the menu, lab `rbtest n`
static void HandleCommand(const std::string& line);
static void RbTestApply() {
  std::string all = std::string("rbv2c 0 0;rbmvf 0;rbcol 0;rbself 0;rbprev 0;rbown 1;rbstale 1;rbmove 0.01;") + kRbTestCmd[g_rbTest];
  size_t i = 0;
  while (i < all.size()) { size_t j = all.find(';', i); if (j == std::string::npos) j = all.size(); if (j > i) HandleCommand(all.substr(i, j - i)); i = j + 1; }
  Log("RBTEST %s (%s)", kRbTestName[g_rbTest], kRbTestCmd[g_rbTest]);
}
enum RowId { rRecenter, rResolution, rClose, rStageDist, rStageWidth, rDepth, rMenuDist, rMenuWidth, rMenuDrop, rReset, rWorldSize, rSnapshot, rScreenMode, rHud3d, rHudSize, rCamLock, rSharpen, rRtLight, rPostScale, rDlssModel, rShadows, rFog, rRefl, rWater, rStereo, rTickBlend, rRbMotion, rMotionCap, rRbFilter, rRbTest, rBdSkip, rBdEye, rBdFit, rPrompts, rPopOut, rVoid, rSilFix };
struct Tab { const char* name; std::vector<Row> rows; };
static std::vector<Tab> g_tabs = {
    // Build 62 (Steve's design, 2026-12-15): no Game picture row and no Auto. Two view tabs, each starting with the same
    // View mode row, holding the rows that matter in that mode.
    {"General", {{"Recenter", kButton, rRecenter}, {"Take snapshot", kButton, rSnapshot}, {"Resolution", kValue, rResolution}, {"Sharpening", kValue, rSharpen}, {"Reset to defaults", kButton, rReset}, {"Close menu", kButton, rClose}}},
    {"3D view", {{"View mode", kValue, rScreenMode}, {"World size", kValue, rWorldSize}, {"Camera turns", kValue, rCamLock}, {"Game HUD in 3D", kValue, rHud3d}, {"HUD size", kValue, rHudSize}, {"World prompts", kValue, rPrompts}}},
    {"Screen view", {{"View mode", kValue, rScreenMode}, {"Screen distance", kValue, rStageDist}, {"Screen size", kValue, rStageWidth}, {"Screen depth", kValue, rDepth}, {"Pop-out", kValue, rPopOut}, {"Background", kValue, rVoid}, {"Silhouette fix", kValue, rSilFix}}},
    // Build 70 (Steve 2026-12-16): Ray traced lighting, Shadows, Fog, Reflection probes and Water rows removed (turning them
    // off breaks things). Ray traced lighting stays on in VR as before; the other four stay the game's own. Lab rtlight / set still work.
    {"Performance", {{"Stereo", kValue, rStereo}, {"DLSS output size", kValue, rPostScale}, {"DLSS model", kValue, rDlssModel}, {"Water", kValue, rWater}}},
    {"Mod Menu", {{"Menu distance", kValue, rMenuDist}, {"Menu size", kValue, rMenuWidth}, {"Menu height", kValue, rMenuDrop}}},
    // Build 68 (Steve 2026-12-16): Test tab removed. DLSS output size and DLSS model moved to Performance; Capture motion
    // frames, Rebuilt motion (Full), Rebuilt filter (Sharp) and Motion timing (Smooth) stay at their defaults, lab commands only.
    // Build 67 (Steve 2026-12-16): the Block Debug tab is off the menu. Its switches stay as lab commands only:
    // skippass <text> [1|2], passcount, cullfit 0|2 (command file).
};
// Block Debug tab: the engine step names (GPU marker text) and what the menu calls them.
static const char* kBdPass[] = {"", "ComputeResolvedShadows", "ApplyScattering", "UpdateScatteringVolume", "Fog Reproject", "TraceDistantScattering", "UpdateGPUCulling", "Water Classify tiles"};
static const char* kBdName[] = {"Nothing (normal)", "Sun shadows", "Fog lighting", "Fog volume", "Fog reuse of last frame", "Distant haze", "Light lists", "Water tiles"};
static const int kBdCount = 8;
static int g_bdSkip = 0, g_bdEye = 0;
void PerfSkipSet(const char* text, int nth); bool PerfSkipReady();
static void BdApply() { PerfSkipSet(kBdPass[g_bdSkip], g_bdSkip ? g_bdEye : 0); }
static std::atomic<bool> g_padSwallow{false}, g_keysSwallow{false};
static std::atomic<bool> g_menuKeys{false};
static int g_tab, g_row;
static std::mutex g_menuMu;

static std::string RowValue(int id) {
  char b[160] = "";
  int w, h;
  switch (id) {
    case rResolution: if (ResolutionSize(g_set.resPct, &w, &h)) snprintf(b, sizeof b, "%d%%  (%dx%d)", g_set.resPct, w, h); else snprintf(b, sizeof b, "%d%%", g_set.resPct); break;
    case rStageDist: snprintf(b, sizeof b, "%.2f m", g_set.stageDist); break;
    case rStageWidth: snprintf(b, sizeof b, "%.2f m wide", g_set.stageWidth); break;
    case rDepth: snprintf(b, sizeof b, "%d%%", (int)lroundf(g_set.depth * 100)); break;
    case rWorldSize: snprintf(b, sizeof b, "%d%%", (int)lroundf(g_set.worldSize)); break;
    case rCamLock: snprintf(b, sizeof b, "%s", g_set.camLock ? "Locked" : "With the game"); break;
    case rSharpen: snprintf(b, sizeof b, "%.1f", g_set.sharpen); break;
    case rRtLight: snprintf(b, sizeof b, "%s", g_set.rtLight ? "On" : "Off"); break;
    case rStereo: snprintf(b, sizeof b, "%s", g_set.stereo == 1 ? "Rebuilt Stereo" : g_set.stereo == 2 ? "Own Stereo" : "Native"); break;
    case rTickBlend: snprintf(b, sizeof b, "%s", g_set.tickBlend ? "Smooth" : "Game's"); break;
    case rRbMotion: snprintf(b, sizeof b, "%s", g_set.rbMotion ? "Camera only" : "Full"); break;
    case rRbTest: snprintf(b, sizeof b, "%s", kRbTestName[g_rbTest]); break;
    case rRbFilter: snprintf(b, sizeof b, "%s", g_set.rbFilter ? "Sharp" : "Soft"); break;
    case rPostScale: if (g_set.postScale) snprintf(b, sizeof b, "%d%%", g_set.postScale); else snprintf(b, sizeof b, "Game's (87.5%%)"); break;
    case rDlssModel: snprintf(b, sizeof b, "%s", g_set.dlssModel ? "Older (F)" : "Game's (J)"); break;
    case rShadows: snprintf(b, sizeof b, "%s", PerfLabel(kShadowV, kShadowN, 5, g_set.shadows)); break;
    case rFog: snprintf(b, sizeof b, "%s", PerfLabel(kFogV, kFogN, 4, g_set.fog)); break;
    case rRefl: snprintf(b, sizeof b, "%s", PerfLabel(kReflV, kReflN, 3, g_set.refl)); break;
    case rWater: snprintf(b, sizeof b, "%s", PerfLabel(kWaterV, kWaterN, 4, g_set.water)); break;
    case rScreenMode: snprintf(b, sizeof b, "%s", g_set.screenMode == 2 ? "Screen" : "3D world"); break;
    case rPopOut: snprintf(b, sizeof b, "%d%%", (int)lroundf(g_set.popOut * 100)); break;
    case rVoid: snprintf(b, sizeof b, "%s", g_set.voidGreen ? "Green" : "Black"); break;
    case rSilFix: snprintf(b, sizeof b, "%s", g_set.silFix ? "On" : "Off"); break;
    case rHud3d: snprintf(b, sizeof b, "%s", g_set.hud3d == 0 ? "Panel" : g_set.hud3d == 1 ? "Hidden" : "In your view"); break;
    case rHudSize: snprintf(b, sizeof b, "%d%% of the screen", (int)lroundf(g_set.hudSize * 100)); break;
    case rPrompts: snprintf(b, sizeof b, "%s", g_set.promptsWhole ? "Whole" : "As the game draws them"); break;
    case rBdSkip: snprintf(b, sizeof b, "%s%s", kBdName[g_bdSkip], PerfSkipReady() ? "" : "  (getting ready)"); break;
    case rBdEye: snprintf(b, sizeof b, "%s", g_bdEye == 0 ? "Both eyes" : g_bdEye == 1 ? "First eye drawn" : "Second eye drawn"); break;
    case rBdFit: snprintf(b, sizeof b, "%s", g_cullFit.load() == 2 ? "Headset's view (new)" : "Game's view (old)"); break;
    case rMenuDist: snprintf(b, sizeof b, "%.2f m", g_set.menuDist); break;
    case rMenuWidth: snprintf(b, sizeof b, "%.2f m wide", g_set.menuWidth); break;
    case rMenuDrop: snprintf(b, sizeof b, g_set.menuDrop >= 0 ? "%.2f m below eyes" : "%.2f m above eyes", fabsf(g_set.menuDrop)); break;
  }
  return b;
}
static std::string RowHelp(int id) {
  char b[400] = "";
  int w = 0, h = 0, f = 0, cw = CaptureEyeInfo(&w, &h, &f) ? w : 0, ch = cw ? h : 0;
  switch (id) {
    case rBdSkip: return "For finding the dark blocks. Turns one step of the game's drawing off, so you can see if the blocks go. Some steps leave the picture wrong (too bright, flat or no fog) while off: that is expected. Tell me which one makes the blocks go away. Back to normal on Nothing, or at the next launch.";
    case rBdEye: return "Which eye the step above is turned off in. Both eyes, or only one, to see if the blocks of one eye follow it.";
    case rBdFit: return "For finding the dark blocks. Which view the game sizes its sun shadows for. Game's view (default) is the game's own way, sized for the flat camera. Headset's view covers where you look, but makes the game draw more shadows, which may cost frames.";
    case rRecenter: return "Makes the way you face now the game camera's direction, and your head's position now its starting point. Your headset's own recenter does the same.";
    case rCamLock: return "With the game: the world turns when the game camera turns to follow Rayman. Locked: the world never turns around you; the view only slides along with Rayman. Locked is steadier, but Rayman can run further to the side of your view. Recenter takes the new direction.";
    case rPostScale: return "The size DLSS draws each eye at before the game's last steps. The game uses 87.5%. Lower is softer and faster: 50% saves about 1.8 ms a frame on a test PC. Changes at once.";
    case rDlssModel: return "Game's: the newer DLSS model (J), sharper in motion. Older (F): about 0.8 ms faster a frame, a little softer. Changes at once.";
    case rShadows: return "The game's shadow quality. Off saves about 1 ms a frame on a test PC, Low about 0.2 ms. Game's leaves the game's own setting.";
    case rFog: return "The game's fog and light shafts. Off saves about 0.5 ms a frame on a test PC. Game's leaves the game's own setting.";
    case rRefl: return "The game's reflection probes. Off saves about 0.7 ms a frame on a test PC. Game's leaves the game's own setting.";
    case rRbFilter: return "Rebuilt Stereo only. How the in-between picture of each eye is redrawn. Soft blurs it when you move your head, so each eye flickers sharp, soft, sharp. Sharp (new) keeps it close to the drawn picture.";
    case rRbMotion: return "Rebuilt Stereo only. What DLSS is told about movement. Full (default) gives the camera and the movement of things. Camera only leaves out the movement of things, so fast moving things may smear a little.";
    case rTickBlend: return "The game moves things in 60 steps a second. At 72 Hz one frame in six has no step, and the game then leaves every moving thing where it was, so they hitch 12 times a second. Smooth moves them on every frame. Game's is the original.";
    case rRbTest: return "Test build only. Rebuilt Stereo only. A is the current default. B and C take Rayman (and anything else that moves by itself) from the eye drawn this frame instead of the older picture; C catches slower movement too. Run left and right and tell Claude which letter looks cleanest. Not saved.";
    case rWater: return "The game's water quality (not in the game's own menu). Lowest: flat water that looks the same in both eyes, about 0.4 ms faster a frame. Low and Medium: ripples, but the sparkle on them differs between the eyes. Game's leaves the game's own setting.";
    case rStereo: return "Native: the game's own stereo draws both eyes every frame. Rebuilt Stereo: the game draws one eye a frame, left then right, and the other eye is rebuilt from depth for the same moment (much faster; edges of moving things can show small errors). Changes at once.";
    case rRtLight: return "The game's ray traced lighting. On: richer shading and water reflections. Off: flatter, brighter picture, about 2 ms faster per frame. Changes at once.";
    case rSharpen: return "The game's own sharpening. 0.4 is the game's default; higher looks crisper, too high adds bright edges.";
    case rWorldSize: return "How big the game world looks around you. Smaller makes it a model you look into with strong 3D, bigger makes it closer to life size with less depth. Your head moves the view by the same amount.";
    case rResolution: {
      int nw = 0, nh = 0, rw = 0, rh = 0, mw, mh; ResolutionSize(g_set.resPct, &nw, &nh); XrRecommendedSize(&rw, &rh, &mw, &mh);
      snprintf(b, sizeof b, "How many pixels the game draws for each eye. 100%% is what your headset asks for (%dx%d), drawn in the game's 16:9 shape. Higher is sharper and slower. Now: %dx%d. Next launch: %dx%d. Changes apply when the game starts again.",
               rw, rh, cw, ch, nw, nh);
      return b;
    }
    case rMotionCap: return "Two seconds after you press A, saves the middle of both eyes on 16 frames in a row, as your headset gets them. Move your head or Rayman while it runs, so I can see noise that only shows in motion. Pictures go to vrlab_snaps.";
    case rSnapshot: return "Saves what each eye sees two seconds after you press A (the menu closes first), so you can show me a problem. The pictures go to the vrlab_snaps folder in the game folder.";
    case rReset: return "Puts every setting in this menu back to its default: view mode 3D world, HUD on its panel in 3D at 100%, world prompts whole, world size 10%, screen 2.30 m wide at 2.50 m, screen depth 100%, pop-out 100%, background black, silhouette fix on, resolution 100%, water Lowest, menu 1.10 m wide at 1.20 m.";
    case rClose: return "Closes this menu. Both sticks held, Insert, or B also close it.";
    case rStageDist: return "How far the screen is from you. The screen is fixed in the room. In 3D world mode the game's menus, pause screen and videos show there too.";
    case rStageWidth: return "How wide the screen is. At the default you can see all four edges; bigger fills more of your view.";
    case rScreenMode: return "3D world: you stand in the game world; the game's HUD, menus, pause screen, loading screens and videos show on a flat panel fixed in front of you. Screen: the game plays on a 16:9 screen in front of you like a stage, with real 3D depth behind and in front of it; menus, loading and videos on it are flat. The 3D view and Screen view tabs hold the settings for each. Recenter moves the panel and screen in front of you.";
    case rPopOut: return "Screen mode only: moves the screen deeper into the game world, so more of the world sits in front of the screen and comes out toward you. 0% keeps the screen at the play area.";
    case rSilFix: return "Screen mode only. On: removes the pale ghost copy of the scene (a second anchor chain, rock outlines) in fog and underwater haze. The game draws the full headset-shaped picture instead of a 16:9 band with black bars. That costs a little more headset time on the Pimax. Off: the 16:9 band, as before.";
    case rVoid: return "Screen mode only: the colour of the empty room around the screen. Black, or Green (pure green, for cutting the screen out with a chroma key when recording).";
    case rDepth:
      snprintf(b, sizeof b, "Screen mode only: how strong the 3D is on the screen. 0%% is flat, 100%% is natural for the screen size. Move your head to look around the edges. Lower it if far scenery is hard to focus on. Now %d%%.", (int)lroundf(g_set.depth * 100));
      return b;
    case rHud3d: return "Where the game's HUD goes while you play in the 3D world. Panel: on its own flat panel fixed in the room, where the screen is (Recenter moves it in front of you). Hidden: no HUD while you play; menus, pause and videos still show on the panel. In your view: everything the game draws flat is drawn in each eye, so it follows your head.";
    case rPrompts: return "Prompts on the HUD panel, like Enter at doors, counters and Teensie bubbles. Whole: always drawn in full. As the game draws them: the game hides parts that are behind scenery or Rayman, but in VR it works that out from a different view, so holes in the shape of scenery cut into them.";
    case rHudSize: return "How wide the HUD panel is, compared with the screen (Screen size, Screen view tab). The HUD sits at the panel's corners, so bigger spreads it wider.";
    case rMenuDist: return "How far this menu opens from you. It stays where it opened until you close it.";
    case rMenuWidth: return "How wide this menu is.";
    case rMenuDrop: return "How far below your eye height this menu opens.";
  }
  return "";
}

// ---------------- drawing (GDI, then RGBA for the headset) ----------------
static const int kMenuW = 1100, kMenuH = 700;
static std::vector<uint32_t> g_lastMenu;
static void MenuDraw() {
  BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = kMenuW; bi.bmiHeader.biHeight = -kMenuH;
  bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
  HDC dc = CreateCompatibleDC(nullptr);
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bmp) { DeleteDC(dc); return; }
  HGDIOBJ oldBmp = SelectObject(dc, bmp);
  // Colours taken from the game's own menus: deep teal panels, pale cyan highlight, white text, warm yellow title.
  const COLORREF cBg = RGB(10, 34, 38), cPanel = RGB(16, 52, 57), cSel = RGB(38, 112, 110), cLine = RGB(92, 210, 205);
  const COLORREF cText = RGB(240, 244, 240), cValue = RGB(160, 240, 232), cTitle = RGB(246, 196, 72), cDim = RGB(150, 175, 172);
  auto fill = [&](int x, int y, int w, int h, COLORREF c) { RECT r{x, y, x + w, y + h}; HBRUSH b = CreateSolidBrush(c); FillRect(dc, &r, b); DeleteObject(b); };
  fill(0, 0, kMenuW, kMenuH, cBg);
  fill(0, 0, kMenuW, 4, cLine); fill(0, kMenuH - 4, kMenuW, 4, cLine);
  SetBkMode(dc, TRANSPARENT);
  HFONT fTitle = CreateFontW(46, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Bahnschrift");
  HFONT fTab = CreateFontW(g_tabs.size() > 5 ? 29 : 36, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Bahnschrift");
  HFONT fRow = CreateFontW(36, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Bahnschrift");
  HFONT fTip = CreateFontW(29, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Bahnschrift");
  HFONT fSmall = CreateFontW(24, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Bahnschrift");
  HGDIOBJ oldFont = SelectObject(dc, fTitle);
  SetTextColor(dc, cTitle);
  RECT r{40, 22, kMenuW - 40, 80};
  DrawTextA(dc, "Rayman Legends Retold VR", -1, &r, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
  SelectObject(dc, fSmall); SetTextColor(dc, cDim);
  DrawTextA(dc, kBuild, -1, &r, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
  if (g_ver < 0) {  // game updated since this mod version: say so under the title (release list item 8)
    RECT rv{40, 72, kMenuW - 40, 95}; SetTextColor(dc, RGB(255, 190, 90));
    DrawTextA(dc, "Game version not known to this mod (game updated?): some features are off. Look for a mod update.", -1, &rv, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
  }
  // Tabs
  SelectObject(dc, fTab);
  int tw = (kMenuW - 80) / (int)g_tabs.size();
  for (int t = 0; t < (int)g_tabs.size(); t++) {
    int x = 40 + t * tw;
    if (t == g_tab) { fill(x + 6, 96, tw - 12, 54, cSel); fill(x + 6, 146, tw - 12, 4, cLine); }
    else fill(x + 6, 96, tw - 12, 54, cPanel);
    SetTextColor(dc, t == g_tab ? cText : cDim);
    RECT a{x, 96, x + tw, 150};
    DrawTextA(dc, g_tabs[t].name, -1, &a, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
  }
  // Rows
  SelectObject(dc, fRow);
  const auto& rows = g_tabs[g_tab].rows;
  // Build 22 (Steve: Performance rows were cut off): 5 rows show at a time and the list scrolls with the selection.
  const int kVis = 5, kStep = 58, kBox = 52;
  static int s_first = 0;
  int n = (int)rows.size();
  if (g_row < s_first) s_first = g_row;
  if (g_row >= s_first + kVis) s_first = g_row - kVis + 1;
  if (s_first > std::max(0, n - kVis)) s_first = std::max(0, n - kVis);
  if (s_first < 0) s_first = 0;
  SelectObject(dc, fSmall); SetTextColor(dc, cLine);
  if (s_first > 0) { RECT m{40, 152, kMenuW - 40, 176}; DrawTextA(dc, "more above", -1, &m, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX); }
  if (s_first + kVis < n) { RECT m{40, 176 + kVis * kStep - 8, kMenuW - 40, 176 + kVis * kStep + 14}; DrawTextA(dc, "more below", -1, &m, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX); }
  SelectObject(dc, fRow);
  for (int i = s_first; i < n && i < s_first + kVis; i++) {
    int y = 176 + (i - s_first) * kStep;
    if (i == g_row) { fill(40, y, kMenuW - 80, kBox, cSel); fill(40, y, 6, kBox, cLine); }
    SetTextColor(dc, cText);
    RECT a{70, y, kMenuW - 60, y + kBox};
    DrawTextA(dc, rows[i].label, -1, &a, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    if (rows[i].kind == kValue) {
      std::string v = RowValue(rows[i].id);
      if (i == g_row) v = "<  " + v + "  >";
      SetTextColor(dc, cValue);
      DrawTextA(dc, v.c_str(), -1, &a, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    }
  }
  // Explanation area
  fill(40, 480, kMenuW - 80, 140, cPanel);
  fill(40, 480, kMenuW - 80, 3, cLine);
  SelectObject(dc, fTip); SetTextColor(dc, cText);
  std::string help = rows.empty() ? "" : RowHelp(rows[g_row].id);
  RECT t{60, 490, kMenuW - 60, 616};
  DrawTextA(dc, help.c_str(), -1, &t, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
  // Footer
  SelectObject(dc, fSmall); SetTextColor(dc, cDim);
  RECT f{40, 630, kMenuW - 40, 690};
  DrawTextA(dc, g_menuKeys ? "PgUp / PgDn: tab     Arrows: choose and change     Enter: select     Esc or Insert: close"
                           : "LB / RB or LT / RT: tab     D-pad: choose and change     A: select     B: close", -1, &f, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
  GdiFlush();
  std::vector<uint32_t> rgba((size_t)kMenuW * kMenuH);
  const uint32_t* src = (const uint32_t*)bits;
  for (size_t i = 0; i < rgba.size(); i++) {
    uint32_t p = src[i];  // BGRA from GDI, alpha unused
    rgba[i] = 0xF0000000u | ((p & 0xFF) << 16) | (p & 0xFF00) | ((p >> 16) & 0xFF);
  }
  SelectObject(dc, oldFont); SelectObject(dc, oldBmp);
  DeleteObject(fTitle); DeleteObject(fTab); DeleteObject(fRow); DeleteObject(fTip); DeleteObject(fSmall);
  DeleteObject(bmp); DeleteDC(dc);
  XrMenuShow(rgba.data(), kMenuW, kMenuH);
  g_lastMenu.swap(rgba);
}
// Lab: the last menu picture as a BMP (what the headset gets).
static void MenuSaveBmp(const std::string& path) {
  if (g_lastMenu.empty()) return;
  FILE* f = fopen(path.c_str(), "wb"); if (!f) return;
  BITMAPFILEHEADER fh{}; BITMAPINFOHEADER ih{};
  ih.biSize = sizeof ih; ih.biWidth = kMenuW; ih.biHeight = -kMenuH; ih.biPlanes = 1; ih.biBitCount = 32;
  fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + (DWORD)g_lastMenu.size() * 4;
  fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f);
  for (uint32_t p : g_lastMenu) { uint32_t q = (p & 0xFF00FF00u) | ((p & 0xFF) << 16) | ((p >> 16) & 0xFF); fwrite(&q, 4, 1, f); }
  fclose(f);
}

static void MenuOpen() {
  std::lock_guard<std::mutex> l(g_menuMu);
  g_menuOpen = true; g_padSwallow = true;
  MenuDraw();
  Log("MENU opened");
  ScrLogDump(0);
}
static void MenuClose() {
  std::lock_guard<std::mutex> l(g_menuMu);
  g_menuOpen = false; g_padSwallow = true;
  XrMenuHide();
  Log("MENU closed");
}
// Returns true when the row asks to close the menu.
static bool MenuChange(int dir, bool select) {
  const auto& rows = g_tabs[g_tab].rows;
  if (rows.empty()) return false;
  int id = rows[g_row].id;
  auto step = [&](float& v, float s, float lo, float hi) { v = std::fmin(hi, std::fmax(lo, roundf((v + dir * s) / s) * s)); };
  if (select && rows[g_row].kind == kButton) {
    if (id == rRecenter) { XrRecenter(); Log("MENU recenter"); }
    else if (id == rReset) { g_set = Settings(); Log("MENU reset to defaults"); }
    else if (id == rClose) return true;
    else if (id == rSnapshot) { SnapshotStart(); Log("MENU snapshot in 2 s"); return true; }
    else if (id == rMotionCap) { CreateThread(nullptr, 0, MotionCapThread, nullptr, 0, nullptr); Log("MENU motion capture in 2 s"); return true; }
  } else if (dir != 0) {
    switch (id) {
      case rResolution: g_set.resPct = std::max(50, std::min(200, g_set.resPct + 10 * dir)); break;
      case rStageDist: step(g_set.stageDist, 0.05f, 0.4f, 3.0f); break;
      case rStageWidth: step(g_set.stageWidth, 0.05f, 0.6f, 4.0f); break;
      case rDepth: step(g_set.depth, 0.1f, 0.0f, 1.0f); break;  // build 56: over 100% far things need the eyes to diverge
      case rWorldSize: step(g_set.worldSize, 5.0f, 5.0f, 100.0f); break;
      case rCamLock: g_set.camLock = !g_set.camLock; break;
      case rPrompts: g_set.promptsWhole = !g_set.promptsWhole; break;
      case rSharpen: step(g_set.sharpen, 0.1f, 0.0f, 1.5f); break;
      case rRtLight: g_set.rtLight = !g_set.rtLight; break;
      case rStereo: g_set.stereo = g_set.stereo ? 0 : 1; break;   // Native / Rebuilt Stereo only (Own Stereo: lab command alteye 5)
      case rTickBlend: g_set.tickBlend = !g_set.tickBlend; break;
      case rRbMotion: g_set.rbMotion = !g_set.rbMotion; break;
      case rRbFilter: g_set.rbFilter = !g_set.rbFilter; break;
      case rRbTest: g_rbTest = (g_rbTest + (dir > 0 ? 1 : kRbTestN - 1)) % kRbTestN; break;
      case rPostScale: PerfCycle(g_set.postScale, kPostV, 8, dir); break;
      case rDlssModel: g_set.dlssModel = !g_set.dlssModel; break;
      case rShadows: PerfCycle(g_set.shadows, kShadowV, 5, dir); break;
      case rFog: PerfCycle(g_set.fog, kFogV, 4, dir); break;
      case rRefl: PerfCycle(g_set.refl, kReflV, 3, dir); break;
      case rWater: PerfCycle(g_set.water, kWaterV, 4, dir); break;
      case rScreenMode: g_set.screenMode = g_set.screenMode == 2 ? 1 : 2; break;
      case rPopOut: step(g_set.popOut, 0.1f, 0.0f, 1.0f); break;
      case rVoid: g_set.voidGreen = !g_set.voidGreen; break;
      case rSilFix: g_set.silFix = !g_set.silFix; break;
      case rHud3d: g_set.hud3d = (g_set.hud3d + (dir > 0 ? 1 : 2)) % 3; break;
      case rHudSize: step(g_set.hudSize, 0.05f, 0.4f, 2.0f); break;
      case rBdSkip: g_bdSkip = (g_bdSkip + (dir > 0 ? 1 : kBdCount - 1)) % kBdCount; BdApply(); break;
      case rBdEye: g_bdEye = (g_bdEye + (dir > 0 ? 1 : 2)) % 3; BdApply(); break;
      case rBdFit: g_cullFit = g_cullFit.load() == 2 ? 0 : 2; Log("BLOCKDEBUG shadow fit %d", g_cullFit.load()); break;
      case rMenuDist: step(g_set.menuDist, 0.05f, 0.4f, 3.0f); break;
      case rMenuWidth: step(g_set.menuWidth, 0.05f, 0.5f, 2.5f); break;
      case rMenuDrop: step(g_set.menuDrop, 0.05f, -0.5f, 0.8f); break;
      default: return false;
    }
  } else return false;
  SettingsSave();
  SettingsApply();
  if (id == rMenuDist || id == rMenuWidth || id == rMenuDrop) Log("MENU menu placement %.2f m wide at %.2f m, %.2f m down", g_set.menuWidth, g_set.menuDist, g_set.menuDrop);
  else if (id != rRecenter) Log("MENU %s -> %s", rows[g_row].label, RowValue(id).c_str());
  return false;
}

// ---------------- input: the game sees an idle pad and no keys while the menu is open ----------------
static bool PadBlocked() { return g_menuOpen.load() || g_padSwallow.load(); }
static bool KeysBlocked() { return g_menuOpen.load() || g_keysSwallow.load(); }
using XInputGetStateFn = DWORD(WINAPI*)(DWORD, void*);
static XInputGetStateFn g_origXInput, g_origXInputEx;
template <XInputGetStateFn* Orig>
static DWORD WINAPI HookXInput(DWORD pad, void* state) {
  ++g_padCalls;
  DWORD r = (*Orig)(pad, state);
  if (r == 0 && PadBlocked()) {
    DWORD packet = *(DWORD*)state;
    memset(state, 0, 16);
    *(DWORD*)state = packet;
    ++g_padBlocked;
  }
  return r;
}
using GetRawInputDataFn = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
static GetRawInputDataFn g_origRawData;
static std::atomic<uint64_t> g_rawDownBlocked[4];
static UINT WINAPI HookRawData(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT headerSize) {
  UINT r = g_origRawData(h, cmd, data, size, headerSize);
  if (data && cmd == RID_INPUT && r != (UINT)-1 && r >= sizeof(RAWINPUTHEADER) + sizeof(RAWKEYBOARD)) {
    RAWINPUT* ri = (RAWINPUT*)data;
    if (ri->header.dwType == RIM_TYPEKEYBOARD) {
      ++g_rawKeys;
      UINT vk = ri->data.keyboard.VKey;
      bool up = (ri->data.keyboard.Flags & RI_KEY_BREAK) != 0, blank = false;
      // A key whose press the game never saw also loses its release, so nothing sticks and Esc never pauses.
      if (vk < 256) {
        uint64_t bit = 1ull << (vk % 64);
        if (!up && KeysBlocked()) { g_rawDownBlocked[vk / 64].fetch_or(bit); blank = true; }
        else if (up && (g_rawDownBlocked[vk / 64].fetch_and(~bit) & bit)) blank = true;
      }
      if (blank) { ri->data.keyboard.MakeCode = 0; ri->data.keyboard.VKey = 0xFF; ++g_rawBlocked; }
    }
  }
  return r;
}
static void InstallInputHooks() {
  void* f = (void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetRawInputData");
  MH_STATUS a = f ? MH_CreateHook(f, (void*)&HookRawData, (void**)&g_origRawData) : MH_ERROR_FUNCTION_NOT_FOUND;
  MH_STATUS b = f ? MH_EnableHook(f) : MH_ERROR_FUNCTION_NOT_FOUND;
  Log("INPUT raw input hook %s %s", MH_StatusToString(a), MH_StatusToString(b));
  // The game ships its own XInput1_4.dll next to the exe; LoadLibrary finds that copy first, the same one the game loads.
  HMODULE x = LoadLibraryW(L"xinput1_4.dll");
  char path[MAX_PATH] = ""; if (x) GetModuleFileNameA(x, path, MAX_PATH);
  struct Item { const char* name; void* hook; void** orig; } items[] = {
      {"XInputGetState", (void*)&HookXInput<&g_origXInput>, (void**)&g_origXInput},
      {MAKEINTRESOURCEA(100), (void*)&HookXInput<&g_origXInputEx>, (void**)&g_origXInputEx},
  };
  for (auto& it : items) {
    void* p = x ? (void*)GetProcAddress(x, it.name) : nullptr;
    if (!p) continue;
    MH_STATUS s = MH_CreateHook(p, it.hook, it.orig), e = MH_EnableHook(p);
    Log("INPUT xinput hook %s in %s: %s %s", IS_INTRESOURCE(it.name) ? "ordinal 100" : it.name, path, MH_StatusToString(s), MH_StatusToString(e));
  }
}


// The game reads pads through Windows.Gaming.Input (Windows.Gaming.Input.dll is loaded, XInputGetState is never
// called: RigB 2026-12-04). As in RiftApartVR: hook the shared implementation of IGamepad::GetCurrentReading
// (slot 8) and IRawGameController::GetCurrentReading (slot 13), reached through a controller the mod asks for.
// Needs a pad connected, so it is retried every second until it takes.
struct GamepadReading { uint64_t timestamp; uint32_t buttons; uint32_t pad; double lt, rt, lx, ly, rx, ry; };
using WgiGamepadReadFn = HRESULT(STDMETHODCALLTYPE*)(void*, GamepadReading*);
using WgiRawReadFn = HRESULT(STDMETHODCALLTYPE*)(void*, UINT32, uint8_t*, UINT32, int*, UINT32, double*, uint64_t*);
static WgiGamepadReadFn g_origWgiGamepad;
static WgiRawReadFn g_origWgiRaw;
static HRESULT STDMETHODCALLTYPE HookWgiGamepad(void* self, GamepadReading* out) {
  HRESULT r = g_origWgiGamepad(self, out);
  ++g_wgiCalls;
  if (SUCCEEDED(r) && out && PadBlocked()) { out->buttons = 0; out->lt = out->rt = out->lx = out->ly = out->rx = out->ry = 0; ++g_wgiBlocked; }
  return r;
}
static HRESULT STDMETHODCALLTYPE HookWgiRaw(void* self, UINT32 nb, uint8_t* b, UINT32 ns, int* sw, UINT32 na, double* a, uint64_t* t) {
  HRESULT r = g_origWgiRaw(self, nb, b, ns, sw, na, a, t);
  ++g_wgiRawCalls;
  static double lastAxes[16];  // rest values differ by controller: axes hold what they read before the menu opened
  if (SUCCEEDED(r)) {
    if (PadBlocked()) {
      if (b) memset(b, 0, nb);
      if (sw) memset(sw, 0, ns * sizeof(int));
      if (a) memcpy(a, lastAxes, std::min<UINT32>(na, 16) * sizeof(double));
    } else if (a) memcpy(lastAxes, a, std::min<UINT32>(na, 16) * sizeof(double));
  }
  return r;
}
struct ComLike { void** vt; };
static void InstallWgiHooks() {
  static bool padDone = false, rawDone = false, failed = false, inited = false;
  if ((padDone && rawDone) || failed) return;
  HMODULE combase = LoadLibraryW(L"combase.dll");
  using RoInitFn = HRESULT(WINAPI*)(int);
  using RoGetFactoryFn = HRESULT(WINAPI*)(void*, const GUID&, void**);
  using MakeStringFn = HRESULT(WINAPI*)(const wchar_t*, UINT32, void**);
  auto roInit = combase ? (RoInitFn)GetProcAddress(combase, "RoInitialize") : nullptr;
  auto roFactory = combase ? (RoGetFactoryFn)GetProcAddress(combase, "RoGetActivationFactory") : nullptr;
  auto makeString = combase ? (MakeStringFn)GetProcAddress(combase, "WindowsCreateString") : nullptr;
  if (!roInit || !roFactory || !makeString) { failed = true; Log("WGI combase functions missing"); return; }
  if (!inited) { roInit(1); inited = true; }  // multithreaded, on the mod's own menu thread
  auto firstOf = [&](const wchar_t* cls, const GUID& iid) -> ComLike* {
    void* name = nullptr;
    if (FAILED(makeString(cls, (UINT32)wcslen(cls), &name))) return nullptr;
    ComLike* statics = nullptr;
    if (FAILED(roFactory(name, iid, (void**)&statics)) || !statics) return nullptr;
    ComLike* vec = nullptr;
    using GetVecFn = HRESULT(STDMETHODCALLTYPE*)(void*, ComLike**);
    if (FAILED(((GetVecFn)statics->vt[10])(statics, &vec)) || !vec) return nullptr;
    UINT32 n = 0;
    using SizeFn = HRESULT(STDMETHODCALLTYPE*)(void*, UINT32*);
    ((SizeFn)vec->vt[7])(vec, &n);
    if (!n) return nullptr;
    ComLike* item = nullptr;
    using GetAtFn = HRESULT(STDMETHODCALLTYPE*)(void*, UINT32, ComLike**);
    if (FAILED(((GetAtFn)vec->vt[6])(vec, 0, &item))) return nullptr;
    return item;
  };
  static const GUID kGamepadStatics{0x8BBCE529, 0xD49C, 0x39E9, {0x95, 0x60, 0xE4, 0x7D, 0xDE, 0x96, 0xB7, 0xC8}};
  static const GUID kRawStatics{0xEB8D0792, 0xE95A, 0x4B19, {0xAF, 0xC7, 0x0A, 0x59, 0xF8, 0xBF, 0x75, 0x9E}};
  if (!padDone) if (ComLike* p = firstOf(L"Windows.Gaming.Input.Gamepad", kGamepadStatics)) {
    void* f = p->vt[8];
    MH_STATUS a = MH_CreateHook(f, (void*)&HookWgiGamepad, (void**)&g_origWgiGamepad), b = MH_EnableHook(f);
    Log("WGI gamepad hook %s %s", MH_StatusToString(a), MH_StatusToString(b));
    padDone = true;
  }
  if (!rawDone) if (ComLike* p = firstOf(L"Windows.Gaming.Input.RawGameController", kRawStatics)) {
    void* f = p->vt[13];
    MH_STATUS a = MH_CreateHook(f, (void*)&HookWgiRaw, (void**)&g_origWgiRaw), b = MH_EnableHook(f);
    Log("WGI raw controller hook %s %s", MH_StatusToString(a), MH_StatusToString(b));
    rawDone = true;
  }
}

// Every 16 ms: read the pad under the hooks, and the keys while the game's window is really in front.
static bool GameInFront() {
  DWORD pid = 0; HWND f = GetForegroundWindow();
  if (f) GetWindowThreadProcessId(f, &pid);
  return pid == GetCurrentProcessId();
}
static void PollMenu() {
  XInputGetStateFn get = g_origXInput;
  struct { DWORD packet; WORD buttons; uint8_t lt, rt; short lx, ly, rx, ry; } st{};
  WORD buttons = 0; short lx = 0, ly = 0; uint8_t lt = 0, rt = 0;
  if (get) for (DWORD pad = 0; pad < 4; ++pad) if (get(pad, &st) == 0) {
    buttons |= st.buttons; lt = std::max(lt, st.lt); rt = std::max(rt, st.rt);
    if (abs(st.lx) > abs(lx)) lx = st.lx;
    if (abs(st.ly) > abs(ly)) ly = st.ly;
  }
  bool front = GameInFront();
  auto key = [front](int vk) { return front && (GetAsyncKeyState(vk) & 0x8000) != 0; };
  ULONGLONG now = GetTickCount64();
  // Insert opens and closes, on the press only.
  static bool keyWas = false;
  bool keyNow = key(VK_INSERT);
  bool anyNav = keyNow || key(VK_UP) || key(VK_DOWN) || key(VK_LEFT) || key(VK_RIGHT) || key(VK_RETURN) || key(VK_ESCAPE) || key(VK_PRIOR) || key(VK_NEXT);
  if (g_keysSwallow && !g_menuOpen && !anyNav) g_keysSwallow = false;
  if (keyNow && !keyWas) {
    keyWas = true; g_menuKeys = true;
    if (g_menuOpen) { MenuClose(); g_keysSwallow = true; } else MenuOpen();
    return;
  }
  keyWas = keyNow;
  // Both sticks clicked and held 0.5 s.
  static ULONGLONG since = 0; static bool fired = false;
  bool held = (buttons & 0x00C0) == 0x00C0;
  if (!held) { since = 0; fired = false; }
  else if (!since) since = now;
  else if (!fired && now - since >= 500) { fired = true; g_menuKeys = false; if (g_menuOpen) MenuClose(); else MenuOpen(); return; }
  // After closing, the game sees nothing until every button is released.
  if (g_padSwallow && !g_menuOpen && buttons == 0 && lt < 30 && rt < 30 && abs(lx) < 8000 && abs(ly) < 8000) g_padSwallow = false;
  if (!g_menuOpen) return;
  enum { kUp, kDown, kLeft, kRight, kA, kB, kTabL, kTabR, kCount };
  bool pad[kCount] = {(buttons & 1) || ly > 16000, (buttons & 2) || ly < -16000, (buttons & 4) || lx < -16000, (buttons & 8) || lx > 16000,
                      (buttons & 0x1000) != 0, (buttons & 0x2000) != 0, (buttons & 0x0100) || lt > 120, (buttons & 0x0200) || rt > 120};
  bool kb[kCount] = {key(VK_UP), key(VK_DOWN), key(VK_LEFT), key(VK_RIGHT), key(VK_RETURN), key(VK_ESCAPE), key(VK_PRIOR), key(VK_NEXT)};
  static ULONGLONG next[kCount]; static bool was[kCount];
  bool redraw = false;
  for (int i = 0; i < kCount; i++) {
    bool down = pad[i] || kb[i];
    if (pad[i]) g_menuKeys = false; else if (kb[i]) g_menuKeys = true;
    bool press = false;
    if (down && !was[i]) { press = true; next[i] = now + 400; }
    else if (down && i <= kRight && now >= next[i]) { press = true; next[i] = now + 150; }  // repeat after a short hold
    was[i] = down;
    if (!press) continue;
    std::unique_lock<std::mutex> l(g_menuMu);
    int n = (int)g_tabs[g_tab].rows.size();
    switch (i) {
      case kUp: g_row = (g_row + n - 1) % n; break;
      case kDown: g_row = (g_row + 1) % n; break;
      case kLeft: MenuChange(-1, false); break;
      case kRight: MenuChange(1, false); break;
      case kA: if (MenuChange(0, true)) { l.unlock(); MenuClose(); return; } break;
      case kB: l.unlock(); MenuClose(); if (kb[kB]) g_keysSwallow = true; return;
      case kTabL: g_tab = (g_tab + (int)g_tabs.size() - 1) % (int)g_tabs.size(); g_row = 0; break;
      case kTabR: g_tab = (g_tab + 1) % (int)g_tabs.size(); g_row = 0; break;
    }
    redraw = true;
  }
  if (redraw && g_menuOpen) { std::lock_guard<std::mutex> l(g_menuMu); MenuDraw(); }
}
static DWORD WINAPI MenuThread(void*) {
  for (int i = 0;; i++) {
    Sleep(16);
    if (i % 60 == 0) InstallWgiHooks();
    if (g_vrOn && XrRunning()) PollMenu();
  }
}
