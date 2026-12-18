// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
//
// Lab probe (prompt holes, 2026-12-15): which textures the game's UI draws read. World prompts (door "Enter", counters,
// Teensie bubbles) get scenery-shaped holes on the HUD panel; the bound UI depth buffer is not the cause (lab notes
// "In-world prompts"), so the prompt shader samples a depth texture of its own. This file tracks shader resource views
// (where they are made and copied to), root signatures and the descriptor tables a command list binds, and logs them for
// each draw into the HUD texture. Armed only when the game folder holds vrlab_uiprobe.txt (lab only; the descriptor
// tracking costs CPU). System d3d12 vtables only, never game code.
#include <windows.h>
#include <d3d12.h>
#include <MinHook.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <unordered_set>
void PromptFixNoteSrv(ID3D12Resource* r, const D3D12_SHADER_RESOURCE_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h); void PromptFixHeaps(UINT n, ID3D12DescriptorHeap* const* hs);
void PromptFixClosed(void* cl); void PromptFixTable(void* cl, UINT i, UINT64 gpu);
// Lab 58v: the game's lists dispatch Draw / Dispatch / root bindings / PSO straight into the NVIDIA driver
// (nvwgf2umx.dll functions in the list's own table), past the D3D12Core functions the mod hooked. The driver
// functions get the same detours through a per-slot wrapper that tells the detour which original to call.
typedef unsigned long long u64;
static thread_local int t_viaDrv = 0;
static void* g_drvTramp[96]; static void* g_drvDetour[96];
void* UiOrig(int slot, void* core) { if (t_viaDrv == slot) { t_viaDrv = 0; return g_drvTramp[slot]; } return core; }
void UiRegisterDetour(int slot, void* fn) { if (slot >= 0 && slot < 96) g_drvDetour[slot] = fn; }
template <int S> static void STDMETHODCALLTYPE DrvWrap(void* cl, u64 a, u64 b, u64 c, u64 d, u64 e) {
  int was = t_viaDrv; t_viaDrv = S;
  ((void(STDMETHODCALLTYPE*)(void*, u64, u64, u64, u64, u64))g_drvDetour[S])(cl, a, b, c, d, e);
  t_viaDrv = was;
}
static void* DrvWrapFor(int s) {
  switch (s) { case 12: return (void*)&DrvWrap<12>; case 13: return (void*)&DrvWrap<13>; case 14: return (void*)&DrvWrap<14>; case 25: return (void*)&DrvWrap<25>;
    case 30: return (void*)&DrvWrap<30>; case 32: return (void*)&DrvWrap<32>; case 36: return (void*)&DrvWrap<36>; case 38: return (void*)&DrvWrap<38>;
    case 40: return (void*)&DrvWrap<40>; case 79: return (void*)&DrvWrap<79>; }
  return nullptr;
}

extern void Log(const char* fmt, ...);
unsigned long long CapturePresentCount();
bool HudDrawingNow();

namespace {
using CreateSrvFn = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, const D3D12_SHADER_RESOURCE_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
using CopySimpleFn = void(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_DESCRIPTOR_HEAP_TYPE);
using CopyFn = void(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, D3D12_DESCRIPTOR_HEAP_TYPE);
using CreateRsFn = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, const void*, SIZE_T, REFIID, void**);
using SetHeapsFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, ID3D12DescriptorHeap* const*);
using SetRsFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12RootSignature*);
using SetTableFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, D3D12_GPU_DESCRIPTOR_HANDLE);
using SetVaFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, D3D12_GPU_VIRTUAL_ADDRESS);
using SetPsoFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12PipelineState*);
using Set32sFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, const void*, UINT);
CreateSrvFn o_createSrv; CopySimpleFn o_copySimple; CopyFn o_copy; CreateRsFn o_createRs;
SetHeapsFn o_setHeaps; SetRsFn o_setRs; SetTableFn o_setTable; SetVaFn o_setSrv, o_setCbv; SetPsoFn o_setPso; Set32sFn o_set32s;

std::atomic<bool> g_armed{false};
UINT g_step = 32;  // CBV_SRV_UAV descriptor size
struct Srv { ID3D12Resource* res; DXGI_FORMAT fmt; uint8_t dim; bool hasDesc; D3D12_SHADER_RESOURCE_VIEW_DESC desc; };
std::mutex g_srvLock;
std::unordered_map<SIZE_T, Srv> g_srv;   // CPU handle -> view
std::atomic<uint64_t> g_srvMade{0}, g_srvCopied{0};

struct Range { uint8_t type; UINT n, reg, space, off; };
struct Param { uint8_t type; UINT reg, space, num; std::vector<Range> ranges; };
std::mutex g_rsLock;
std::unordered_map<void*, std::vector<Param>> g_rs;

struct HeapInfo { SIZE_T cpu; UINT64 gpu; UINT n; };
std::mutex g_heapLock;
std::unordered_map<ID3D12DescriptorHeap*, HeapInfo> g_heaps;

struct ListState { int type = -1; uint32_t draws = 0; ID3D12DescriptorHeap* heap = nullptr; void* rs = nullptr; void* pso = nullptr; UINT64 table[64] = {}; UINT64 va[64] = {}; uint32_t k[64][4] = {}; };
// Global, not per thread: the engine records one list on several threads (job system), seen 2026-12-15.
std::mutex g_listLock;
std::unordered_map<ID3D12GraphicsCommandList*, ListState> t_lists(4096);
ListState* FindLS(ID3D12GraphicsCommandList* cl) { std::lock_guard<std::mutex> l(g_listLock); auto it = t_lists.find(cl); return it == t_lists.end() ? nullptr : &it->second; }

// ---- the fix (lab "uidepth 1 [value]"): HUD draws read a far depth instead of the eye's scene depth ----
// Views of depth resources (ALLOW_DEPTH_STENCIL) are remembered by CPU handle, through copies too. While the HUD texture
// is the render target on this thread (HudDrawingNow), a copy or creation of such a view is pointed at our own 1x1
// texture holding the value (0 = far with the game's reversed Z), so the prompt's depth test never cuts it.

std::atomic<int> g_fix{0};
std::atomic<float> g_fixVal{0.0f};
std::atomic<uint64_t> g_fixCopies{0}, g_fixCreates{0}, g_hudDepthSeen{0};
struct DepthView { ID3D12Resource* res; D3D12_SHADER_RESOURCE_VIEW_DESC desc; };
std::mutex g_depLock;
std::unordered_map<SIZE_T, DepthView> g_dep;   // CPU handle -> view of a depth resource
ID3D12Device* g_dev;
ID3D12DescriptorHeap* g_farHeap; UINT g_farN;
struct Far { DXGI_FORMAT fmt; UINT dim; UINT slices; ID3D12Resource* res; SIZE_T h; float val; UINT64 w; UINT hgt; };
std::vector<Far> g_far;
uint16_t HalfOf(float f) { uint32_t x; memcpy(&x, &f, 4); uint32_t sgn = (x >> 16) & 0x8000; int e = (int)((x >> 23) & 0xFF) - 127 + 15; uint32_t m = (x >> 13) & 0x3FF;
  if (e <= 0) return (uint16_t)sgn; if (e >= 31) return (uint16_t)(sgn | 0x7C00); return (uint16_t)(sgn | (e << 10) | m); }
