"""
OVERWATCH Modular Loadout Props + CPU Cycles Studio Thumbnail Generator (Blender 4.2).

Zero GPU lease required (strictly Cycles CPU for thumbnail renders).
Exports modular swappable FBX meshes to Content/Overwatch/Meshes/ and
renders clean 384x384 dark-slate + amber studio thumbnails to Content/Overwatch/Art/Renders/:
  - SM_OW_Suppressor.fbx
  - SM_OW_MuzzleBrake.fbx
  - SM_OW_FlashHider.fbx
  - SM_OW_ShootingBag.fbx
  - SM_OW_Kestrel.fbx
  - SM_OW_DopeBook.fbx
  - SM_OW_SandbagBerm.fbx

Run headless:
  "C:\Program Files\Blender Foundation\Blender 4.2\blender.exe" --background --python tools/overwatch_blender/build_loadout_props.py
"""

from __future__ import annotations

import math
from pathlib import Path

import bpy
from mathutils import Euler, Vector
import os as _os
ROOT = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))  # repo root

MESH_DIR = Path(ROOT + r"\Content\Overwatch\Meshes")
RENDER_DIR = Path(ROOT + r"\Content\Overwatch\Art\Renders")
MESH_DIR.mkdir(parents=True, exist_ok=True)
RENDER_DIR.mkdir(parents=True, exist_ok=True)


def clear_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def make_mat(name: str, color: tuple[float, float, float, float], metallic: float, roughness: float) -> bpy.types.Material:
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


def mats() -> dict[str, bpy.types.Material]:
    return {
        "fde": make_mat("M_OW_FDE_Tan", (0.40, 0.34, 0.23, 1.0), 0.10, 0.62),
        "burlap": make_mat("M_OW_Burlap", (0.44, 0.37, 0.25, 1.0), 0.0, 0.88),
        "black": make_mat("M_OW_AnodizedBlack", (0.05, 0.055, 0.06, 1.0), 0.72, 0.35),
        "steel": make_mat("M_OW_DarkSteel", (0.11, 0.115, 0.125, 1.0), 0.88, 0.26),
        "olive": make_mat("M_OW_OliveDrab", (0.16, 0.20, 0.12, 1.0), 0.08, 0.60),
        "rubber": make_mat("M_OW_RubberGrip", (0.035, 0.038, 0.042, 1.0), 0.0, 0.82),
        "screen": make_mat("M_OW_DarkLCD", (0.06, 0.10, 0.08, 1.0), 0.2, 0.12),
        "paper": make_mat("M_OW_TanPaper", (0.58, 0.52, 0.40, 1.0), 0.0, 0.85),
    }


def finish(obj: bpy.types.Object, mat: bpy.types.Material, bevel: float = 0.002) -> bpy.types.Object:
    obj.data.materials.clear()
    obj.data.materials.append(mat)
    if bevel > 0.0:
        m = obj.modifiers.new("Bevel", "BEVEL")
        m.width = bevel
        m.segments = 2
        m.limit_method = "ANGLE"
        m.angle_limit = math.radians(32.0)
    for p in obj.data.polygons:
        p.use_smooth = True
    return obj


def add_box(name: str, loc, dim, mat, rot=(0.0, 0.0, 0.0), bevel=0.002) -> bpy.types.Object:
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    o.scale = dim
    bpy.ops.object.transform_apply(scale=True)
    return finish(o, mat, bevel)


def add_cyl(name: str, loc, radius: float, length: float, mat, axis="X", verts=28, bevel=0.001) -> bpy.types.Object:
    rot = (0.0, math.pi / 2.0, 0.0) if axis == "X" else ((math.pi / 2.0, 0.0, 0.0) if axis == "Y" else (0.0, 0.0, 0.0))
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=radius, depth=length, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    return finish(o, mat, bevel)


