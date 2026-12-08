# Fable brief: why is Rayman Legends Retold so heavy on the GPU?

Written 2026-12-08 for a fresh Fable pass, at Steve's request. Read HOOK_MAP.md (the map) and RE_NOTES.md sections named below first.

## The exe

- Rayman Legends Retold, Steam app 4084710, Snowdrop, D3D12, Denuvo. Steam buildid **26941194** (patched 2026-12-07), image size 0x1B9A2000. HOOK_MAP.md was made on 26720422; RE_NOTES "Port to 26941194" maps the addresses (code mostly +0x1AC10 or +0x196D0, data +0x26C00 to +0x27E60). Sections are now .data1 / .srdata.
- Denuvo rules: hook call sites, vtables or plain functions only; never patch protected bodies; nothing on disk but the mod's files.

## The question

Steve: "everything in my gut is telling me that performance should be better based on what I'm seeing on screen." Find what the GPU spends its time on, and which engine switches cut it without wrecking the picture. Static work plus our runtime numbers below; RigB can measure anything you propose.

## Measurements so far (RigB RTX 4090, treehouse hub, standing still, uncapped)

| Case | Output per view | ms per frame |
|---|---|---|
| Our stereo, Balanced, RT lighting on | 3760x3264 x 2 eyes | 14.2 |
| Our stereo, Balanced, RT lighting off | same | 11.7 |
| Flat (mod VR off), Balanced, RT on | 4672x2628 (same pixels) | 8.2 |
| Two flat views, estimate | | 16.4 |

- Stereo adds no overhead: the second eye costs less than a second flat frame (RE_NOTES "Flat vs stereo cost").
- Cost follows eye size because the render size is a ratio of it (3760: 68 fps, 3000: 90, 2600: 104).
- PIX capture, Balanced, 3760x3264 (RE_NOTES "GPU capture at Steve's eye size"): direct queue 15.7 ms per frame, about 7.8 ms per eye. Full-eye-size passes about 0.5 ms per eye; everything else at render size (4.25 M px) or quarter size. A 13-dispatch quarter-size compute chain spans 1.1 to 2.5 ms per eye. **8.2 of 31.4 ms the direct queue waits on other queues** (async compute, not readable in pixtool: no queue names). No PIX markers in the game. DLSS's own pass not identified in the replay.
- Engine globals poked live (RE_NOTES "Lighting settings cost", "Hidden settings cost"): only `Raytracing Enabled` changes cost (off: 72 to 86 fps; on the old build at a larger size it made it slower, 69 to 58, unexplained). `Probe Placement` 0 made it much slower. Probe updates, denoisers, diffuse quality, volumetric clouds, SSS, shadow distance, vegetation, detail levels, vista: no measurable change, likely because the global alone does not apply without the (often protected) setting callback.
- Steve's RigA (RTX 5090, Pimax Dream Air 72 Hz, 3760x3264, Performance, RT lighting off): holds 72, fpsVR app GPU about 7 ms.

## Open questions for you

1. What is the 13-dispatch quarter-size compute chain per eye, and the async-queue work the direct queue waits on (8 ms of 31)? GI probes, volumetrics, light culling, something else?
2. How do setting changes really apply? Find the apply path for the settings registry (callbacks, a "dirty" flag, a re-init) so a menu row could switch a setting live without touching protected bodies. Which settings cost the most GPU: GI quality/resolution, shadow quality, reflection probe resolution, spotlight shadows, post effect resolution, ambient occlusion, volumetric fog, water?
3. Is any per-view work repeated per eye that could be shared (shadow maps: an 858-draw list per eye at 0.22 ms; GI probe updates; clustered light lists)?
4. Anything clearly wasteful for VR: work sized by the window instead of the view, full-res passes that could be half-res, a pass that runs twice?

## Not wanted

- Removing or bypassing DRM, patching protected bodies, any online feature.
- Frame generation, alternate eye or warping (later phases).
