"""
OVERWATCH Offline Blender 4.2 Hero-Gear Mesh Generator.

Builds detailed, non-blocky FBX hero meshes (UE scale: meters->cm handled by FBX export,
+X forward, +Z up) into Content/Overwatch/Meshes/:
  - SM_OW_MRAD_Rifle.fbx      Barrett MRAD / Mk 22 precision rifle + 5-25x scope + suppressor + bipod
  - SM_OW_SpottingScope.fbx   20-60x angled tactical spotting scope on low hide tripod
  - SM_OW_LRF.fbx             Rugged handheld laser rangefinder

Run headless:
  "C:\Program Files\Blender Foundation\Blender 4.2\blender.exe" --background --python tools/overwatch_blender/build_hero_gear.py
"""

from __future__ import annotations

import math
import os
from pathlib import Path

import bpy
from mathutils import Euler, Vector
import os as _os
ROOT = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))  # repo root

OUT_DIR = Path(ROOT + r"\Content\Overwatch\Meshes")
OUT_DIR.mkdir(parents=True, exist_ok=True)


def clear_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def make_material(name: str, color: tuple[float, float, float, float], metallic: float, roughness: float) -> bpy.types.Material:
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    if bsdf:
        bsdf.inputs["Base Color"].default_value = color
        bsdf.inputs["Metallic"].default_value = metallic
        bsdf.inputs["Roughness"].default_value = roughness
    return mat


def init_materials() -> dict[str, bpy.types.Material]:
    return {
        "fde": make_material("M_OW_FDE_Tan", (0.38, 0.32, 0.22, 1.0), 0.15, 0.55),
        "black": make_material("M_OW_AnodizedBlack", (0.045, 0.048, 0.052, 1.0), 0.72, 0.36),
        "steel": make_material("M_OW_DarkSteel", (0.09, 0.095, 0.105, 1.0), 0.88, 0.28),
        "olive": make_material("M_OW_OliveDrab", (0.14, 0.17, 0.11, 1.0), 0.10, 0.58),
        "rubber": make_material("M_OW_RubberGrip", (0.03, 0.032, 0.035, 1.0), 0.0, 0.82),
        "glass": make_material("M_OW_OpticGlass", (0.02, 0.11, 0.08, 1.0), 0.95, 0.04),
    }


def apply_mat_and_bevel(obj: bpy.types.Object, mat: bpy.types.Material, bevel_w: float = 0.0025) -> bpy.types.Object:
    obj.data.materials.clear()
    obj.data.materials.append(mat)
    if bevel_w > 0.0:
        mod = obj.modifiers.new(name="Bevel", type="BEVEL")
        mod.width = bevel_w
        mod.segments = 2
        mod.limit_method = "ANGLE"
        mod.angle_limit = math.radians(32.0)
    for poly in obj.data.polygons:
        poly.use_smooth = True
    return obj


def add_box(name: str, loc: tuple[float, float, float], dim: tuple[float, float, float], mat: bpy.types.Material, rot=(0.0, 0.0, 0.0), bevel=0.0025) -> bpy.types.Object:
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc, rotation=rot)
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = dim
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return apply_mat_and_bevel(obj, mat, bevel)


def add_cyl(name: str, loc: tuple[float, float, float], radius: float, length: float, mat: bpy.types.Material, axis: str = "X", verts: int = 28, bevel: float = 0.0012) -> bpy.types.Object:
    rot = (0.0, math.pi / 2.0, 0.0) if axis == "X" else ((math.pi / 2.0, 0.0, 0.0) if axis == "Y" else (0.0, 0.0, 0.0))
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=radius, depth=length, location=loc, rotation=rot)
    obj = bpy.context.active_object
    obj.name = name
    return apply_mat_and_bevel(obj, mat, bevel)