def export_and_render(parts: list[bpy.types.Object], mesh_name: str, render_name: str) -> None:
    bpy.ops.object.select_all(action="DESELECT")
    for p in parts:
        p.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.convert(target="MESH")
    bpy.ops.object.join()
    root = bpy.context.active_object
    root.name = mesh_name
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)

    fbx_path = MESH_DIR / f"{mesh_name}.fbx"
    bpy.ops.export_scene.fbx(
        filepath=str(fbx_path),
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
    print(f"Exported {mesh_name} -> {fbx_path} ({len(root.data.polygons)} polys)")

    # CPU Cycles studio thumbnail render (zero GPU lease needed)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 24
    scene.cycles.use_denoising = False
    scene.render.resolution_x = 384
    scene.render.resolution_y = 384
    scene.render.film_transparent = False
    scene.render.image_settings.file_format = "PNG"

    # Dark slate studio world
    world = bpy.data.worlds.new("StudioWorld")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.025, 0.032, 0.040, 1.0)
        bg.inputs["Strength"].default_value = 0.65

    # Compute bounding sphere to frame camera cleanly
    bbox = [root.matrix_world @ Vector(c) for c in root.bound_box]
    center = sum(bbox, Vector()) / 8.0
    radius = max((v - center).length for v in bbox)
    dist = max(radius * 2.65, 0.14)

    cam_pos = center + Vector((dist * 0.72, -dist * 0.85, dist * 0.48))
    bpy.ops.object.camera_add(location=cam_pos)
    cam = bpy.context.active_object
    cam.data.lens = 50.0
    direction = center - cam_pos
    cam.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam

    # Warm amber key/rim light + cool slate fill
    bpy.ops.object.light_add(type="AREA", location=center + Vector((dist * 0.9, dist * 0.7, dist * 0.9)))
    key = bpy.context.active_object
    key.data.energy = 120.0 * (dist ** 2)
    key.data.size = dist * 0.9
    key.data.color = (1.0, 0.78, 0.50)
    key.rotation_euler = (center - key.location).to_track_quat("-Z", "Y").to_euler()

    bpy.ops.object.light_add(type="AREA", location=center + Vector((-dist * 0.8, -dist * 0.9, dist * 0.4)))
    fill = bpy.context.active_object
    fill.data.energy = 65.0 * (dist ** 2)
    fill.data.size = dist * 1.2
    fill.data.color = (0.62, 0.76, 0.96)
    fill.rotation_euler = (center - fill.location).to_track_quat("-Z", "Y").to_euler()

    render_path = RENDER_DIR / f"{render_name}.png"
    scene.render.filepath = str(render_path)
    bpy.ops.render.render(write_still=True)
    print(f"Rendered studio thumbnail -> {render_path}")


def build_suppressor() -> None:
    clear_scene()
    m = mats()
    parts = [
        add_cyl("CanBody", (0.105, 0.0, 0.0), 0.021, 0.20, m["black"], "X", 32, 0.0015),
        add_cyl("QDCollar", (0.012, 0.0, 0.0), 0.0235, 0.028, m["steel"], "X", 24, 0.001),
        add_cyl("EndCap", (0.208, 0.0, 0.0), 0.017, 0.010, m["steel"], "X", 24, 0.001),
    ]
    for rx in (0.055, 0.105, 0.155):
        parts.append(add_cyl(f"WeldRing_{rx}", (rx, 0.0, 0.0), 0.0218, 0.006, m["steel"], "X", 32, 0.0005))
    export_and_render(parts, "SM_OW_Suppressor", "render_ow_suppressor")


def build_muzzle_brake() -> None:
    clear_scene()
    m = mats()
    parts = [
        add_cyl("Collar", (0.012, 0.0, 0.0), 0.0145, 0.024, m["steel"], "X", 24, 0.001),
        add_box("TopPlate", (0.058, 0.0, 0.012), (0.072, 0.032, 0.006), m["steel"], bevel=0.0012),
        add_box("BotPlate", (0.058, 0.0, -0.012), (0.072, 0.032, 0.006), m["steel"], bevel=0.0012),
    ]
    for bx in (0.030, 0.052, 0.074, 0.092):
        parts.append(add_box(f"Baffle_{bx}", (bx, 0.0, 0.0), (0.008, 0.032, 0.026), m["black"], bevel=0.001))
    export_and_render(parts, "SM_OW_MuzzleBrake", "render_ow_muzzle_brake")