// Lab census and swap (uitex / uiswap): every texture the HUD's descriptor copies point at, and one picked to be replaced.
std::atomic<int> g_census{0};
std::atomic<ID3D12Resource*> g_swapRes{nullptr};
std::atomic<float> g_swapVal{0.0f};
std::atomic<uint64_t> g_swapN{0};
std::atomic<UINT64> g_swapW{0}; std::atomic<UINT> g_swapH{0}; std::atomic<int> g_swapF{0};
struct CensusEntry { DXGI_FORMAT fmt; uint8_t dim; uint64_t n; };
std::mutex g_censusLock;
std::unordered_map<ID3D12Resource*, CensusEntry> g_censusMap;
void CensusNote(ID3D12Resource* r, DXGI_FORMAT f, uint8_t dim) {
  if (!g_census.load()) return;
  std::lock_guard<std::mutex> l(g_censusLock); auto& e = g_censusMap[r]; e.fmt = f; e.dim = dim; e.n++;
}
SIZE_T FarView(const D3D12_SHADER_RESOURCE_VIEW_DESC& like, float val, UINT64 w = 1, UINT hgt = 1);
DXGI_FORMAT ResFormatFor(DXGI_FORMAT v) {
  switch (v) {
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS: case DXGI_FORMAT_X24_TYPELESS_G8_UINT: return DXGI_FORMAT_R24G8_TYPELESS;
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS: case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT: return DXGI_FORMAT_R32G8X24_TYPELESS;
    default: return v;
  }
}
// A CPU descriptor of a view like `like` on our far texture (made once per format, dimension and value).
SIZE_T FarView(const D3D12_SHADER_RESOURCE_VIEW_DESC& like, float val, UINT64 w, UINT hgt) {
  std::lock_guard<std::mutex> l(g_depLock);
  UINT slices = like.ViewDimension == D3D12_SRV_DIMENSION_TEXTURE2DARRAY ? like.Texture2DArray.FirstArraySlice + like.Texture2DArray.ArraySize : 1;
  for (auto& f : g_far) if (f.fmt == like.Format && f.dim == (UINT)like.ViewDimension && f.slices == slices && f.val == val && f.w == w && f.hgt == hgt) return f.h;
  if (!g_dev) return 0;
  if (!g_farHeap) { D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 32; if (FAILED(g_dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_farHeap)))) return 0; }
  if (g_farN >= 32) return 0;
  D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_CUSTOM; hp.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK; hp.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
  D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = w; rd.Height = hgt; rd.DepthOrArraySize = (UINT16)(slices < 1 ? 1 : slices); rd.MipLevels = 1;
  rd.Format = ResFormatFor(like.Format); rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
  ID3D12Resource* r = nullptr;
  HRESULT hr = g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&r));
  if (FAILED(hr)) { Log("UIDEPTH could not make the far texture f%d (view f%d) hr %08lx", (int)rd.Format, (int)like.Format, (unsigned long)hr); return 0; }
  uint8_t px[16] = {};
  if (like.Format == DXGI_FORMAT_R32_FLOAT || like.Format == DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS) memcpy(px, &val, 4);
  else if (like.Format == DXGI_FORMAT_R16_UNORM) { uint16_t u = (uint16_t)(val <= 0 ? 0 : val >= 1 ? 65535 : val * 65535.f + 0.5f); memcpy(px, &u, 2); }
  else if (like.Format == DXGI_FORMAT_R8_UNORM || like.Format == DXGI_FORMAT_R8G8_UNORM || like.Format == DXGI_FORMAT_R8G8B8A8_UNORM || like.Format == DXGI_FORMAT_B8G8R8A8_UNORM || like.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) { memset(px, (int)(val <= 0 ? 0 : val >= 1 ? 255 : val * 255.f + 0.5f), 4); }
  else if (like.Format == DXGI_FORMAT_R16_FLOAT || like.Format == DXGI_FORMAT_R16G16_FLOAT || like.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) { uint16_t hv = HalfOf(val); for (int i = 0; i < 4; i++) memcpy(px + 2 * i, &hv, 2); }
  else if (like.Format == DXGI_FORMAT_R32G32_FLOAT || like.Format == DXGI_FORMAT_R32G32B32A32_FLOAT) { for (int i = 0; i < 4; i++) memcpy(px + 4 * i, &val, 4); }
  else if (like.Format == DXGI_FORMAT_R24_UNORM_X8_TYPELESS) { uint32_t u = (uint32_t)(val <= 0 ? 0 : val >= 1 ? 0xFFFFFF : val * 16777215.f); memcpy(px, &u, 4); }
  { UINT bpp = 16; std::vector<uint8_t> img((size_t)w * hgt * bpp); for (size_t i = 0; i < (size_t)w * hgt; i++) memcpy(&img[i * bpp], px, bpp);
    // rows of 16-byte texels: WriteToSubresource reads only the format's bytes per texel, so lay the pixel out per format size
    UINT fb = 16; switch (rd.Format) { case DXGI_FORMAT_R16_FLOAT: case DXGI_FORMAT_R16_UNORM: fb = 2; break; case DXGI_FORMAT_R32_FLOAT: case DXGI_FORMAT_R16G16_FLOAT: case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_R11G11B10_FLOAT: case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R24G8_TYPELESS: fb = 4; break;
      case DXGI_FORMAT_R8G8_UNORM: fb = 2; break; case DXGI_FORMAT_R8_UNORM: fb = 1; break; case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R32G32_FLOAT: case DXGI_FORMAT_R32G8X24_TYPELESS: fb = 8; break; default: break; }
    if (fb != 16) for (size_t i = 0; i < (size_t)w * hgt; i++) memcpy(&img[i * fb], px, fb);
    if (SUCCEEDED(r->Map(0, nullptr, nullptr))) { for (UINT i = 0; i < rd.DepthOrArraySize; i++) r->WriteToSubresource(i, nullptr, img.data(), (UINT)(w * fb), (UINT)(w * hgt * fb)); r->Unmap(0, nullptr); } }
  D3D12_CPU_DESCRIPTOR_HANDLE h = g_farHeap->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)g_farN++ * g_step;
  D3D12_SHADER_RESOURCE_VIEW_DESC v = like;
  if (v.ViewDimension == D3D12_SRV_DIMENSION_TEXTURE2D) { v.Texture2D.MostDetailedMip = 0; v.Texture2D.MipLevels = 1; v.Texture2D.ResourceMinLODClamp = 0; }
  else if (v.ViewDimension == D3D12_SRV_DIMENSION_TEXTURE2DARRAY) { v.Texture2DArray.MostDetailedMip = 0; v.Texture2DArray.MipLevels = 1; v.Texture2DArray.ResourceMinLODClamp = 0; }
  o_createSrv(g_dev, r, &v, h);
  g_far.push_back({like.Format, (UINT)like.ViewDimension, slices, r, h.ptr, val, w, hgt});
  Log("UIDEPTH far texture %p f%d view f%d dim %u slices %u value %.4f", r, (int)rd.Format, (int)like.Format, (UINT)like.ViewDimension, slices, val);
  return h.ptr;
}
bool DepthLookup(SIZE_T h, DepthView* out) { std::lock_guard<std::mutex> l(g_depLock); auto it = g_dep.find(h); if (it == g_dep.end()) return false; *out = it->second; return true; }
// After a copy of n descriptors src -> dst: carry the depth marks along and, while the HUD draws, point depth views at far.
void DepthCopy(D3D12_CPU_DESCRIPTOR_HANDLE dst, D3D12_CPU_DESCRIPTOR_HANDLE src, UINT n) {
  bool hud = HudDrawingNow();
  { std::lock_guard<std::mutex> l(g_depLock); if (g_dep.empty()) return; }
  for (UINT i = 0; i < n; i++) {
    SIZE_T s = src.ptr + (SIZE_T)i * g_step, d = dst.ptr + (SIZE_T)i * g_step;
    DepthView v;
    if (!DepthLookup(s, &v)) { std::lock_guard<std::mutex> l(g_depLock); g_dep.erase(d); continue; }
    { std::lock_guard<std::mutex> l(g_depLock); g_dep[d] = v; }
    if (!hud) continue;
    g_hudDepthSeen++;
    static std::atomic<int> told{0};
    if (told++ < 12) { D3D12_RESOURCE_DESC rd = v.res->GetDesc(); Log("UIDEPTH HUD copy of a depth view: %p %llux%u res f%d view f%d dim %d, dst %llx (fix %d)", v.res, rd.Width, rd.Height, (int)rd.Format, (int)v.desc.Format, (int)v.desc.ViewDimension, (unsigned long long)d, g_fix.load()); }
    if (g_fix.load()) { SIZE_T fh = FarView(v.desc, g_fixVal.load()); if (fh) { D3D12_CPU_DESCRIPTOR_HANDLE a{d}, b{fh}; o_copySimple(g_dev, 1, a, b, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); g_fixCopies++; } }
  }
}