def add_cone(name: str, loc: tuple[float, float, float], r1: float, r2: float, length: float, mat: bpy.types.Material, axis: str = "X", verts: int = 28) -> bpy.types.Object:
    rot = (0.0, math.pi / 2.0, 0.0) if axis == "X" else ((math.pi / 2.0, 0.0, 0.0) if axis == "Y" else (0.0, 0.0, 0.0))
    bpy.ops.mesh.primitive_cone_add(vertices=verts, radius1=r1, radius2=r2, depth=length, location=loc, rotation=rot)
    obj = bpy.context.active_object
    obj.name = name
    return apply_mat_and_bevel(obj, mat, 0.0)


def join_and_export(parts: list[bpy.types.Object], mesh_name: str, out_path: Path) -> None:
    bpy.ops.object.select_all(action="DESELECT")
    for p in parts:
        p.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.convert(target="MESH")
    bpy.ops.object.join()
    root = bpy.context.active_object
    root.name = mesh_name
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)

    bpy.ops.export_scene.fbx(
        filepath=str(out_path),
        use_selection=True,
        global_scale=1.0,
        apply_unit_scale=True,
        apply_scale_options="FBX_SCALE_ALL",
        axis_forward="X",
        axis_up="Z",
        mesh_smooth_type="FACE",
        use_mesh_modifiers=True,
        bake_space_transform=True,
    )
    print(f"Exported {mesh_name} -> {out_path} ({len(root.data.polygons)} tris/polys)")


