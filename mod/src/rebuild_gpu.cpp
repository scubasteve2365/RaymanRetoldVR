// Rayman Legends Retold VR. Copyright (c) 2026 scubasteve2365. MIT licence.
//
// Rebuilt Stereo steps 4 to 8: the eye not drawn this tick is rebuilt on the GPU from the drawn eye (this tick) and its
// own last drawn picture (the held picture, last tick), each with its depth and camera.
// Ported from Wo Long VR's rebuild_gpu.inc (same author, MIT, WoLongVR commit 843ae13), itself after Rift Apart VR's
// rebuild (same author, MIT). Splat: every depth texel of a picture is placed in the world with the camera it was drawn
// with and seen from the target eye's camera (nearest wins: reversed Z, the larger value). Resolve2: for each output pixel
// the depth guesses around it are checked against the picture they would fetch from, the held picture first.
#include <windows.h>
#include <d3d12.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

extern void Log(const char* fmt, ...);
void CaptureRawCopy(ID3D12GraphicsCommandList* l, ID3D12Resource* dst, ID3D12Resource* src);
extern ID3D12Resource* g_rbDepth[2];
extern ID3D12Resource* g_rbMv[2];
extern bool g_rbValid[2];
extern uint32_t g_rbW, g_rbH;
extern uint8_t g_rbConst[2][452];
std::atomic<int> g_rbDiag{0};  // lab `rbdiag n`, and 4 at each snapshot / grabeyes: log the cameras of the next n rebuilds
ID3D12Resource* RbTexture(ID3D12Device* dev, UINT w, UINT h, DXGI_FORMAT f, D3D12_RESOURCE_FLAGS fl, D3D12_RESOURCE_STATES st);
void RbBarrier(ID3D12GraphicsCommandList* l, ID3D12Resource* r, uint32_t from, uint32_t to);

