# Fable brief: the 60 Hz clock that makes moving things hitch at 72 Hz

Rayman Legends Retold, Steam buildid 26941194, exe `RaymanLegendsRetold_steam.exe` (Snowdrop + UbiArt ITF, Denuvo). Repo github.com/scubasteve2365/RaymanRetoldVR, branch main. Read HOOK_MAP.md ("TICK_*" rows) and RE_NOTES.md sections "Frame pacing at 72 Hz", "Rayman stutters against the world every 6th frame" and its follow-up tests.

Steve approved this pass on 2026-12-10.

## Rules

- Denuvo: only hook call sites, vtables or plain functions. Never patch inside protected function bodies, and never touch DRM.
- Addresses: HOOK_MAP addresses are static file addresses. Live rvas in this run are static + 0x1A210 in this area (scheduler call site static 0x24C3EF3 = live 0x24DE103). Give both where you can, and signatures where you can.
- Say for every claim whether it is static-only or was seen live.

## The problem

The VR mod renders at the headset rate, 72 Hz, both eyes from the same game tick. It sets the game camera itself on every frame, and the camera is smooth. The game's logic runs in fixed 1/60 steps: the scheduler at static 0x24C4510 sets the steps per frame (framework+0xC0) and the blend factor D8 (framework+0xD8).

Steve feels "subtle rubber banding" even with his head still. He says it's the whole moving scene, not only Rayman.

## Runtime evidence (RigB)

These come from per-frame captures of a strip of the left eye, block-matching Rayman and the ground. The ground moves 8 to 9 px every frame, evenly (sd under 1 px).

Rayman's move through the world in px per frame, by position after the frame with 0 logic steps:

| Mode | 0 | 1 | 2 | 3 | 4 | 5 |
|---|---|---|---|---|---|---|
| game's own blend | 8.0 | 1.1 | 12.2 | 7.2 | 8.1 | 8.1 |
| our even blend | 6.5 | 3.1 | 16.3 | 8.0 | 7.3 | 7.4 |
| blend fixed 1 | 9.8 | 1.3 | 10.1 | 10.3 | 9.3 | 10.3 |

1. **Alternating the blend 1/0 every frame** fits a model where what is drawn on frame k comes from the logic count and blend of call k-1. The exception is a 0-step frame: its own blend is not taken.
2. **One logic step of 1/72 on every frame** (scheduler call-site hook, steps=1, step 1/72, blend 1): there is never a 0-step frame. Rayman still moves about 7 px a frame and then about double (13 to 15 px) every 6 to 7 frames, roughly 12 times a second. The camera trace shows exactly one game frame per render frame. So something that places Rayman follows its own 60 Hz clock, apart from the logic steps. Rayman's speed also changed (about 9 % slower by camera speed) in this mode.
3. **Running the paused path's hand-off on 0-step frames changed nothing.** That hand-off is 1A6D150 with ids from 8161E38, 8165278 and 8161E34, then 191E510, then 1A707C0 (live rvas), called after the blend apply via the framework vtable +0x28.
4. **The blend apply runs every frame.** At live 24DE653..674, 1A673F0(ctx, D8) walks an object list and calls virtual +0x40 on objects of class 0x2371cc09.

## Questions

1. **What clock places animated actors on screen?** This covers Rayman, enemies, lums, and plants or props with animation: animation pose and root motion, the actor transform hand-off to Snowdrop, and any physics. Which of them accumulate real time in fixed 1/60 steps, or are gated to logic steps, apart from framework+0xC0? Give the function, the accumulator field and the constant (for example 1/60 or 60.0).
2. **Where is each actor's drawn transform handed to the renderer?** And does that hand-off run on frames without a logic step?
3. **What is the smallest call-site or vtable change** that gives every rendered frame an interpolated or updated transform for all moving things, at normal game speed? Options include driving that clock at the frame's real dt or 1/72, interpolating the hand-off with our own blend, or running the hand-off on 0-step frames.
4. **Why is the game about 9 % slower with one 1/72 step a frame?** Which code uses a fixed 1/60 instead of the step length?

Deliver your findings as additions to HOOK_MAP.md (new rows) plus a short answer section in this file. I will verify live.

## Added 2026-12-10 14:10 (RigB, still camera, no input, hub)

I took 96 consecutive frames with the camera still and Rayman idling, and measured the per-block image change frame to frame. Idle animation (Rayman's pose, rows 1950 to 2200, cols 2700 to 3000) changes on every frame, including the frame after a 0-step frame. The change ratio there is 0.95 to 0.99 of normal frames. No block holds still. So **pose animation updates every rendered frame**. The hitch is in **where actors are placed (world position or translation) while they move**, not in the pose. Prioritise question 1 for actor position: movement, physics, root motion, and the transform hand-off.