def build_mrad_rifle() -> Path:
    """Build Barrett MRAD / Mk 22 pattern .338 NM bolt-action rifle + 5-25x scope + suppressor + bipod."""
    clear_scene()
    m = init_materials()
    parts: list[bpy.types.Object] = []

    # Monolithic upper receiver & chassis (origin at chamber/receiver center)
    parts.append(add_box("UpperReceiver", (0.02, 0.0, 0.015), (0.30, 0.044, 0.056), m["fde"], bevel=0.004))
    parts.append(add_box("LowerReceiver", (-0.01, 0.0, -0.028), (0.24, 0.040, 0.042), m["fde"], bevel=0.003))
    # Top continuous Picatinny rail
    parts.append(add_box("TopRailBase", (0.20, 0.0, 0.048), (0.64, 0.022, 0.011), m["black"], bevel=0.0015))
    for i in range(28):
        rx = -0.10 + i * 0.022
        parts.append(add_box(f"RailLug_{i}", (rx, 0.0, 0.055), (0.010, 0.023, 0.005), m["black"], bevel=0.0005))

    # Octagonal M-LOK handguard
    parts.append(add_cyl("Handguard", (0.35, 0.0, 0.016), 0.026, 0.38, m["fde"], axis="X", verts=8, bevel=0.002))
    # Fluted heavy barrel + suppressor
    parts.append(add_cyl("Barrel", (0.52, 0.0, 0.018), 0.0125, 0.68, m["steel"], axis="X", verts=24))
    parts.append(add_cyl("Suppressor", (0.94, 0.0, 0.018), 0.021, 0.21, m["black"], axis="X", verts=28, bevel=0.002))
    parts.append(add_cyl("SuppressorCap", (1.048, 0.0, 0.018), 0.014, 0.010, m["steel"], axis="X", verts=20))

    # Bolt body + angled bolt handle + oversized tactical knob
    parts.append(add_cyl("BoltBody", (-0.06, 0.0, 0.018), 0.011, 0.16, m["steel"], axis="X", verts=20))
    parts.append(add_box("BoltArm", (-0.10, 0.030, 0.008), (0.012, 0.048, 0.010), m["black"], rot=(math.radians(-22), 0.0, math.radians(-12)), bevel=0.0015))
    parts.append(add_cyl("BoltKnob", (-0.108, 0.056, -0.006), 0.010, 0.026, m["black"], axis="Y", verts=20))

    # Detachable .338 box magazine + magwell
    parts.append(add_box("Magwell", (0.055, 0.0, -0.054), (0.115, 0.042, 0.036), m["fde"], bevel=0.003))
    parts.append(add_box("Magazine", (0.058, 0.0, -0.105), (0.102, 0.030, 0.115), m["black"], rot=(0.0, math.radians(6), 0.0), bevel=0.0025))
    parts.append(add_box("MagBase", (0.064, 0.0, -0.164), (0.108, 0.034, 0.012), m["rubber"], bevel=0.002))

    # Trigger guard + ergonomic pistol grip
    parts.append(add_box("TriggerGuard", (-0.042, 0.0, -0.068), (0.068, 0.014, 0.006), m["black"], bevel=0.001))
    parts.append(add_box("PistolGrip", (-0.095, 0.0, -0.098), (0.038, 0.030, 0.108), m["rubber"], rot=(0.0, math.radians(-18), 0.0), bevel=0.005))

    # Folding skeletonized precision stock + adjustable cheek riser + recoil pad
    parts.append(add_box("StockHinge", (-0.145, 0.0, 0.002), (0.032, 0.044, 0.054), m["black"], bevel=0.003))
    parts.append(add_box("StockTopBeam", (-0.285, 0.0, 0.018), (0.26, 0.028, 0.024), m["fde"], bevel=0.003))
    parts.append(add_box("StockBotStrut", (-0.280, 0.0, -0.036), (0.24, 0.020, 0.018), m["fde"], rot=(0.0, math.radians(-11), 0.0), bevel=0.0025))
    parts.append(add_box("CheekRiser", (-0.285, 0.0, 0.046), (0.145, 0.036, 0.026), m["rubber"], bevel=0.006))
    parts.append(add_box("ButtPlate", (-0.420, 0.0, -0.018), (0.022, 0.038, 0.118), m["fde"], bevel=0.003))
    parts.append(add_box("RecoilPad", (-0.436, 0.0, -0.018), (0.016, 0.040, 0.120), m["rubber"], bevel=0.004))

    # Deployed tactical bipod on forward rail
    parts.append(add_box("BipodMount", (0.50, 0.0, -0.016), (0.054, 0.042, 0.022), m["black"], bevel=0.002))
    for sgn, label in ((-1, "L"), (1, "R")):
        parts.append(add_cyl(f"BipodLeg_{label}", (0.525, sgn * 0.088, -0.125), 0.0075, 0.23, m["steel"], axis="Z", verts=16))
        parts[-1].rotation_euler = Euler((math.radians(sgn * 28), math.radians(12), 0.0), "XYZ")
        parts.append(add_cyl(f"BipodFoot_{label}", (0.548, sgn * 0.142, -0.228), 0.013, 0.022, m["rubber"], axis="Z", verts=16))

    # 5-25x FFP Tactical Scope (dual rings, tube, objective bell, sunshade, turrets, ocular bell)
    sz = 0.098
    parts.append(add_cyl("ScopeTube", (0.08, 0.0, sz), 0.017, 0.24, m["black"], axis="X", verts=28))
    parts.append(add_cone("ScopeObjCone", (0.225, 0.0, sz), 0.017, 0.032, 0.055, m["black"], axis="X", verts=32))
    parts.append(add_cyl("ScopeObjBell", (0.295, 0.0, sz), 0.032, 0.095, m["black"], axis="X", verts=32))
    parts.append(add_cyl("ScopeObjLens", (0.336, 0.0, sz), 0.028, 0.006, m["glass"], axis="X", verts=28))
    parts.append(add_cone("ScopeOcularCone", (-0.065, 0.0, sz), 0.022, 0.017, 0.050, m["black"], axis="X", verts=28))
    parts.append(add_cyl("ScopeOcularBell", (-0.118, 0.0, sz), 0.022, 0.062, m["black"], axis="X", verts=28))
    parts.append(add_cyl("ScopeOcularLens", (-0.147, 0.0, sz), 0.018, 0.005, m["glass"], axis="X", verts=24))
    # Dual heavy scope rings
    for rx, label in ((0.00, "Rear"), (0.14, "Front")):
        parts.append(add_box(f"ScopeRingBase_{label}", (rx, 0.0, 0.072), (0.026, 0.034, 0.036), m["black"], bevel=0.002))
        parts.append(add_cyl(f"ScopeRingCap_{label}", (rx, 0.0, sz), 0.0215, 0.026, m["black"], axis="X", verts=24))
    # Turret saddle + elevation, windage, parallax turrets
    parts.append(add_box("TurretSaddle", (0.075, 0.0, sz), (0.044, 0.042, 0.042), m["black"], bevel=0.003))
    parts.append(add_cyl("ElevTurret", (0.075, 0.0, sz + 0.036), 0.018, 0.034, m["steel"], axis="Z", verts=24))
    parts.append(add_cyl("WindTurret", (0.075, 0.034, sz), 0.015, 0.028, m["steel"], axis="Y", verts=24))
    parts.append(add_cyl("ParallaxTurret", (0.075, -0.032, sz), 0.015, 0.024, m["black"], axis="Y", verts=24))

    out = OUT_DIR / "SM_OW_MRAD_Rifle.fbx"
    join_and_export(parts, "SM_OW_MRAD_Rifle", out)
    return out


