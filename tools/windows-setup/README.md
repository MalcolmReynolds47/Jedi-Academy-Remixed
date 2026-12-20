# Windows release ZIP

The public setup contains the Windows engines, a single player launcher, media builders and a private Python runtime. Setup generates the interface, effects, icons and models from the player's installed game files. An adjacent Jedi Outcast installation supplies optional legacy characters. The ZIP includes the original multiplayer maps Switchyard and Sky Relay. Setup also converts Construct and Flatgrass from a local Steam installation of Garry's Mod. It can import a previously converted JA:R maps ZIP or `jar-gmod-maps.pk3`. All conversion runs offline. Players on a pure server should use the same optional media as the host.

Extract the ZIP outside the game and open **Install JA-R.cmd**. Confirm the detected Steam library or paste the Jedi Academy or GameData folder. Setup verifies the native files, backs up changed files under `GameData/JA-R Backups` and verifies each replacement. A repeat run checks the game archives, builder inputs, and installed media hashes before reusing the existing textures and models.

Start **GameData/jar_mp.x86_64.exe** for Campaign, Sandbox or Multiplayer.
Both engine folders are required. The existing multiplayer command files and
shortcuts still work. For internal compatibility checks on legacy saves,
use the same launcher with `--legacy-sp` as the first argument.

## Installing Construct and Flatgrass

Setup looks beside the extracted installer for a converted `jar-gmod-maps.pk3` or `JA-R-*-GMod-Maps.zip`, then checks the existing JA:R map packs and your Steam libraries. It installs the same verified pack for both game modes. A fresh conversion can take several minutes. To choose a specific source from PowerShell, run one of these commands from the extracted ZIP folder.

```powershell
& ".\Install JA-R.cmd" --map-pack "D:\Downloads\JA-R-1.257.0-GMod-Maps.zip"
& ".\Install JA-R.cmd" --gmod "D:\SteamLibrary\steamapps\common\GarrysMod"
```

Jedi Academy alone is sufficient to play Switchyard and Sky Relay. Multiplayer lists installed maps under **Host JA:R Sandbox → Browse maps**.

## Building a release

Use a clean checkout of the matching public game source in a neutral path. The ZIP build needs Visual Studio 2022 with the C++ workload, CMake and Python 3. Run these commands from the checkout in PowerShell, replacing the version with the one in `shared/qcommon/jar_release.h`.

```powershell
$version = '1.350.0'
cmake -S . -B build/native -G "Visual Studio 17 2022" -A x64 -DBuildMPEngine=ON -DBuildMPRdVanilla=ON -DBuildMPRend2=ON -DBuildMPDed=ON -DBuildMPGame=ON -DBuildMPCGame=ON -DBuildMPUI=ON -DBuildSPRdVanilla=ON -DBuildSPRend2=ON "-DJARBuildId=release-$version"
cmake --build build/native --config Release --parallel
cmake --install build/native --config Release --prefix build/stage
python tools/windows-setup/build.py build/stage/JediAcademy build/installer/JA-R-Windows-x64.zip
```

To build a local setup with all four playable maps, use the full staged release as input. A ZIP ending in `-With-Maps.zip` always requires both converted maps. The setup stores a single copy of the verified Construct and Flatgrass pack and installs it for both game modes. The public setup uses the offline converter.

```powershell
python tools/windows-setup/build.py build/jar-package/JediAcademy build/installer/JA-R-Windows-x64-With-Maps.zip --with-staged-maps
```

The packager verifies the SHA-256 hashes of its pinned dependencies and accepts only the listed native files. For an unattended installation test, run `"Install JA-R.cmd" "<test GameData folder>"` from the extracted ZIP and check its exit code.