static const char kRbHlsl[] =
"cbuffer C : register(b0) {\n"
"    row_major float4x4 srcInv; row_major float4x4 dstVP; row_major float4x4 dstInv; row_major float4x4 srcVP;\n"
"    row_major float4x4 heldInv; row_major float4x4 heldVP; row_major float4x4 srcPrev; row_major float4x4 heldPrev;\n"
"    uint2 ds; uint2 os; uint own; float nearer; uint filt; uint edge;\n"
"    float moveThr; float lumThr; float2 srcJit; float2 heldJit; float jitSign; float viz;\n"
"    uint gapR; uint skySel; float2 mvScale;\n"
"    uint moveBg; float moveBgR; uint stale; uint holeMove;\n"
"    uint mvf; float mvTol; float2 pad3;\n"
"    row_major float4x4 dstVPd; row_major float4x4 dstInvd;\n"
"    row_major float4x4 prevEVP; uint selfMove; float selfThr; float2 pad4;\n"
"};\n"
"Texture2D<float4> srcColor : register(t0);\n"
"Texture2D<float> srcDepth : register(t1);\n"
"Texture2D<float4> heldColor : register(t2);\n"
"Texture2D<float> heldDepth : register(t3);\n"
"Texture2D<float2> srcMv : register(t4);\n"
"Texture2D<float2> heldMv : register(t5);\n"
"Texture2D<float4> prevColor : register(t6);\n"
"RWTexture2D<uint> map : register(u0);\n"
"RWTexture2D<float4> outColor : register(u1);\n"
"RWTexture2D<uint> ownMap : register(u2);\n"
"RWTexture2D<uint> maskA : register(u3);\n"
"RWTexture2D<uint> maskB : register(u4);\n"
"SamplerState lin : register(s0);\n"
"// How far a texel moved by itself since the engine's last frame (uv): where its camera alone would put it before, against\n"
"// where the game's motion vector says it was. Rayman's vectors are in clip units: uv change = mv x mvScale.\n"
"float2 ObjRes(float2 uv, float d, float4x4 inv, float4x4 prevVP, float2 mv) {\n"
"    float2 n = uv * 2 - 1; n.y = -n.y;\n"
"    float4 w = mul(float4(n, d, 1), inv); w /= w.w;\n"
"    float4 c = mul(w, prevVP);\n"
"    float2 pc = float2(c.x / c.w * 0.5 + 0.5, -c.y / c.w * 0.5 + 0.5);\n"
"    return pc - (uv + mv * mvScale);\n"
"}\n"
"// Build 76 lab (rbmovebg 1): moved by itself = residual differs from the scenery around it. 8 texels moveBgR away,\n"
"// the smallest residual of those stands for the camera error here (a shared camera error is not motion).\n"
"float ObjMoveRel(int2 id, float2 jit, Texture2D<float> dep, Texture2D<float2> mvt, float4x4 inv, float4x4 prevVP) {\n"
"    float2 uv = (float2(id) + 0.5 + jit * jitSign) / float2(ds);\n"
"    float2 r0 = ObjRes(uv, dep[id], inv, prevVP, mvt[id]);\n"
"    float best = 1e9; float2 rb = 0;\n"
"    [unroll] for (int i = 0; i < 8; i++) {\n"
"        float a = i * 0.785398; int2 t = clamp(id + int2(round(cos(a) * moveBgR), round(sin(a) * moveBgR)), int2(0, 0), int2(ds) - 1);\n"
"        float dt = dep[t]; if (dt <= 0) continue;\n"
"        float2 r = ObjRes((float2(t) + 0.5 + jit * jitSign) / float2(ds), dt, inv, prevVP, mvt[t]);\n"
"        float l = length(r); if (l < best) { best = l; rb = r; }\n"
"    }\n"
"    return best < 1e8 ? length(r0 - rb) : length(r0);\n"
"}\n"
"float ObjMove(float2 uv, float d, float4x4 inv, float4x4 prevVP, float2 mv) {\n"
"    float2 n = uv * 2 - 1; n.y = -n.y;\n"
"    float4 w = mul(float4(n, d, 1), inv); w /= w.w;\n"
"    float4 c = mul(w, prevVP);\n"
"    float2 pc = float2(c.x / c.w * 0.5 + 0.5, -c.y / c.w * 0.5 + 0.5);\n"
"    return length(pc - (uv + mv * mvScale));  // build 41: the game's vector times mvScale points to before (mv_probe, 0.02 px)\n"
"}\n"
"// Catmull-Rom, 5 taps (the 9 without the corners), kept inside the 2x2 texels around it so it cannot ring (Wo Long build 88).\n"
"float4 FetchF(Texture2D<float4> t, float2 uv, uint fm) {\n"
"    if (fm == 2) return t[min(int2(uv * float2(os)), int2(os) - 1)];\n"
"    if (!fm) return t.SampleLevel(lin, uv, 0);\n"
"    if (fm == 5) {  // Lanczos 2, 4x4 texels, no clamp (build 39 lab: rebuilt frames softer than drawn ones in head motion)\n"
"        float2 sp5 = uv * float2(os) - 0.5, b5 = floor(sp5), f5 = sp5 - b5; float4 acc = 0; float ws = 0;\n"
"        [unroll] for (int y = -1; y <= 2; y++) [unroll] for (int x = -1; x <= 2; x++) {\n"
"            float2 dd = float2(x, y) - f5; float2 pd = 3.14159265 * dd;\n"
"            float2 lw = (abs(dd) < 1e-4) ? 1.0 : 2.0 * sin(pd) * sin(pd * 0.5) / (pd * pd);\n"
"            float wgt = lw.x * lw.y; acc += t[clamp(int2(b5) + int2(x, y), int2(0, 0), int2(os) - 1)] * wgt; ws += wgt; }\n"
"        return max(acc / ws, 0); }\n"
"    float2 sz = float2(os), sp = uv * sz, t1 = floor(sp - 0.5) + 0.5, f = sp - t1;\n"
"    float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);\n"
"    float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);\n"
"    float2 w12 = w1 + w2, o12 = w2 / w12;\n"
"    float2 p0 = (t1 - 1) / sz, p3 = (t1 + 2) / sz, p12 = (t1 + o12) / sz;\n"
"    float wc = w12.x * w12.y, wu = w12.x * w0.y, wd = w12.x * w3.y, wl = w0.x * w12.y, wr = w3.x * w12.y;\n"
"    float4 r = (t.SampleLevel(lin, p12, 0) * wc + t.SampleLevel(lin, float2(p12.x, p0.y), 0) * wu + t.SampleLevel(lin, float2(p12.x, p3.y), 0) * wd\n"
"           + t.SampleLevel(lin, float2(p0.x, p12.y), 0) * wl + t.SampleLevel(lin, float2(p3.x, p12.y), 0) * wr) / (wc + wu + wd + wl + wr);\n"
"    if (fm == 4) return r;\n"
"    int2 b = clamp(int2(t1 - 0.5), int2(0, 0), int2(os) - 2);\n"
"    float4 a0 = t[b], a1 = t[b + int2(1, 0)], a2 = t[b + int2(0, 1)], a3 = t[b + int2(1, 1)];\n"
"    return clamp(r, min(min(a0, a1), min(a2, a3)), max(max(a0, a1), max(a2, a3)));\n"
"}\n"
"float4 Fetch(Texture2D<float4> t, float2 uv) { return FetchF(t, uv, filt); }\n"
"float4 FetchSky(Texture2D<float4> t, float2 uv) { uint m = skySel & 3; return FetchF(t, uv, m ? m : filt); }\n"
"[numthreads(16, 16, 1)] void Clear(uint2 id : SV_DispatchThreadID) { if (all(id < ds)) { map[id] = 0; ownMap[id] = 0; } }\n"
"[numthreads(16, 16, 1)] void SplatOwn(uint2 id : SV_DispatchThreadID) {\n"
"    if (!own || any(id >= ds)) return;\n"
"    float d = heldDepth[id];\n"
"    if (d <= 0) return;\n"
"    float2 n = (float2(id) + 0.5 + heldJit * jitSign) / float2(ds) * 2 - 1; n.y = -n.y;\n"
"    float4 w = mul(float4(n, d, 1), heldInv); w /= w.w;\n"
"    float4 c = mul(w, dstVP);\n"
"    if (c.w <= 0) return;\n"
"    float3 q = c.xyz / c.w;\n"
"    float2 p = float2(q.x * 0.5 + 0.5, -q.y * 0.5 + 0.5) * float2(ds);\n"
"    if (p.x < 0 || p.y < 0 || p.x >= ds.x || p.y >= ds.y || q.z <= 0) return;\n"
"    uint v = asuint(q.z) & ~1u;\n"
"    if ((own >= 3 || selfMove == 3) && (moveBg ? ObjMoveRel(int2(id), heldJit, heldDepth, heldMv, heldInv, heldPrev) : ObjMove((float2(id) + 0.5 + heldJit * jitSign) / float2(ds), d, heldInv, heldPrev, heldMv[id])) > moveThr) v |= 1;\n"
"    InterlockedMax(ownMap[uint2(p)], v);\n"
"}\n"
"[numthreads(16, 16, 1)] void Splat(uint2 id : SV_DispatchThreadID) {\n"
"    if (any(id >= ds)) return;\n"
"    float d = srcDepth[id];\n"
"    if (d <= 0) return;\n"
"    float2 n = (float2(id) + 0.5 + srcJit * jitSign) / float2(ds) * 2 - 1; n.y = -n.y;\n"
"    float4 w = mul(float4(n, d, 1), srcInv); w /= w.w;\n"
"    float4 c = mul(w, dstVPd);\n"
"    if (c.w <= 0) return;\n"
"    float3 q = c.xyz / c.w;\n"
"    float2 p = float2(q.x * 0.5 + 0.5, -q.y * 0.5 + 0.5) * float2(ds);\n"
"    if (p.x < 0 || p.y < 0 || p.x >= ds.x || p.y >= ds.y || q.z <= 0) return;\n"
"    uint v = asuint(q.z) & ~1u;\n"
"    if ((own >= 3 || selfMove == 3) && (moveBg ? ObjMoveRel(int2(id), srcJit, srcDepth, srcMv, srcInv, srcPrev) : ObjMove((float2(id) + 0.5 + srcJit * jitSign) / float2(ds), d, srcInv, srcPrev, srcMv[id])) > moveThr) v |= 1;\n"
"    InterlockedMax(map[uint2(p)], v);\n"
"}\n"
"// One depth guess d (or the sky) for the output pixel on ray n, looked up in the held picture (fromOwn) or the drawn eye's.\n"
"// Returns how far that picture's depth is from the guess where it lands (smaller is better), 1e9 when it shows something\n"
"// else there or the spot is outside it. s: where to fetch the colour.\n"
"float Try2(bool fromOwn, float2 n, float d, bool sky, out float2 s) {\n"
"    s = 0;\n"
"    float4 w = mul(float4(n, sky ? 1e-7 : d, 1), fromOwn ? dstInv : dstInvd); w /= w.w;\n"
"    float4 c = fromOwn ? mul(w, heldVP) : mul(w, srcVP);\n"
"    if (c.w <= 0) return 1e9;\n"
"    float3 q = c.xyz / c.w;\n"
"    s = float2(q.x * 0.5 + 0.5, -q.y * 0.5 + 0.5);\n"
"    if (s.x < 0 || s.x > 1 || s.y < 0 || s.y > 1) return 1e9;\n"
"    float2 j = fromOwn ? heldJit : srcJit;\n"
"    int2 st = clamp(int2(s * float2(ds) - j * jitSign), int2(0, 0), int2(ds) - 1);\n"
"    float sd = 0;\n"
"    if (fromOwn) sd = heldDepth[st]; else sd = srcDepth[st];\n"
"    if (sky) return sd <= 0 ? 1.0 : 1e9;\n"
"    if (sd > q.z * nearer || sd * nearer * nearer < q.z) return 1e9;  // reversed Z: larger is nearer\n"
"    return abs(sd - q.z) / max(q.z, 1e-7);\n"
"}\n"
"// Build 88 lab (rbstale 1): is the held picture's thing at depth d on ray n gone? Its point is put in the drawn eye's\n"
"// picture (this tick). If the drawn eye sees clearly farther there on all 4 texels around it, nothing hid the point\n"
"// from the drawn eye, so it would show if it were still there: it moved away (the old place of a moving thing).\n"
"// Needs no motion vectors and no threshold, so it does not depend on how fast the thing moves on screen.\n"
"bool HeldGone(float2 n, float d) {\n"
"    float4 w = mul(float4(n, d, 1), dstInv); w /= w.w;\n"
"    float4 c = mul(w, srcVP);\n"
"    if (c.w <= 0) return false;\n"
"    float3 q = c.xyz / c.w;\n"
"    float2 s = float2(q.x * 0.5 + 0.5, -q.y * 0.5 + 0.5);\n"
"    if (s.x < 0 || s.x > 1 || s.y < 0 || s.y > 1 || q.z <= 0) return false;\n"
"    int2 b = clamp(int2(floor(s * float2(ds) - srcJit * jitSign - 0.5)), int2(0, 0), int2(ds) - 2);\n"
"    float mx = max(max(srcDepth[b], srcDepth[b + int2(1, 0)]), max(srcDepth[b + int2(0, 1)], srcDepth[b + int2(1, 1)]));\n"
"    return mx * nearer < q.z;  // reversed Z: smaller is farther\n"
"}\n"
"[numthreads(16, 16, 1)] void Resolve2(uint2 id : SV_DispatchThreadID) {\n"
"    if (any(id >= os)) return;\n"
"    float2 uv = (float2(id) + 0.5) / float2(os);\n"
"    float2 n = uv * 2 - 1; n.y = -n.y;\n"
"    int2 m = int2(uv * float2(ds));\n"
"    int2 b = int2(floor(uv * float2(ds) - 0.5));\n"
"    float eo = 1e9, ed = 1e9; float2 so = 0, sdr = 0, s = 0; uint ko = 0, kd = 0;\n"
"    [unroll] for (int k = 0; k < 4; k++) {\n"
"        int2 t = clamp(b + int2(k & 1, k >> 1), int2(0, 0), int2(ds) - 1);\n"
"        uint a = own ? ownMap[t] : 0;\n"
"        if (a) { float e = Try2(true, n, asfloat(a & ~1u), false, s); if (e < eo) { eo = e; so = s; ko = a; } }\n"
"        uint c = map[t];\n"
"        if (c) { float e2 = Try2(false, n, asfloat(c & ~1u), false, s); if (e2 < ed) { ed = e2; sdr = s; kd = c; } }\n"
"    }\n"
"    bool ownOk = eo < 1e8, drawnOk = ed < 1e8;\n"
"    float od = asfloat(ko & ~1u), cd = asfloat(kd & ~1u);\n"
"    // build 88 lab: drop a held pick that is the old place of a moving thing (rbstale), or a moving held pick in a hole (rbholemove)\n"
"    bool gone = ownOk && ((stale && HeldGone(n, od)) || (holeMove && !drawnOk && (ko & 1)));\n"
"    if (gone) ownOk = false;\n"
"    // build 98 lab (rbself 3): things that move by themselves (the game's vectors minus the camera, over moveThr: Rayman\n"
"    // running) never come from the held picture; where the drawn eye has one, its picture of this tick is used.\n"
"    if (selfMove == 3 && drawnOk && ((kd & 1) || (ownOk && (ko & 1)))) { if (viz > 2.5) { outColor[id] = (kd & 1) ? float4(1, 0.5, 0, 1) : float4(1, 1, 0, 1); return; } outColor[id] = Fetch(srcColor, sdr); return; }\n"
"    // The drawn eye where the held picture has nothing valid, where it sees something clearly nearer (moved in front since),\n"
"    // and for things that move by themselves (own 3).\n"
"    bool takeDrawn = drawnOk && (!ownOk || cd > od * nearer || (own >= 3 && ((ko & 1) || ((kd & 1) && cd >= od * 0.97))));\n"
"    // build 91 lab (rbcol t): the held picture is one frame older. Where both pictures show the same surface but its colour\n"
"    // changed by more than t (an animation, Rayman moving over himself, a flame), take the drawn eye (this tick), so the\n"
"    // rebuilt frame is not a repeat of the last one. Small differences (the eyes' own shading) keep the held picture.\n"
"    // build 95 lab (rbself n): moved by itself, found without motion vectors. The drawn eye's surface here is put in the\n"
"    // drawn eye's OWN last picture (two ticks back, same eye, so the same shading): a colour change of more than selfThr\n"
"    // there means the thing moved or animated (Rayman, enemies), so the rebuilt eye takes this tick's picture.\n"
"    // build 96 lab (rbself 2 tol): inside the mask grown from the old place of a moving thing over the drawn eye's surfaces of\n"
"    // about the same depth (its whole body), take this tick's picture.\n"
"    if (selfMove == 2 && own && !takeDrawn && drawnOk && maskA[clamp(m, int2(0, 0), int2(ds) - 1)]) { takeDrawn = true; if (viz > 2.5) { outColor[id] = float4(1, 0.5, 0, 1); return; } }\n"
"    if (selfMove == 1 && !takeDrawn && ownOk && drawnOk && cd * nearer >= od) {\n"
"        float4 ws = mul(float4(n, cd, 1), dstInvd); ws /= ws.w; float4 cp = mul(ws, prevEVP);\n"
"        if (cp.w > 0) { float2 sp = float2(cp.x / cp.w * 0.5 + 0.5, -cp.y / cp.w * 0.5 + 0.5);\n"
"            if (sp.x >= 0 && sp.x <= 1 && sp.y >= 0 && sp.y <= 1) {\n"
"                float3 ca = FetchF(srcColor, sdr, 0).rgb, cb = FetchF(prevColor, sp, 0).rgb; float3 dd = abs(ca - cb);\n"
"                if (max(dd.r, max(dd.g, dd.b)) > selfThr) { takeDrawn = true; if (viz > 2.5) { outColor[id] = float4(1, 0.5, 0, 1); return; } } } } }\n"
"    if (!takeDrawn && lumThr > 0 && ownOk && drawnOk && cd * nearer >= od) {\n"
"        float3 ca = FetchF(heldColor, so, 0).rgb, cb = FetchF(srcColor, sdr, 0).rgb; float3 dd = abs(ca - cb);\n"
"        if (max(dd.r, max(dd.g, dd.b)) > lumThr) takeDrawn = true; }\n"
"    // build 92 lab (rbmvf): the held picture of this eye is the engine's previous frame, which the drawn eye's motion\n"
"    // vectors point into. So the drawn eye gives this tick's shape and place, and its vector finds the same surface in\n"
"    // this eye's own last picture: colour with this eye's shading, nothing repeated from the last frame. mvf 2 also\n"
"    // prefers the drawn shape wherever it is not clearly behind the held one. A colour far from the drawn one (the\n"
"    // vector led somewhere else) falls back to the drawn colour.\n"
"    if (mvf >= 2 && !takeDrawn && drawnOk && own && cd * nearer >= od) takeDrawn = true;\n"
"    if (takeDrawn && mvf && own && viz <= 0) {\n"
"        int2 st = clamp(int2(sdr * float2(ds) - srcJit * jitSign), int2(0, 0), int2(ds) - 1);\n"
"        float2 hp = sdr + srcMv[st] * mvScale;\n"
"        float4 dc = Fetch(srcColor, sdr);\n"
"        if (hp.x >= 0 && hp.x <= 1 && hp.y >= 0 && hp.y <= 1) {\n"
"            float4 hc = Fetch(heldColor, hp); float3 dd = abs(hc.rgb - dc.rgb);\n"
"            outColor[id] = max(dd.r, max(dd.g, dd.b)) < mvTol ? hc : dc; return; }\n"
"        outColor[id] = dc; return; }\n"
"    if (takeDrawn) { outColor[id] = (viz > 1.5 && gone) ? float4(1, 1, 0, 1) : viz > 0 ? float4(1, 0, 0, 1) : Fetch(srcColor, sdr); return; }\n"
"    if (ownOk) { outColor[id] = viz > 0 ? float4(0, 0.8, 0, 1) : Fetch(heldColor, so); return; }\n"
"    // sky (no depth, so never in a map): valid only where the source picture shows sky there too\n"
"    if ((skySel & 4) && Try2(false, n, 0, true, s) < 1e8) { outColor[id] = viz > 0 ? float4(0.5, 0, 0, 1) : FetchSky(srcColor, s); return; }\n"
"    if (own && Try2(true, n, 0, true, s) < 1e8) { outColor[id] = viz > 0 ? float4(0, 0.4, 0, 1) : FetchSky(heldColor, s); return; }\n"
"    if (Try2(false, n, 0, true, s) < 1e8) { outColor[id] = viz > 0 ? float4(0.5, 0, 0, 1) : FetchSky(srcColor, s); return; }\n"
"    // Seen by neither picture. Walk out in 8 directions to the first texel with a valid guess of its own (or valid sky).\n"
"    // Of those, leave out the nearest thing (the outline that uncovered this spot) and take the closest of the rest:\n"
"    // its colour is stretched over the gap.\n"
"    float hk[8] = {0, 0, 0, 0, 0, 0, 0, 0}; float hr[8] = {0, 0, 0, 0, 0, 0, 0, 0}; bool ho[8] = {false, false, false, false, false, false, false, false};\n"
"    float2 hs[8] = {float2(0, 0), float2(0, 0), float2(0, 0), float2(0, 0), float2(0, 0), float2(0, 0), float2(0, 0), float2(0, 0)};\n"
"    float kn = 0;\n"
"    [loop] for (int i = 0; i < 8; i++) {\n"
"        int2 dir = int2(i == 0 || i == 1 || i == 7 ? 1 : i == 3 || i == 4 || i == 5 ? -1 : 0, i == 1 || i == 2 || i == 3 ? 1 : i == 5 || i == 6 || i == 7 ? -1 : 0);\n"
"        [loop] for (int r = 1; r <= (int)gapR; r += (r < 8 ? 1 : r < 32 ? 2 : 4)) {\n"
"            int2 t2 = m + dir * r;\n"
"            if (t2.x < 0 || t2.y < 0 || t2.x >= (int)ds.x || t2.y >= (int)ds.y) break;\n"
"            float2 nt = (float2(t2) + 0.5) / float2(ds) * 2 - 1; nt.y = -nt.y;\n"
"            uint a2 = own ? ownMap[t2] : 0; uint c2 = map[t2];\n"
"            bool hit = false;\n"
"            if (a2 && !(holeMove && (a2 & 1)) && !(stale && HeldGone(nt, asfloat(a2 & ~1u))) && Try2(true, nt, asfloat(a2 & ~1u), false, s) < 1e8) { hit = true; ho[i] = true; hk[i] = asfloat(a2 & ~1u); }\n"
"            else if (c2 && Try2(false, nt, asfloat(c2 & ~1u), false, s) < 1e8) { hit = true; hk[i] = asfloat(c2 & ~1u); }\n"
"            else if (!a2 && !c2) {\n"
"                if (own && Try2(true, nt, 0, true, s) < 1e8) { hit = true; ho[i] = true; }\n"
"                else if (Try2(false, nt, 0, true, s) < 1e8) hit = true;\n"
"            }\n"
"            if (hit) { hs[i] = s; hr[i] = r * ((dir.x != 0 && dir.y != 0) ? 1.414 : 1.0); kn = max(kn, hk[i]); break; }\n"
"        }\n"
"    }\n"
"    int pick = -1; float pr = 1e9;\n"
"    [loop] for (int i2 = 0; i2 < 8; i2++) if (hr[i2] > 0 && hk[i2] * nearer < kn && hr[i2] < pr) { pr = hr[i2]; pick = i2; }\n"
"    if (pick < 0) { [loop] for (int i3 = 0; i3 < 8; i3++) if (hr[i3] > 0 && hr[i3] < pr) { pr = hr[i3]; pick = i3; } }\n"
"    if (pick >= 0) { outColor[id] = viz > 0 ? float4(0, 0, 1, 1) : (ho[pick] ? Fetch(heldColor, hs[pick]) : Fetch(srcColor, hs[pick])); return; }\n"
"    // last resort (nothing valid within reach): the held picture turned to this view\n"
"    float4 w9 = mul(float4(n, 1e-7, 1), own ? dstInv : dstInvd); w9 /= w9.w;\n"
"    float4 c9 = own ? mul(w9, heldVP) : mul(w9, srcVP);\n"
"    float2 s9 = saturate(float2(c9.x / c9.w * 0.5 + 0.5, -c9.y / c9.w * 0.5 + 0.5));\n"
"    outColor[id] = viz > 0 ? float4(1, 0, 1, 1) : (own ? Fetch(heldColor, s9) : Fetch(srcColor, s9));\n"
"}\n"
"// build 96 lab: did the drawn eye itself see a change at this rebuilt texel since its own last picture (same eye, no\n"
"// shading difference)? Its surface here is put in both of its pictures and the colours compared (rbseed t).\n"
"bool SeedChanged(float2 n, uint2 id) {\n"
"    uint c = map[id]; if (!c) return false;\n"
"    float4 w = mul(float4(n, asfloat(c & ~1u), 1), dstInvd); w /= w.w; float4 q1 = mul(w, srcVP), q2 = mul(w, prevEVP);\n"
"    if (q1.w <= 0 || q2.w <= 0) return false;\n"
"    float2 u1 = float2(q1.x / q1.w * 0.5 + 0.5, -q1.y / q1.w * 0.5 + 0.5), u2 = float2(q2.x / q2.w * 0.5 + 0.5, -q2.y / q2.w * 0.5 + 0.5);\n"
"    float3 dd = abs(FetchF(srcColor, u1, 0).rgb - FetchF(prevColor, u2, 0).rgb); return max(dd.r, max(dd.g, dd.b)) > pad4.x;\n"
"}\n"
"// build 96 lab: seeds = held texels whose thing is gone (old place of a moving thing), carrying its depth\n"
"[numthreads(16, 16, 1)] void Seed(uint2 id : SV_DispatchThreadID) {\n"
"    if (any(id >= ds)) return; uint v = 0; uint a = own ? ownMap[id] : 0;\n"
"    if (a) { float2 n = (float2(id) + 0.5) / float2(ds) * 2 - 1; n.y = -n.y; if (HeldGone(n, asfloat(a & ~1u)) && SeedChanged(n, id)) v = a & ~1u; }\n"
"    maskA[id] = v;\n"
"}\n"
"#define GROW(SRC, DST, R) { if (any(id >= ds)) return; uint v = SRC[id]; if (!v) { uint c = map[id] & ~1u; if (c) { float d = asfloat(c); [unroll] for (int k = 0; k < 8; k++) { int2 o = int2(k == 0 || k == 1 || k == 7 ? 1 : k == 3 || k == 4 || k == 5 ? -1 : 0, k == 1 || k == 2 || k == 3 ? 1 : k == 5 || k == 6 || k == 7 ? -1 : 0) * R; int2 t = int2(id) + o; if (t.x < 0 || t.y < 0 || t.x >= (int)ds.x || t.y >= (int)ds.y) continue; uint w = SRC[t]; if (w && abs(asfloat(w) - d) <= selfThr * asfloat(w)) { v = c; break; } } } } DST[id] = v; }\n"
"[numthreads(16, 16, 1)] void G32(uint2 id : SV_DispatchThreadID) GROW(maskA, maskB, 32)\n"
"[numthreads(16, 16, 1)] void G16(uint2 id : SV_DispatchThreadID) GROW(maskB, maskA, 16)\n"
"[numthreads(16, 16, 1)] void G8(uint2 id : SV_DispatchThreadID) GROW(maskA, maskB, 8)\n"
"[numthreads(16, 16, 1)] void G4(uint2 id : SV_DispatchThreadID) GROW(maskB, maskA, 4)\n"
"[numthreads(16, 16, 1)] void G2(uint2 id : SV_DispatchThreadID) GROW(maskA, maskB, 2)\n"
"[numthreads(16, 16, 1)] void G1(uint2 id : SV_DispatchThreadID) GROW(maskB, maskA, 1)\n";

