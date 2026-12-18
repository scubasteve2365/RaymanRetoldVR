Rayman Legends Retold VR
VR mod for Rayman Legends Retold (Steam). The game in true 3D around you, both eyes drawn by the game, played seated with a gamepad.
This mod is free. If you enjoy it, you can buy me a coffee: https://buymeacoffee.com/scubasteve2365

You need
- Rayman Legends Retold on Steam.
- A PC VR headset with an OpenXR runtime. Tested: Pimax through SteamVR (SteamVR set as the OpenXR runtime), and Meta Quest 3 through Virtual Desktop (VDXR) on an earlier build.
- A gamepad (Xbox type). No motion controls.
- An NVIDIA card is best: DLSS works in both eyes.

Install
1. Unzip this folder anywhere.
2. Double click "Install RaymanRetoldVR.bat" and type 1. It finds the game through Steam. If it cannot, paste the game folder when asked.
If another mod already uses version.dll in the game folder, the installer renames it to version_chain.dll and this mod loads it, so both keep working.

Play
1. Start SteamVR or connect Virtual Desktop.
2. Start the game from Steam as usual. VR starts by itself.
3. You stand in the game world. The game's HUD, menus, pause screen, loading screens and videos show on a flat panel in front of you.

Mod menu
Hold both sticks in for half a second to open it, or press Insert on the keyboard. The game pauses input while it is open.
LB and RB (or Page Up and Page Down) switch tabs. Up and down choose a row, left and right change it, A (Enter) selects, B (Esc) closes. Every row explains itself at the bottom of the menu.
- General: Recenter, Take snapshot (saves what each eye sees, for bug reports), Resolution, Sharpening, Reset to defaults.
- 3D view: View mode, World size (smaller is a model with strong 3D, bigger is closer to life size), Camera turns, Game HUD in 3D, HUD size, World prompts.
- Screen view: View mode, Screen distance, Screen size, Screen depth, Pop-out, Background (Black, or Green for chroma key passthrough).
- Performance: Stereo (Native or Rebuilt), DLSS output size, DLSS model, Water (Lowest by default: flat water that matches in both eyes).
- Mod Menu: where this menu opens.
Settings are saved in RaymanRetoldVR.ini in the game folder. You never need to edit it.

Performance
- Resolution starts at 100% of what your headset asks for. Lower it in SteamVR (per application video settings) or in Virtual Desktop first; the menu's Resolution row also works.
- Stereo, Performance tab: Native (default) has the game draw both eyes every frame. Rebuilt Stereo has the game draw one eye a frame and rebuilds the other from depth: much faster, with small errors at the edges of moving things.
- The game runs at its normal speed at any headset rate (72, 90, 120 Hz). The mod lifts the game's 60 fps cap to your headset's rate.
- SteamVR: Motion Smoothing off is recommended.

What the mod changes in the game
- While VR runs: the frame rate cap follows your headset, and ray traced lighting is kept on (turning it off breaks the lighting in VR).
- Nothing on disk except its own files in the game folder.

Uninstall
Double click "Install RaymanRetoldVR.bat" and type 2. The game folder goes back to how it was. The game's own settings are kept.

Known issues
- Screen view is not finished: the picture can look slightly stretched up and down, the camera can lose Rayman on vertical climbs, and world prompts can flicker. 3D view is the main mode.
- Some plants in The Winds of Strange can look lit in one eye and darker in the other. This is the game's own shading (it lights near plants on every other picture it draws), not the mod, and it shows in Native and Rebuilt Stereo alike.
- Rebuilt Stereo can show small errors at the edges of moving things.
- After a game update the mod may not know the new game version. The game still starts and VR still works, but the picture stays on the flat screen and some features switch off. The mod menu then says "Game version not known to this mod". Look for a mod update.
- With no headset or no OpenXR runtime (SteamVR, Virtual Desktop) the game simply starts flat on the monitor.

Good to know
- Single player only. The mod uses no online features. The game itself still needs Steam and Ubisoft Connect as usual.
- The game uses Denuvo, which allows a limited number of new PCs a day. The mod does not touch it.
- Windows Defender or other antivirus may flag version.dll, because mod DLLs hook into a game. The mod is open source (MIT) and contains no game files. If your antivirus removes it, the game simply starts flat.
- Smart App Control can block unsigned mod DLLs. If the game starts flat, check it first.
- Ubisoft cloud saves work as normal; the mod does not touch saves.

If something goes wrong
- The game stays flat: check your OpenXR runtime (SteamVR or Virtual Desktop) is set and running before you start the game. Then look at RaymanRetoldVR.log in the game folder.
- After a game update some features may switch off until the mod is updated. The log says so.
- Please attach RaymanRetoldVR.log (and snapshots from the vrlab_snaps folder, if any) when you report a problem.

Credits and licence
Made by scubasteve2365. MIT licence. Third party parts and credits: THIRD-PARTY-NOTICES.txt.
Rayman Legends Retold belongs to Ubisoft. This mod is not made or endorsed by Ubisoft.
