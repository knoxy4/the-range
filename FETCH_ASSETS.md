# Optional third-party content

The Range builds and runs from this repository alone. Without the packs below, you get the valley, the steel plates, the rifle and the full ballistics, with code-built blockout for rocks, ruins and optics. The human targets are a code-built range dummy and the weapon sounds are synthesized; the packs below are upgrades.

To get the full look, add these to your own copy of the project. Each one is free under its own licence, which you accept when you get it. Don't commit them: `.gitignore` already excludes these folders.

| Folder | What | Where to get it |
|---|---|---|
| `Content/Fab`, `Content/Megascans` | Dead Shrubs, Cliff XXL 02, Pile Rock Rough 01, Dry Cracked Mud, Arid Gravel (Megascans); an industrial junkyard chassis; ruin walls | Fab (free Megascans), "Add to project" |
| `Content/MetaHumans/GUY`, `Content/Fab/MetaHuman` | HD target bodies (`ow.HdOpps 1`) | Your own MetaHuman named GUY, plus Fab MetaHuman outfits |
| `Content/Characters/Mannequins` | Dressed mannequin target bodies, their idle animations, and the Z-Anatomy x-ray fit (without it: the code-built range dummy, standing still, procedural anatomy only) | Any UE 5.8 template project (Third Person): migrate `Characters/Mannequins` |
| `Content/FPS_Weapon_Bundle` | The default 5-25x scope and the suppressor | Fab, "FPS Weapon Bundle" |
| `Content/VehicleVarietyPack` | Compound vehicles | Fab, "Vehicle Variety Pack" |
| `Content/EssentialUISFX` | Loadout screen clicks | Fab, "Essential UI SFX" |
| `Content/Roll/Sfx/*.wav` | Recorded shot, bolt, click and impact clips (without them: synthesized ones) | Bring your own: `RollSfx` plays any 16-bit PCM `.wav` from this folder by name prefix (`ak`, `shot_`, `click`, `ring`). A prefix with any clip on disk uses only your clips. See `Source/TheRange/RollSfx.cpp` |
