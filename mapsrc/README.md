# Multiplayer sandbox maps

These are editable Radiant brush maps. Their compiled Jedi Academy RBSPs, arena definitions, sky shaders and in-game levelshots live in `assets/mp/play-maps`. The maps reference stock Jedi Academy textures.

To edit a map, open its `.map` in NetRadiant with Jedi Academy selected. To rebuild it, stage the four retail assets PK3s under a temporary `GameData/base`, copy the source into `base/maps` and copy its shader to `base/shaders`. Add the shader filename without the extension to the Jedi Academy shader list at `base/shaders/shaderlist.txt`.

Run these commands with NetRadiant-custom q3map2 (20260114) and the staged paths:

```powershell
q3map2 -game ja -fs_basepath $gameData -meta $map
q3map2 -game ja -fs_basepath $gameData -vis -fast $map
q3map2 -game ja -fs_basepath $gameData -light -fast -samplesize 24 $map
```

Copy the resulting BSP into the content directory. For a levelshot, capture the map in-game with the HUD and weapon hidden, then crop the image to 512 × 320. The release builder packages the reviewed BSPs directly.