void CopyEntries(SIZE_T dst, SIZE_T src, UINT n) {
  if (!g_armed) return;
  bool hud = HudDrawingNow();
  ID3D12Resource* sw = g_swapRes.load();
  std::vector<std::pair<SIZE_T, D3D12_SHADER_RESOURCE_VIEW_DESC>> swaps;
  {
    std::lock_guard<std::mutex> l(g_srvLock);
    for (UINT i = 0; i < n; i++) {
      auto it = g_srv.find(src + (SIZE_T)i * g_step);
      if (it != g_srv.end()) {
        Srv v = it->second; g_srv[dst + (SIZE_T)i * g_step] = v;
        if (hud && v.res) { CensusNote(v.res, v.fmt, v.dim); if (v.res == sw && v.hasDesc) swaps.push_back({dst + (SIZE_T)i * g_step, v.desc}); }
      } else g_srv.erase(dst + (SIZE_T)i * g_step);
    }
  }
  g_srvCopied += n;
  for (auto& w : swaps) { SIZE_T fh = FarView(w.second, g_swapVal.load()); if (fh) { D3D12_CPU_DESCRIPTOR_HANDLE a{w.first}, b{fh}; o_copySimple(g_dev, 1, a, b, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); g_swapN++; } }
}
static void HCreateSrvInner(ID3D12Device* d, ID3D12Resource* r, const D3D12_SHADER_RESOURCE_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h);
void STDMETHODCALLTYPE HCreateSrv(ID3D12Device* d, ID3D12Resource* r, const D3D12_SHADER_RESOURCE_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h) { HCreateSrvInner(d, r, v, h); PromptFixNoteSrv(r, v, h); }
static void HCreateSrvInner(ID3D12Device* d, ID3D12Resource* r, const D3D12_SHADER_RESOURCE_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h) {
  if (r && v && (r->GetDesc().Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) {
    if (!g_dev) g_dev = d;
    bool hud = HudDrawingNow();
    if (hud) { g_hudDepthSeen++; static std::atomic<int> told{0}; if (told++ < 12) { D3D12_RESOURCE_DESC rd = r->GetDesc(); Log("UIDEPTH HUD made a depth view: %p %llux%u res f%d view f%d dim %d at %llx (fix %d)", r, rd.Width, rd.Height, (int)rd.Format, (int)v->Format, (int)v->ViewDimension, (unsigned long long)h.ptr, g_fix.load()); } }
    { std::lock_guard<std::mutex> l(g_depLock); g_dep[h.ptr] = {r, *v}; }
    SIZE_T fh = (hud && g_fix.load()) ? FarView(*v, g_fixVal.load()) : 0;
    if (fh) { D3D12_CPU_DESCRIPTOR_HANDLE b{fh}; o_copySimple(d, 1, h, b, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); g_fixCreates++; }
    else o_createSrv(d, r, v, h);
  } else {
    o_createSrv(d, r, v, h);
    std::lock_guard<std::mutex> l(g_depLock); if (!g_dep.empty()) g_dep.erase(h.ptr);
  }
  if (!g_armed) return;
  Srv s{r, v ? v->Format : (r ? r->GetDesc().Format : DXGI_FORMAT_UNKNOWN), (uint8_t)(v ? v->ViewDimension : 4), v != nullptr, {}};
  if (v) s.desc = *v;
  bool hudNow = HudDrawingNow();
  if (hudNow && r) CensusNote(r, s.fmt, s.dim);
  { std::lock_guard<std::mutex> l(g_srvLock); g_srv[h.ptr] = s; g_srvMade++; }
  if (hudNow && r && r == g_swapRes.load() && v) { SIZE_T fh = FarView(*v, g_swapVal.load()); if (fh) { D3D12_CPU_DESCRIPTOR_HANDLE b{fh}; o_copySimple(d, 1, h, b, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); g_swapN++; } }
}
void STDMETHODCALLTYPE HCopySimple(ID3D12Device* d, UINT n, D3D12_CPU_DESCRIPTOR_HANDLE dst, D3D12_CPU_DESCRIPTOR_HANDLE src, D3D12_DESCRIPTOR_HEAP_TYPE t) {
  o_copySimple(d, n, dst, src, t);
  if (t != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV) return;
  if (!g_dev) g_dev = d;
  DepthCopy(dst, src, n);
  CopyEntries(dst.ptr, src.ptr, n);
}
void STDMETHODCALLTYPE HCopy(ID3D12Device* d, UINT nd, const D3D12_CPU_DESCRIPTOR_HANDLE* ds, const UINT* dsz, UINT ns, const D3D12_CPU_DESCRIPTOR_HANDLE* ss, const UINT* ssz, D3D12_DESCRIPTOR_HEAP_TYPE t) {
  o_copy(d, nd, ds, dsz, ns, ss, ssz, t);
  if (t != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV) return;
  if (!g_dev) g_dev = d;
  // Walk both range lists in step, one descriptor at a time.
  UINT di = 0, dk = 0, si = 0, sk = 0;
  while (di < nd && si < ns) {
    UINT dn = dsz ? dsz[di] : 1, sn = ssz ? ssz[si] : 1;
    UINT run = (dn - dk) < (sn - sk) ? (dn - dk) : (sn - sk);
    D3D12_CPU_DESCRIPTOR_HANDLE a{ds[di].ptr + (SIZE_T)dk * g_step}, b{ss[si].ptr + (SIZE_T)sk * g_step};
    DepthCopy(a, b, run);
    CopyEntries(a.ptr, b.ptr, run);
    dk += run; sk += run;
    if (dk == dn) { di++; dk = 0; }
    if (sk == sn) { si++; sk = 0; }
  }
}
HRESULT STDMETHODCALLTYPE HCreateRs(ID3D12Device* d, UINT mask, const void* blob, SIZE_T size, REFIID iid, void** out) {
  HRESULT hr = o_createRs(d, mask, blob, size, iid, out);
  if (FAILED(hr) || !out || !*out) return hr;
  using DeserFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, REFIID, void**);
  static auto deser = (DeserFn)GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12CreateVersionedRootSignatureDeserializer");
  ID3D12VersionedRootSignatureDeserializer* ds = nullptr;
  if (!deser || FAILED(deser(blob, size, IID_PPV_ARGS(&ds)))) return hr;
  const D3D12_VERSIONED_ROOT_SIGNATURE_DESC* vd = nullptr;
  if (SUCCEEDED(ds->GetRootSignatureDescAtVersion(D3D_ROOT_SIGNATURE_VERSION_1_1, &vd)) && vd) {
    std::vector<Param> ps;
    for (UINT i = 0; i < vd->Desc_1_1.NumParameters; i++) {
      const auto& p = vd->Desc_1_1.pParameters[i]; Param q{(uint8_t)p.ParameterType, 0, 0, 0, {}};
      if (p.ParameterType == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE) {
        UINT off = 0;
        for (UINT r = 0; r < p.DescriptorTable.NumDescriptorRanges; r++) {
          const auto& g = p.DescriptorTable.pDescriptorRanges[r];
          if (g.OffsetInDescriptorsFromTableStart != D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND) off = g.OffsetInDescriptorsFromTableStart;
          q.ranges.push_back({(uint8_t)g.RangeType, g.NumDescriptors, g.BaseShaderRegister, g.RegisterSpace, off});
          off += g.NumDescriptors == UINT_MAX ? 0 : g.NumDescriptors;
        }
      } else if (p.ParameterType == D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS) { q.reg = p.Constants.ShaderRegister; q.space = p.Constants.RegisterSpace; q.num = p.Constants.Num32BitValues; }
      else { q.reg = p.Descriptor.ShaderRegister; q.space = p.Descriptor.RegisterSpace; }
      ps.push_back(std::move(q));
    }
    std::lock_guard<std::mutex> l(g_rsLock); g_rs[*out] = std::move(ps);
  }
  ds->Release();
  return hr;
}
// Bundles are recorded on any thread and executed on the HUD list later: their state is mirrored to a global map.
std::mutex g_bundleLock;
std::unordered_map<ID3D12GraphicsCommandList*, ListState> g_bundles;
std::atomic<uint64_t> g_bundleCalls{0}, g_hudEI{0}, g_hudBundles{0}, g_hudMesh{0}, g_hudDispatch{0}, g_allMesh{0};
ListState& LS(ID3D12GraphicsCommandList* cl) { ListState* sp; { std::lock_guard<std::mutex> l(g_listLock); sp = &t_lists[cl]; } ListState& s = *sp; if (s.type < 0) s.type = (int)cl->GetType(); return s; }
void Mirror(ID3D12GraphicsCommandList* cl, ListState& s) { if (s.type == D3D12_COMMAND_LIST_TYPE_BUNDLE) { std::lock_guard<std::mutex> l(g_bundleLock); g_bundles[cl] = s; g_bundleCalls++; } }
// Command signatures (ExecuteIndirect): argument types in order.
using CreateSigFn = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_COMMAND_SIGNATURE_DESC*, ID3D12RootSignature*, REFIID, void**);
CreateSigFn o_createSig;
std::mutex g_sigLock;
std::unordered_map<void*, std::string> g_sigs;
HRESULT STDMETHODCALLTYPE HCreateSig(ID3D12Device* d, const D3D12_COMMAND_SIGNATURE_DESC* desc, ID3D12RootSignature* rs, REFIID iid, void** out) {
  HRESULT hr = o_createSig(d, desc, rs, iid, out);
  if (SUCCEEDED(hr) && out && *out && desc) {
    static const char* nm[] = {"draw", "drawidx", "dispatch", "vbv", "ibv", "const", "cbv", "srv", "uav", "rays", "mesh"};
    std::string t; char b[64];
    snprintf(b, sizeof b, "stride %u rs %p:", desc->ByteStride, (void*)rs); t += b;
    for (UINT i = 0; i < desc->NumArgumentDescs; i++) { const auto& a = desc->pArgumentDescs[i]; UINT ty = (UINT)a.Type;
      if (a.Type == D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT) snprintf(b, sizeof b, " const(p%u +%u x%u)", a.Constant.RootParameterIndex, a.Constant.DestOffsetIn32BitValues, a.Constant.Num32BitValuesToSet);
      else if (a.Type == D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW || a.Type == D3D12_INDIRECT_ARGUMENT_TYPE_SHADER_RESOURCE_VIEW || a.Type == D3D12_INDIRECT_ARGUMENT_TYPE_UNORDERED_ACCESS_VIEW) snprintf(b, sizeof b, " %s(p%u)", nm[ty], a.ConstantBufferView.RootParameterIndex);
      else snprintf(b, sizeof b, " %s", ty < 11 ? nm[ty] : "?");
      t += b; }
    std::lock_guard<std::mutex> l(g_sigLock); g_sigs[*out] = t;
  }
  return hr;
}
void STDMETHODCALLTYPE HSetHeaps(ID3D12GraphicsCommandList* cl, UINT n, ID3D12DescriptorHeap* const* h) {
  o_setHeaps(cl, n, h);
  PromptFixHeaps(n, h);
  if (!g_armed) return;
  for (UINT i = 0; i < n; i++) {
    if (!h[i]) continue;
    D3D12_DESCRIPTOR_HEAP_DESC dd = h[i]->GetDesc();
    if (dd.Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV) continue;
    { auto& ls = LS(cl); ls.heap = h[i]; Mirror(cl, ls); }
    std::lock_guard<std::mutex> l(g_heapLock);
    if (!g_heaps.count(h[i])) { g_heaps[h[i]] = {h[i]->GetCPUDescriptorHandleForHeapStart().ptr, h[i]->GetGPUDescriptorHandleForHeapStart().ptr, dd.NumDescriptors};
      Log("UIPROBE heap %p %u descriptors cpu %llx gpu %llx", h[i], dd.NumDescriptors, (unsigned long long)g_heaps[h[i]].cpu, (unsigned long long)g_heaps[h[i]].gpu); }
  }
}
void STDMETHODCALLTYPE HSetRs(ID3D12GraphicsCommandList* cl, ID3D12RootSignature* r) { ((decltype(o_setRs))UiOrig(30, (void*)o_setRs))(cl, r); if (g_armed) { auto& s = LS(cl); s.rs = r; memset(s.table, 0, sizeof s.table); memset(s.va, 0, sizeof s.va); Mirror(cl, s); } }
void STDMETHODCALLTYPE HSetTable(ID3D12GraphicsCommandList* cl, UINT i, D3D12_GPU_DESCRIPTOR_HANDLE g) { ((decltype(o_setTable))UiOrig(32, (void*)o_setTable))(cl, i, g); PromptFixTable(cl, i, g.ptr); if (g_armed && i < 64) { auto& s = LS(cl); s.table[i] = g.ptr; Mirror(cl, s); } }
void STDMETHODCALLTYPE HSetSrv(ID3D12GraphicsCommandList* cl, UINT i, D3D12_GPU_VIRTUAL_ADDRESS a) { ((decltype(o_setSrv))UiOrig(40, (void*)o_setSrv))(cl, i, a); if (g_armed && i < 64) { auto& s = LS(cl); s.va[i] = a; Mirror(cl, s); } }
void STDMETHODCALLTYPE HSetCbv(ID3D12GraphicsCommandList* cl, UINT i, D3D12_GPU_VIRTUAL_ADDRESS a) { ((decltype(o_setCbv))UiOrig(38, (void*)o_setCbv))(cl, i, a); if (g_armed && i < 64) { auto& s = LS(cl); s.va[i] = a; Mirror(cl, s); } }
void STDMETHODCALLTYPE HSet32s(ID3D12GraphicsCommandList* cl, UINT i, UINT n, const void* v, UINT off) {
  ((decltype(o_set32s))UiOrig(36, (void*)o_set32s))(cl, i, n, v, off);
  if (g_armed && i < 64) { auto& s = LS(cl); for (UINT j = 0; j < n && off + j < 4; j++) s.k[i][off + j] = ((const uint32_t*)v)[j]; }
}
void STDMETHODCALLTYPE HSetPso(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* p) { ((decltype(o_setPso))UiOrig(25, (void*)o_setPso))(cl, p); if (g_armed) { auto& s = LS(cl); s.pso = p; Mirror(cl, s); } }