def build_spotting_scope() -> Path:
    """Build 20-60x angled tactical spotting scope on a low-profile 3-leg hide tripod."""
    clear_scene()
    m = init_materials()
    parts: list[bpy.types.Object] = []

    sz = 0.24
    # Main optical body + tapered objective bell + sunshade
    parts.append(add_cyl("SpotBody", (0.0, 0.0, sz), 0.034, 0.16, m["olive"], axis="X", verts=32))
    parts.append(add_cone("SpotTaper", (0.115, 0.0, sz), 0.034, 0.050, 0.075, m["olive"], axis="X", verts=32))
    parts.append(add_cyl("SpotObjHood", (0.205, 0.0, sz), 0.050, 0.115, m["olive"], axis="X", verts=32))
    parts.append(add_cyl("SpotObjRim", (0.262, 0.0, sz), 0.051, 0.012, m["rubber"], axis="X", verts=32))
    parts.append(add_cyl("SpotObjLens", (0.242, 0.0, sz), 0.044, 0.008, m["glass"], axis="X", verts=28))

    # Dual focus/zoom rubberized collars
    parts.append(add_cyl("FocusRing", (0.055, 0.0, sz), 0.038, 0.034, m["rubber"], axis="X", verts=28))
    parts.append(add_cyl("TripodCollar", (-0.015, 0.0, sz), 0.037, 0.026, m["black"], axis="X", verts=28))

    # 45-degree angled eyepiece + twist eyecup
    parts.append(add_cyl("PrismHousing", (-0.095, 0.0, sz + 0.008), 0.030, 0.065, m["olive"], axis="X", verts=24))
    ep = add_cyl("EyepieceTube", (-0.155, 0.0, sz + 0.058), 0.021, 0.095, m["black"], axis="X", verts=24)
    ep.rotation_euler = Euler((0.0, math.radians(-42), 0.0), "XYZ")
    parts.append(ep)
    cup = add_cyl("Eyecup", (-0.192, 0.0, sz + 0.092), 0.024, 0.030, m["rubber"], axis="X", verts=24)
    cup.rotation_euler = Euler((0.0, math.radians(-42), 0.0), "XYZ")
    parts.append(cup)
    elens = add_cyl("OcularLens", (-0.198, 0.0, sz + 0.098), 0.018, 0.005, m["glass"], axis="X", verts=20)
    elens.rotation_euler = Euler((0.0, math.radians(-42), 0.0), "XYZ")
    parts.append(elens)

    # Low-profile hide tripod head + pan handle + 3 splayed legs
    parts.append(add_box("TripodShoe", (-0.015, 0.0, sz - 0.048), (0.055, 0.044, 0.024), m["black"], bevel=0.002))
    parts.append(add_cyl("TripodHead", (-0.015, 0.0, sz - 0.075), 0.028, 0.040, m["black"], axis="Z", verts=24))
    # Pan handle: short, out the back of the head, sloping a little down, rubber grip on its end (see build_gunsmith_pack).
    pan_from = Vector((-0.040, 0.0, sz - 0.078))
    pan_dir = Vector((-0.96, 0.26, -0.12)).normalized()
    handle = add_cyl("PanHandle", tuple(pan_from + pan_dir * 0.05), 0.0055, 0.100, m["black"], axis="Z", verts=14)
    handle.rotation_euler = pan_dir.to_track_quat("Z", "Y").to_euler()
    parts.append(handle)
    grip = add_cyl("PanGrip", tuple(pan_from + pan_dir * 0.078), 0.0085, 0.044, m["rubber"], axis="Z", verts=14)
    grip.rotation_euler = pan_dir.to_track_quat("Z", "Y").to_euler()
    parts.append(grip)

    for idx, az_deg in enumerate((0, 120, 240)):
        az = math.radians(az_deg)
        # Leg top near head, foot at z=0
        top = Vector((-0.015 + 0.022 * math.cos(az), 0.022 * math.sin(az), sz - 0.088))
        bot = Vector((-0.015 + 0.175 * math.cos(az), 0.175 * math.sin(az), 0.012))
        mid = (top + bot) * 0.5
        vec = bot - top
        leg = add_cyl(f"TripodLeg_{idx}", (mid.x, mid.y, mid.z), 0.009, vec.length, m["black"], axis="Z", verts=16)
        leg.rotation_euler = vec.to_track_quat("-Z", "Y").to_euler()
        parts.append(leg)
        parts.append(add_cyl(f"TripodFoot_{idx}", (bot.x, bot.y, 0.012), 0.014, 0.024, m["rubber"], axis="Z", verts=16))

    out = OUT_DIR / "SM_OW_SpottingScope.fbx"
    join_and_export(parts, "SM_OW_SpottingScope", out)
    return out