struct RbConst {
  float srcInv[16], dstVP[16], dstInv[16], srcVP[16], heldInv[16], heldVP[16], srcPrev[16], heldPrev[16];
  uint32_t ds[2], os[2]; uint32_t own; float nearer; uint32_t filt, edge;
  float moveThr, lumThr, srcJit[2], heldJit[2], jitSign, viz;
  uint32_t gapR, skySel; float mvScale[2];
  uint32_t moveBg; float moveBgR; uint32_t stale, holeMove;
  uint32_t mvf; float mvTol, pad3[2];
  float dstVPd[16], dstInvd[16];  // build 94: the rebuilt eye for the drawn-eye path (jitter taken out, rbv2c)
  float prevEVP[16]; uint32_t selfMove; float selfThr, pad4[2];  // build 95: the drawn eye's own last picture (rbself)
};
static_assert(sizeof(RbConst) <= 1024, "constants");

// Settings (lab commands in main.cpp: rbown, rbnear, rbfilt, rbviz, rbgap, rbjit, rbmove, rbsky).
std::atomic<int> g_rbOwn{1};  // build 89: 1 with rbstale 1 (lab notes "Rebuilt blur on moving Rayman": +12 dB moving, Rayman clean). build 41: 3.  // build 41: 3 default (+1.3 dB running once the vector sign was fixed).            // 0 drawn eye only (step 4), 1 held picture first (step 5), 3 + moving things (steps 6, 7)
std::atomic<float> g_rbNearer{1.15f};    // reversed Z ratio counted as clearly nearer
std::atomic<int> g_rbFilt{0};            // build 37: bilinear (Catmull-Rom made the rebuilt frames 10 % sharper than the drawn ones in motion, lab notes "Rebuilt over-sharp"). 0 bilinear, 1 9-tap Catmull-Rom, 2 nearest, 3 5-tap Catmull-Rom
std::atomic<int> g_rbViz{0};             // 1: colours by source (green held, red drawn, blue gap fill, magenta last resort)
std::atomic<float> g_rbGapNear{2.0f};    // game units: the nearest thing whose stereo band the gap walk must cross
std::atomic<int> g_rbGapMax{192};
std::atomic<float> g_rbJitSign{1.f};
std::atomic<int> g_rbMoveBg{0}; std::atomic<float> g_rbMoveBgR{48.f};  // build 76 lab: rbmovebg 0|1 [reach in texels]
std::atomic<float> g_rbMoveThr{0.001f};  // build 99: 0.001 with rbself 3 (a tester chose B, 2026-12-20). build 78: 0.01 (lab notes "Rebuilt moving-thing sweep": 0.05 smeared moving things). build 70: 0.05 (0.0015 fired on still scenery and copied the drawn eye's lighting, lab notes "Ghosting audit, build 68"); lab `rbmove 0.0015` = old
std::atomic<float> g_rbV2cX{0.f}, g_rbV2cY{0.f}; std::atomic<int> g_rbV2cLog{0};  // build 93 lab
std::atomic<int> g_rbMvf{0}; std::atomic<float> g_rbMvTol{0.25f};  // build 92 lab: rbmvf n [tol]
std::atomic<float> g_rbCol{0.f};  // build 91 lab: rbcol t (0 off)
std::atomic<int> g_rbSelf{3}; std::atomic<float> g_rbSelfThr{0.06f}, g_rbSeedThr{0.1f};  // build 95 lab: rbself n [t]
std::atomic<float> g_rbPrev{0.f};  // build 89 lab: rbprev f
std::atomic<int> g_rbStale{1}, g_rbHoleMove{0};  // build 89: rbstale on by default  // build 88 lab: rbstale 0|1, rbholemove 0|1 (lab notes "Rebuilt blur on moving Rayman")
std::atomic<int> g_rbSky{2};
std::atomic<int> g_rbFwdSign{1};         // view z = fwdSign x camera row 2 (set from RBCAM: Streamline fwd against the mod's row 2)

