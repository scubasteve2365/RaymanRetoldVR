// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence. Included at the end of rebuild_gpu.cpp.
//
// Rebuilt Stereo step 9: DLSS motion vectors per eye (one eye a tick).
// In one eye a tick the game's motion vectors start from the engine's last frame, which drew the OTHER eye, while each
// eye's DLSS history is that eye's own last frame two ticks back (Death Stranding VR had the same). At each eye's DLSS
// call the vectors are rewritten on the game's list: the camera part from this eye's own last camera, plus the game's
// object part (game minus the camera part from the other eye's camera) doubled for two ticks. Cameras from Streamline's
// constants. Lab `rbmvfix 0/1/2` (2: camera part only), `rbmvsign 1/-1` (which way the game's vectors point).
static const char kMvHlsl[] =
"cbuffer C : register(b0) { row_major float4x4 curInv; row_major float4x4 prevSelf; row_major float4x4 prevOther; uint2 ds; float2 jit; float2 mvScale; float sgn; uint mode; float thr; };\n"
"Texture2D<float> depth : register(t0);\n"
"Texture2D<float2> mv : register(t1);\n"
"RWTexture2D<float2> mvOut : register(u0);\n"
"float2 Prev(float2 n, float d, float4x4 vp) { float4 w = mul(float4(n, d, 1), curInv); w /= w.w; float4 c = mul(w, vp); return float2(c.x / c.w * 0.5 + 0.5, -c.y / c.w * 0.5 + 0.5); }\n"
"[numthreads(16, 16, 1)] void MvFix(uint2 id : SV_DispatchThreadID) {\n"
"    if (any(id >= ds)) return;\n"
"    float d = depth[id]; if (d <= 0) d = 1e-7;\n"
"    float2 uv = (float2(id) + 0.5 + jit) / float2(ds); float2 n = uv * 2 - 1; n.y = -n.y;\n"
"    float2 g = mv[id], unit = sgn * mvScale;\n"
"    float2 dGame = g * unit;                    // uv offset from now to where the game says it was (engine's last frame)\n"
"    float2 dOther = Prev(n, d, prevOther) - uv; // camera only, other eye's last camera\n"
"    float2 dSelf = Prev(n, d, prevSelf) - uv;   // camera only, this eye's own last camera\n"
"    float2 obj = dGame - dOther; if (mode == 3 && length(obj * float2(ds)) < thr) obj = 0; float2 o = mode == 2 ? dSelf : dSelf + 2 * obj;\n"
"    mvOut[id] = o / unit;\n"
"}\n";
std::atomic<int> g_rbMvFix{1};           // 1 on, 2 camera part only (lab), 0 off
std::atomic<float> g_rbMvSign{1.f};  // build 41: +1 measured (tools/mv_probe.py: the game's vector x mvScale = before - now, 0.02 px on still scenery). -1 (builds 19 to 40) sent DLSS the camera motion backwards
std::atomic<float> g_rbMvThr{1.0f};  // mode 3: object motion under this many pixels counts as none (2026-12-12)
static ID3D12RootSignature* g_mvRoot; static ID3D12PipelineState* g_mvPso; static ID3D12DescriptorHeap* g_mvHeap;
static ID3D12Resource *g_mvCb, *g_mvTex; static uint8_t* g_mvCbMem; static bool g_mvFailed; static int g_mvAt;
static float g_slVP[2][16], g_slLastVP[16]; static bool g_slHave[2], g_slLastHave;
static std::atomic<uint64_t> c_mvFix{0};
static void SlVP(const uint8_t* c, float* vp) {  // world-to-clip from Streamline constants (view = right, up, fwd from cameraPos)
  const float* f = (const float*)c; const float* P = f + 94; const float* U = f + 97; const float* R = f + 100; const float* F = f + 103;
  const float* P2c = f + 8;
  float w2v[16] = {R[0], U[0], F[0], 0, R[1], U[1], F[1], 0, R[2], U[2], F[2], 0,
                   -(P[0] * R[0] + P[1] * R[1] + P[2] * R[2]), -(P[0] * U[0] + P[1] * U[1] + P[2] * U[2]), -(P[0] * F[0] + P[1] * F[1] + P[2] * F[2]), 1};
  for (int r = 0; r < 4; r++) for (int cc = 0; cc < 4; cc++) { float a = 0; for (int k = 0; k < 4; k++) a += w2v[r * 4 + k] * P2c[k * 4 + cc]; vp[r * 4 + cc] = a; }
}
static bool MvInit(ID3D12Device* dev) {
  if (g_mvPso) return true;
  if (g_mvFailed) return false;
  g_mvFailed = true;
  HMODULE dc = LoadLibraryW(L"d3dcompiler_47.dll");
  auto compile = dc ? (D3DCompileFn)GetProcAddress(dc, "D3DCompile") : nullptr;
  ID3DBlob *b = nullptr, *e = nullptr;
  if (!compile || FAILED(compile(kMvHlsl, sizeof kMvHlsl - 1, "mvfix", nullptr, nullptr, "MvFix", "cs_5_0", 0, 0, &b, &e))) { Log("REBUILD MvFix shader: %s", e ? (const char*)e->GetBufferPointer() : "no compiler"); return false; }
  D3D12_DESCRIPTOR_RANGE r[2] = {};
  r[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; r[0].NumDescriptors = 2; r[0].OffsetInDescriptorsFromTableStart = 0;
  r[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV; r[1].NumDescriptors = 1; r[1].OffsetInDescriptorsFromTableStart = 2;
  D3D12_ROOT_PARAMETER p[2] = {};
  p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[1].DescriptorTable.NumDescriptorRanges = 2; p[1].DescriptorTable.pDescriptorRanges = r; p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  D3D12_ROOT_SIGNATURE_DESC rd{}; rd.NumParameters = 2; rd.pParameters = p;
  ID3DBlob *sig = nullptr, *err = nullptr;
  auto ser = (HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**, ID3DBlob**))GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12SerializeRootSignature");
  if (!ser || FAILED(ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err)) || FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), __uuidof(ID3D12RootSignature), (void**)&g_mvRoot))) return false;
  D3D12_COMPUTE_PIPELINE_STATE_DESC pd{}; pd.pRootSignature = g_mvRoot; pd.CS.pShaderBytecode = b->GetBufferPointer(); pd.CS.BytecodeLength = b->GetBufferSize();
  if (FAILED(dev->CreateComputePipelineState(&pd, __uuidof(ID3D12PipelineState), (void**)&g_mvPso))) return false;
  D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 4 * 64; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  if (FAILED(dev->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void**)&g_mvHeap))) { g_mvPso = nullptr; return false; }
  D3D12_HEAP_PROPERTIES up{}; up.Type = D3D12_HEAP_TYPE_UPLOAD;
  D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = 256 * 64; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  if (FAILED(dev->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, __uuidof(ID3D12Resource), (void**)&g_mvCb))) { g_mvPso = nullptr; return false; }
  D3D12_RANGE none{0, 0}; g_mvCb->Map(0, &none, (void**)&g_mvCbMem);
  g_mvFailed = false;
  Log("REBUILD motion vector fix ready");
  return true;
}
// At eye `eye`'s DLSS call (game's list, before Streamline), after its depth and vectors were copied (g_rbDepth, g_rbMv
// in NON_PIXEL_SHADER_RESOURCE). `c`: this eye's Streamline constants. Writes the game's tagged vectors `gameMv`.
void RbMvFixAtDlss(ID3D12GraphicsCommandList* l, int eye, const uint8_t* c, ID3D12Resource* gameMv, uint32_t gameState, bool oneEye) {
  float cur[16]; SlVP(c, cur);
  bool ready = oneEye && g_rbMvFix.load() && g_slHave[eye] && g_slLastHave && gameMv && g_rbDepth[eye] && g_rbMv[eye];
  float prevSelf[16], prevOther[16]; memcpy(prevSelf, g_slVP[eye], 64); memcpy(prevOther, g_slLastVP, 64);
  memcpy(g_slVP[eye], cur, 64); g_slHave[eye] = true; memcpy(g_slLastVP, cur, 64); g_slLastHave = true;
  if (!ready) return;
  ID3D12Device* dev = nullptr; if (FAILED(gameMv->GetDevice(__uuidof(ID3D12Device), (void**)&dev))) return;
  bool ok = MvInit(dev);
  D3D12_RESOURCE_DESC md = gameMv->GetDesc();
  if (ok && (!g_mvTex || g_mvTex->GetDesc().Width != md.Width || g_mvTex->GetDesc().Height != md.Height))
    g_mvTex = RbTexture(dev, (UINT)md.Width, md.Height, md.Format, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
  UINT inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  struct { float curInv[16], prevSelf[16], prevOther[16]; uint32_t ds[2]; float jit[2], mvScale[2], sgn; uint32_t mode; float thr; } k{};
  if (!ok || !g_mvTex || !Inv(cur, k.curInv)) { dev->Release(); return; }
  memcpy(k.prevSelf, prevSelf, 64); memcpy(k.prevOther, prevOther, 64);
  k.ds[0] = (uint32_t)md.Width; k.ds[1] = md.Height;
  memcpy(k.jit, c + 352, 8); memcpy(k.mvScale, c + 360, 8); k.sgn = g_rbMvSign; k.mode = (uint32_t)g_rbMvFix.load(); k.thr = g_rbMvThr.load();
  int a = g_mvAt = (g_mvAt + 1) & 63;  // the game records lists well ahead of the GPU
  memcpy(g_mvCbMem + 256 * a, &k, sizeof k);
  D3D12_CPU_DESCRIPTOR_HANDLE h = g_mvHeap->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)inc * 4 * a;
  D3D12_SHADER_RESOURCE_VIEW_DESC sv{}; sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sv.Texture2D.MipLevels = 1;
  sv.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; dev->CreateShaderResourceView(g_rbDepth[eye], &sv, h); h.ptr += inc;
  sv.Format = md.Format; dev->CreateShaderResourceView(g_rbMv[eye], &sv, h); h.ptr += inc;
  D3D12_UNORDERED_ACCESS_VIEW_DESC uv{}; uv.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D; uv.Format = md.Format;
  dev->CreateUnorderedAccessView(g_mvTex, nullptr, &uv, h);
  dev->Release();
  RbBarrier(l, g_mvTex, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  l->SetComputeRootSignature(g_mvRoot); l->SetDescriptorHeaps(1, &g_mvHeap);
  l->SetComputeRootConstantBufferView(0, g_mvCb->GetGPUVirtualAddress() + 256 * a);
  D3D12_GPU_DESCRIPTOR_HANDLE gh = g_mvHeap->GetGPUDescriptorHandleForHeapStart(); gh.ptr += (UINT64)inc * 4 * a;
  l->SetComputeRootDescriptorTable(1, gh);
  l->SetPipelineState(g_mvPso); l->Dispatch(((UINT)md.Width + 15) / 16, (md.Height + 15) / 16, 1);
  RbBarrier(l, g_mvTex, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
  RbBarrier(l, gameMv, gameState, D3D12_RESOURCE_STATE_COPY_DEST);
  CaptureRawCopy(l, gameMv, g_mvTex);
  RbBarrier(l, gameMv, D3D12_RESOURCE_STATE_COPY_DEST, gameState);
  c_mvFix++;
}
uint64_t RbMvFixCount() { return c_mvFix.exchange(0); }
