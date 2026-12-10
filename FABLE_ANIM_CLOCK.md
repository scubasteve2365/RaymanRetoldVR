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

## Answer (static pass, 2026-12-10)

Read from the exe on disk only: buildid 26941194, sha256 `4716c421c7736387c5c8f219ba6d0597d9cc1a1124332b4f82eb323de49227ed`. The game was not launched and no process was read. **Everything here is static-only; nothing was seen live.** Addresses are rvas in this exe (the same as live rvas). Rows, fields and signatures: HOOK_MAP.md section 10. Full working notes and disassembly on RigB: `C:\VRLab\scratch\fable_anim_pass\FINDINGS.md`.

### Outcome

- **It is the whole moving scene, as Steve feels.** Rayman, enemies, lums, platforms and friezes all get their drawn position through one list and one blend. Nothing is special about Rayman.
- **The freeze after a 0-step frame is explained.** Things get on this frame's list only when their update runs, and updates run only inside logic steps. With 0 steps the list is empty, so nothing is blended and nothing is pushed to the renderer.
- **The fix is one call site**, 0x24DE674 (ACTOR_BLEND_CALL): blend every interpolated object on every frame with an even blend.
- **No separate 60 Hz clock was found.** The 12 Hz double step in the forced 1/72 test is not explained by the code read. Keep the 1/60 tick and fix the blend instead; the 1/72 mode is not needed.

### Question 1: what clock places actors

Only the framework's step count. There is no other fixed-step accumulator in plain code (protected code was not read).

| Thing | When it runs | Code |
|---|---|---|
| Actor logic, movement, physics | per logic step, with the step length | step loop, world update 0x1A68950, actor update 0x1A6F210 |
| Snapshot of each instance's transform (P0 <- P1 <- P2) | once per logic step | 0x1A67340, called at 0x24DE4FA |
| Blend, position = lerp(P0, P1, D8) | every frame, but only over this frame's list W+0x220 | 0x1A673F0, called at 0x24DE674 |
| Pose animation | every frame, over the list W+0xBF0 | 0x1A67540, called at 0x24DE0FE |

Only position is blended. Rotation and scale always come from the newest step, so they move in 60 Hz steps even after the fix (see "Limits").

### Question 2: where the drawn transform is handed over

`INSTANCE_PUSH` 0xC85E20 writes the instance's matrix (from P2) into the Snowdrop entity's transform component. It is reached two ways: at once from the blend leaf 0xC87390 when instance+0x398 == 0 (the constructor default), and from the bridge jobs (0x1A678D0, 64 jobs after the framework update) for the pickables on W+0x220. Both depend on that list, so **neither runs for an object on a frame without a logic step**. The list is cleared at the end of each frame (0x1A67A50).

This fits runtime point 1 (a 0-step frame does not take its own blend) and explains why `stepfill` changed nothing: the paused-path phases it ran are not the bridge.

The one-frame delay (drawn on frame k = state of call k-1) is not traced. It should be the same for the camera and for actors, so it does not cause the hitch; it only matters if you compare against the camera you set yourself.

### Question 3: the smallest change

**G1 (recommended): replace the call at 0x24DE674.** There rcx = W (`*(exe+0x8729428)`), xmm1 = D8, rsi = framework. In our function:

