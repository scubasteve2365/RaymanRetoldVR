// Prompt holes fix (build 58, Steve's "scenery holes" in world prompts, 2026-12-15).
//
// World prompts (door "Enter", counters, Teensie bubbles) are UI draws that read the eye's render-size scene depth
// (an R16_FLOAT texture, RE_NOTES "Prompt holes") at a screen position worked out from another camera: the game's flat
// camera in Native, so parts of the prompt fall "behind" scenery and Rayman and get cut out. While the HUD texture is
// the bound target (hud.cpp redirect), this points every descriptor of such a depth texture in the UI draws' tables at
// a full-size texture of "far", so prompts are never cut.
//
// The game's command lists carry their own dispatch table (list + 0x588) that sends Draw, DrawIndexed and the root
// table calls straight into the GPU driver (nvwgf2umx.dll on NVIDIA), past D3D12Core, so those are hooked at the
// functions the list's own table names, found at the first HUD bind.
#include <windows.h>
#include <d3d12.h>
#include <atomic>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>
#include "MinHook.h"

void Log(const char* fmt, ...);
bool UiProbeArmed();

static std::atomic<int> g_on{-1};
// Root parameters scanned for the prompt's depth. Build 58 found it in table 4 (hub, menus). Build 74 (Steve, build 73:
// silhouettes on the Stink Bog wind effect): in levels it is in table 2 (RigB 16:24 to 16:52: 0 reads a frame with
// table 4 only, in Screen and in 3D world alike; table 2 holds the 2475x1393 / 1238x697 depth), so nothing was swapped
// there. Tables 2 and 4 are scanned in every mode. Lab `promptmask <mask>`, `promptscreen <mask>` (Screen view only).
static std::atomic<int> g_mask{0x14};
static std::atomic<int> g_screenMask{0x14}, g_screenOn{0};
static std::atomic<long long> g_qpc{0}, g_reads{0};
static std::atomic<void*> g_list{nullptr};
static std::atomic<SIZE_T> g_tab[16];
static ID3D12Device* g_dev;
static UINT g_step;
static void* g_coreVt[96];
static bool g_ready, g_drvDone;
static std::atomic<long long> g_swaps{0}, g_frames{0};

void PromptFixScreen(int on) { if (g_screenOn.exchange(on) != on) Log("PROMPTFIX Screen view %d: scans mask %x", on, on ? g_screenMask.load() : g_mask.load()); }
void PromptFixScreenMask(int m) { g_screenMask = m; Log("PROMPTFIX Screen view mask %x", m); }
void PromptFixMask(int m) { g_mask = m; Log("PROMPTFIX scans root parameters mask %x", m); }
void PromptFixSet(int on) { if (g_on.exchange(on ? 1 : 0) == (on ? 1 : 0)) return; Log("PROMPTFIX %s", on ? "on: world prompts are not cut by scenery" : "off: world prompts as the game draws them"); }
int PromptFixOn() { return g_on.load(); }