std::atomic<int> g_logFrames{0};
std::atomic<uint64_t> g_logAt{~0ull};
std::atomic<int> g_drawNo{0};
std::atomic<int> g_skipDepth{0};   // lab `uiskipdepth 1`: skip HUD draws that read a depth texture
std::atomic<int> g_skipDraw{-1};   // lab `uiskip n`: skip the n-th HUD draw of each frame
std::atomic<uint64_t> g_frameAt{~0ull};
std::atomic<int> g_frameDraw{0};

bool IsDepthRes(ID3D12Resource* r) { return r && (r->GetDesc().Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL); }
const char* RtName(uint8_t t) { return t == 0 ? "SRV" : t == 1 ? "UAV" : t == 2 ? "CBV" : "SMP"; }
}  // namespace

bool UiProbeArmed() { return g_armed; }
void UiProbeLog(int frames) { g_logFrames = frames; g_logAt = ~0ull; Log("UIPROBE log the HUD draws of %d frames (HUD list so far: ExecuteIndirect %llu, bundles %llu, mesh %llu of %llu, dispatch %llu; bundle binding calls %llu) (views made %llu, copied %llu, tracked %zu)", frames, (unsigned long long)g_hudEI.load(), (unsigned long long)g_hudBundles.load(), (unsigned long long)g_hudMesh.load(), (unsigned long long)g_allMesh.load(), (unsigned long long)g_hudDispatch.load(), (unsigned long long)g_bundleCalls.load(),
    (unsigned long long)g_srvMade.load(), (unsigned long long)g_srvCopied.load(), [] { std::lock_guard<std::mutex> l(g_srvLock); return g_srv.size(); }()); }
