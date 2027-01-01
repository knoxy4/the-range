# Credits and licences

The code, tools and original content are licensed under the Apache License 2.0 (see `LICENSE` and `NOTICE`). Everything below keeps its own licence and is not covered by Apache 2.0.

## Shipped in this repository

| Asset | Where | Licence |
|---|---|---|
| "Model 700 Carbine" by Stein Games ([Sketchfab](https://skfb.ly/pQsDJ)) | `Content/Overwatch/Rifle/M700` | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Textures packed into game materials; scale and orientation changed. |
| Z-Anatomy, derived from BodyParts3D | `Content/Overwatch/Anatomy` | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). See `Content/Overwatch/Anatomy/LICENSE.txt` |
| Bebas Neue, IBM Plex Mono, IBM Plex Sans Condensed | `Content/Overwatch/UI/Fonts` | SIL Open Font License 1.1 (`OFL-BebasNeue.txt`, `OFL-IBMPlexMono.txt`, `OFL-IBMPlexSansCondensed.txt` alongside them) |

Everything else under `Content/` was made for this project: meshes from the Blender scripts in `tools/overwatch_blender`, textures and UI art from `tools/overwatch_art`, and the KotH materials from code.

Built from code at runtime, no asset shipped: the range dummy target body (`Source/TheRange/OverwatchDummy.cpp`; its skeleton reuses the UE5 mannequin's bone names so it fits the same code, nothing of Epic's mesh or rig data is included) and the synthesized weapon sounds (`Source/TheRange/RollSynth.h`). Both MIT.

## Not shipped (see FETCH_ASSETS.md)

Fab / Megascans scenery, MetaHuman bodies and outfits, the UE5 mannequin, FPS Weapon Bundle, Vehicle Variety Pack, Essential UI SFX, and recorded weapon sound clips. Their licences don't allow redistribution in a public repository, or weren't recorded. The game falls back to built-in blockout shapes, the range dummy and the synthesized sounds when they are missing.