// ---- the depth views: descriptor bytes of every render-size R16_FLOAT 2D view the game makes ----
struct Key { uint64_t q[4]; bool operator==(const Key& o) const { return !memcmp(q, o.q, sizeof q); } };
struct KeyHash { size_t operator()(const Key& k) const { return (size_t)(k.q[0] * 0x9E3779B97F4A7C15ull ^ k.q[1] ^ (k.q[2] << 1) ^ (k.q[3] << 3)); } };
struct Size2 { UINT64 w; UINT h; };
static std::mutex g_keyLock;
static std::unordered_map<Key, Size2, KeyHash> g_keys;
static bool ReadKey(SIZE_T addr, Key* k) {
  __try { memset(k, 0, sizeof *k); memcpy(k->q, (const void*)addr, g_step < 32 ? g_step : 32); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void PromptFixNoteSrv(ID3D12Resource* r, const D3D12_SHADER_RESOURCE_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h) {
  if (!r || !v || v->Format != DXGI_FORMAT_R16_FLOAT || v->ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D || !g_step) return;
  D3D12_RESOURCE_DESC d = r->GetDesc();
  if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.Width < 1024 || d.Height < 512) return;
  Key k; if (!ReadKey(h.ptr, &k)) return;
  std::lock_guard<std::mutex> l(g_keyLock);
  if (g_keys.size() > 8192) g_keys.clear();
  g_keys[k] = {d.Width, d.Height};
}

// ---- shader-visible heaps, to turn a table's GPU handle into the CPU address of its descriptors ----
struct Heap { ID3D12DescriptorHeap* p; UINT64 gpu; SIZE_T cpu; UINT n; };
static std::mutex g_heapLock;
static Heap g_heaps[16]; static std::atomic<int> g_heapN{0};
void PromptFixHeaps(UINT n, ID3D12DescriptorHeap* const* hs) {
  for (UINT i = 0; i < n; i++) {
    ID3D12DescriptorHeap* p = hs[i]; if (!p) continue;
    int c = g_heapN.load(); bool known = false;
    for (int j = 0; j < c; j++) if (g_heaps[j].p == p) { known = true; break; }
    if (known) continue;
    D3D12_DESCRIPTOR_HEAP_DESC d = p->GetDesc();
    if (d.Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV || !(d.Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE)) continue;
    std::lock_guard<std::mutex> l(g_heapLock);
    c = g_heapN.load(); if (c >= 16) continue;
    g_heaps[c] = {p, p->GetGPUDescriptorHandleForHeapStart().ptr, p->GetCPUDescriptorHandleForHeapStart().ptr, d.NumDescriptors};
    g_heapN = c + 1;
  }
}
static SIZE_T CpuOf(UINT64 gpu) {
  int c = g_heapN.load();
  for (int j = c - 1; j >= 0; j--) { const Heap& h = g_heaps[j]; if (gpu >= h.gpu && gpu < h.gpu + (UINT64)h.n * g_step) return h.cpu + (SIZE_T)(gpu - h.gpu); }
  return 0;
}

// ---- far textures (full size: the prompt shader reads the depth by texel) ----
struct Far { UINT64 w; UINT h; ID3D12Resource* r; SIZE_T cpu; };
static std::mutex g_farLock;
static std::vector<Far> g_far;
static ID3D12DescriptorHeap* g_farHeap;
// In video memory, cleared on the game's list right before the first draw that uses it (a far texture in system
// memory cost 8 ms a frame in Native: build 58x launch 8).
static ID3D12DescriptorHeap* g_farRtvHeap; static UINT g_rtvStep;
static SIZE_T FarFor(UINT64 w, UINT h, ID3D12GraphicsCommandList* cl) {
  std::lock_guard<std::mutex> l(g_farLock);
  for (auto& f : g_far) if (f.w == w && f.h == h) return f.cpu;
  if (!g_dev || !cl || g_far.size() >= 8) return 0;
  if (!g_farHeap) { D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 8; if (FAILED(g_dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_farHeap)))) return 0; }
  if (!g_farRtvHeap) { D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = 8; if (FAILED(g_dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_farRtvHeap)))) return 0; g_rtvStep = g_dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); }
  D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = w; rd.Height = h; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
  rd.Format = DXGI_FORMAT_R16_FLOAT; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  const float kFar = 60000.f;
  D3D12_CLEAR_VALUE cv{}; cv.Format = DXGI_FORMAT_R16_FLOAT; cv.Color[0] = cv.Color[1] = cv.Color[2] = cv.Color[3] = kFar;
  ID3D12Resource* r = nullptr;
  HRESULT hr = g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&r));
  if (FAILED(hr)) { Log("PROMPTFIX could not make the far texture %llux%u hr %08lx", w, h, (unsigned long)hr); return 0; }
  D3D12_CPU_DESCRIPTOR_HANDLE rtv = g_farRtvHeap->GetCPUDescriptorHandleForHeapStart(); rtv.ptr += g_far.size() * g_rtvStep;
  g_dev->CreateRenderTargetView(r, nullptr, rtv);
  cl->ClearRenderTargetView(rtv, cv.Color, 0, nullptr);
  D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = r; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  cl->ResourceBarrier(1, &b);
  D3D12_CPU_DESCRIPTOR_HANDLE c = g_farHeap->GetCPUDescriptorHandleForHeapStart(); c.ptr += g_far.size() * g_step;
  D3D12_SHADER_RESOURCE_VIEW_DESC v{}; v.Format = DXGI_FORMAT_R16_FLOAT; v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; v.Texture2D.MipLevels = 1;
  g_dev->CreateShaderResourceView(r, &v, c);
  g_far.push_back({w, h, r, c.ptr});
  Log("PROMPTFIX far depth texture %llux%u made (video memory, cleared on list %p)", w, h, (void*)cl);
  return c.ptr;
}