def build_lrf() -> Path:
    """Build compact rugged handheld laser rangefinder."""
    clear_scene()
    m = init_materials()
    parts: list[bpy.types.Object] = []

    # Armored main housing (13 cm long x 9.5 cm wide x 5.2 cm tall)
    parts.append(add_box("LRF_Body", (0.0, 0.0, 0.026), (0.128, 0.092, 0.050), m["fde"], bevel=0.006))
    parts.append(add_box("LRF_GripL", (0.0, -0.048, 0.026), (0.105, 0.010, 0.044), m["rubber"], bevel=0.003))
    parts.append(add_box("LRF_GripR", (0.0, 0.048, 0.026), (0.105, 0.010, 0.044), m["rubber"], bevel=0.003))

    # Dual front recessed lenses (optic receiver + laser emitter)
    for ly, rad, name in ((-0.022, 0.016, "Receiver"), (0.022, 0.012, "Emitter")):
        parts.append(add_cyl(f"LRF_Bezel_{name}", (0.066, ly, 0.028), rad + 0.003, 0.014, m["black"], axis="X", verts=24))
        parts.append(add_cyl(f"LRF_Lens_{name}", (0.070, ly, 0.028), rad, 0.004, m["glass"], axis="X", verts=24))

    # Rear eyepiece + rubber cup
    parts.append(add_cyl("LRF_Eyepiece", (-0.074, -0.018, 0.028), 0.016, 0.028, m["rubber"], axis="X", verts=24))
    parts.append(add_cyl("LRF_OcularLens", (-0.086, -0.018, 0.028), 0.012, 0.004, m["glass"], axis="X", verts=20))

    # Top recessed fire + mode tactile buttons
    parts.append(add_cyl("LRF_FireBtn", (0.016, 0.020, 0.054), 0.011, 0.008, m["rubber"], axis="Z", verts=20))
    parts.append(add_cyl("LRF_ModeBtn", (-0.016, 0.020, 0.054), 0.009, 0.007, m["black"], axis="Z", verts=20))

    out = OUT_DIR / "SM_OW_LRF.fbx"
    join_and_export(parts, "SM_OW_LRF", out)
    return out


def main() -> None:
    build_mrad_rifle()
    build_spotting_scope()
    build_lrf()


if __name__ == "__main__":
    main()
