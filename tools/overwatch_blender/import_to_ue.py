"""
Headless Unreal Engine 5.8 FBX + PBR Material Importer for OVERWATCH Non-Gun Gear.

Imports the 7 polished, UV-mapped, PBR-textured .fbx meshes into /Game/Overwatch/Meshes/
and explicitly wires every M_OW_* material to its T_OW_*_{D,N,R} texture assets so UE5
renders full Albedo, Normal, and Roughness maps cleanly.
"""

import os
import unreal
import os as _os
ROOT = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))  # repo root

FBX_DIR = ROOT + r"\Content\Overwatch\Meshes"
TEX_DIR = ROOT + r"\Content\Overwatch\Textures"
DEST_PATH = "/Game/Overwatch/Meshes"

FILES = [
    "SM_OW_Bipod.fbx",
    "SM_OW_ShootingBag.fbx",
    "SM_OW_SpottingScope.fbx",
    "SM_OW_LRF.fbx",
    "SM_OW_Kestrel.fbx",
    "SM_OW_DopeBook.fbx",
    "SM_OW_SandbagBerm.fbx",
]

# 1. Import all FBX meshes
tasks = []
for fname in FILES:
    full = os.path.join(FBX_DIR, fname)
    if not os.path.exists(full):
        continue
    task = unreal.AssetImportTask()
    task.filename = full
    task.destination_path = DEST_PATH
    task.destination_name = os.path.splitext(fname)[0]
    task.replace_existing = True
    task.automated = True
    task.save = True

    opts = unreal.FbxImportUI()
    opts.import_mesh = True
    opts.import_textures = True
    opts.import_materials = True
    opts.import_as_skeletal = False
    opts.automated_import_should_detect_type = False
    opts.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    opts.static_mesh_import_data.combine_meshes = True
    opts.static_mesh_import_data.auto_generate_collision = True
    opts.static_mesh_import_data.convert_scene = True
    task.options = opts
    tasks.append(task)

unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)

# 2. Explicitly wire PBR TextureSamples into every M_OW_* material so UE5 renders crisp PBR
MAT_SPECS = {
    "M_OW_CerakoteFDE": ("T_OW_CerakoteFDE", 0.12, 0.58),
    "M_OW_AnodizedBlack": ("T_OW_AnodizedBlack", 0.78, 0.34),
    "M_OW_GunmetalSteel": ("T_OW_GunmetalSteel", 0.90, 0.28),
    "M_OW_OlivePolymer": ("T_OW_OlivePolymer", 0.06, 0.62),
    "M_OW_RubberArmor": ("T_OW_AnodizedBlack", 0.00, 0.84),
    "M_OW_CorduraTan": ("T_OW_Cordura", 0.00, 0.88),
    "M_OW_DopeCover": ("T_OW_DopeCover", 0.00, 0.72),
    "M_OW_KestrelLCD": ("T_OW_KestrelLCD", 0.08, 0.14),
}

mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary

for mat_name, (tex_prefix, metallic, rough_fallback) in MAT_SPECS.items():
    mat_path = f"{DEST_PATH}/{mat_name}"
    mat = eal.load_asset(mat_path)
    if not mat or not isinstance(mat, unreal.Material):
        continue
    mel.delete_all_material_expressions(mat)

    # Metallic constant
    m_node = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -260, 120)
    m_node.r = metallic
    mel.connect_material_property(m_node, "", unreal.MaterialProperty.MP_METALLIC)

    # Albedo (_D)
    d_tex = eal.load_asset(f"{DEST_PATH}/{tex_prefix}_D")
    if d_tex:
        d_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -420, -180)
        d_node.texture = d_tex
        mel.connect_material_property(d_node, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    # Roughness (_R)
    r_tex = eal.load_asset(f"{DEST_PATH}/{tex_prefix}_R")
    if r_tex:
        r_tex.set_editor_property("srgb", False)
        r_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -420, 40)
        r_node.texture = r_tex
        r_node.sampler_type = unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
        mel.connect_material_property(r_node, "R", unreal.MaterialProperty.MP_ROUGHNESS)
    else:
        r_const = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -260, 40)
        r_const.r = rough_fallback
        mel.connect_material_property(r_const, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # Normal (_N)
    n_tex = eal.load_asset(f"{DEST_PATH}/{tex_prefix}_N")
    if n_tex:
        n_tex.set_editor_property("srgb", False)
        n_tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        n_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -420, 260)
        n_node.texture = n_tex
        n_node.sampler_type = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
        mel.connect_material_property(n_node, "RGB", unreal.MaterialProperty.MP_NORMAL)

    mel.recompile_material(mat)
    unreal.log(f"OW import: wired PBR textures for {mat_name}")

eal.save_directory(DEST_PATH, only_if_is_dirty=False, recursive=True)
unreal.log(f"OW import: finished importing & wiring {len(tasks)} FBX meshes into {DEST_PATH}.")