// ---- per HUD bind ----
static std::mutex g_scanLock;
static std::vector<SIZE_T> g_scanned;
// The game sets some tables (the one with the depth among them) before it binds the UI target, so the last tables of
// every list are kept (a small table hashed by list; a clash only loses that list's tables until they are set again).
struct ListTabs { std::atomic<void*> cl{nullptr}; std::atomic<SIZE_T> t[16]; };
static ListTabs g_lt[1024];
static ListTabs& LtOf(void* cl) { return g_lt[((uintptr_t)cl >> 6) & 1023]; }
void PromptFixTable(void* cl, UINT i, UINT64 gpu) {
  if (i >= 16 || g_on.load(std::memory_order_relaxed) != 1) return;
  SIZE_T c = CpuOf(gpu);
  ListTabs& e = LtOf(cl);
  if (e.cl.load(std::memory_order_relaxed) != cl) { for (auto& t : e.t) t.store(0, std::memory_order_relaxed); e.cl.store(cl, std::memory_order_relaxed); }
  e.t[i].store(c, std::memory_order_relaxed);
  if (cl == g_list.load(std::memory_order_relaxed)) g_tab[i] = c;
}
static void DrawTime(LARGE_INTEGER q0);
void PromptFixDraw(void* cl) {
  if (cl != g_list.load(std::memory_order_relaxed) || g_on.load() != 1) return;
  LARGE_INTEGER q0; QueryPerformanceCounter(&q0);
  std::lock_guard<std::mutex> l(g_scanLock);
  int mask = g_screenOn.load() ? g_screenMask.load() : g_mask.load();
  for (int i = 0; i < 16; i++) {
    if (!(mask & (1 << i))) continue;
    SIZE_T t = g_tab[i].load(); if (!t) continue;
    bool seen = false; for (SIZE_T s : g_scanned) if (s == t) { seen = true; break; }
    if (seen) continue;
    g_scanned.push_back(t);
    for (UINT k = 0; k < 16; k++) {
      SIZE_T a = t + (SIZE_T)k * g_step; Key key; if (!ReadKey(a, &key)) break; g_reads++;
      Size2 sz; { std::lock_guard<std::mutex> kl(g_keyLock); auto it = g_keys.find(key); if (it == g_keys.end()) continue; sz = it->second; }
      SIZE_T farH = FarFor(sz.w, sz.h, (ID3D12GraphicsCommandList*)cl); if (!farH) continue;
      D3D12_CPU_DESCRIPTOR_HANDLE dst{a}, src{farH};
      g_dev->CopyDescriptorsSimple(1, dst, src, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
      { static std::atomic<int> seenIdx{0}; int bit = 1 << i; if (!(seenIdx.fetch_or(bit) & bit)) Log("PROMPTFIX first swap from root table %d (%llux%u)", i, sz.w, sz.h); }
      long long n = ++g_swaps; if (n <= 3 || n % 20000 == 0) Log("PROMPTFIX depth view in a UI table pointed at far (%llux%u), %lld so far in %lld HUD frames", sz.w, sz.h, n, g_frames.load());
    }
  }
  DrawTime(q0);
}
static void DrawTime(LARGE_INTEGER q0) { LARGE_INTEGER q1, f; QueryPerformanceCounter(&q1); QueryPerformanceFrequency(&f); g_qpc += (q1.QuadPart - q0.QuadPart) * 1000000 / f.QuadPart; }
static void ClearSession() { for (auto& t : g_tab) t = 0; std::lock_guard<std::mutex> l(g_scanLock); g_scanned.clear(); }

// ---- hooks used when the lab probe (uiprobe.cpp) does not own them ----
typedef void(STDMETHODCALLTYPE* CreateSrvFn)(ID3D12Device*, ID3D12Resource*, const D3D12_SHADER_RESOURCE_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
typedef void(STDMETHODCALLTYPE* HeapsFn)(ID3D12GraphicsCommandList*, UINT, ID3D12DescriptorHeap* const*);
typedef HRESULT(STDMETHODCALLTYPE* CloseFn)(ID3D12GraphicsCommandList*);
typedef void(STDMETHODCALLTYPE* DrawFn)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT);
typedef void(STDMETHODCALLTYPE* DrawIdxFn)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, INT, UINT);
typedef void(STDMETHODCALLTYPE* TableFn)(ID3D12GraphicsCommandList*, UINT, D3D12_GPU_DESCRIPTOR_HANDLE);
static CreateSrvFn o_srv; static HeapsFn o_heaps; static CloseFn o_close; static DrawFn o_draw; static DrawIdxFn o_drawIdx; static TableFn o_table;
void PromptFixClosed(void* cl) { ListTabs& e = LtOf(cl); if (e.cl.load() == cl) e.cl = nullptr; if (cl == g_list.load()) { g_list = nullptr; ClearSession(); } }
static void STDMETHODCALLTYPE PSrv(ID3D12Device* d, ID3D12Resource* r, const D3D12_SHADER_RESOURCE_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h) { o_srv(d, r, v, h); PromptFixNoteSrv(r, v, h); }
static void STDMETHODCALLTYPE PHeaps(ID3D12GraphicsCommandList* cl, UINT n, ID3D12DescriptorHeap* const* hs) { o_heaps(cl, n, hs); PromptFixHeaps(n, hs); }
static HRESULT STDMETHODCALLTYPE PClose(ID3D12GraphicsCommandList* cl) { PromptFixClosed(cl); return o_close(cl); }
static void STDMETHODCALLTYPE PDraw(ID3D12GraphicsCommandList* cl, UINT a, UINT b, UINT c, UINT d) { PromptFixDraw(cl); o_draw(cl, a, b, c, d); }
static void STDMETHODCALLTYPE PDrawIdx(ID3D12GraphicsCommandList* cl, UINT a, UINT b, UINT c, INT d, UINT e) { PromptFixDraw(cl); o_drawIdx(cl, a, b, c, d, e); }
static void STDMETHODCALLTYPE PTable(ID3D12GraphicsCommandList* cl, UINT i, D3D12_GPU_DESCRIPTOR_HANDLE g) { o_table(cl, i, g); PromptFixTable(cl, i, g.ptr); }