void UiDepthFix(int on, float val) { g_fix = on; g_fixVal = val; Log("UIDEPTH HUD draws read far depth: %d (value %.4f) | depth views tracked %zu, HUD depth views seen %llu, swapped copies %llu creates %llu", on, val,
    [] { std::lock_guard<std::mutex> l(g_depLock); return g_dep.size(); }(), (unsigned long long)g_hudDepthSeen.load(), (unsigned long long)g_fixCopies.load(), (unsigned long long)g_fixCreates.load()); }
void UiTex(int on) {
  if (on) { std::lock_guard<std::mutex> l(g_censusLock); g_censusMap.clear(); g_census = 1; Log("UITEX census of HUD textures started"); return; }
  g_census = 0;
  std::lock_guard<std::mutex> l(g_censusLock);
  Log("UITEX %zu textures read by HUD draws:", g_censusMap.size());
  for (auto& kv : g_censusMap) { D3D12_RESOURCE_DESC d = kv.first->GetDesc();
    Log("UITEX %p %llux%u x%u res f%d view f%d dim %u flags %x copies %llu", kv.first, d.Width, d.Height, (unsigned)d.DepthOrArraySize, (int)d.Format, (int)kv.second.fmt, kv.second.dim, (unsigned)d.Flags, (unsigned long long)kv.second.n); }
}
void UiSwapClass(unsigned w, unsigned h, int f, float val) { g_swapW = w; g_swapH = h; g_swapF = f; g_swapVal = val; Log("UISWAP class %ux%u view f%d -> 1x1 of %.4f (swapped so far %llu)", w, h, f, val, (unsigned long long)g_swapN.load()); }
void UiSwap(unsigned long long res, float val) { g_swapRes = (ID3D12Resource*)res; g_swapVal = val; Log("UISWAP HUD views of %llx replaced by a 1x1 texture of %.4f (swapped so far %llu)", res, val, (unsigned long long)g_swapN.load()); }
void UiProbeSkip(int depthOnly, int n) { g_skipDepth = depthOnly; g_skipDraw = n; Log("UIPROBE skip HUD draws: depth readers %d, draw number %d", depthOnly, n); }

// Called before each draw into the HUD texture. Returns false to skip the draw (lab).
static bool Describe(ListState& s, const char* kind, UINT count, UINT inst, uint64_t f, int dn);
// GetDesc on a resource that may have been released since its view was made (lab probe): never crash the game.
static bool SafeDesc(ID3D12Resource* r, D3D12_RESOURCE_DESC* out) { __try { *out = r->GetDesc(); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
bool UiProbeDraw(ID3D12GraphicsCommandList* cl, bool indexed, UINT count, UINT inst) {
  if (!g_armed) return true;
  uint64_t f = CapturePresentCount();
  if (g_frameAt.exchange(f) != f) g_frameDraw = 0;
  int dn = g_frameDraw++;
  ListState* ls = FindLS(cl);
  if (!ls) { if (g_logFrames.load() > 0) { static std::atomic<int> told{0}; if (told++ < 4) Log("UIDRAW f%llu #%d %s n%u: no root state seen for list %p", (unsigned long long)f, dn, indexed ? "idx" : "draw", count, cl); } return true; }
  return Describe(*ls, indexed ? "idx" : "draw", count, inst, f, dn);
}
bool HudListIs(void* cl); bool HudListCount(void* cl, int kind);
// Any draw on any list (hud.cpp): counts draws recorded into bundles.
void UiProbeAnyDraw(ID3D12GraphicsCommandList* cl) {
  if (!g_armed) return;
  ListState& s = LS(cl);
  if (s.type == D3D12_COMMAND_LIST_TYPE_BUNDLE) { s.draws++; Mirror(cl, s); }
}
// ExecuteIndirect (perf.cpp's hook) on the HUD list.

bool UiProbeEI(ID3D12GraphicsCommandList* cl, void* sig, UINT n, void* args) {
  if (!g_armed || !HudListCount(cl, 0)) return true;
  g_hudEI++;
  uint64_t f = CapturePresentCount();
  if (g_frameAt.exchange(f) != f) g_frameDraw = 0;
  int dn = g_frameDraw++;
  std::string sd; { std::lock_guard<std::mutex> l(g_sigLock); auto i = g_sigs.find(sig); sd = i != g_sigs.end() ? i->second : "unknown signature"; }
  char k[700]; snprintf(k, sizeof k, "EI max %u args %p sig %p [%s] thread %lu list %p", n, args, sig, sd.c_str(), GetCurrentThreadId(), (void*)cl);
  ListState* ls = FindLS(cl);
  if (!ls) { if (g_logFrames.load() > 0) Log("UIDRAW f%llu #%d %s: no root state", (unsigned long long)f, dn, k); return g_skipDraw.load() != dn; }
  return Describe(*ls, k, n, 0, f, dn);
}
using MeshFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT);
MeshFn o_mesh;
using CloseFn = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*);
CloseFn o_close;
void HudListClosed(void* cl); bool HudListCount(void* cl, int kind);