def build_flash_hider() -> None:
    clear_scene()
    m = mats()
    parts = [
        add_cyl("Base", (0.014, 0.0, 0.0), 0.014, 0.028, m["steel"], "X", 24, 0.001),
    ]
    for idx, ang_deg in enumerate((0, 120, 240)):
        a = math.radians(ang_deg)
        py = 0.0105 * math.cos(a)
        pz = 0.0105 * math.sin(a)
        parts.append(add_box(f"Prong_{idx}", (0.052, py, pz), (0.056, 0.006, 0.006), m["black"], rot=(a, 0.0, 0.0), bevel=0.0008))
    export_and_render(parts, "SM_OW_FlashHider", "render_ow_flash_hider")


def build_shooting_bag() -> None:
    clear_scene()
    m = mats()
    parts = [
        add_box("BagCore", (0.0, 0.0, 0.055), (0.18, 0.14, 0.105), m["fde"], bevel=0.038),
        add_box("Strap", (0.0, 0.0, 0.055), (0.186, 0.032, 0.110), m["olive"], bevel=0.004),
    ]
    export_and_render(parts, "SM_OW_ShootingBag", "render_ow_shooting_bag")


def build_kestrel() -> None:
    clear_scene()
    m = mats()
    parts = [
        add_box("KestrelBody", (0.0, 0.0, 0.062), (0.024, 0.048, 0.124), m["olive"], bevel=0.005),
        add_cyl("ImpellerRing", (0.0, 0.0, 0.098), 0.016, 0.026, m["black"], "X", 24, 0.001),
        add_box("LCD", (0.012, 0.0, 0.056), (0.004, 0.034, 0.028), m["screen"], bevel=0.0008),
    ]
    for by in (-0.011, 0.0, 0.011):
        parts.append(add_cyl(f"Btn_{by}", (0.013, by, 0.028), 0.004, 0.004, m["rubber"], "X", 16, 0.0005))
    export_and_render(parts, "SM_OW_Kestrel", "render_ow_kestrel")


def build_dope_book() -> None:
    clear_scene()
    m = mats()
    parts = [
        add_box("Cover", (0.0, 0.0, 0.012), (0.145, 0.105, 0.022), m["fde"], bevel=0.003),
        add_box("Pages", (0.003, 0.0, 0.012), (0.138, 0.098, 0.018), m["paper"], bevel=0.001),
        add_cyl("Pen", (0.005, 0.062, 0.012), 0.0055, 0.132, m["black"], "X", 16, 0.0008),
    ]
    for ry in (-0.042, -0.021, 0.0, 0.021, 0.042):
        parts.append(add_cyl(f"Ring_{ry}", (-0.074, ry, 0.012), 0.012, 0.004, m["steel"], "Y", 16, 0.0))
    export_and_render(parts, "SM_OW_DopeBook", "render_ow_dope_book")


def build_sandbag_berm() -> None:
    clear_scene()
    m = mats()
    parts = []
    # Curved 2-tier stack of 9 beveled burlap sandbags (~1.45 m wide, ~0.34 m tall)
    bottom_row = [(-0.56, -0.06, 14), (-0.28, 0.0, 6), (0.0, 0.02, 0), (0.28, 0.0, -6), (0.56, -0.06, -14)]
    for i, (by, bx, yaw) in enumerate(bottom_row):
        parts.append(add_box(f"BagB_{i}", (bx, by, 0.085), (0.26, 0.30, 0.16), m["burlap"], rot=(0.0, 0.0, math.radians(yaw)), bevel=0.055))
    top_row = [(-0.42, -0.03, 10), (-0.14, 0.01, 3), (0.14, 0.01, -3), (0.42, -0.03, -10)]
    for i, (by, bx, yaw) in enumerate(top_row):
        parts.append(add_box(f"BagT_{i}", (bx, by, 0.235), (0.25, 0.29, 0.155), m["burlap"], rot=(0.0, 0.0, math.radians(yaw)), bevel=0.055))
    export_and_render(parts, "SM_OW_SandbagBerm", "render_ow_sandbag_berm")


def main() -> None:
    build_suppressor()
    build_muzzle_brake()
    build_flash_hider()
    build_shooting_bag()
    build_kestrel()
    build_dope_book()
    build_sandbag_berm()


if __name__ == "__main__":
    main()