void PromptFixInstall(void* devv, void* listv) {
  g_dev = (ID3D12Device*)devv; g_step = g_dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  void** lv = *reinterpret_cast<void***>(listv);
  for (int i = 0; i < 96; i++) g_coreVt[i] = lv[i];  // our list's table: D3D12Core's functions (the game's lists may differ)
  if (UiProbeArmed()) { g_ready = true; Log("PROMPTFIX ready (lab probe owns the hooks)"); return; }
  void** dv = *reinterpret_cast<void***>(devv);
  MH_STATUS a = MH_CreateHook(dv[18], (void*)&PSrv, (void**)&o_srv); if (a == MH_OK) a = MH_EnableHook(dv[18]);
  MH_STATUS b = MH_CreateHook(lv[28], (void*)&PHeaps, (void**)&o_heaps); if (b == MH_OK) b = MH_EnableHook(lv[28]);
  MH_STATUS c = MH_CreateHook(lv[9], (void*)&PClose, (void**)&o_close); if (c == MH_OK) c = MH_EnableHook(lv[9]);
  g_ready = a == MH_OK && b == MH_OK && c == MH_OK;
  Log("PROMPTFIX hooks: CreateShaderResourceView %s, SetDescriptorHeaps %s, Close %s (%s)", MH_StatusToString(a), MH_StatusToString(b), MH_StatusToString(c), g_ready ? "ready" : "not ready, fix off");
}
// The HUD texture was just bound on cl (hud.cpp). The first time, hook Draw, DrawIndexed and the root table call
// where the game's list table points.
void PromptFixBind(void* cl) {
  if (!g_ready) return;
  if (g_list.load() != cl) { ClearSession(); ListTabs& e = LtOf(cl); if (e.cl.load() == cl) for (int i = 0; i < 16; i++) g_tab[i] = e.t[i].load(); g_list = cl; }
  long long fr = ++g_frames;
  if (fr % 720 == 0) { Log("PROMPTFIX cost: %.1f us and %.0f descriptor reads per HUD frame (last 720)", g_qpc.exchange(0) / 720.0, g_reads.exchange(0) / 720.0); }
  if (g_drvDone || UiProbeArmed()) return;
  g_drvDone = true;
  void** v = *reinterpret_cast<void***>(cl);
  MH_STATUS s12 = MH_UNKNOWN, s13 = MH_UNKNOWN, s32;
  // Draw / DrawIndexed in D3D12Core are hooked by hud.cpp, which calls PromptFixDraw; only a separate driver function needs a hook.
  if (v[12] != g_coreVt[12]) { s12 = MH_CreateHook(v[12], (void*)&PDraw, (void**)&o_draw); if (s12 == MH_OK) s12 = MH_EnableHook(v[12]); }
  if (v[13] != g_coreVt[13]) { s13 = MH_CreateHook(v[13], (void*)&PDrawIdx, (void**)&o_drawIdx); if (s13 == MH_OK) s13 = MH_EnableHook(v[13]); }
  s32 = MH_CreateHook(v[32], (void*)&PTable, (void**)&o_table); if (s32 == MH_OK) s32 = MH_EnableHook(v[32]);
  Log("PROMPTFIX game list table %p: Draw %s (%s), DrawIndexed %s (%s), SetGraphicsRootDescriptorTable %s (%s)", (void*)v,
      v[12] != g_coreVt[12] ? "driver" : "D3D12Core", MH_StatusToString(s12), v[13] != g_coreVt[13] ? "driver" : "D3D12Core", MH_StatusToString(s13),
      v[32] != g_coreVt[32] ? "driver" : "D3D12Core", MH_StatusToString(s32));
}
void PromptFixUnbind(void* cl) { if (cl == g_list.load()) { g_list = nullptr; ClearSession(); } }
