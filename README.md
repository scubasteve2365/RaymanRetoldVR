# Rayman Legends Retold VR

A VR mod for Rayman Legends Retold (Steam). The game in true 3D around you, both eyes drawn by the game from the same game tick, played seated with a gamepad. OpenXR, so it works with SteamVR headsets and with Quest through Virtual Desktop. DLSS works in both eyes on NVIDIA cards.

## Install (players)

Download the zip from the Releases page, unzip it anywhere, double click `Install RaymanRetoldVR.bat` and type 1. Full instructions, the mod menu, known issues and uninstall are in [install/README.txt](install/README.txt), which is also inside the zip.

## Build (developers)

- Windows, Visual Studio 2022 Build Tools (MSVC, x64), CMake.
- The Khronos OpenXR loader for Windows (include and x64/bin). Set `OPENXR_DIR` in CMake to its folder.
- `mod\release.bat "<version>"` makes a player build (no lab commands or probes). `install\make_package.py` builds the install folder and zip from it.

## How it works, in short

- A `version.dll` proxy that chain-loads the real one (and any other mod's `version.dll`, renamed to `version_chain.dll`).
- Hooks in memory only: nothing in the game folder changes except the mod's own files. The game's DRM is not touched.
- The game's frame cap follows the headset's display rate; the game keeps its normal speed.
- The game's HUD, menus and videos go on a panel fixed in the room.

## Credits and licence

Made by scubasteve2365. MIT licence (see [LICENSE](LICENSE)). Third party parts and credits: [install/THIRD-PARTY-NOTICES.txt](install/THIRD-PARTY-NOTICES.txt).

Rayman Legends Retold belongs to Ubisoft. This mod is not made or endorsed by Ubisoft and contains no game files.
