<div align="center">

# The Range

**A two-player sniper and spotter long-range shooting simulator for Unreal Engine 5 (5.8).**
One rifle, one spotting scope, one hide on a ridge, and steel 1000 to 1800 m down a desert valley.

![Unreal Engine 5.8](https://img.shields.io/badge/Unreal_Engine-5.8-0e1128?logo=unrealengine)
![C++](https://img.shields.io/badge/C%2B%2B-code--built_world-00599C?logo=cplusplus)
![Players](https://img.shields.io/badge/players-2_(or_solo)-c8a85a)
![Licence: Apache 2.0](https://img.shields.io/badge/licence-Apache_2.0_%2B_credited_assets-555)

![The valley from the hide, in the game: the wadi down the left, the track to the compound, the scoped rifle on its bipod](docs/img/hero.jpg)
<sub>In the game, from the rifle seat with the HUD off. Code-built, no optional packs.</sub>

</div>

---

## What it is

Two players sit side by side in a hide 200 m above a valley floor. **The spotter** has the wide glass, the laser rangefinder and the wind. **The sniper** has a .338 bolt gun and a tunnel through the scope. Neither sees the other's screen, so you talk: range, hold, wind, *send it*, then *splash, low left, come up two-tenths*.

Nothing here is hitscan. Every round is flown step by step through drag, gravity, wind and spin drift, and it lands where the physics puts it, one and a half to three and a half seconds after the trigger break. The sound of whatever it hit comes back to the hide at the speed of sound.

It's a toy and a testbed, not a finished game. The interesting parts are the exterior ballistics solver, the two-seat sniper/spotter loop and a world that's built entirely from code.

## How a shot goes

1. **Spotter lases** the mark (LMB). The rangefinder reads line-of-sight range and, with the better unit, the angle. The call goes straight onto the sniper's glass, for example `SPOTTER: plate, 1213 m, -9 deg`.
2. **Sniper dials** elevation on the turret in 0.1 mil clicks and holds the wind in the reticle. The dope card on the Ballistics tab gives the drop by horizontal range (a lased line-of-sight range times the cosine of the angle); from this hide that lands within 0.04 mil of the full downhill solution. The dope line on the glass is by line-of-sight range, labelled `DOPE (LOS m:mil)`.
3. **Breath, press.** Space holds the breath (sway drops to a quarter for four seconds). The shot kicks the sight picture up about 4.5 mils, and a sprung, damped recoil brings it back. So the sniper loses the target at the moment of impact.
4. **The spotter watches the trace and the splash.** That's why the job exists: by the time the round lands, the sniper's picture is still settling, and the spotter's never moved. Call the miss, the sniper dials, and you go again.

## Features

### Exterior ballistics
<img align="right" width="420" src="docs/img/dope-card.jpg" alt="In-game dope card: drop and drift table 1000-1800 m, wind clock, cosine angle correction and mover lead">

- **Point-mass G7 solver** in SI units with a 2 ms integrator step. Each step is a world line trace, so a round can clip a rock or a berm on the way down. (`OverwatchBallistics.cpp`)
- **The load is .338 Norma Magnum, 300 gr**, with G7 BC 0.40 and 820 m/s by default. Air density (1.05 kg/m³, a high valley) and the speed of sound are console variables.
- **Wind** is rolled once per session: a mean of 1 to 7 m/s from a random direction, with gusts. It's applied in three zones along the shot (near, mid and far), so the wind at the hide is not the wind at the target.
- **Spin drift and angle:** the stability factor drives the spin drift, and the 200 m drop from the hide means real cosine correction (about 11° down at 1000 m, 6° at 1800 m).
- **Zeroed at 100 m.** The same solver feeds the dope card, the turrets and the **auto-test** (`ow.AutoTest 1`): the rifle solves and fires one round at each plate in turn, then one at the nearest visible body. The log lines are the validation table.

<br clear="right">

### Two seats, two jobs

| | Sniper | Spotter |
|---|---|---|
| Glass | Rifle scope (5-25x by default), mil reticle, depth of field and chromatic fringe behind the glass | Spotting scope (20-60x by default) |
| Tools | 0.1 mil elevation and windage turrets, scope rangefinder (MMB), bolt (0.9 s), mag | Laser rangefinder (range, or range and angle), optional wind meter |
| Sees | The spotter's last call on the glass for 8 seconds | The wind at the hide, if the meter is fitted. The far wind still has to be read. |
| Feels | Breathing sway, recoil that throws the picture off | The splash. Impact dust and effects are scaled up on purpose, because reading them is the whole job. |

Reading the wind without a meter works the way it does outdoors: **mirage** (a heat boil past 300 m, scaled to the scope's field of view so it's a real angle, strongest on a calm noon), **flags and a windsock** at the hide, and **scrub that sways** in the session wind.

### The valley
<img align="right" width="420" src="docs/img/intel-map.jpg" alt="Intel map drawn to scale: the hide at +200 m, range rings at 500/1000/1200/1500/1800 m centred on it, the steel, the movers, the compound at 1480 m, the track and the wadi">

There is **no level asset**. The game mode loads a stock engine template map, and `AOverwatchRange` builds everything at runtime from a seed, identically on host and client:

- A heightfield valley with escarpment walls, side canyons, sandstone terraces and a dry **wadi** with greener scrub along its banks.
- A layered terrain material (rock by slope, dry grass, the track) written in code.
- A **mud-brick compound** at about 1480 m at the end of a dirt track, with outlying small compounds, vehicles, a cook fire's smoke, birds circling, and dust the wind lifts.
- Time of day (`ow.Hour`) drives the sun, the haze and the mirage heat.
- Rocks, cliffs and ground fall back to code-built blockout when the optional scanned packs are absent.

<br clear="right">

**Targets.** Steel plates at 1000, 1200, 1500 and 1800 m (the validation lines). There's also a near bay at 350 to 600 m for warming up, and reactive targets scattered out to 1300 m:

| Target | What it does |
|---|---|
| Gong | Steel on a hinge. It swings. |
| Mover | Steel on a rail for lead practice (12 m of travel at 1050 m). |
| Bottle | A 2-litre on a post. It bursts. |
| Jug | A binary exploding target. It goes up and shoves its neighbours. |
| Rabbit | It hops about, spooks off near misses, and tumbles when hit. |
| Dummy | A silhouette on a post that ragdolls. |
| Bodies | Human targets with layered anatomy. Two in three past 950 m stand behind a low sandbag berm. These need the mannequin or MetaHuman content (see below). |

### Loadout
<img align="right" width="380" src="docs/img/spotter-kit.jpg" alt="Blender render of the spotter kit: the spotting scope on its tripod, dope book, wind meter, shooting bag, rangefinder">

Press **L** to open a full Slate loadout screen with a lit 3D studio of the rifle. It has five tabs: **Rifle Rig**, **Wound Lab**, **Spotter**, **Ballistics** and **Intel**. It works with mouse, keyboard (Q/E, arrows, Enter, F, I, Esc) or gamepad.

Every stat is a number the game actually flies. Hovering a part previews it, and the bars flash better or worse for velocity, stability, suppression and range.

<br clear="right">

| Slot | Options |
|---|---|
| Optic | Fixed 10x, 3-18x, 5-25x, 7-35x |
| Muzzle | Bare crown, brake, flash hider, suppressor (changes recoil and how far the report carries) |
| Barrel | 20" carbine, 24" standard, 26" fluted, 27" heavy (muzzle velocity scales with the load) |
| Support | None, bipod, rear bag |
| Magazine | 5, 10, 15 rounds |
| Ammo | .338 Match 300 gr, Long Range 300 gr, Light 250 gr, Subsonic 300 gr |
| Bullet | Ball, armour-piercing, hollow point, frangible, incendiary (played out in the Wound Lab) |
| Spotter | 15-45x, 20-60x or 30-80x glass; rangefinder or rangefinder with angle; wind meter or none; blank or filled dope book |

Your build saves to `Saved/Overwatch/loadout.txt` as a plain-text record.

![Loadout icons](docs/img/loadout-icons.jpg)
![Prop renders: suppressor, muzzle brake, flash hider, shooting bag, wind meter, dope book, sandbag berm](docs/img/prop-renders.jpg)
<sub>Loadout tile art and Blender prop renders, generated by the scripts in `tools/`.</sub>

### The wound model, in x-ray

A kill plays a bullet-cam. The body goes to x-ray 5 m before impact, and the round crawls through layered anatomy. Every structure on its path lights red-orange. Then the body falls with the x-ray held. The round arrives with whatever energy the ballistics left it, and every centimetre of tissue spends some of that.

| | |
|---|---|
| ![Bullet-cam: the round at the ribcage, the structures on its path lit](docs/img/shot-bulletcam.jpg) | ![The round out through the back, the struck lung and liver lit](docs/img/xray-wound.jpg) |
| *Entry. The path lights when the round is fired.* | *Through and out the back.* |
| ![The channel after the round has gone, lung and liver lit along the track](docs/img/xray-channel.jpg) | ![The body folding forward, still in x-ray](docs/img/xray-fall.jpg) |
| *The channel. The 12 bone fragments stay inside the chest.* | *The fall. The x-ray holds until the body stops.* |

All four frames are from one auto-test shot (`ow.AutoTest 1`, no wind, `ow.LookDev 1`, UE5 mannequin added locally). From the game's log for it: body at 450 m (491 m of flight path from the hide, 200 m up); 8.6 mm, 670 m/s and 4349 J at the skin; a 30 cm track with an 8 cm exit through the back; costal cartilages fractured, diaphragm perforated, liver torn, stomach perforated, aorta transected, L1 comminuted, 12 bone fragments. The Wound Lab tab in the loadout screen runs the same model on a gel block.

The anatomy is layered meshes derived from **Z-Anatomy** (CC BY-SA). The cam's pacing, the x-ray distance and the effects are all console variables.

### Multiplayer
A listen server with two seats. The **first player in gets the rifle, the second gets the spotting scope**. The valley builds from the same seed on both machines, and the targets replicate and build themselves locally. The server resolves every hit from the ballistics trace and multicasts the result.

```
host.cmd             :: you host and take the rifle
join.cmd <host ip>   :: you join and take the spotting scope (the host's LAN address)
solo.cmd             :: rifle seat alone, debug readout on
solo.cmd 2           :: spotter seat alone
```

The host needs the game port (UDP 7777 by default) reachable by the other player.

## Screenshots

These frames come from a fresh clone with **none of the optional packs** installed. The x-ray frames above add only the UE5 mannequin. This is the code-built look you get out of the box; with the [`FETCH_ASSETS.md`](FETCH_ASSETS.md) packs the valley is dressed with scanned rock, scrub and vehicles.

![Behind the 5-25x scope at 25x: the 1800 m plate under the crosshair, turrets and dope strip at the bottom](docs/img/shot-scope.jpg)
<sub>Behind the glass at 25x. Elevation dialed to the dope strip's 1800 m line-of-sight value (E +23.2; the 1800 m plate itself is 1811 m line of sight and wants E +23.5), the hi-vis plate under the crosshair, the turret tapes bottom right.</sub>

![Loadout screen, Rifle Rig tab](docs/img/shot-loadout.jpg)
<sub>The loadout screen: rifle slots with callouts, the spotter station, the part grid and live rifle stats.</sub>

> Still to capture: the spotter's glass.

To take clean ones yourself:

| Console variable | Effect |
|---|---|
| `ow.LookDev 1` | Hides the whole HUD (readouts, turrets, feed, glass) |
| `ow.ForceGlass 1` | Puts you behind the glass as if RMB were held |
| `ow.LookCam x:y:z:pitch:yaw:fov` | Places the view anywhere, in metres and degrees. Separate several shots with `\|` and they play in sequence (`ow.LookCamHold`, `ow.LookCamStart`). |
| `ow.Hour 7` | Low morning sun, crisp air, little mirage |
| `ow.LoadoutTab 0`-`4` | Picks which tab the loadout screen opens on |

Then use `HighResShot 2` or your capture tool of choice.

## Build and run

You need Unreal Engine 5.8 and Visual Studio 2022 with the C++ game workload. You also need a DX12 GPU with hardware ray tracing: the project uses hardware-RT Lumen.

1. Clone the repo with Git LFS installed (`git lfs install` first).
2. Right-click `TheRange.uproject` and choose *Generate Visual Studio project files*. Then build `TheRangeEditor` (Development Editor, Win64), or just open the `.uproject` and let it compile.
3. Run `solo.cmd` (rifle seat) or `solo.cmd 2` (spotter seat). For two players, one machine runs `host.cmd` and the other runs `join.cmd <host ip>` with the host's LAN address. The scripts find UE 5.8 from the Epic launcher's registry entry, then the default path; set `UE` to your engine folder if neither works. They run the full-quality "look" preset; `set OW_PRESET=play` first for the lighter "play" preset (about 30 fps at 1440p on an RTX 3080 with "look"). `solo.cmd` turns on the `ow.Debug` readout, which a testbed wants and a player doesn't.

**A packaged build.** The game builds several materials in code at first use, which only the editor can do. Before packaging, run `UnrealEditor-Cmd.exe TheRange.uproject -run=OverwatchBakeMaterials` once: it saves those materials to `Content/Overwatch/Baked`, and a game build loads them from there. `Config/DefaultGame.ini` cooks `/Game/Overwatch` and `/Game/KotH` whole; add any optional pack folders you use the same way.

Out of the box you get the valley, the plates, the ballistics, human targets and weapon audio. With no UE mannequin in the project, the targets are a plain range dummy built from code (`ow.DummyBody`), and the shot, bolt, click and steel sounds are synthesized at startup (`roll.SynthSfx`). The mannequin, your own `.wav` clips and the free packs in `FETCH_ASSETS.md` replace them when present.

**Optional packs.** Megascans scenery, MetaHuman bodies, the FPS Weapon Bundle scope and suppressor, vehicles, UI clicks and weapon sound clips are all free. Their licences keep them out of a public repo, so you add them to your own copy: [`FETCH_ASSETS.md`](FETCH_ASSETS.md) lists each one, where to get it and which folder it goes in. `.gitignore` already excludes those folders. The game detects what's present and falls back to code-built blockout for anything missing.

**Known gaps:** target bodies don't replicate to the joining client yet.

## Controls

| Key | Sniper | Spotter |
|---|---|---|
| Mouse | Look | Look |
| RMB (hold) | Behind the scope | Behind the spotting scope |
| Wheel | Magnification | Magnification |
| LMB | Fire | Lase (range and angle), which sends the call to the rifle |
| MMB | Scope rangefinder | |
| Up / Down | Elevation 0.1 mil (Shift: 1 mil) | |
| Left / Right | Windage 0.1 mil (Shift: 1 mil) | |
| R | Cycle the bolt, or reload when the mag is empty | |
| Space | Hold breath | Hold breath |
| L | Loadout screen | Loadout screen |

## Tuning

Everything is a console variable under `ow.*` (plus `roll.*` for the kill-cam and gore), and each one documents itself in the console. A few to start with:

| Variable | Default | What it does |
|---|---|---|
| `ow.Role` | 0 | Forces a seat: 0 first-in shoots, 1 sniper, 2 spotter |
| `ow.WindRoll` | -1 | Fixes the session wind mean in m/s instead of rolling 1-7 |
| `ow.Wind` / `ow.WindDir` | -1 / 90 | Overrides the wind outright (speed m/s, direction the air moves) |
| `ow.WindNear` / `Mid` / `Far` | 1 | Wind multiplier per third of the range |
| `ow.HideZ` | 20000 | Hide height above the floor, cm |
| `ow.Zero` | 100 | Zero range, m |
| `ow.Sway` / `ow.Recoil` | 0.25 / 4.5 | Breathing sway and recoil jump, mils |
| `ow.Mirage` / `ow.Haze` | 1 / 1 | Heat shimmer and aerial haze |
| `ow.Hour` | 16.5 | Local solar time, 5-19. 16.5 is the hero hour: a low raking sun with the ground still hot enough to boil |
| `ow.ExposureLock` / `ow.ExposureLevel` | 1 / 1.2 | Fixed exposure for the valley (0 = histogram auto-exposure) |
| `ow.Erode` / `ow.ErodeTalus` / `ow.ErodeRain` | 1 / 55 / 0.5 | Weathers the side and far walls once at build: slump past the talus angle, rain-cut gullies, grit fans. The floor, lane, plates and compounds are untouched |
| `ow.Walls` | 0 | Sets the sculpted rock-face meshes into the walls (off: they draw untextured until the cliff paint is fixed) |
| `ow.BulletCamGate` | 1 | Bullet-cam only for vital or immediate kills, kills past `ow.BulletCamMinRange` (1000 m), or the last body standing, at most once per `ow.BulletCamCool` (20 s). 0 = every kill |
| `ow.Debug` | 0 | Shows the last round's numbers on both screens (for validation) |
| `ow.Trace` | 0 | Draws the flown path (development builds) |
| `ow.AutoTest` | 0 | Fires the validation table at every plate, then at the nearest body |

While a cam runs, either player presses **X** (gamepad: Menu) to skip it. The host ends it on both machines.

## Layout

- `Source/TheRange/Overwatch*`: the game: mode, pawns, ballistics, targets, scenery, materials, effects, loadout, wound model, cams.
- `Source/TheRange/Roll*`: bodies, gore, the kill-cam, ground noise and heightfields, and the clip player. These are inherited from an earlier toy.
- `Source/TheRangeEditor`: the commandlet that imports the anatomy meshes.
- `tools/`: Blender and Python generators for the props, mud-brick buildings, textures, UI art and anatomy.
- `Content/Overwatch`: generated and credited content. Third-party credits are in `CREDITS.md`.
- `docs/img`: README images.

## Credits and licence

Code and original content: Apache License 2.0 (`LICENSE`, `NOTICE`). Third-party content keeps its own licence and is not covered by Apache 2.0 (`CREDITS.md`): the Model 700 carbine mesh is by Stein Games (CC BY 4.0), the anatomy is Z-Anatomy / BodyParts3D (CC BY-SA 4.0, `Content/Overwatch/Anatomy`), and the fonts are Bebas Neue and IBM Plex (OFL 1.1). Packs you add from `FETCH_ASSETS.md` stay under their own terms and out of the repo.

## Spotter wind call

On the spotting scope, LEFT/RIGHT set a wind hold in mils (SHIFT for whole mils) and send it to the rifle's glass beside the lased range. When the round lands both seats see the call graded against the hold that round needed (wind plus spin drift). Playing alone as spotter, the server's shooter dials your call. The grading maths is plain C++ in `Source/TheRange/OverwatchWindCall.h`; test it with `g++ -std=c++17 -I Source/TheRange tools/wind_call_test/test.cpp -o wind_call_test && ./wind_call_test`.