// One event on a HUD list: counts it in the frame's order (the skip test numbers every kind together) and logs it.
static bool HudEvent(ID3D12GraphicsCommandList* cl, const char* what, UINT a, UINT b, UINT c) {
  uint64_t f = CapturePresentCount();
  if (g_frameAt.exchange(f) != f) g_frameDraw = 0;
  int dn = g_frameDraw++;
  char k[160]; snprintf(k, sizeof k, "%s %u %u %u thread %lu list %p", what, a, b, c, GetCurrentThreadId(), (void*)cl);
  ListState* ls = FindLS(cl);
  if (!ls) { if (g_logFrames.load() > 0) Log("UIDRAW f%llu #%d %s: no root state", (unsigned long long)f, dn, k); return g_skipDraw.load() != dn; }
  return Describe(*ls, k, a, 0, f, dn);
}
void STDMETHODCALLTYPE HMesh(ID3D12GraphicsCommandList* cl, UINT x, UINT y, UINT z) {
  if (g_armed) { g_allMesh++; if (HudListCount(cl, 2)) { g_hudMesh++; if (!HudEvent(cl, "MESH", x, y, z)) return; } }
  ((decltype(o_mesh))UiOrig(79, (void*)o_mesh))(cl, x, y, z);
}
HRESULT STDMETHODCALLTYPE HClose(ID3D12GraphicsCommandList* cl) { PromptFixClosed(cl); if (g_armed) HudListClosed(cl); return o_close(cl); }
bool UiProbeDispatch(ID3D12GraphicsCommandList* cl, UINT x, UINT y, UINT z) {
  if (!g_armed || !HudListCount(cl, 3)) return true;
  g_hudDispatch++;
  return HudEvent(cl, "DISPATCH", x, y, z);
}
using ExecBundleFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12GraphicsCommandList*);
ExecBundleFn o_execBundle;
void STDMETHODCALLTYPE HExecBundle(ID3D12GraphicsCommandList* cl, ID3D12GraphicsCommandList* b) {
  if (g_armed && HudListIs(cl)) {
    g_hudBundles++;
    uint64_t f = CapturePresentCount();
    if (g_frameAt.exchange(f) != f) g_frameDraw = 0;
    int dn = g_frameDraw++;
    ListState bs; bool k; { std::lock_guard<std::mutex> l(g_bundleLock); auto i = g_bundles.find(b); k = i != g_bundles.end(); if (k) bs = i->second; }
    if (!k) { if (g_logFrames.load() > 0) Log("UIDRAW f%llu #%d bundle %p: not seen recorded", (unsigned long long)f, dn, b); }
    else { if (!bs.heap) { ListState* ls = FindLS(cl); if (ls) bs.heap = ls->heap; }  // a bundle inherits the caller's heaps
      char kk[80]; snprintf(kk, sizeof kk, "bundle %p (%u draws)", b, bs.draws); Describe(bs, kk, bs.draws, 0, f, dn); }
  }
  o_execBundle(cl, b);
}
static bool Describe(ListState& s, const char* kind, UINT count, UINT inst, uint64_t f, int dn) {
  std::vector<Param> ps;
  { std::lock_guard<std::mutex> l(g_rsLock); auto r = g_rs.find(s.rs); if (r != g_rs.end()) ps = r->second; }
  HeapInfo hi{}; { std::lock_guard<std::mutex> l(g_heapLock); auto h = g_heaps.find(s.heap); if (h != g_heaps.end()) hi = h->second; }
  bool logNow = false;
  if (g_logFrames.load() > 0) {
    uint64_t a = g_logAt.load();
    if (a == ~0ull) { g_logAt = f; a = f; }
    if (f != a) { g_logAt = f; if (--g_logFrames <= 0) logNow = false; else logNow = true; } else logNow = true;
  }
  // Nothing to log, swap or skip: leave at once (views can point at resources freed since, e.g. at a level load).
  if (!logNow && !g_swapRes.load() && !g_swapW.load() && !g_skipDepth.load()) return g_skipDraw.load() != dn;
  if (ps.empty()) {  // root signature made before the probe was armed: guess 16 SRVs at the start of each table set
    for (int p = 0; p < 64; p++) { Param q{}; q.type = s.table[p] ? (uint8_t)D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE : (uint8_t)(s.va[p] ? D3D12_ROOT_PARAMETER_TYPE_SRV : 255);
      if (q.type == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE) q.ranges.push_back({0, 16, 0, 0, 0});
      ps.push_back(q); }
    while (!ps.empty() && ps.back().type == 255) ps.pop_back();
  }
  bool readsDepth = false;
  std::string line; char b[256];
  for (size_t p = 0; p < ps.size() && p < 64; p++) {
    const Param& q = ps[p];
    if (q.type == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE) {
      UINT64 g = s.table[p];
      if (logNow) { snprintf(b, sizeof b, " | p%zu table %s", p, g ? "" : "unset"); line += b; }
      if (!g || !hi.gpu || g < hi.gpu) continue;
      SIZE_T cpu = hi.cpu + (SIZE_T)(g - hi.gpu);
      for (const Range& r : q.ranges) {
        UINT n = r.n == UINT_MAX ? 0 : (r.n > 24 ? 24 : r.n);
        if (logNow) { snprintf(b, sizeof b, " %s%u(t%u s%u) +%u x%u%s:", RtName(r.type), r.n == UINT_MAX ? 0 : r.n, r.reg, r.space, r.off, r.n == UINT_MAX ? 0 : r.n, r.n == UINT_MAX ? " unbounded" : ""); line += b; }
        if (r.type != 0) continue;
        for (UINT i = 0; i < n; i++) {
          Srv v{}; bool k;
          { std::lock_guard<std::mutex> l(g_srvLock); auto e = g_srv.find(cpu + (SIZE_T)(r.off + i) * g_step); k = e != g_srv.end(); if (k) v = e->second; }
          if (!k) { if (logNow) line += " ?"; continue; }
          if (!v.res) { if (logNow) line += " null"; continue; }
          D3D12_RESOURCE_DESC d{};
          if (!SafeDesc(v.res, &d)) { if (logNow) line += " freed"; continue; }
          bool dep = (d.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) != 0;
          readsDepth |= dep;
          bool sw = (v.res == g_swapRes.load()) || (g_swapW.load() && d.Width == g_swapW.load() && d.Height == g_swapH.load() && (int)v.fmt == g_swapF.load());
          if (sw && v.hasDesc && g_dev) { SIZE_T fh = FarView(v.desc, g_swapVal.load(), d.Width, d.Height); if (fh) { D3D12_CPU_DESCRIPTOR_HANDLE a{cpu + (SIZE_T)(r.off + i) * g_step}, bb{fh}; o_copySimple(g_dev, 1, a, bb, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); g_swapN++; } }
          if (logNow) { snprintf(b, sizeof b, " [t%u %p %llux%u f%d v%d d%u%s]", r.reg + i, v.res, d.Width, d.Height, (int)d.Format, (int)v.fmt, v.dim, dep ? " DEPTH" : ""); line += b; }
        }
      }
    } else if (logNow && q.type != 255) {
      if (q.type == D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS) snprintf(b, sizeof b, " | p%zu k(b%u)x%u %08x %08x", p, q.reg, q.num, s.k[p][0], s.k[p][1]);
      else snprintf(b, sizeof b, " | p%zu %s(r%u s%u) %llx", p, q.type == D3D12_ROOT_PARAMETER_TYPE_CBV ? "CBV" : q.type == D3D12_ROOT_PARAMETER_TYPE_SRV ? "SRV" : "UAV", q.reg, q.space, (unsigned long long)s.va[p]);
      line += b;
    }
  }
  if (logNow) Log("UIDRAW f%llu #%d %s n%u i%u pso %p rs %p%s%s", (unsigned long long)f, dn, kind, count, inst, s.pso, s.rs, readsDepth ? " READS-DEPTH" : "", line.c_str());
  if (g_skipDepth.load() && readsDepth) return false;
  if (g_skipDraw.load() == dn) return false;
  return true;
}

