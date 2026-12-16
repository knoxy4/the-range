# The Range

A two-player long-range shooting toy for Unreal Engine 5.8. One player is the sniper and the other is the spotter, side by side in a hide on a ridge, with steel plates and a compound 1000 to 1800 m down a desert valley.

The spotter has the wide glass, the rangefinder and the wind. The sniper has the rifle and a tunnel through the scope. Neither sees the other's screen, so you call range, hold and wind out loud.

- **Exterior ballistics:** a point-mass solver with drag, gravity, wind and spin drift, zeroed at 100 m. It feeds a dope card, the turrets and an auto-test.
- **Wind:** rolled once per session. You read it from mirage, flags and scrub sway.
- **Scope:** a mil reticle, 0.1 mil turrets, breath hold, and depth of field behind the glass.
- **Wound model:** a ballistic-gel energy ledger through layered anatomy (meshes derived from Z-Anatomy, CC BY-SA). It drives an x-ray bullet-cam on long hits.
- **Loadout:** a loadout screen with a 3D studio, ammo, optics, muzzle devices and a ballistics tab.
- **World:** everything is code-built at runtime. There is no level asset. The valley, the materials and the lighting all come from code.

## The wound model, in x-ray

A kill plays a bullet-cam. The body goes to x-ray 5 m before impact, and the round crawls through layered anatomy, tinting each structure as it reaches it. Then the body falls with the x-ray held. The round arrives with whatever energy the ballistics left it, and every centimetre of tissue spends some of that.

| | |
|---|---|
| ![Bullet-cam: the round entering the ribcage](docs/img/shot-bulletcam.jpg) | ![The round inside the chest, the structures it has passed tinted](docs/img/xray-wound.jpg) |
| *Entry.* | *Inside. Each structure tints as the round reaches it.* |
| ![The round leaving the back, bone fragments spraying off it](docs/img/xray-channel.jpg) | ![The body folding forward, still in x-ray](docs/img/xray-fall.jpg) |
| *Exit through the back, 12 bone fragments.* | *The fall. The x-ray holds until the body stops.* |

The last three frames are from one auto-test shot (`ow.AutoTest 1`, no wind, `ow.LookDev 1`, UE5 mannequin added locally). From the game's log for it: body at 450 m (491 m of flight path from the hide, 200 m up); 8.6 mm, 670 m/s and 4349 J at the skin; a 30 cm track with an 8 cm exit through the back; costal cartilages fractured, diaphragm perforated, liver torn, stomach perforated, aorta transected, L1 comminuted, 12 bone fragments. The Wound Lab tab in the loadout screen runs the same model on a gel block.

Status: a toy and a testbed, not a finished game. Known gaps include: target bodies don't replicate to the joining client yet, and there's no audio unless you supply clips (see `FETCH_ASSETS.md`).

## Build and run

You need Unreal Engine 5.8 and Visual Studio 2022 with the C++ game workload. You also need a DX12 GPU with hardware ray tracing: the project uses hardware-RT Lumen.

1. Clone the repo with Git LFS installed (`git lfs install` first).
2. Right-click `TheRange.uproject` and choose *Generate Visual Studio project files*. Then build `TheRangeEditor` (Development Editor, Win64), or just open the `.uproject` and let it compile.
3. Run `solo.cmd` (rifle seat) or `solo.cmd 2` (spotter seat). For two players, one machine runs `host.cmd` and the other runs `join.cmd <host ip>`. If your engine isn't in the default path, set `UE` to it first.

Out of the box you get the valley, the plates and the ballistics. The human targets need the UE mannequin, and the full look needs the free packs listed in `FETCH_ASSETS.md`.

## Controls

| Key | Sniper | Spotter |
|---|---|---|
| Mouse | Look | Look |
| RMB (hold) | Behind the scope | Behind the spotting scope |
| Wheel | Magnification | Magnification |
| LMB | Fire | Lase (range and angle) |
| MMB | Scope rangefinder | |
| Up / Down | Elevation 0.1 mil (Shift: 1 mil) | |
| Left / Right | Windage 0.1 mil (Shift: 1 mil) | |
| R | Cycle the bolt, or reload when the mag is empty | |
| Space | Hold breath | Hold breath |
| L | Loadout screen | Loadout screen |

Tunables are console variables under `ow.*` (plus `roll.*` for the kill-cam and gore). Each one documents itself in the console.

## Layout

- `Source/TheRange/Overwatch*`: the game: mode, pawns, ballistics, targets, scenery, materials, effects, loadout, wound model, cams.
- `Source/TheRange/Roll*`: bodies, gore, the kill-cam, ground noise and heightfields, and the clip player. These are inherited from an earlier toy.
- `Source/TheRangeEditor`: the commandlet that imports the anatomy meshes.
- `tools/`: Blender and Python generators for the props, mud-brick buildings, textures, UI art and anatomy.
- `Content/Overwatch`: generated and credited content. Third-party credits are in `CREDITS.md`.

## Licence

Code and original content: Apache License 2.0 (`LICENSE`, `NOTICE`). Third-party content keeps its own licence (`CREDITS.md`), and `Content/Overwatch/Anatomy` is CC BY-SA 4.0.