static ID3D12Device* g_dev;
static ID3D12RootSignature* g_root;
static ID3D12PipelineState *g_psoClear, *g_psoSplat, *g_psoSplatOwn, *g_psoResolve, *g_psoMask[7];  // build 96: Seed, G32..G1
static ID3D12DescriptorHeap* g_heap; static UINT g_inc;
static ID3D12Resource* g_cb; static uint8_t* g_cbMem;
static ID3D12Resource *g_maskA, *g_maskB;
static ID3D12Resource *g_map, *g_ownMap, *g_out, *g_held[2], *g_heldD[2], *g_heldM[2], *g_prevE[2];  // build 95: g_prevE = each eye's picture before its held one  // held picture, depth and motion of each eye
static bool g_failed;
static float g_heldVP[2][16], g_heldCam[2][16]; static bool g_heldOk[2]; static bool g_prevOk[2];
static float g_heldJit[2][2];
static std::atomic<uint64_t> c_rebuilds{0}, c_skipped{0};
static std::atomic<bool> g_lastOk{false};

static bool Inv(const float* m, float* o) {  // 4x4 inverse (general)
  float inv[16];
  inv[0] = m[5]*m[10]*m[15]-m[5]*m[11]*m[14]-m[9]*m[6]*m[15]+m[9]*m[7]*m[14]+m[13]*m[6]*m[11]-m[13]*m[7]*m[10];
  inv[4] = -m[4]*m[10]*m[15]+m[4]*m[11]*m[14]+m[8]*m[6]*m[15]-m[8]*m[7]*m[14]-m[12]*m[6]*m[11]+m[12]*m[7]*m[10];
  inv[8] = m[4]*m[9]*m[15]-m[4]*m[11]*m[13]-m[8]*m[5]*m[15]+m[8]*m[7]*m[13]+m[12]*m[5]*m[11]-m[12]*m[7]*m[9];
  inv[12] = -m[4]*m[9]*m[14]+m[4]*m[10]*m[13]+m[8]*m[5]*m[14]-m[8]*m[6]*m[13]-m[12]*m[5]*m[10]+m[12]*m[6]*m[9];
  inv[1] = -m[1]*m[10]*m[15]+m[1]*m[11]*m[14]+m[9]*m[2]*m[15]-m[9]*m[3]*m[14]-m[13]*m[2]*m[11]+m[13]*m[3]*m[10];
  inv[5] = m[0]*m[10]*m[15]-m[0]*m[11]*m[14]-m[8]*m[2]*m[15]+m[8]*m[3]*m[14]+m[12]*m[2]*m[11]-m[12]*m[3]*m[10];
  inv[9] = -m[0]*m[9]*m[15]+m[0]*m[11]*m[13]+m[8]*m[1]*m[15]-m[8]*m[3]*m[13]-m[12]*m[1]*m[11]+m[12]*m[3]*m[9];
  inv[13] = m[0]*m[9]*m[14]-m[0]*m[10]*m[13]-m[8]*m[1]*m[14]+m[8]*m[2]*m[13]+m[12]*m[1]*m[10]-m[12]*m[2]*m[9];
  inv[2] = m[1]*m[6]*m[15]-m[1]*m[7]*m[14]-m[5]*m[2]*m[15]+m[5]*m[3]*m[14]+m[13]*m[2]*m[7]-m[13]*m[3]*m[6];
  inv[6] = -m[0]*m[6]*m[15]+m[0]*m[7]*m[14]+m[4]*m[2]*m[15]-m[4]*m[3]*m[14]-m[12]*m[2]*m[7]+m[12]*m[3]*m[6];
  inv[10] = m[0]*m[5]*m[15]-m[0]*m[7]*m[13]-m[4]*m[1]*m[15]+m[4]*m[3]*m[13]+m[12]*m[1]*m[7]-m[12]*m[3]*m[5];
  inv[14] = -m[0]*m[5]*m[14]+m[0]*m[6]*m[13]+m[4]*m[1]*m[14]-m[4]*m[2]*m[13]-m[12]*m[1]*m[6]+m[12]*m[2]*m[5];
  inv[3] = -m[1]*m[6]*m[11]+m[1]*m[7]*m[10]+m[5]*m[2]*m[11]-m[5]*m[3]*m[10]-m[9]*m[2]*m[7]+m[9]*m[3]*m[6];
  inv[7] = m[0]*m[6]*m[11]-m[0]*m[7]*m[10]-m[4]*m[2]*m[11]+m[4]*m[3]*m[10]+m[8]*m[2]*m[7]-m[8]*m[3]*m[6];
  inv[11] = -m[0]*m[5]*m[11]+m[0]*m[7]*m[9]+m[4]*m[1]*m[11]-m[4]*m[3]*m[9]-m[8]*m[1]*m[7]+m[8]*m[3]*m[5];
  inv[15] = m[0]*m[5]*m[10]-m[0]*m[6]*m[9]-m[4]*m[1]*m[10]+m[4]*m[2]*m[9]+m[8]*m[1]*m[6]-m[8]*m[2]*m[5];
  float det = m[0]*inv[0]+m[1]*inv[4]+m[2]*inv[8]+m[3]*inv[12];
  if (std::fabs(det) < 1e-30f) return false;
  for (int i = 0; i < 16; i++) o[i] = inv[i] / det;
  return true;
}
// World-to-clip (row vectors) from a camera-to-world (rows right, up, row 2, position) and the eye's view-to-clip.
static void MakeVP(const float* cam, const float* v2c, float* vp) {
  const float s = (float)g_rbFwdSign.load();
  const float* R = cam; const float* U = cam + 4; float F[3] = {cam[8] * s, cam[9] * s, cam[10] * s}; const float* P = cam + 12;
  float w2v[16] = {R[0], U[0], F[0], 0, R[1], U[1], F[1], 0, R[2], U[2], F[2], 0,
                   -(P[0] * R[0] + P[1] * R[1] + P[2] * R[2]), -(P[0] * U[0] + P[1] * U[1] + P[2] * U[2]), -(P[0] * F[0] + P[1] * F[1] + P[2] * F[2]), 1};
  for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) { float a = 0; for (int k = 0; k < 4; k++) a += w2v[r * 4 + k] * v2c[k * 4 + c]; vp[r * 4 + c] = a; }
}
typedef HRESULT(WINAPI* D3DCompileFn)(LPCVOID, SIZE_T, LPCSTR, const void*, void*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
static bool InitGpu(ID3D12Device* dev) {
  if (g_root) return true;
  if (g_failed || !dev) return false;
  g_failed = true;  // until everything below worked
  HMODULE dc = LoadLibraryW(L"d3dcompiler_47.dll");
  auto compile = dc ? (D3DCompileFn)GetProcAddress(dc, "D3DCompile") : nullptr;
  if (!compile) { Log("REBUILD d3dcompiler_47.dll missing"); return false; }
  const char* names[11] = {"Clear", "Splat", "SplatOwn", "Resolve2", "Seed", "G32", "G16", "G8", "G4", "G2", "G1"};
  ID3DBlob* cs[11] = {};
  for (int i = 0; i < 11; i++) {
    ID3DBlob* err = nullptr;
    if (FAILED(compile(kRbHlsl, sizeof kRbHlsl - 1, "rebuild", nullptr, nullptr, names[i], "cs_5_0", 0, 0, &cs[i], &err))) {
      Log("REBUILD shader %s: %s", names[i], err ? (const char*)err->GetBufferPointer() : "?"); return false; }
  }
  D3D12_DESCRIPTOR_RANGE r[2] = {};
  r[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; r[0].NumDescriptors = 7; r[0].OffsetInDescriptorsFromTableStart = 0;
  r[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV; r[1].NumDescriptors = 5; r[1].OffsetInDescriptorsFromTableStart = 7;
  D3D12_ROOT_PARAMETER p[2] = {};
  p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[1].DescriptorTable.NumDescriptorRanges = 2; p[1].DescriptorTable.pDescriptorRanges = r;
  p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  D3D12_STATIC_SAMPLER_DESC s{}; s.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR; s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  s.MaxLOD = D3D12_FLOAT32_MAX; s.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  D3D12_ROOT_SIGNATURE_DESC rd{}; rd.NumParameters = 2; rd.pParameters = p; rd.NumStaticSamplers = 1; rd.pStaticSamplers = &s;
  ID3DBlob *sig = nullptr, *err = nullptr;
  auto ser = (HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**, ID3DBlob**))GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12SerializeRootSignature");
  if (!ser || FAILED(ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) { Log("REBUILD root signature failed"); return false; }
  if (FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), __uuidof(ID3D12RootSignature), (void**)&g_root))) return false;
  ID3D12PipelineState** pso[11] = {&g_psoClear, &g_psoSplat, &g_psoSplatOwn, &g_psoResolve, &g_psoMask[0], &g_psoMask[1], &g_psoMask[2], &g_psoMask[3], &g_psoMask[4], &g_psoMask[5], &g_psoMask[6]};
  for (int i = 0; i < 11; i++) {
    D3D12_COMPUTE_PIPELINE_STATE_DESC pd{}; pd.pRootSignature = g_root; pd.CS.pShaderBytecode = cs[i]->GetBufferPointer(); pd.CS.BytecodeLength = cs[i]->GetBufferSize();
    if (FAILED(dev->CreateComputePipelineState(&pd, __uuidof(ID3D12PipelineState), (void**)pso[i]))) { Log("REBUILD pipeline %s failed", names[i]); g_root = nullptr; return false; }
  }
  D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 12 * 4; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  if (FAILED(dev->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void**)&g_heap))) { g_root = nullptr; return false; }
  g_inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  D3D12_HEAP_PROPERTIES up{}; up.Type = D3D12_HEAP_TYPE_UPLOAD;
  D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = 1024 * 4; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
  bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  if (FAILED(dev->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, __uuidof(ID3D12Resource), (void**)&g_cb))) { g_root = nullptr; return false; }
  D3D12_RANGE none{0, 0}; g_cb->Map(0, &none, (void**)&g_cbMem);
  g_dev = dev; g_failed = false;
  Log("REBUILD compute ready (clear, splat, splat held, resolve)");
  return true;
}
static uint32_t GapReach(const float* camA, const float* camB, const float* v2c) {
  float dx = camA[12] - camB[12], dy = camA[13] - camB[13], dz = camA[14] - camB[14];
  float base = sqrtf(dx * dx + dy * dy + dz * dz), fpx = v2c[0] * g_rbW * 0.5f;
  int r = (int)(fpx * base / std::max(g_rbGapNear.load(), 0.01f) * 1.25f) + 4;
  return (uint32_t)std::max(8, std::min(r, g_rbGapMax.load()));
}