// Lab: log access violations (module + offset) before the game's own handler ends the process without a dump.
static LONG CALLBACK UiVeh(EXCEPTION_POINTERS* e) {
  DWORD c = e->ExceptionRecord->ExceptionCode;
  if (c != EXCEPTION_ACCESS_VIOLATION && c != EXCEPTION_ILLEGAL_INSTRUCTION && c != EXCEPTION_STACK_OVERFLOW) return EXCEPTION_CONTINUE_SEARCH;
  static std::atomic<int> n{0}; if (n++ >= 8) return EXCEPTION_CONTINUE_SEARCH;
  auto where = [](void* a, char* o, size_t on) { HMODULE m = nullptr; char nm[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m) && m) GetModuleFileNameA(m, nm, MAX_PATH);
    const char* b = strrchr(nm, 92); snprintf(o, on, "%s+%llx", b ? b + 1 : nm, (unsigned long long)((uint8_t*)a - (uint8_t*)m)); };
  char w[300]; where(e->ExceptionRecord->ExceptionAddress, w, sizeof w);
  Log("EXCEPTION %08lx at %s (access %llx %llx) thread %lu", c, w, (unsigned long long)e->ExceptionRecord->ExceptionInformation[0], (unsigned long long)e->ExceptionRecord->ExceptionInformation[1], GetCurrentThreadId());
  return EXCEPTION_CONTINUE_SEARCH;
}

void UiProbeInstall(void* devv, void* listv) {
#ifdef RRVR_RELEASE
  return;  // player build: no lab probes
#endif
  if (GetFileAttributesA("vrlab_uiprobe.txt") == INVALID_FILE_ATTRIBUTES) return;
  auto* dev = (ID3D12Device*)devv; auto* cl = (ID3D12GraphicsCommandList*)listv;
  void** lv = *reinterpret_cast<void***>(cl);
  void** dv = *reinterpret_cast<void***>(dev);
  g_step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  struct H { void* t; void* d; void** o; const char* n; } hs[] = {
    {dv[18], (void*)&HCreateSrv, (void**)&o_createSrv, "CreateShaderResourceView"},
    {dv[23], (void*)&HCopy, (void**)&o_copy, "CopyDescriptors"},
    {dv[24], (void*)&HCopySimple, (void**)&o_copySimple, "CopyDescriptorsSimple"},
    {dv[16], (void*)&HCreateRs, (void**)&o_createRs, "CreateRootSignature"},
    {dv[41], (void*)&HCreateSig, (void**)&o_createSig, "CreateCommandSignature"},
    {lv[27], (void*)&HExecBundle, (void**)&o_execBundle, "ExecuteBundle"},
    {lv[9], (void*)&HClose, (void**)&o_close, "Close"},
    {lv[25], (void*)&HSetPso, (void**)&o_setPso, "SetPipelineState"},
    {lv[28], (void*)&HSetHeaps, (void**)&o_setHeaps, "SetDescriptorHeaps"},
    {lv[30], (void*)&HSetRs, (void**)&o_setRs, "SetGraphicsRootSignature"},
    {lv[32], (void*)&HSetTable, (void**)&o_setTable, "SetGraphicsRootDescriptorTable"},
    {lv[36], (void*)&HSet32s, (void**)&o_set32s, "SetGraphicsRoot32BitConstants"},
    {lv[38], (void*)&HSetCbv, (void**)&o_setCbv, "SetGraphicsRootConstantBufferView"},
    {lv[40], (void*)&HSetSrv, (void**)&o_setSrv, "SetGraphicsRootShaderResourceView"},
  };
  std::string r;
  for (auto& h : hs) { MH_STATUS s = MH_CreateHook(h.t, h.d, h.o); if (s == MH_OK) s = MH_EnableHook(h.t); r += " "; r += h.n; r += " "; r += MH_StatusToString(s); }
  { ID3D12GraphicsCommandList6* l6 = nullptr;
    if (SUCCEEDED(cl->QueryInterface(IID_PPV_ARGS(&l6))) && l6) { void** v6 = *reinterpret_cast<void***>(l6); MH_STATUS ms = MH_CreateHook(v6[79], (void*)&HMesh, (void**)&o_mesh); if (ms == MH_OK) ms = MH_EnableHook(v6[79]); r += " DispatchMesh "; r += MH_StatusToString(ms); l6->Release(); }
    else r += " DispatchMesh (no List6)"; }
  UiRegisterDetour(25, (void*)&HSetPso); UiRegisterDetour(30, (void*)&HSetRs); UiRegisterDetour(32, (void*)&HSetTable); UiRegisterDetour(36, (void*)&HSet32s);
  UiRegisterDetour(38, (void*)&HSetCbv); UiRegisterDetour(40, (void*)&HSetSrv); UiRegisterDetour(79, (void*)&HMesh);
  { void UiSlotInstall(void*); UiSlotInstall(listv); }
  g_armed = true;
  AddVectoredExceptionHandler(1, UiVeh);
  Log("UIPROBE armed (descriptor step %u):%s", g_step, r.c_str());
}