1. Work out our own blend t (the mod's Even blend: lag += steps - dt/step, clamped 0 to 1, t = 1 - lag). On a 0-step frame t then lands near 1, which shows the newest step in full, so the sequence of shown times is even: about 0.83 of a step every frame.
2. Call the original 0x1A673F0(W, t).
3. For each handle in W+0xBF0 (count W+0xBF8) whose pickable is not already listed (pickable+0x198 == 0): resolve the handle as 0x1A673F0 does (HOOK_MAP section 10, "Handle to object"), check virtual +0x08 with 0x2371CC09, call virtual +0x40 with t. Instances with +0x398 == 0 push at once. If any instance has +0x398 == 1, also call 0x1A47550(W, pickable) so the bridge pushes it this frame.

That gives every rendered frame a new, evenly spaced position for every interpolated object, at normal game speed, with the logic untouched. It is the game's own code path run on one more set of objects, so the risk is low. Cost: one lerp per instance per frame.

Smaller variant: before the original call, call 0x1A47550(W, pickable) for every pickable in W+0xBF0 and pass our t. Only valid if registrations from this thread go straight to W+0x220 (probe P1).

Not recommended: running logic at 1/72. It changes game speed (0x18ED870 multiplies by a fixed 60), quantises scripted motion (0x1A74B80 rounds to 60 frames a second), and did not remove the hitch.

### Question 4: why about 9 % slow with one 1/72 step a frame

Not fully explained. One 1/72 step per frame at RigB's 69 to 70 fps is 3 to 4 % slow by itself. The rest is unexplained; 0x18ED870 (velocity = delta x 60 per call) is a candidate but it points the other way for most uses. Low priority, because the recommended fix keeps the 1/60 step.

### Open point: the 12 Hz double step in the forced 1/72 test

By the code, with a step on every frame and blend 1, every updated actor is snapshotted, P2 = P1, and pushed, so the picture should be as even as the logic. It was not. Candidates, all guesses:

1. Registrations from the actor update land on the pending list (thread check in 0x1A47550) and reach W+0x220 only after the blend has run, so on some frames the blend applies to nothing.
2. The actor's position is written from outside the step (a protected caller of 0xC67010, or a component's per-frame virtual +0x80 carrying root motion).
3. RigB's own 69 to 70 fps against a 72 Hz display.

Probe P2 tells them apart. This does not block G1.

### Read-only probes, in order (one launch)

| Probe | How | Expect |
|---|---|---|
| P1 | Pass-through hook at 0x24DE674. Per frame log steps (fw+0xC0), D8, count W+0x228, pending count W+0x288, interpolated count W+0xBF8, thread id. | W+0x228 = 0 on every 0-step frame, above 0 otherwise. If it is 0 on every frame and W+0x288 is above 0, the game's own blend never applies: use G1 with our own loop over W+0xBF0 and call 0x1A47550 for each. |
| P2 | Pick Rayman's instance (in W+0xBF0, the one whose P1 moves most, or the camera target). Per frame log P0.pos (+0x3D0), P1.pos (+0x410), P2.pos (+0x450) and the step counter (0x87ECAAC), at the hook and again at the entry of 0x1A67A50. | At the 60 tick: P1 moves on step frames, P2 unchanged on 0-step frames. In forced 1/72 mode: P1 going 1, 1, 1, 1, 1, 2 means the logic itself is uneven; P1 even but P2 uneven means something rewrites P2 after the blend. |
| P3 | Offset one instance's P2 on one frame only (zero-difference control first), then `grabseq`. | Shows which rendered frame draws it: the one-frame delay. |

Zero-difference control for G1: hook in place, call only the original with the game's own D8. Strips must match the unhooked run. Then switch on step 3 with the game's D8, then our t. Check with `grabseq` and `rayman_track.py`: Rayman's move per frame should be flat across the 6 positions, like the ground.

### Limits and what could go wrong

| Item | Note |
|---|---|
| Rotation and scale | Not blended by the game. Spinning or swinging things will still step 5 times in 6 frames after G1. If Steve sees it, the hook can blend the 3x3 rows of P0 and P1 itself (P0 keeps the full matrix). Not needed for the first test. |
| Teleport guard | The blend leaf skips the lerp when the move is larger than the float at 0x53B2AD4. Keep using the game's leaf so teleports and respawns do not smear. |
| Objects not in W+0xBF0 | Who fills that list was not found. Anything moving that is not on it (particles, cloth, things placed by Snowdrop itself) is not covered. If some class of object still hitches after G1, log whether it is on the list. |
| Threads | The hook site runs on the job thread that runs the game frame. Call 0x1A47550 only from there. |
| Game patches | All signatures are for 26941194 and are not in sigcheck.py yet. |