bool RbRebuiltOk() { return g_lastOk.load(); }
// Lab scoring: the rebuilt picture (COPY_SOURCE) and an eye's held picture (NON_PIXEL_SHADER_RESOURCE).
ID3D12Resource* RbOutTex() { return g_out; }
ID3D12Resource* RbHeldTex(int e) { return g_held[e]; }
// Called from the mono eye copy at Present (alternate eye, Rebuilt Stereo), on its own command list, after the drawn eye
// `e` was copied into eye[e] (state COPY_SOURCE). Rebuilds eye[1 - e] for this tick's cameras `cams` (camera-to-world).
// `slot` 0..2: the caller's ring slot, free on the GPU (its fence was waited for).
// writeEye false (lab scoring): the rebuilt picture stays in g_out.
std::atomic<int> g_rbSlCam{1}; static float g_slCamDiff = 0;
// Build 38 (REBUILT_STEREO.md "Time the rebuild's own command list with GPU timestamps"): a timestamp before the first
// pass and after the eye copy, per command slot (3), read back when the slot comes round again (its fence has passed).
static ID3D12QueryHeap* g_tsHeap; static ID3D12Resource* g_tsBuf; static double g_tsFreq = 0; static bool g_tsFailed;
static bool g_tsPending[8]; static double g_tsSum = 0, g_tsMax = 0; static uint32_t g_tsN = 0;
static bool TsInit() {
  if (g_tsHeap) return true; if (g_tsFailed) return false; g_tsFailed = true;
  D3D12_QUERY_HEAP_DESC qd{}; qd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP; qd.Count = 16;
  if (FAILED(g_dev->CreateQueryHeap(&qd, IID_PPV_ARGS(&g_tsHeap)))) return false;
  D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
  D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = 16 * 8; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g_tsBuf)))) return false;
  ID3D12CommandQueue* q = nullptr; D3D12_COMMAND_QUEUE_DESC cq{}; cq.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
  if (SUCCEEDED(g_dev->CreateCommandQueue(&cq, IID_PPV_ARGS(&q)))) { UINT64 f = 0; q->GetTimestampFrequency(&f); g_tsFreq = (double)f; q->Release(); }
  if (g_tsFreq <= 0) return false;
  g_tsFailed = false; return true;
}
static void TsRead(int slot) {
  if (!g_tsBuf || !g_tsPending[slot]) return;
  g_tsPending[slot] = false;
  D3D12_RANGE r{(SIZE_T)slot * 16, (SIZE_T)slot * 16 + 16}; uint64_t* p = nullptr;
  if (SUCCEEDED(g_tsBuf->Map(0, &r, (void**)&p))) {
    uint64_t a = p[slot * 2], b = p[slot * 2 + 1]; D3D12_RANGE none{0, 0}; g_tsBuf->Unmap(0, &none);
    if (b > a) { double ms = (b - a) * 1000.0 / g_tsFreq; g_tsSum += ms; if (ms > g_tsMax) g_tsMax = ms; g_tsN++; }
  }
}
bool RbRecord(ID3D12GraphicsCommandList* l, int slot, int e, ID3D12Resource* const eye[2], const float camsIn[2][16], bool writeEye) {
  int tsSlot = slot & 7; bool ts = false;
  const float (*cams)[16] = camsIn;
  g_lastOk = false;
  int o = 1 - e;
  if (!eye[0] || !eye[1] || !g_rbValid[e] || !g_rbDepth[e]) { c_skipped++; return false; }
  ID3D12Device* dev = nullptr;
  if (FAILED(eye[e]->GetDevice(__uuidof(ID3D12Device), (void**)&dev))) return false;
  bool ok = InitGpu(dev);
  D3D12_RESOURCE_DESC cd = eye[e]->GetDesc();
  if (ok && (!g_out || g_out->GetDesc().Width != cd.Width || g_out->GetDesc().Height != cd.Height || !g_map || g_map->GetDesc().Width != g_rbW || g_map->GetDesc().Height != g_rbH || !g_heldD[0])) {
    g_out = RbTexture(dev, (UINT)cd.Width, cd.Height, cd.Format, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    for (int k = 0; k < 2; k++) {
      g_held[k] = RbTexture(dev, (UINT)cd.Width, cd.Height, cd.Format, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE); g_heldOk[k] = false;
      g_prevE[k] = RbTexture(dev, (UINT)cd.Width, cd.Height, cd.Format, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE); g_prevOk[k] = false;
      D3D12_RESOURCE_DESC dd = g_rbDepth[e]->GetDesc(), md = g_rbMv[e]->GetDesc();
      g_heldD[k] = RbTexture(dev, (UINT)dd.Width, dd.Height, dd.Format, dd.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
      g_heldM[k] = RbTexture(dev, (UINT)md.Width, md.Height, md.Format, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    g_map = RbTexture(dev, g_rbW, g_rbH, DXGI_FORMAT_R32_UINT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    g_ownMap = RbTexture(dev, g_rbW, g_rbH, DXGI_FORMAT_R32_UINT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    g_maskA = RbTexture(dev, g_rbW, g_rbH, DXGI_FORMAT_R32_UINT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    g_maskB = RbTexture(dev, g_rbW, g_rbH, DXGI_FORMAT_R32_UINT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    Log("REBUILD output %llux%u format %u, depth map %ux%u", (unsigned long long)cd.Width, cd.Height, (unsigned)cd.Format, g_rbW, g_rbH);
  }
  dev->Release();
  if (!ok || !g_out || !g_map || !g_ownMap || !g_held[0] || !g_held[1] || !g_heldD[0] || !g_heldD[1] || !g_heldM[0] || !g_heldM[1] || !g_prevE[0] || !g_prevE[1] || !g_maskA || !g_maskB) { c_skipped++; return false; }
  // build 95: keep this eye's last picture and camera (two ticks back) before the held picture is replaced
  bool prevOk = false; float prevVP[16];
  if (g_heldOk[e]) {
    RbBarrier(l, g_prevE[e], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    RbBarrier(l, g_held[e], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    CaptureRawCopy(l, g_prevE[e], g_held[e]);
    RbBarrier(l, g_held[e], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    RbBarrier(l, g_prevE[e], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    memcpy(prevVP, g_heldVP[e], 64); prevOk = true; g_prevOk[e] = true;
  }
  // The drawn eye's picture becomes its held picture (source now, held for the rebuild of this eye next tick).
  RbBarrier(l, g_held[e], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  CaptureRawCopy(l, g_held[e], eye[e]);
  RbBarrier(l, g_held[e], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  // Its depth and motion too: the capture textures are rewritten at the eye's next DLSS call, which the game may record
  // before this eye is rebuilt from them (and in native lab scoring, every tick).
  ID3D12Resource* cp[4][2] = {{g_heldD[e], g_rbDepth[e]}, {g_heldM[e], g_rbMv[e]}};
  for (int i = 0; i < 2; i++) {
    RbBarrier(l, cp[i][0], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    RbBarrier(l, cp[i][1], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    CaptureRawCopy(l, cp[i][0], cp[i][1]);
    RbBarrier(l, cp[i][0], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    RbBarrier(l, cp[i][1], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  }
  const float* v2cIn = (const float*)(g_rbConst[e] + 32);
  const float* jit = (const float*)(g_rbConst[e] + 352);
  // Build 93 lab (rbv2c sx sy): the 0.2 to 0.3 px up/down wobble of the reprojected drawn eye (lab notes "Real Rebuilt
  // measured") does not follow rbjit, so the jitter may sit inside Streamline's view-to-clip too. Take it out:
  // row 2 x / y terms minus s * 2 * jitter / render size. rbv2clog n logs the terms of the next n rebuilds.
  float v2cU[16]; memcpy(v2cU, v2cIn, 64);
  { float sx = g_rbV2cX.load(), sy = g_rbV2cY.load();
    if (g_rbW && g_rbH) { v2cU[8] -= sx * 2.f * jit[0] / (float)g_rbW; v2cU[9] -= sy * 2.f * jit[1] / (float)g_rbH; }
    if (g_rbV2cLog.load() > 0) { g_rbV2cLog--; Log("RBV2C eye %d | v2c row2 %.6f %.6f %.6f %.6f | row0 %.5f %.5f row1 %.5f %.5f | jit %.4f %.4f px | render %ux%u | used %.6f %.6f",
        e, v2cIn[8], v2cIn[9], v2cIn[10], v2cIn[11], v2cIn[0], v2cIn[1], v2cIn[4], v2cIn[5], jit[0], jit[1], g_rbW, g_rbH, v2cU[8], v2cU[9]); } }
  const float* v2c = v2cIn;  // build 94: the held-picture path keeps the game's matrix (measured: it needs it)
  const float* mvs = (const float*)(g_rbConst[e] + 360);
  RbConst k{};
  // rbslcam 1: the drawn eye's camera comes from the Streamline constants given with its depth (same frame for sure), and
  // the other eye keeps its offset from the drawn eye taken from the mod's pair (the pair ring may be a frame off).
  float use[2][16]; memcpy(use, cams, sizeof use);
  if (g_rbSlCam.load()) {
    const float* f = (const float*)g_rbConst[e];
    const float* P = f + 94; const float* U = f + 97; const float* R = f + 100; const float* F = f + 103; const float s = (float)g_rbFwdSign.load();
    float sl[16] = {R[0], R[1], R[2], 0, U[0], U[1], U[2], 0, F[0] * s, F[1] * s, F[2] * s, 0, P[0], P[1], P[2], 1};
    float ce[16], co[16], ie[16], rel[16];
    memcpy(ce, cams[e], 64); memcpy(co, cams[o], 64); ce[3] = ce[7] = ce[11] = 0; ce[15] = 1; co[3] = co[7] = co[11] = 0; co[15] = 1;
    float dp = 0; for (int i = 0; i < 3; i++) dp = (std::max)(dp, fabsf(ce[12 + i] - sl[12 + i]));
    if (dp > g_slCamDiff) g_slCamDiff = dp;
    if (Inv(ce, ie)) {
      for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) { float a = 0; for (int q = 0; q < 4; q++) a += co[r * 4 + q] * ie[q * 4 + c]; rel[r * 4 + c] = a; }
      for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) { float a = 0; for (int q = 0; q < 4; q++) a += rel[r * 4 + q] * sl[q * 4 + c]; use[o][r * 4 + c] = a; }
      memcpy(use[e], sl, 64);
      if (s < 0) for (int i = 8; i < 11; i++) { use[0][i] = -use[0][i]; use[1][i] = -use[1][i]; }  // MakeVP applies the sign again
    }
  }
  cams = use;
  float srcVP[16], dstVP[16]; MakeVP(cams[e], v2c, srcVP); MakeVP(cams[o], v2c, dstVP);
  float srcVPd[16], dstVPd[16]; MakeVP(cams[e], v2cU, srcVPd); MakeVP(cams[o], v2cU, dstVPd);
  if (g_rbDiag.load() > 0) {  // build 29: what the rebuild of the other eye starts from (headset Rebuilt pictures came out identical)
    g_rbDiag--;
    float dc = 0, dvp = 0; for (int i = 0; i < 3; i++) { float d = cams[o][12 + i] - cams[e][12 + i]; dc += d * d; }
    for (int i = 0; i < 16; i++) dvp = (std::max)(dvp, fabsf(srcVP[i] - dstVP[i]));
    float dp = 0; for (int i = 0; i < 3; i++) { float d = camsIn[o][12 + i] - camsIn[e][12 + i]; dp += d * d; }
    Log("RBDIAG drawn eye %d, rebuilt eye %d | drawn camera at %.4f %.4f %.4f (Streamline), rebuilt at %.4f %.4f %.4f: %.4f apart (pair ring %.4f apart) | view-projection max difference %.5f | slcam %d",
        e, o, cams[e][12], cams[e][13], cams[e][14], cams[o][12], cams[o][13], cams[o][14], sqrtf(dc), sqrtf(dp), dvp, g_rbSlCam.load());
  }
  // The engine's last frame before this one drew the other eye: its camera is what the game's motion vectors start from.
  if (g_heldOk[o]) memcpy(k.srcPrev, g_heldVP[o], 64); else memcpy(k.srcPrev, srcVP, 64);
  if (g_heldOk[e]) memcpy(k.heldPrev, g_heldVP[e], 64); else memcpy(k.heldPrev, dstVP, 64);
  // Build 89 lab (rbprev f): the camera the game's motion vectors start from, moved by f times this tick's eye offset toward
  // the eye of the picture (0 = the other eye's last camera, as before; 0.5 = between the eyes; 1 = this eye's own place).
  // At World size 10 % the eyes are 0.64 game units apart, about 66 px of parallax: if the game's previous camera is not the
  // other eye, every near still thing looks as if it moved (lab notes "Rebuilt blur on moving Rayman").
  float pf = g_rbPrev.load();
  if (pf != 0.f) {
    float pc[16], vp[16];
    if (g_heldOk[o]) { memcpy(pc, g_heldCam[o], 64); for (int i = 0; i < 3; i++) pc[12 + i] += pf * (cams[e][12 + i] - cams[o][12 + i]); MakeVP(pc, v2c, vp); memcpy(k.srcPrev, vp, 64); }
    if (g_heldOk[e]) { memcpy(pc, g_heldCam[e], 64); for (int i = 0; i < 3; i++) pc[12 + i] += pf * (cams[o][12 + i] - cams[e][12 + i]); MakeVP(pc, v2c, vp); memcpy(k.heldPrev, vp, 64); }
  }
  if (!Inv(srcVPd, k.srcInv) || !Inv(dstVP, k.dstInv) || !Inv(dstVPd, k.dstInvd)) { c_skipped++; return false; }
  memcpy(k.srcVP, srcVPd, 64); memcpy(k.dstVP, dstVP, 64); memcpy(k.dstVPd, dstVPd, 64);
  bool own = g_rbOwn.load() > 0 && g_heldOk[o] && Inv(g_heldVP[o], k.heldInv);
  if (own) memcpy(k.heldVP, g_heldVP[o], 64);
  k.own = own ? (uint32_t)g_rbOwn.load() : 0;
  k.ds[0] = g_rbW; k.ds[1] = g_rbH; k.os[0] = (uint32_t)cd.Width; k.os[1] = cd.Height;
  k.nearer = g_rbNearer; k.filt = (uint32_t)g_rbFilt.load(); k.edge = 0; k.moveThr = g_rbMoveThr; k.lumThr = g_rbCol;
  k.srcJit[0] = jit[0]; k.srcJit[1] = jit[1]; k.heldJit[0] = g_heldJit[o][0]; k.heldJit[1] = g_heldJit[o][1];
  k.jitSign = g_rbJitSign; k.viz = (float)g_rbViz.load(); k.gapR = GapReach(cams[e], cams[o], v2c); k.skySel = (uint32_t)g_rbSky.load();
  k.mvScale[0] = mvs[0]; k.mvScale[1] = mvs[1]; k.moveBg = (uint32_t)g_rbMoveBg.load(); k.moveBgR = g_rbMoveBgR; k.stale = (uint32_t)g_rbStale.load(); k.mvf = (uint32_t)g_rbMvf.load(); k.mvTol = g_rbMvTol; k.holeMove = (uint32_t)g_rbHoleMove.load();
  if (prevOk) memcpy(k.prevEVP, prevVP, 64); k.selfMove = (prevOk || g_rbSelf.load() == 2) ? (uint32_t)g_rbSelf.load() : 0; k.selfThr = g_rbSelfThr; k.pad4[0] = g_rbSeedThr;
  memcpy(g_cbMem + 1024 * slot, &k, sizeof k);
  // Descriptors: t0 drawn colour, t1 drawn depth, t2 held colour, t3 held depth, t4 drawn motion, t5 held motion, u0 map, u1 out, u2 own map.
  D3D12_CPU_DESCRIPTOR_HANDLE h = g_heap->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)g_inc * 12 * slot;
  D3D12_SHADER_RESOURCE_VIEW_DESC sv{}; sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sv.Texture2D.MipLevels = 1;
  int he = own ? o : e;
  sv.Format = cd.Format; g_dev->CreateShaderResourceView(g_held[e], &sv, h); h.ptr += g_inc;
  sv.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; g_dev->CreateShaderResourceView(g_heldD[e], &sv, h); h.ptr += g_inc;
  sv.Format = cd.Format; g_dev->CreateShaderResourceView(g_held[he], &sv, h); h.ptr += g_inc;
  sv.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; g_dev->CreateShaderResourceView(g_heldD[he], &sv, h); h.ptr += g_inc;
  sv.Format = DXGI_FORMAT_R16G16_FLOAT; g_dev->CreateShaderResourceView(g_heldM[e], &sv, h); h.ptr += g_inc;
  g_dev->CreateShaderResourceView(g_heldM[he], &sv, h); h.ptr += g_inc;
  sv.Format = cd.Format; g_dev->CreateShaderResourceView(g_prevE[e], &sv, h); h.ptr += g_inc;
  D3D12_UNORDERED_ACCESS_VIEW_DESC uv{}; uv.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
  uv.Format = DXGI_FORMAT_R32_UINT; g_dev->CreateUnorderedAccessView(g_map, nullptr, &uv, h); h.ptr += g_inc;
  uv.Format = cd.Format; g_dev->CreateUnorderedAccessView(g_out, nullptr, &uv, h); h.ptr += g_inc;
  uv.Format = DXGI_FORMAT_R32_UINT; g_dev->CreateUnorderedAccessView(g_ownMap, nullptr, &uv, h); h.ptr += g_inc;
  g_dev->CreateUnorderedAccessView(g_maskA, nullptr, &uv, h); h.ptr += g_inc;
  g_dev->CreateUnorderedAccessView(g_maskB, nullptr, &uv, h);
  RbBarrier(l, g_out, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  l->SetComputeRootSignature(g_root);
  l->SetDescriptorHeaps(1, &g_heap);
  l->SetComputeRootConstantBufferView(0, g_cb->GetGPUVirtualAddress() + 1024 * slot);
  D3D12_GPU_DESCRIPTOR_HANDLE gh = g_heap->GetGPUDescriptorHandleForHeapStart(); gh.ptr += (UINT64)g_inc * 12 * slot;
  l->SetComputeRootDescriptorTable(1, gh);
  D3D12_RESOURCE_BARRIER ub[2] = {}; ub[0].Type = ub[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; ub[0].UAV.pResource = g_map; ub[1].UAV.pResource = g_ownMap;
  UINT gx = (g_rbW + 15) / 16, gy = (g_rbH + 15) / 16;
  if (g_dev && TsInit()) { TsRead(tsSlot); l->EndQuery(g_tsHeap, D3D12_QUERY_TYPE_TIMESTAMP, tsSlot * 2); ts = true; }
  l->SetPipelineState(g_psoClear); l->Dispatch(gx, gy, 1); l->ResourceBarrier(2, ub);
  l->SetPipelineState(g_psoSplat); l->Dispatch(gx, gy, 1);
  if (own) { l->SetPipelineState(g_psoSplatOwn); l->Dispatch(gx, gy, 1); }
  l->ResourceBarrier(2, ub);
  if (k.selfMove == 2 && own) {  // build 96 lab: seed and grow the moving-thing mask
    D3D12_RESOURCE_BARRIER all{}; all.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; all.UAV.pResource = nullptr;
    for (int i = 0; i < 7; i++) { l->SetPipelineState(g_psoMask[i]); l->Dispatch(gx, gy, 1); l->ResourceBarrier(1, &all); }
  }
  l->SetPipelineState(g_psoResolve); l->Dispatch(((UINT)cd.Width + 15) / 16, (cd.Height + 15) / 16, 1);
  RbBarrier(l, g_out, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
  if (writeEye) {
    RbBarrier(l, eye[o], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    CaptureRawCopy(l, eye[o], g_out);
    RbBarrier(l, eye[o], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
  }
  if (ts) { l->EndQuery(g_tsHeap, D3D12_QUERY_TYPE_TIMESTAMP, tsSlot * 2 + 1); l->ResolveQueryData(g_tsHeap, D3D12_QUERY_TYPE_TIMESTAMP, tsSlot * 2, 2, g_tsBuf, (UINT64)tsSlot * 16); g_tsPending[tsSlot] = true; }
  // This eye's picture, depth and camera are now the held ones for the other eye's next rebuild of it.
  memcpy(g_heldVP[e], srcVP, 64); memcpy(g_heldCam[e], cams[e], 64); g_heldJit[e][0] = jit[0]; g_heldJit[e][1] = jit[1]; g_heldOk[e] = true;
  c_rebuilds++;
  g_lastOk = true;
  return true;
}
void RbGpuStats(char* out, size_t n) {
  extern uint64_t RbMvFixCount();
  { static int k = 0; if (++k % 5 == 0 || g_tsN) { if (g_tsN) Log("RBTIME rebuild on the GPU: avg %.3f ms, max %.3f ms over %u rebuilds", g_tsSum / g_tsN, g_tsMax, g_tsN); g_tsSum = g_tsMax = 0; g_tsN = 0; } }
  snprintf(out, n, "rebuilt %llu, skipped %llu, motion fixes %llu | own %d near %.3f filter %d viz %d gap near %.2f jit %+.0f fwd %+d | slcam %d, pair camera vs Streamline up to %.3f",
           (unsigned long long)c_rebuilds.exchange(0), (unsigned long long)c_skipped.exchange(0), (unsigned long long)RbMvFixCount(), g_rbOwn.load(), g_rbNearer.load(), g_rbFilt.load(),
           g_rbViz.load(), g_rbGapNear.load(), g_rbJitSign.load(), g_rbFwdSign.load(), g_rbSlCam.load(), g_slCamDiff); g_slCamDiff = 0;
}
#include "rebuild_mv.inc"
#include <string>
// Lab commands (command file): rbown n, rbnear f, rbfilt n, rbviz n, rbgap near max, rbjit s, rbmove f, rbsky n, rbfwd s.
bool RbCommand(const std::string& c, const std::string& line) {
  float a = 0, b = 0; int n = sscanf(line.c_str(), "%*s %f %f", &a, &b);
  if (n < 1) return false;
  if (c == "rbslcam") g_rbSlCam = (int)a;
  if (c == "rbown") g_rbOwn = (int)a;
  else if (c == "rbnear") g_rbNearer = a;
  else if (c == "rbfilt") g_rbFilt = (int)a;
  else if (c == "rbviz") g_rbViz = (int)a;
  else if (c == "rbgap") { g_rbGapNear = a; if (n > 1) g_rbGapMax = (int)b; }
  else if (c == "rbjit") g_rbJitSign = a;
  else if (c == "rbmove") g_rbMoveThr = a;
  else if (c == "rbstale") g_rbStale = (int)a;
  else if (c == "rbprev") g_rbPrev = a;
  else if (c == "rbcol") g_rbCol = a;
  else if (c == "rbv2c") { g_rbV2cX = a; g_rbV2cY = n > 1 ? b : a; }
  else if (c == "rbv2clog") g_rbV2cLog = (int)a;
  else if (c == "rbseed") g_rbSeedThr = a;
  else if (c == "rbself") { g_rbSelf = (int)a; if (n > 1) g_rbSelfThr = b; }
  else if (c == "rbmvf") { g_rbMvf = (int)a; if (n > 1) g_rbMvTol = b; }
  else if (c == "rbholemove") g_rbHoleMove = (int)a;
  else if (c == "rbmovebg") { g_rbMoveBg = (int)a; if (n > 1) g_rbMoveBgR = b; }
  else if (c == "rbsky") g_rbSky = (int)a;
  else if (c == "rbfwd") g_rbFwdSign = a < 0 ? -1 : 1;
  else if (c == "rbmvfix") g_rbMvFix = (int)a;
  else if (c == "rbmvthr") { extern std::atomic<float> g_rbMvThr; g_rbMvThr = a; }
  else if (c == "rbmvsign") g_rbMvSign = a < 0 ? -1.f : 1.f;
  else return false;
  Log("CMD %s", line.c_str());
  return true;
}