// ---- Lab 58u: every list method counted while the HUD texture is bound (one generic thunk per vtable slot) ----
static std::atomic<void*> g_slotList{nullptr};
static std::atomic<uint32_t> g_slotN[96];
static int g_slotMax = 0;
static void* g_hookVt[96];
static std::mutex g_vtLock; static std::unordered_set<void*> g_extraHooked; static std::atomic<int> g_vtLogs{0};
static void SlotHit(void* cl, int i) { if (cl == g_slotList.load(std::memory_order_relaxed) && i < 96) g_slotN[i].fetch_add(1, std::memory_order_relaxed); }
void UiSlotBegin(void* cl) { if (!g_slotMax) return; for (auto& n : g_slotN) n.store(0, std::memory_order_relaxed); g_slotList = cl; }
void UiSlotEnd(void* cl, char* out, size_t cap) {
  if (out) out[0] = 0;
  if (!g_slotMax || g_slotList.load() != cl) return;
  g_slotList = nullptr; if (!out) return; size_t k = 0;
  for (int i = 0; i < 96 && k + 16 < cap; i++) { uint32_t n = g_slotN[i].load(); if (n) k += snprintf(out + k, cap - k, " s%d:%u", i, n); }
}
// thunk: save rcx rdx r8 r9 xmm0-3, call SlotHit(rcx, slot), restore, jump to the MinHook trampoline
static void* MakeThunk(int slot, void*** trampSlot) {
  static uint8_t* page = nullptr; static size_t used = 0;
  if (!page || used + 128 > 65536) { page = (uint8_t*)VirtualAlloc(nullptr, 65536, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); used = 0; if (!page) return nullptr; }
  uint8_t* p = page + used; uint8_t* s = p;
  const uint8_t a[] = {0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x48, 0x83, 0xEC, 0x68,
    0xF3, 0x0F, 0x7F, 0x44, 0x24, 0x20, 0xF3, 0x0F, 0x7F, 0x4C, 0x24, 0x30, 0xF3, 0x0F, 0x7F, 0x54, 0x24, 0x40, 0xF3, 0x0F, 0x7F, 0x5C, 0x24, 0x50};
  memcpy(p, a, sizeof a); p += sizeof a;
  *p++ = 0xBA; *(int32_t*)p = slot; p += 4;                       // mov edx, slot
  *p++ = 0x48; *p++ = 0xB8; *(void**)p = (void*)&SlotHit; p += 8;  // mov rax, SlotHit
  *p++ = 0xFF; *p++ = 0xD0;                                       // call rax
  const uint8_t b[] = {0xF3, 0x0F, 0x6F, 0x44, 0x24, 0x20, 0xF3, 0x0F, 0x6F, 0x4C, 0x24, 0x30, 0xF3, 0x0F, 0x6F, 0x54, 0x24, 0x40, 0xF3, 0x0F, 0x6F, 0x5C, 0x24, 0x50,
    0x48, 0x83, 0xC4, 0x68, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0xFF, 0x25, 0, 0, 0, 0};
  memcpy(p, b, sizeof b); p += sizeof b;
  *trampSlot = (void**)p; *(void**)p = nullptr; p += 8;           // jmp [rip]: trampoline address goes here
  used += ((p - s) + 15) & ~15; return s;
}
void UiSlotInstall(void* listv) {
  auto* cl = (ID3D12GraphicsCommandList*)listv; IUnknown* q = nullptr; int top = 59;
  if (SUCCEEDED(cl->QueryInterface(__uuidof(ID3D12GraphicsCommandList10), (void**)&q))) top = 85;
  else if (SUCCEEDED(cl->QueryInterface(__uuidof(ID3D12GraphicsCommandList9), (void**)&q))) top = 83;
  else if (SUCCEEDED(cl->QueryInterface(__uuidof(ID3D12GraphicsCommandList7), (void**)&q))) top = 80;
  else if (SUCCEEDED(cl->QueryInterface(__uuidof(ID3D12GraphicsCommandList6), (void**)&q))) top = 79;
  void** v = *reinterpret_cast<void***>(q ? (void*)q : (void*)cl);
  int ok = 0, taken = 0; std::string skipped;
  for (int i = 0; i <= top && i < 96; i++) g_hookVt[i] = v[i];
  for (int i = 7; i <= top; i++) {
    void** tramp = nullptr; void* th = MakeThunk(i, &tramp); if (!th) break;
    void* orig = nullptr; MH_STATUS s = MH_CreateHook(v[i], th, &orig);
    if (s == MH_OK) { *tramp = orig; s = MH_EnableHook(v[i]); }
    if (s == MH_OK) ok++; else { taken++; skipped += " " + std::to_string(i); }
  }
  if (q) q->Release();
  g_slotMax = top;
  Log("UIPROBE hooked list vtable %p om %p ei %p close %p", (void*)*(void***)cl, (*(void***)cl)[46], (*(void***)cl)[59], (*(void***)cl)[9]);
  Log("UIPROBE slot counters on list methods 7..%d: %d hooked, %d already hooked or failed:%s", top, ok, taken, skipped.c_str());
}

// Lab 58v: the game's lists carry their own dispatch table inside the object (vtable = list + 0x588), which the runtime
// may point at other functions than the ones hooked. At each HUD bind, compare it with the hooked table, log the
// differences and put slot counters on the new functions too.
void UiSlotCheck(void* clv) {
  if (!g_slotMax) return;
  void** v = *reinterpret_cast<void***>(clv);
  std::string diff; std::vector<std::pair<int, void*>> todo;
  for (int i = 7; i <= g_slotMax; i++) if (v[i] != g_hookVt[i]) {
    char b[64]; snprintf(b, sizeof b, " s%d %p (hooked %p)", i, v[i], g_hookVt[i]); diff += b;
    std::lock_guard<std::mutex> l(g_vtLock); if (g_extraHooked.insert(v[i]).second) todo.push_back({i, v[i]});
  }
  if (g_vtLogs.load() < 12 || !todo.empty()) { g_vtLogs++; Log("UIVT list %p table %p differs from the hooked one in:%s", clv, (void*)v, diff.empty() ? " nothing" : diff.c_str()); }
  for (auto& t : todo) {
    int i = t.first; void* w = (i < 96 && g_drvDetour[i]) ? DrvWrapFor(i) : nullptr;
    if (w) { void* orig = nullptr; MH_STATUS s = MH_CreateHook(t.second, w, &orig); if (s == MH_OK) { g_drvTramp[i] = orig; s = MH_EnableHook(t.second); }
      Log("UIVT slot %d driver function %p: the mod's detour %s", i, t.second, MH_StatusToString(s)); continue; }
    void** tramp = nullptr; void* th = MakeThunk(i, &tramp); if (!th) break;
    void* orig = nullptr; MH_STATUS s = MH_CreateHook(t.second, th, &orig);
    if (s == MH_OK) { *tramp = orig; s = MH_EnableHook(t.second); }
    Log("UIVT slot %d function %p counter hook %s", i, t.second, MH_StatusToString(s));
  }
}
