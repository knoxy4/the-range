"""
Headless import of the OVERWATCH valley wall pieces (build_walls.py output) into /Game/Overwatch/Walls as Nanite static
meshes with complex-as-simple collision (rounds that reach a wall hit the rock, not a hull). No materials: the game paints
them at runtime with the cliff scan (OverwatchScenery.cpp).

    UnrealEditor-Cmd.exe TheRange.uproject -run=pythonscript -script="<this> <fbx_dir>" -unattended -nosplash -nullrhi
"""

import os
import sys

import unreal
import os as _os
ROOT = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))  # repo root

FBX_DIR = sys.argv[-1] if len(sys.argv) > 1 and os.path.isdir(sys.argv[-1]) else ROOT + r"\_build\overwatch\walls"
MUD = os.path.basename(FBX_DIR.rstrip("\\/")).lower() == "mud"   # the mud-brick modules (build_mudbrick.py) share this importer
DEST = "/Game/Overwatch/Walls"
PREFIX = "SM_OW_Wall_"
if MUD:
    DEST, PREFIX = "/Game/Overwatch/Mud", "SM_OW_Mud"

files = sorted(f for f in os.listdir(FBX_DIR) if f.startswith(PREFIX) and f.endswith(".fbx"))
tasks = []
for f in files:
    t = unreal.AssetImportTask()
    t.filename = os.path.join(FBX_DIR, f)
    t.destination_path = DEST
    t.destination_name = os.path.splitext(f)[0]
    t.replace_existing = True
    t.automated = True
    t.save = False
    o = unreal.FbxImportUI()
    o.import_mesh = True
    o.import_materials = False
    o.import_textures = False
    o.import_as_skeletal = False
    o.automated_import_should_detect_type = False
    o.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    o.static_mesh_import_data.combine_meshes = True
    o.static_mesh_import_data.auto_generate_collision = False
    o.static_mesh_import_data.convert_scene = True
    o.static_mesh_import_data.import_uniform_scale = 1.0
    t.options = o
    tasks.append(t)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)

eal = unreal.EditorAssetLibrary
for f in files:
    path = f"{DEST}/{os.path.splitext(f)[0]}"
    mesh = eal.load_asset(path)
    if not mesh:
        unreal.log_error(f"OW walls: {path} did not import")
        continue
    ns = mesh.get_editor_property("nanite_settings")
    ns.enabled = True
    mesh.set_editor_property("nanite_settings", ns)
    bs = mesh.get_editor_property("body_setup")
    if bs:
        bs.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    eal.save_loaded_asset(mesh, only_if_is_dirty=False)
    b = mesh.get_bounds()
    unreal.log(f"OW walls: {path} nanite on, extent {b.box_extent.x * 2:.0f} x {b.box_extent.y * 2:.0f} x {b.box_extent.z * 2:.0f} cm")
unreal.log(f"OW walls: imported {len(files)} pieces into {DEST}")
