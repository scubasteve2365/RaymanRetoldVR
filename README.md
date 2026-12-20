# Rayman Legends Retold VR

<img src="docs/images/cover.jpg" alt="Rayman Legends Retold VR cover art" width="60%">

True stereo VR for Rayman Legends Retold. Both eyes are drawn from the same game tick, so there is no alternate-eye shimmer and no warping. You stand inside the game's 3D world, or play it on a big screen with real depth, seated with a gamepad; there are no motion controls. DLSS works in both eyes.

**Download:** see [Releases](../../releases). Version 1.1 is for the game update of 18 December 2026 (Steam build 27387622).

**New in 1.1:**
- Rebuilt Stereo: Rayman no longer smears when he runs. Things that move on their own (Rayman, characters) now come from the eye the game just drew.
- Rebuilt Stereo: world prompts (such as "Y Enter") update every frame, so they no longer judder when the camera pans.
- The green light beams of the underwater spy cameras now match in both eyes.
- Screen view: new Silhouette fix setting (On by default) removes a faint ghost copy of the scene in fog and haze.

**Support:** Rayman Legends Retold VR is free. If you enjoy it, you can [buy me a coffee](https://buymeacoffee.com/scubasteve2365).

## What you need

- The Steam version of Rayman Legends Retold
- A PC VR headset with an OpenXR runtime. Two have been tested:
  - SteamVR, set as your OpenXR runtime (SteamVR settings, OpenXR), with a Pimax headset
  - Virtual Desktop's VDXR, for headsets like the Meta Quest 3
- A gamepad (Xbox type)
- For DLSS in both eyes, an NVIDIA RTX card

## Install

1. Unzip the release anywhere.
2. Double click `Install RaymanRetoldVR.bat` and type 1. It finds the game through Steam. If it cannot, paste the game folder when asked.
3. Start SteamVR or connect Virtual Desktop, then start the game from Steam as usual. VR starts by itself.

To uninstall, run the same bat file and type 2. The game folder goes back to how it was, and the game's own settings are kept.

If another mod already uses `version.dll` in the game folder, the installer renames it to `version_chain.dll` and this mod loads it, so both keep working. Uninstall puts it back.

The mod is not signed, so Windows may warn you about the bat file. It is plain text, so you can read it first. Windows Smart App Control can block unsigned mod DLLs. If it is on and the game stays flat, that is the likely cause.

## Two ways to play

- **3D world** (the default): you stand in the game world. The game's HUD, menus, pause screen, loading screens and videos show on a flat panel fixed in the room in front of you.
- **Screen**: the game plays on a big 16:9 screen in front of you like a stage, with real 3D depth behind it and in front of it.

Switch with the **View mode** row, at the top of both the 3D view and Screen view tabs.

## Mod menu

Hold both thumbsticks in for half a second to open the menu in the headset, or press Insert on the keyboard. The game does not see your input while it is open. Every change is saved straight away and takes effect at once, unless it says next launch. The bottom of the menu explains the setting you are on.

| Control | In the menu |
|---|---|
| LB / RB or LT / RT | Change tab |
| D-pad up / down | Choose a setting |
| D-pad left / right | Change it |
| A | Select |
| B, or both thumbsticks | Close |

On the keyboard: Page Up and Page Down change tab, arrow keys choose and change, Enter selects, Esc or Insert closes.

Settings are saved in `RaymanRetoldVR.ini` in the game folder. You never need to edit it.

### General

<img src="docs/images/menu-general.png" alt="The General tab of the mod menu" width="70%">

| Setting | What it does |
|---|---|
| Recenter | Makes the way you face now the game camera's direction, and your head's position its starting point. Your headset's own recenter does the same |
| Take snapshot | Saves what each eye sees two seconds after you press A (the menu closes first). The pictures go to the `vrlab_snaps` folder in the game folder. Attach them to bug reports |
| Resolution | How many pixels the game draws for each eye. 100% (the default) is what your headset asks for. Higher is sharper and slower. Next launch |
| Sharpening | The game's own sharpening. 0.4 is the game's default |
| Reset to defaults | Puts every setting in the menu back to its default |

### 3D view

<img src="docs/images/menu-3d.png" alt="The 3D view tab of the mod menu" width="70%">

| Setting | What it does |
|---|---|
| View mode | 3D world or Screen |
| World size | How big the world looks around you. Smaller makes it a model you look into with strong 3D, bigger makes it closer to life size with less depth. 10% is the default |
| Camera turns | Locked (the default): the world never turns around you, and the view only slides along with Rayman. With the game: the world turns when the game camera turns |
| Game HUD in 3D | Panel (the default): the HUD on its own panel fixed in the room. Hidden: no HUD while you play. In your view: drawn in each eye, so it follows your head |
| HUD size | How wide the HUD panel is |
| World prompts | Prompts like Enter at doors and Teensie bubbles. Whole (the default) always draws them in full. As the game draws them can cut holes in them in VR |

### Screen view

<img src="docs/images/menu-screen.png" alt="The Screen view tab of the mod menu" width="70%">

| Setting | What it does |
|---|---|
| View mode | 3D world or Screen |
| Screen distance, Screen size | Where the screen sits and how big it is. The default is 2.30 m wide at 2.50 m |
| Screen depth | How strong the 3D is on the screen. 0% is flat, 100% (the default) is natural for the screen size. Lower it if far scenery is hard to focus on |
| Pop-out | Moves the screen deeper into the game world, so more of the world comes out toward you. 100% is the default, 0% keeps the screen at the play area |
| Background | The colour of the empty room around the screen: Black, or Green for cutting the screen out with a chroma key (Virtual Desktop passthrough or recording) |
| Silhouette fix | On (the default) draws the full eye picture, which removes a faint ghost copy of the scene in fog and haze. Off uses the old 16:9 picture |

### Performance

<img src="docs/images/menu-performance.png" alt="The Performance tab of the mod menu" width="70%">

| Setting | What it does |
|---|---|
| Stereo | Native (the default): the game draws both eyes every frame. Rebuilt Stereo: the game draws one eye a frame and the other is rebuilt from depth for the same moment. Much faster, but the edges of moving things can show small errors |
| DLSS output size | The size DLSS draws each eye at before the game's last steps. The game uses 87.5%. Lower is softer and faster |
| DLSS model | Game's (J, the default) is sharper in motion. Older (F) is a little faster and softer |
| Water | The game's water quality, which the game's own menu does not show. Lowest (the default) gives flat water that looks the same in both eyes. Low and Medium add ripples, but their sparkle differs between the eyes. Game's leaves the game's own setting |

### Mod Menu

<img src="docs/images/menu-menu.png" alt="The Mod Menu tab of the mod menu" width="70%">

| Setting | What it does |
|---|---|
| Menu distance, Menu size, Menu height | Where this menu opens and how big it is |

## Recommended game settings

<img src="docs/images/recommended-settings.png" alt="Recommended starting settings in the game's graphics menu" width="90%">

A starting point for a Quest 3 on Virtual Desktop with an RTX 4080 or 5070 class card, set in the game's own graphics menu. Not measured on those cards, so adjust from there.

| Setting | Start with | Why |
|---|---|---|
| Upscaler | DLSS, Favor Performance | Runs once per eye: the biggest fps lever |
| Motion blur | Off | The mod turns it off in VR anyway |
| Shadow quality | Low or Medium | Shadows are drawn per eye and cost a lot |
| Global illumination quality | Medium | The ray traced lighting the mod keeps on. Lower looks flat |
| Global illumination resolution | Low | Much cheaper lighting, hard to spot in a headset |
| RT specular reflections | Off | Expensive, small payoff in VR |
| RT reflections resolution | Low | Not used with reflections off |
| Post effect resolution | 75 | Cheaper glow and haze, barely visible |
| Post effect upscale method | Lanczos | Sharper, almost free |
| Reflection probe resolution | 512 | Cheap stand-in reflections, fine at 512 |
| Spotlight shadow update count | 4 | Fewer shadow redraws per frame |
| Spotlight shadow resolution | 1024 | A good middle ground |

In Virtual Desktop use Godlike or Ultra at 72 or 90 Hz. Lower the mod's Resolution row only if fps still drops.

## Performance tips

- Lower the resolution in SteamVR (per application video settings) or in Virtual Desktop first. The menu's Resolution row also works.
- If you still need more speed, try Stereo: Rebuilt Stereo on the Performance tab.
- The game runs at its normal speed at any headset rate (72, 90, 120 Hz). The mod lifts the game's 60 fps cap to your headset's rate.
- In SteamVR, Motion Smoothing off is recommended.
- Ray traced lighting stays on while VR runs: turning it off breaks the lighting in VR.

## Known issues

- Rebuilt Stereo can show small errors, such as a faint doubled outline, at the edges of moving things. Native is the default and the cleanest.
- Screen view is still being polished: the picture can look slightly stretched up and down, the camera can lose Rayman on vertical climbs, and world prompts can flicker.
- Some plants in The Winds of Strange can look lit in one eye and darker in the other. This is the game's own shading, not the mod, and it shows in Native and Rebuilt Stereo alike.
- After a game update the mod may not know the new game version. The game still starts and VR still works, but the picture stays on the flat screen and some features switch off. The mod menu then says "Game version not known to this mod". Look for a mod update.
- With no headset or no OpenXR runtime, the game simply starts flat on the monitor.

## Good to know

- Single player only. The mod uses no online features. The game itself still needs Steam and Ubisoft Connect as usual.
- The game uses Denuvo, which allows a limited number of new PCs a day. The mod does not touch it, and nothing on disk changes except the mod's own files.
- Windows Defender or other antivirus may flag `version.dll`, because mod DLLs hook into a game. The mod is open source and contains no game files.
- Bug reports: please attach `RaymanRetoldVR.log` from the game folder, and snapshots from `vrlab_snaps` if you have them.

## Build from source

- Windows, Visual Studio 2022 Build Tools (MSVC, x64), CMake.
- The Khronos OpenXR loader for Windows (include and x64/bin). Set `OPENXR_DIR` in CMake to its folder.
- `mod\release.bat "<version>"` makes a player build. `install\make_package.py` builds the install folder and zip from it.

## Credits and licence

Made by scubasteve2365. MIT licence, see [LICENSE](LICENSE).

- [OpenXR loader](https://github.com/KhronosGroup/OpenXR-SDK-Source) (Khronos Group), Apache-2.0
- [MinHook](https://github.com/TsudaKageyu/minhook) (Tsuda Kageyu), BSD 2-Clause
- The frame rate unlock follows the Nexus mod "Uncap FPS + High-FPS Physics/Anim Fix" by the RLR Mod Loader authors (MIT)
- Rebuilt Stereo is ported from Wo Long VR and Rift Apart VR (same author, MIT)

Full notices: [install/THIRD-PARTY-NOTICES.txt](install/THIRD-PARTY-NOTICES.txt).

Rayman Legends Retold belongs to Ubisoft. This mod is not made or endorsed by Ubisoft.
