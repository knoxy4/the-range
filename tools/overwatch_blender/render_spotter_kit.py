"""
OVERWATCH spotter-kit showcase render (Blender 4.2, Cycles CPU: no GPU lease needed).

Builds the spotter's kit in one studio scene from the same part builders the FBX exports use, each object standing the
way it is used: the 20-60x spotting scope upright on its own low tripod, the laser rangefinder lying flat on its own,
the Kestrel standing, the dope book open-side up, the rifle rest bag. The floor is a seamless sweep (it curves up into
the backdrop), so there is no hard edge against black.

Writes Content/Overwatch/Art/Renders/render_ow_spotter_props_showcase.png (1920x1080) and docs/img/spotter-kit.jpg
(1024x576).

Run headless:
  "C:\\Program Files\\Blender Foundation\\Blender 4.2\\blender.exe" --background --python tools/overwatch_blender/render_spotter_kit.py
"""

from __future__ import annotations

import math
import os
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)

import build_hero_gear as hero  # noqa: E402
import build_loadout_props as props  # noqa: E402

RENDER_PNG = Path(ROOT) / "Content" / "Overwatch" / "Art" / "Renders" / "render_ow_spotter_props_showcase.png"
DOC_JPG = Path(ROOT) / "docs" / "img" / "spotter-kit.jpg"


def join(parts: list[bpy.types.Object], name: str) -> bpy.types.Object:
    """Join the builder's parts into one object, the way the FBX export does, and leave it in the scene."""
    bpy.ops.object.select_all(action="DESELECT")
    for p in parts:
        p.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.convert(target="MESH")
    bpy.ops.object.join()
    obj = bpy.context.active_object
    obj.name = name
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    return obj


def capture(builder, module, hook_name: str) -> bpy.types.Object:
    """Run one part builder with its scene reset and export turned into a plain join; return the joined object."""
    made: list[bpy.types.Object] = []
    saved_clear, saved_hook = module.clear_scene, getattr(module, hook_name)
    module.clear_scene = lambda: None
    setattr(module, hook_name, lambda parts, mesh_name, *_: made.append(join(parts, mesh_name)))
    try:
        builder()
    finally:
        module.clear_scene = saved_clear
        setattr(module, hook_name, saved_hook)
    return made[0]


def place(obj: bpy.types.Object, loc, yaw_deg: float = 0.0) -> None:
    """Rotate about Z, then drop the object so its lowest point rests on the floor at z = 0."""
    obj.rotation_euler = (0.0, 0.0, math.radians(yaw_deg))
    bpy.context.view_layer.update()
    low = min((obj.matrix_world @ Vector(c)).z for c in obj.bound_box)
    obj.location = (loc[0], loc[1], obj.location.z - low)


def sweep_floor() -> bpy.types.Object:
    """A seamless studio sweep: flat floor curving up into a back wall, wide enough to fill the frame."""
    mesh = bpy.data.meshes.new("Sweep")
    bm = bmesh.new()
    profile: list[tuple[float, float]] = [(-2.0, 0.0), (0.35, 0.0)]
    radius, back_y = 0.9, 0.35
    for i in range(1, 17):
        a = (math.pi / 2.0) * i / 16.0
        profile.append((back_y + math.sin(a) * radius, radius - math.cos(a) * radius))
    profile.append((back_y + radius, 3.0))
    half_w = 4.0
    rows = []
    for y, z in profile:
        rows.append((bm.verts.new((-half_w, y, z)), bm.verts.new((half_w, y, z))))
    for (a0, a1), (b0, b1) in zip(rows, rows[1:]):
        bm.faces.new((a0, a1, b1, b0))
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("Sweep", mesh)
    bpy.context.scene.collection.objects.link(obj)
    for p in obj.data.polygons:
        p.use_smooth = True
    mat = bpy.data.materials.new("M_Sweep")
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = (0.16, 0.165, 0.17, 1.0)
    bsdf.inputs["Roughness"].default_value = 0.75
    obj.data.materials.append(mat)
    return obj


def area(name: str, loc, target, energy: float, size: float, color) -> None:
    bpy.ops.object.light_add(type="AREA", location=loc)
    light = bpy.context.active_object
    light.name = name
    light.data.energy = energy
    light.data.size = size
    light.data.color = color
    light.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()


def main() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)

    scope = capture(hero.build_spotting_scope, hero, "join_and_export")
    lrf = capture(hero.build_lrf, hero, "join_and_export")
    kestrel = capture(props.build_kestrel, props, "export_and_render")
    book = capture(props.build_dope_book, props, "export_and_render")
    bag = capture(props.build_shooting_bag, props, "export_and_render")

    # Layout in metres, camera looking +Y. The scope is the hero, upright on its tripod, angled toward the camera.
    place(scope, (0.02, 0.10), yaw_deg=-205.0)
    place(lrf, (0.30, -0.12), yaw_deg=-125.0)
    place(kestrel, (-0.20, -0.14), yaw_deg=-100.0)
    place(book, (-0.36, 0.04), yaw_deg=-20.0)
    place(bag, (0.42, 0.18), yaw_deg=-160.0)

    sweep_floor()

    scene = bpy.context.scene
    world = bpy.data.worlds.new("Studio")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    bg.inputs["Color"].default_value = (0.03, 0.035, 0.04, 1.0)
    bg.inputs["Strength"].default_value = 0.25

    center = Vector((0.03, 0.02, 0.10))
    cam_loc = Vector((0.0, -1.05, 0.42))
    bpy.ops.object.camera_add(location=cam_loc)
    cam = bpy.context.active_object
    cam.data.lens = 42.0
    cam.rotation_euler = (center - cam_loc).to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam

    area("Key", (0.9, -0.7, 1.0), center, 40.0, 0.9, (1.0, 0.84, 0.64))
    area("Fill", (-1.0, -0.8, 0.5), center, 12.0, 1.4, (0.66, 0.78, 0.96))
    area("Rim", (-0.3, 1.0, 0.9), center, 30.0, 0.8, (1.0, 0.92, 0.80))

    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 128
    scene.cycles.use_denoising = True
    scene.view_settings.view_transform = "AgX"
    scene.render.resolution_x = 1920
    scene.render.resolution_y = 1080
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = False
    scene.render.image_settings.file_format = "PNG"
    for attr in dir(scene.render):
        if attr.startswith("use_stamp"):
            setattr(scene.render, attr, False)   # no file path, date or render stats in the PNG metadata
    RENDER_PNG.parent.mkdir(parents=True, exist_ok=True)
    scene.render.filepath = str(RENDER_PNG)
    bpy.ops.render.render(write_still=True)
    print(f"Rendered spotter kit -> {RENDER_PNG}")

    # The README copy: 1024x576 JPEG, no metadata beyond what Blender's JPEG writer always puts in.
    img = bpy.data.images.load(str(RENDER_PNG))
    img.scale(1024, 576)
    scene.render.image_settings.file_format = "JPEG"
    scene.render.image_settings.quality = 90
    DOC_JPG.parent.mkdir(parents=True, exist_ok=True)
    img.save_render(str(DOC_JPG), scene=scene)
    print(f"Wrote {DOC_JPG}")


if __name__ == "__main__":
    main()
