"""
OVERWATCH anatomy, step 1 (UE side, headless): dump the reference (bind) pose of the bodies the anatomy rides - ROLL's
Manny / Quinn and the MetaHuman GUY body - as world-space bone transforms (cm, UE axes) to JSON, and export each body
mesh to FBX so the Blender fit can see the skin it has to sit inside.
Run: UnrealEditor-Cmd.exe TheRange.uproject -run=pythonscript -script="<this file>".
"""
import json
import os
import unreal
import os as _os
ROOT = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))  # repo root

OUT = ROOT + r"\_build\overwatch\hd\src\skel"
BODIES = {
    "manny": "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple",
    "quinn": "/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple",
    "guy": "/Game/MetaHumans/GUY/Body/SKM_GUY_BodyMesh",
    "tall": "/Game/Fab/MetaHuman/Casual_M_Outfit/Common/SourceBodies/SK_Metahuman_Tall_Normal_Male",   # full body (GUY's is culled under his outfit)
}
os.makedirs(OUT, exist_ok=True)

for key, path in BODIES.items():
    mesh = unreal.EditorAssetLibrary.load_asset(path)
    if not mesh:
        unreal.log_warning(f"OW anatomy dump: {path} does not load")
        continue
    skel = mesh.get_editor_property("skeleton")
    pose = unreal.AnimPoseExtensions.get_reference_pose(skel)
    names = unreal.AnimPoseExtensions.get_bone_names(pose)
    bones = {}
    for n in names:
        t = unreal.AnimPoseExtensions.get_ref_bone_pose(pose, n, unreal.AnimPoseSpaces.WORLD)
        p = t.translation
        q = t.rotation
        parent = unreal.AnimPoseExtensions.get_parent_bone_name(pose, n) if hasattr(unreal.AnimPoseExtensions, "get_parent_bone_name") else None
        bones[str(n)] = {"t": [p.x, p.y, p.z], "q": [q.x, q.y, q.z, q.w], "parent": str(parent) if parent else None}
    with open(os.path.join(OUT, f"{key}_bind.json"), "w") as f:
        json.dump({"mesh": path, "skeleton": skel.get_path_name(), "bones": bones}, f, indent=1)
    unreal.log(f"OW anatomy dump: {key} {len(bones)} bones")

# the FBX export needs a render mesh: run without -nullrhi
for key, path in BODIES.items():
    mesh = unreal.EditorAssetLibrary.load_asset(path)
    if not mesh:
        continue
    task = unreal.AssetExportTask()
    task.object = mesh
    task.filename = os.path.join(OUT, f"{key}_body.fbx")
    task.automated = True
    task.replace_identical = True
    task.prompt = False
    opts = unreal.FbxExportOption()
    opts.set_editor_property("collision", False)
    opts.set_editor_property("level_of_detail", False)
    task.options = opts
    ok = unreal.Exporter.run_asset_export_task(task)
    unreal.log(f"OW anatomy dump: {key} fbx export {'ok' if ok else 'FAILED'}")
