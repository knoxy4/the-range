"""
OVERWATCH High-Detail Modular Gunsmith & Spotter Gear FBX Pack (Blender 4.2).

Builds 18 polished, UV-mapped, PBR-textured .fbx meshes into Content/Overwatch/Meshes/
with embedded + linked PBR textures (Albedo _D, Normal _N, Roughness _R) from
Content/Overwatch/Textures/. Zero GPU lease needed (Cycles CPU only for showcase render).

Modular Gunsmith & Hide Roster:
  - SM_OW_Chassis.fbx          MRAD / Mk 22 receiver, slotted handguard, Picatinny rail, bolt, folding stock
  - SM_OW_Optic_10x.fbx        Compact fixed 10x tactical scope + knurled turrets + dual rings
  - SM_OW_Optic_3_18x.fbx      Medium 3-18x tactical scope + throw lever + dual rings
  - SM_OW_Optic_5_25x.fbx      Standard 5-25x FFP scope + throw lever + parallax + dual rings
  - SM_OW_Optic_7_35x.fbx      Long-range 7-35x scope + extended sunshade + oversized turrets
  - SM_OW_Suppressor.fbx       Baffled QD suppressor with knurled lock collar & weld seams
  - SM_OW_MuzzleBrake.fbx      Heavy 3-chamber angled sniper muzzle brake + top ports + lock nut
  - SM_OW_FlashHider.fbx       3-prong vortex tactical flash hider
  - SM_OW_Barrel_Heavy.fbx     26" fluted heavy precision barrel + chamber shoulder + muzzle threads
  - SM_OW_Mag_10rd.fbx         Ribbed .338 steel 10-round box mag + rubber floorplate
  - SM_OW_Bipod.fbx            Tactical bipod with Picatinny clamp, dual springs, notched legs & feet
  - SM_OW_ShootingBag.fbx      Sculpted organic Cordura rear squeeze bag + saddle dip + webbing strap
  - SM_OW_SpottingScope.fbx    20-60x angled armored spotting scope + ribbed collars + 3-leg hide tripod
  - SM_OW_LRF.fbx              Armored handheld LRF with dual recessed lenses, grip ribs & buttons
  - SM_OW_Kestrel.fbx          Pocket weather meter with 6-blade impeller cage, UV LCD & keypad
  - SM_OW_DopeBook.fbx         Spiral-bound waterproof DOPE book with UV-mapped cover & clipped pen
  - SM_OW_SandbagBerm.fbx      2-tier curved 9-bag sculpted burlap parapet
  - SM_OW_MRAD_Rifle.fbx       Complete assembled hero rifle (Chassis + 5-25x + Suppressor + Barrel + Mag + Bipod)
"""

from __future__ import annotations

import math
from pathlib import Path

import bmesh
import bpy
from mathutils import Euler, Vector
import os as _os
ROOT = _os.path.dirname(_os.path.dirname(_os.path.dirname(_os.path.abspath(__file__))))  # repo root

TEX_DIR = Path(ROOT + r"\Content\Overwatch\Textures")
MESH_DIR = Path(ROOT + r"\Content\Overwatch\Meshes")
RENDER_DIR = Path(ROOT + r"\Content\Overwatch\Art\Renders")
MESH_DIR.mkdir(parents=True, exist_ok=True)
RENDER_DIR.mkdir(parents=True, exist_ok=True)


def clear_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def load_image(path: Path, colorspace: str = "sRGB") -> bpy.types.Image | None:
    if not path.exists():
        return None
    img = bpy.data.images.load(str(path), check_existing=True)
    img.colorspace_settings.name = colorspace
    try:
        img.pack()
    except Exception:
        pass
    return img


def make_pbr_mat(
    name: str,
    tex_prefix: str | None,
    fallback_rgba: tuple[float, float, float, float],
    metallic: float,
    roughness: float,
    uv_scale: float = 3.0,
    normal_strength: float = 0.85,
) -> bpy.types.Material:
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = fallback_rgba
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness

    if tex_prefix:
        # Wire TexImage directly to Principled BSDF (no Mapping node) so UE5 FBX importer auto-links all PBR textures.
        d_img = load_image(TEX_DIR / f"{tex_prefix}_D.png", "sRGB")
        if d_img:
            td = nt.nodes.new("ShaderNodeTexImage")
            td.image = d_img
            nt.links.new(td.outputs["Color"], bsdf.inputs["Base Color"])

        r_img = load_image(TEX_DIR / f"{tex_prefix}_R.png", "Non-Color")
        if r_img:
            tr = nt.nodes.new("ShaderNodeTexImage")
            tr.image = r_img
            nt.links.new(tr.outputs["Color"], bsdf.inputs["Roughness"])

        n_img = load_image(TEX_DIR / f"{tex_prefix}_N.png", "Non-Color")
        if n_img:
            tn = nt.nodes.new("ShaderNodeTexImage")
            tn.image = n_img
            nm = nt.nodes.new("ShaderNodeNormalMap")
            nm.inputs["Strength"].default_value = normal_strength
            nt.links.new(tn.outputs["Color"], nm.inputs["Color"])
            nt.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])

    return mat


def init_materials() -> dict[str, bpy.types.Material]:
    return {
        "fde": make_pbr_mat("M_OW_CerakoteFDE", "T_OW_CerakoteFDE", (0.42, 0.36, 0.25, 1.0), 0.12, 0.58, uv_scale=4.0),
        "black": make_pbr_mat("M_OW_AnodizedBlack", "T_OW_AnodizedBlack", (0.045, 0.048, 0.052, 1.0), 0.78, 0.34, uv_scale=5.0),
        "steel": make_pbr_mat("M_OW_GunmetalSteel", "T_OW_GunmetalSteel", (0.10, 0.11, 0.12, 1.0), 0.90, 0.28, uv_scale=5.0),
        "olive": make_pbr_mat("M_OW_OlivePolymer", "T_OW_OlivePolymer", (0.16, 0.19, 0.12, 1.0), 0.06, 0.62, uv_scale=4.5),
        "rubber": make_pbr_mat("M_OW_RubberArmor", "T_OW_AnodizedBlack", (0.03, 0.032, 0.035, 1.0), 0.0, 0.84, uv_scale=8.0, normal_strength=1.1),
        "cordura": make_pbr_mat("M_OW_CorduraTan", "T_OW_Cordura", (0.44, 0.38, 0.26, 1.0), 0.0, 0.88, uv_scale=5.0, normal_strength=1.2),
        "glass": make_pbr_mat("M_OW_OpticGlass", None, (0.02, 0.14, 0.10, 1.0), 0.96, 0.03),
        "paper": make_pbr_mat("M_OW_PaperPages", None, (0.64, 0.58, 0.46, 1.0), 0.0, 0.86),
        "dope_cover": make_pbr_mat("M_OW_DopeCover", "T_OW_DopeCover", (0.52, 0.45, 0.34, 1.0), 0.0, 0.72, uv_scale=1.0, normal_strength=0.7),
        "kestrel_lcd": make_pbr_mat("M_OW_KestrelLCD", "T_OW_KestrelLCD", (0.12, 0.20, 0.14, 1.0), 0.08, 0.14, uv_scale=1.0, normal_strength=0.0),
    }


def uv_box_project(obj: bpy.types.Object, scale: float = 2.0) -> None:
    """Assign clean box-projected UVs directly via bmesh (fast & deterministic in headless mode)."""
    me = obj.data
    bm = bmesh.new()
    bm.from_mesh(me)
    uv_layer = bm.loops.layers.uv.verify()
    for face in bm.faces:
        n = face.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for loop in face.loops:
            co = loop.vert.co
            if az >= ax and az >= ay:
                u, v = co.x * scale, co.y * scale
            elif ax >= ay and ax >= az:
                u, v = co.y * scale, co.z * scale
            else:
                u, v = co.x * scale, co.z * scale
            loop[uv_layer].uv = (u + 0.5, v + 0.5)
    bm.to_mesh(me)
    bm.free()


def uv_planar_top(obj: bpy.types.Object, xmin: float, xmax: float, ymin: float, ymax: float) -> None:
    """Exact 0..1 planar UV mapping for printed covers/LCDs (upright portrait orientation)."""
    me = obj.data
    bm = bmesh.new()
    bm.from_mesh(me)
    uv_layer = bm.loops.layers.uv.verify()
    dx = max(xmax - xmin, 1e-5)
    dy = max(ymax - ymin, 1e-5)
    for face in bm.faces:
        for loop in face.loops:
            co = loop.vert.co
            u = (co.x - xmin) / dx
            v = (co.y - ymin) / dy
            loop[uv_layer].uv = (u, v)
    bm.to_mesh(me)
    bm.free()


def finish(obj: bpy.types.Object, mat: bpy.types.Material, bevel: float = 0.002, segs: int = 2) -> bpy.types.Object:
    obj.data.materials.clear()
    obj.data.materials.append(mat)
    if bevel > 0.0:
        m = obj.modifiers.new("Bevel", "BEVEL")
        m.width = bevel
        m.segments = segs
        m.limit_method = "ANGLE"
        m.angle_limit = math.radians(32.0)
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.modifier_apply(modifier=m.name)
    for p in obj.data.polygons:
        p.use_smooth = True
    uv_box_project(obj, scale=2.2)
    return obj


def add_box(name: str, loc, dim, mat, rot=(0.0, 0.0, 0.0), bevel=0.002) -> bpy.types.Object:
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    o.scale = dim
    bpy.ops.object.transform_apply(scale=True)
    return finish(o, mat, bevel)


def add_cyl(name: str, loc, radius: float, length: float, mat, axis="X", verts=32, bevel=0.001) -> bpy.types.Object:
    rot = (0.0, math.pi / 2.0, 0.0) if axis == "X" else ((math.pi / 2.0, 0.0, 0.0) if axis == "Y" else (0.0, 0.0, 0.0))
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=radius, depth=length, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    return finish(o, mat, bevel)


def add_cone(name: str, loc, r1: float, r2: float, length: float, mat, axis="X", verts=32) -> bpy.types.Object:
    rot = (0.0, math.pi / 2.0, 0.0) if axis == "X" else ((math.pi / 2.0, 0.0, 0.0) if axis == "Y" else (0.0, 0.0, 0.0))
    bpy.ops.mesh.primitive_cone_add(vertices=verts, radius1=r1, radius2=r2, depth=length, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    return finish(o, mat, 0.0)


def add_knurled_ring(name: str, loc, radius: float, length: float, mat, axis="X", ribs=18) -> list[bpy.types.Object]:
    """Build a cylinder wrapped with crisp machined knurling ribs."""
    out = [add_cyl(name, loc, radius, length, mat, axis=axis, verts=28, bevel=0.0008)]
    for i in range(ribs):
        a = (i / ribs) * math.tau
        if axis == "X":
            p = (loc[0], loc[1] + radius * math.cos(a), loc[2] + radius * math.sin(a))
            out.append(add_box(f"{name}_k{i}", p, (length * 0.82, 0.0018, 0.0018), mat, rot=(a, 0.0, 0.0), bevel=0.0))
        elif axis == "Z":
            p = (loc[0] + radius * math.cos(a), loc[1] + radius * math.sin(a), loc[2])
            out.append(add_box(f"{name}_k{i}", p, (0.0018, 0.0018, length * 0.82), mat, rot=(0.0, 0.0, a), bevel=0.0))
        else:
            p = (loc[0] + radius * math.cos(a), loc[1], loc[2] + radius * math.sin(a))
            out.append(add_box(f"{name}_k{i}", p, (0.0018, length * 0.82, 0.0018), mat, rot=(0.0, a, 0.0), bevel=0.0))
    return out


def join_and_export(parts: list[bpy.types.Object], mesh_name: str, export: bool = True) -> bpy.types.Object:
    bpy.ops.object.select_all(action="DESELECT")
    for p in parts:
        p.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    root = bpy.context.active_object
    root.name = mesh_name
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    if export:
        out = MESH_DIR / f"{mesh_name}.fbx"
        bpy.ops.export_scene.fbx(
            filepath=str(out),
            use_selection=True,
            global_scale=1.0,
            apply_unit_scale=True,
            apply_scale_options="FBX_SCALE_ALL",
            axis_forward="X",
            axis_up="Z",
            mesh_smooth_type="FACE",
            path_mode="COPY",
            embed_textures=True,
            bake_space_transform=True,
        )
        print(f"Exported {mesh_name} -> {out.name} ({len(root.data.polygons)} polys)")
    return root


# ---------------------------------------------------------------------------
# MODULAR PART BUILDERS (each returns list[Object], reusable for full rifle)
# ---------------------------------------------------------------------------

def parts_chassis(m: dict[str, bpy.types.Material]) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    # Sculpted monolithic upper receiver + chamfered side flats
    p.append(add_box("UpperRec", (0.02, 0.0, 0.018), (0.31, 0.044, 0.056), m["fde"], bevel=0.0045))
    p.append(add_box("RecChamferL", (0.02, -0.024, 0.018), (0.28, 0.006, 0.032), m["fde"], bevel=0.002))
    p.append(add_box("RecChamferR", (0.02, 0.024, 0.018), (0.28, 0.006, 0.032), m["fde"], bevel=0.002))
    # Ejection port recess (dark steel backing)
    p.append(add_box("EjectPort", (0.035, 0.023, 0.020), (0.098, 0.006, 0.022), m["black"], bevel=0.001))
    # Lower receiver & flared magwell
    p.append(add_box("LowerRec", (-0.008, 0.0, -0.028), (0.245, 0.040, 0.040), m["fde"], bevel=0.0035))
    p.append(add_box("MagwellFlare", (0.056, 0.0, -0.054), (0.118, 0.044, 0.032), m["fde"], bevel=0.0035))
    p.append(add_box("MagRelease", (0.116, 0.0, -0.056), (0.010, 0.024, 0.022), m["black"], bevel=0.001))

    # Full-length continuous 20 MOA top Picatinny rail
    p.append(add_box("TopRail", (0.21, 0.0, 0.050), (0.66, 0.021, 0.010), m["black"], bevel=0.0012))
    for i in range(30):
        p.append(add_box(f"PicTooth_{i}", (-0.11 + i * 0.022, 0.0, 0.056), (0.010, 0.022, 0.0045), m["black"], bevel=0.0005))

    # Octagonal M-LOK free-float handguard with recessed cooling vents & front QD sling cups
    p.append(add_cyl("Handguard", (0.365, 0.0, 0.018), 0.0265, 0.40, m["fde"], "X", verts=8, bevel=0.002))
    for i in range(6):
        vx = 0.21 + i * 0.058
        p.append(add_box(f"MLOK_L_{i}", (vx, -0.0255, 0.018), (0.036, 0.004, 0.010), m["black"], bevel=0.001))
        p.append(add_box(f"MLOK_R_{i}", (vx, 0.0255, 0.018), (0.036, 0.004, 0.010), m["black"], bevel=0.001))
    # Short bottom bipod Picatinny rail section
    p.append(add_box("BotRail", (0.495, 0.0, -0.010), (0.11, 0.021, 0.008), m["black"], bevel=0.001))

    # Fluted bolt body, bolt shroud, swept handle & knurled tactical bolt knob
    p.append(add_cyl("BoltBody", (-0.04, 0.0, 0.020), 0.0115, 0.19, m["steel"], "X", verts=24))
    p.append(add_cyl("BoltShroud", (-0.142, 0.0, 0.020), 0.014, 0.026, m["black"], "X", verts=20))
    p.append(add_box("BoltStem", (-0.098, 0.030, 0.008), (0.011, 0.048, 0.010), m["black"], rot=(math.radians(-24), 0.0, math.radians(-14)), bevel=0.0015))
    p.extend(add_knurled_ring("BoltKnob", (-0.110, 0.056, -0.008), 0.0105, 0.024, m["black"], "Y", ribs=12))

    # Trigger guard, flat match trigger & contoured rubberized pistol grip
    p.append(add_box("TrigGuard", (-0.042, 0.0, -0.068), (0.072, 0.014, 0.006), m["black"], bevel=0.001))
    p.append(add_box("Trigger", (-0.044, 0.0, -0.055), (0.005, 0.006, 0.022), m["steel"], rot=(0.0, math.radians(12), 0.0), bevel=0.0005))
    p.append(add_box("Grip", (-0.098, 0.0, -0.098), (0.038, 0.031, 0.110), m["rubber"], rot=(0.0, math.radians(-19), 0.0), bevel=0.006))
    p.append(add_box("GripCap", (-0.116, 0.0, -0.150), (0.040, 0.032, 0.010), m["black"], rot=(0.0, math.radians(-19), 0.0), bevel=0.002))

    # Folding skeletonized precision stock + dual guide rods + thumbwheel cheek riser + monopod rail + buttpad
    p.append(add_box("StockHinge", (-0.146, 0.0, 0.002), (0.034, 0.046, 0.056), m["black"], bevel=0.003))
    p.append(add_box("StockUpper", (-0.285, 0.0, 0.020), (0.26, 0.028, 0.022), m["fde"], bevel=0.003))
    p.append(add_box("StockLower", (-0.282, 0.0, -0.040), (0.25, 0.020, 0.016), m["fde"], rot=(0.0, math.radians(-10), 0.0), bevel=0.0025))
    p.append(add_box("StockWeb1", (-0.245, 0.0, -0.008), (0.018, 0.020, 0.056), m["fde"], rot=(0.0, math.radians(18), 0.0), bevel=0.002))
    p.append(add_box("StockWeb2", (-0.335, 0.0, -0.012), (0.018, 0.020, 0.068), m["fde"], rot=(0.0, math.radians(-14), 0.0), bevel=0.002))
    # Cheek riser + steel guide posts + adjustment wheel
    p.append(add_box("CheekRest", (-0.285, 0.0, 0.050), (0.148, 0.038, 0.024), m["rubber"], bevel=0.007))
    p.append(add_cyl("CheekPost1", (-0.245, 0.0, 0.034), 0.0045, 0.028, m["steel"], "Z", verts=14))
    p.append(add_cyl("CheekPost2", (-0.325, 0.0, 0.034), 0.0045, 0.028, m["steel"], "Z", verts=14))
    p.extend(add_knurled_ring("CheekWheel", (-0.285, 0.018, 0.016), 0.010, 0.008, m["black"], "Y", ribs=10))
    # Buttplate & thick ribbed rubber recoil pad + bottom bag rider rail
    p.append(add_box("BagRider", (-0.370, 0.0, -0.066), (0.095, 0.022, 0.010), m["black"], bevel=0.0015))
    p.append(add_box("ButtPlate", (-0.422, 0.0, -0.018), (0.022, 0.038, 0.122), m["fde"], bevel=0.003))
    p.append(add_box("RecoilPad", (-0.438, 0.0, -0.018), (0.018, 0.040, 0.124), m["rubber"], bevel=0.005))
    return p


def parts_optic(m: dict[str, bpy.types.Material], obj_r: float, sunshade_len: float, tube_len: float, turret_h: float, z_off: float = 0.0) -> list[bpy.types.Object]:
    """Parametric high-detail FFP tactical scope (origin at rail-mount center)."""
    p: list[bpy.types.Object] = []
    sz = z_off
    # One-piece cantilever precision mount + dual heavy 6-screw rings
    p.append(add_box("MountBase", (0.070, 0.0, sz - 0.036), (0.175, 0.028, 0.016), m["black"], bevel=0.002))
    for rx in (0.00, 0.14):
        p.append(add_box(f"RingStem_{rx}", (rx, 0.0, sz - 0.020), (0.026, 0.034, 0.024), m["black"], bevel=0.002))
        p.append(add_cyl(f"RingCap_{rx}", (rx, 0.0, sz), 0.0215, 0.026, m["black"], "X", verts=28, bevel=0.001))
        for sy in (-0.022, 0.022):
            p.append(add_cyl(f"Screw_{rx}_{sy}", (rx, sy, sz + 0.004), 0.003, 0.014, m["steel"], "Z", verts=12, bevel=0.0))

    # Main 34mm optical tube
    p.append(add_cyl("Tube", (0.075, 0.0, sz), 0.017, tube_len, m["black"], "X", verts=32))
    # Objective taper + objective bell + optional sunshade + recessed emerald AR lens
    obj_x = 0.075 + tube_len * 0.5
    p.append(add_cone("ObjCone", (obj_x + 0.028, 0.0, sz), 0.017, obj_r, 0.056, m["black"], "X", verts=32))
    bell_len = 0.075 + sunshade_len
    p.append(add_cyl("ObjBell", (obj_x + 0.056 + bell_len * 0.5, 0.0, sz), obj_r, bell_len, m["black"], "X", verts=32, bevel=0.0012))
    p.append(add_cyl("ObjLens", (obj_x + 0.056 + bell_len - 0.012, 0.0, sz), obj_r - 0.004, 0.005, m["glass"], "X", verts=28, bevel=0.0))

    # Ocular taper + magnification ring + throw lever + eyepiece + recessed lens
    oc_x = 0.075 - tube_len * 0.5
    p.append(add_cone("OcCone", (oc_x - 0.024, 0.0, sz), 0.0225, 0.017, 0.048, m["black"], "X", verts=28))
    p.extend(add_knurled_ring("MagRing", (oc_x - 0.048, 0.0, sz), 0.0235, 0.022, m["steel"], "X", ribs=16))
    # Magnification throw lever
    p.append(add_cyl("ThrowLever", (oc_x - 0.048, -0.026, sz + 0.018), 0.0035, 0.028, m["black"], "Z", verts=14))
    p.append(add_cyl("OcBell", (oc_x - 0.088, 0.0, sz), 0.022, 0.058, m["black"], "X", verts=28, bevel=0.001))
    p.append(add_cyl("OcLens", (oc_x - 0.115, 0.0, sz), 0.018, 0.005, m["glass"], "X", verts=24, bevel=0.0))

    # Turret saddle + knurled elevation, windage, parallax turrets
    p.append(add_box("Saddle", (0.072, 0.0, sz), (0.044, 0.042, 0.042), m["black"], bevel=0.003))
    p.extend(add_knurled_ring("ElevTurret", (0.072, 0.0, sz + 0.022 + turret_h * 0.5), 0.0185, turret_h, m["steel"], "Z", ribs=18))
    p.extend(add_knurled_ring("WindTurret", (0.072, 0.032, sz), 0.0155, 0.024, m["steel"], "Y", ribs=16))
    p.extend(add_knurled_ring("Parallax", (0.072, -0.030, sz), 0.0145, 0.022, m["black"], "Y", ribs=14))
    return p


def parts_barrel(m: dict[str, bpy.types.Material], x_off: float = 0.0, z_off: float = 0.0) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    # Heavy chamber shoulder + fluted precision match barrel + threaded muzzle collar
    p.append(add_cyl("ChamberShank", (x_off + 0.06, 0.0, z_off), 0.016, 0.12, m["steel"], "X", verts=28))
    p.append(add_cyl("BarrelMain", (x_off + 0.39, 0.0, z_off), 0.0128, 0.56, m["steel"], "X", verts=28))
    # 6 longitudinal fluting ribs for specular break-up
    for i in range(6):
        a = (i / 6) * math.tau
        py = 0.0124 * math.cos(a)
        pz = z_off + 0.0124 * math.sin(a)
        p.append(add_box(f"Flute_{i}", (x_off + 0.39, py, pz), (0.48, 0.003, 0.003), m["black"], rot=(a, 0.0, 0.0), bevel=0.0005))
    # Threaded muzzle shoulder
    p.extend(add_knurled_ring("MuzzleThread", (x_off + 0.682, 0.0, z_off), 0.0108, 0.024, m["black"], "X", ribs=10))
    return p


def parts_suppressor(m: dict[str, bpy.types.Material], x_off: float = 0.0, z_off: float = 0.0) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    p.extend(add_knurled_ring("QDCollar", (x_off + 0.016, 0.0, z_off), 0.024, 0.028, m["steel"], "X", ribs=18))
    p.append(add_cyl("CanTube", (x_off + 0.118, 0.0, z_off), 0.0215, 0.185, m["black"], "X", verts=32, bevel=0.0015))
    for rx in (0.062, 0.114, 0.166):
        p.append(add_cyl(f"WeldSeam_{rx}", (x_off + rx, 0.0, z_off), 0.0222, 0.005, m["steel"], "X", verts=32, bevel=0.0005))
    p.append(add_cyl("FrontCap", (x_off + 0.214, 0.0, z_off), 0.0185, 0.010, m["steel"], "X", verts=24))
    p.append(add_cyl("BoreRecess", (x_off + 0.218, 0.0, z_off), 0.007, 0.006, m["rubber"], "X", verts=16, bevel=0.0))
    return p


def parts_muzzle_brake(m: dict[str, bpy.types.Material]) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    p.extend(add_knurled_ring("LockNut", (0.012, 0.0, 0.0), 0.0155, 0.018, m["steel"], "X", ribs=12))
    p.append(add_box("TopPlate", (0.058, 0.0, 0.0125), (0.078, 0.033, 0.006), m["steel"], bevel=0.0012))
    p.append(add_box("BotPlate", (0.058, 0.0, -0.0125), (0.078, 0.033, 0.006), m["steel"], bevel=0.0012))
    for bx in (0.028, 0.050, 0.072, 0.094):
        p.append(add_box(f"Baffle_{bx}", (bx, 0.0, 0.0), (0.0085, 0.033, 0.027), m["black"], rot=(0.0, math.radians(-10), 0.0), bevel=0.001))
    return p


def parts_flash_hider(m: dict[str, bpy.types.Material]) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    p.extend(add_knurled_ring("FHBase", (0.014, 0.0, 0.0), 0.0145, 0.026, m["steel"], "X", ribs=12))
    for i, deg in enumerate((0, 120, 240)):
        a = math.radians(deg)
        p.append(add_box(f"Prong_{i}", (0.054, 0.0105 * math.cos(a), 0.0105 * math.sin(a)), (0.060, 0.006, 0.0065), m["black"], rot=(a, 0.0, 0.0), bevel=0.001))
    return p


def parts_mag(m: dict[str, bpy.types.Material], x_off: float = 0.0, z_off: float = 0.0) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    p.append(add_box("MagBody", (x_off, 0.0, z_off), (0.102, 0.030, 0.122), m["black"], rot=(0.0, math.radians(5), 0.0), bevel=0.0025))
    # Side stiffening ribs
    for sy in (-0.0155, 0.0155):
        p.append(add_box(f"MagRib1_{sy}", (x_off - 0.018, sy, z_off), (0.009, 0.003, 0.096), m["steel"], rot=(0.0, math.radians(5), 0.0), bevel=0.0008))
        p.append(add_box(f"MagRib2_{sy}", (x_off + 0.018, sy, z_off), (0.009, 0.003, 0.096), m["steel"], rot=(0.0, math.radians(5), 0.0), bevel=0.0008))
    p.append(add_box("MagBumper", (x_off + 0.006, 0.0, z_off - 0.064), (0.110, 0.035, 0.014), m["rubber"], bevel=0.003))
    return p


def parts_bipod(m: dict[str, bpy.types.Material], x_off: float = 0.0, z_off: float = 0.0) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    p.append(add_box("Clamp", (x_off, 0.0, z_off), (0.056, 0.044, 0.022), m["black"], bevel=0.002))
    p.append(add_cyl("SwivelKnob", (x_off - 0.032, 0.0, z_off - 0.004), 0.010, 0.018, m["steel"], "X", verts=16))
    for sgn, lbl in ((-1, "L"), (1, "R")):
        # Upper outer tube + notched lower telescoping leg + external tension spring + rubber foot
        top = Vector((x_off + 0.006, sgn * 0.024, z_off - 0.012))
        mid = Vector((x_off + 0.024, sgn * 0.092, z_off - 0.125))
        bot = Vector((x_off + 0.038, sgn * 0.146, z_off - 0.215))
        v1, v2 = mid - top, bot - mid
        u_leg = add_cyl(f"LegUp_{lbl}", tuple((top + mid) * 0.5), 0.0085, v1.length, m["black"], "Z", verts=18)
        u_leg.rotation_euler = v1.to_track_quat("-Z", "Y").to_euler()
        p.append(u_leg)
        l_leg = add_cyl(f"LegLo_{lbl}", tuple((mid + bot) * 0.5), 0.0062, v2.length, m["steel"], "Z", verts=18)
        l_leg.rotation_euler = v2.to_track_quat("-Z", "Y").to_euler()
        p.append(l_leg)
        # Tension spring beside leg
        sp_pos = (top + mid) * 0.5 + Vector((-0.014, sgn * 0.004, 0.0))
        sp = add_cyl(f"Spring_{lbl}", tuple(sp_pos), 0.0045, v1.length * 0.72, m["steel"], "Z", verts=14)
        sp.rotation_euler = v1.to_track_quat("-Z", "Y").to_euler()
        p.append(sp)
        p.append(add_cyl(f"Foot_{lbl}", tuple(bot), 0.014, 0.022, m["rubber"], "Z", verts=18, bevel=0.003))
    return p


def parts_shooting_bag(m: dict[str, bpy.types.Material]) -> list[bpy.types.Object]:
    """Sculpted organic Cordura rear squeeze bag with top rifle saddle dip & webbing strap."""
    p: list[bpy.types.Object] = []
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=3, radius=1.0, location=(0.0, 0.0, 0.055))
    bag = bpy.context.active_object
    bag.name = "CorduraBag"
    bm = bmesh.new()
    bm.from_mesh(bag.data)
    for v in bm.verts:
        x, y, z = v.co.x * 0.095, v.co.y * 0.072, v.co.z * 0.052
        # Flatten bottom so it sits on the rock/stock, add subtle top saddle dip for rifle stock
        if z < -0.036:
            z = -0.036 + (z + 0.036) * 0.2
        if z > 0.015:
            dip = math.exp(-((y / 0.032) ** 2)) * 0.014
            z -= dip
        # Subtle organic pillow creases
        z += 0.0025 * math.sin(x * 55.0) * math.cos(y * 45.0)
        v.co = Vector((x, y, z))
    bm.to_mesh(bag.data)
    bm.free()
    p.append(finish(bag, m["cordura"], bevel=0.0))
    # Webbing carry strap hugging the sides + rear grab loop
    p.append(add_box("WebStrap", (0.0, 0.0, 0.044), (0.194, 0.028, 0.064), m["olive"], bevel=0.005))
    p.append(add_box("StrapHandle", (0.104, 0.0, 0.044), (0.022, 0.024, 0.010), m["rubber"], bevel=0.002))
    return p


def parts_spotting_scope(m: dict[str, bpy.types.Material]) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    sz = 0.24
    # Armored olive optical body + tapered bell + extendable sunshade + recessed emerald lens
    p.append(add_cyl("SpotBody", (0.0, 0.0, sz), 0.034, 0.165, m["olive"], "X", verts=32))
    p.append(add_cone("SpotTaper", (0.118, 0.0, sz), 0.034, 0.051, 0.076, m["olive"], "X", verts=32))
    p.append(add_cyl("SpotHood", (0.212, 0.0, sz), 0.051, 0.118, m["olive"], "X", verts=32, bevel=0.0015))
    p.append(add_cyl("SpotBumper", (0.270, 0.0, sz), 0.053, 0.014, m["rubber"], "X", verts=32))
    p.append(add_cyl("SpotObjLens", (0.252, 0.0, sz), 0.045, 0.006, m["glass"], "X", verts=28, bevel=0.0))
    # Knurled dual focus collar + rotating tripod mounting ring
    p.extend(add_knurled_ring("FocusCollar", (0.054, 0.0, sz), 0.0385, 0.036, m["rubber"], "X", ribs=22))
    p.append(add_cyl("MountRing", (-0.015, 0.0, sz), 0.0375, 0.028, m["black"], "X", verts=28))
    # Top accessory Picatinny micro-rail (for LRF/red-dot co-witness)
    p.append(add_box("SpotTopRail", (0.010, 0.0, sz + 0.042), (0.085, 0.018, 0.009), m["black"], bevel=0.001))
    # 45-degree angled eyepiece + zoom ring + rubber twist eyecup
    p.append(add_cyl("PrismHousing", (-0.098, 0.0, sz + 0.008), 0.031, 0.068, m["olive"], "X", verts=24))
    ep = add_cyl("Eyepiece", (-0.158, 0.0, sz + 0.060), 0.0215, 0.098, m["black"], "X", verts=24)
    ep.rotation_euler = Euler((0.0, math.radians(-42), 0.0), "XYZ")
    p.append(ep)
    cup = add_cyl("Eyecup", (-0.196, 0.0, sz + 0.095), 0.025, 0.032, m["rubber"], "X", verts=24)
    cup.rotation_euler = Euler((0.0, math.radians(-42), 0.0), "XYZ")
    p.append(cup)
    elens = add_cyl("OcLens", (-0.202, 0.0, sz + 0.100), 0.018, 0.005, m["glass"], "X", verts=20, bevel=0.0)
    elens.rotation_euler = Euler((0.0, math.radians(-42), 0.0), "XYZ")
    p.append(elens)
    # Low-profile tactical tripod head + pan arm + 3 legs with twist-lock collars
    p.append(add_box("QuickShoe", (-0.015, 0.0, sz - 0.048), (0.056, 0.044, 0.024), m["black"], bevel=0.002))
    p.append(add_cyl("PanHead", (-0.015, 0.0, sz - 0.076), 0.028, 0.042, m["black"], "Z", verts=24))
    # Pan handle: a short arm straight out the back of the head, sloping a little down, rubber grip on its end. (The old
    # arm's Euler replaced the cylinder's X-axis turn, so it stood near vertical and read as a fourth leg.)
    pan_from = Vector((-0.040, 0.0, sz - 0.078))
    pan_dir = Vector((-0.96, 0.26, -0.12)).normalized()
    arm = add_cyl("PanArm", tuple(pan_from + pan_dir * 0.05), 0.0055, 0.100, m["black"], "Z", verts=16)
    arm.rotation_euler = pan_dir.to_track_quat("Z", "Y").to_euler()
    p.append(arm)
    grip = add_cyl("PanGrip", tuple(pan_from + pan_dir * 0.078), 0.0085, 0.044, m["rubber"], "Z", verts=16)
    grip.rotation_euler = pan_dir.to_track_quat("Z", "Y").to_euler()
    p.append(grip)
    for i, deg in enumerate((0, 120, 240)):
        a = math.radians(deg)
        top = Vector((-0.015 + 0.024 * math.cos(a), 0.024 * math.sin(a), sz - 0.090))
        bot = Vector((-0.015 + 0.178 * math.cos(a), 0.178 * math.sin(a), 0.012))
        mid = (top + bot) * 0.5
        vec = bot - top
        leg = add_cyl(f"TripodLeg_{i}", tuple(mid), 0.0095, vec.length, m["black"], "Z", verts=18)
        leg.rotation_euler = vec.to_track_quat("-Z", "Y").to_euler()
        p.append(leg)
        lock = add_cyl(f"LegLock_{i}", tuple(top + vec * 0.55), 0.0125, 0.022, m["rubber"], "Z", verts=18)
        lock.rotation_euler = vec.to_track_quat("-Z", "Y").to_euler()
        p.append(lock)
        p.append(add_cyl(f"TripodFoot_{i}", tuple(bot), 0.014, 0.024, m["rubber"], "Z", verts=16))
    return p


def parts_lrf(m: dict[str, bpy.types.Material]) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    # Contoured FDE armored chassis + rubberized grip panels with tactile ridges
    p.append(add_box("LRFBody", (0.0, 0.0, 0.028), (0.132, 0.094, 0.052), m["fde"], bevel=0.007))
    p.append(add_box("LRFTopBridge", (0.0, 0.0, 0.054), (0.110, 0.068, 0.008), m["black"], bevel=0.002))
    for sy in (-0.048, 0.048):
        p.append(add_box(f"GripPanel_{sy}", (0.0, sy, 0.028), (0.106, 0.010, 0.042), m["rubber"], bevel=0.003))
        for rx in (-0.032, -0.016, 0.0, 0.016, 0.032):
            p.append(add_box(f"GripRib_{sy}_{rx}", (rx, sy * 1.08, 0.028), (0.005, 0.004, 0.034), m["black"], bevel=0.001))
    # Dual recessed front lenses with steel bezels
    for ly, rad, lbl in ((-0.023, 0.017, "Recv"), (0.023, 0.0125, "Emit")):
        p.append(add_cyl(f"Bezel_{lbl}", (0.068, ly, 0.029), rad + 0.004, 0.016, m["black"], "X", verts=28))
        p.append(add_cyl(f"Lens_{lbl}", (0.072, ly, 0.029), rad, 0.004, m["glass"], "X", verts=24, bevel=0.0))
    # Rear angled eyepiece + rubber eyecup + battery cap
    p.append(add_cyl("LRFEyepiece", (-0.076, -0.020, 0.029), 0.0165, 0.030, m["rubber"], "X", verts=24))
    p.append(add_cyl("LRFOcLens", (-0.089, -0.020, 0.029), 0.012, 0.004, m["glass"], "X", verts=20, bevel=0.0))
    p.extend(add_knurled_ring("BattCap", (-0.068, 0.024, 0.028), 0.012, 0.010, m["steel"], "X", ribs=12))
    # Top laser-fire & mode tactile buttons
    p.append(add_cyl("FireBtn", (0.020, 0.022, 0.060), 0.011, 0.008, m["rubber"], "Z", verts=20))
    p.append(add_cyl("ModeBtn", (-0.014, 0.022, 0.060), 0.0085, 0.007, m["black"], "Z", verts=20))
    return p


def parts_kestrel(m: dict[str, bpy.types.Material]) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    # Olive ergonomic weather-meter body + rubber side bumpers
    p.append(add_box("KBody", (0.0, 0.0, 0.064), (0.024, 0.050, 0.128), m["olive"], bevel=0.006))
    p.append(add_box("KBumperL", (0.0, -0.026, 0.064), (0.026, 0.006, 0.104), m["rubber"], bevel=0.002))
    p.append(add_box("KBumperR", (0.0, 0.026, 0.064), (0.026, 0.006, 0.104), m["rubber"], bevel=0.002))
    # Top wind-impeller cage + 6 turbine fan blades
    p.append(add_cyl("ImpellerRing", (0.0, 0.0, 0.102), 0.0175, 0.028, m["black"], "X", verts=28))
    p.append(add_cyl("ImpellerHub", (0.0, 0.0, 0.102), 0.0045, 0.022, m["steel"], "X", verts=16))
    for i in range(6):
        a = (i / 6) * math.tau
        by = 0.0085 * math.cos(a)
        bz = 0.102 + 0.0085 * math.sin(a)
        p.append(add_box(f"Blade_{i}", (0.0, by, bz), (0.012, 0.011, 0.002), m["fde"], rot=(a, math.radians(24), 0.0), bevel=0.0))
    # Recessed UV-mapped LCD display plate
    lcd = add_box("KestrelLCD", (0.0125, 0.0, 0.058), (0.002, 0.036, 0.030), m["kestrel_lcd"], bevel=0.0)
    # Map exact 0..1 UVs on the front (+X) face
    bm = bmesh.new()
    bm.from_mesh(lcd.data)
    uv_layer = bm.loops.layers.uv.verify()
    for face in bm.faces:
        for loop in face.loops:
            co = loop.vert.co
            u = (co.y + 0.018) / 0.036
            v = (co.z - 0.043) / 0.030
            loop[uv_layer].uv = (u, v)
    bm.to_mesh(lcd.data)
    bm.free()
    p.append(lcd)
    # Recessed bezel around LCD + D-pad + power/capture buttons
    p.append(add_box("LCDBezel", (0.0115, 0.0, 0.058), (0.003, 0.040, 0.034), m["black"], bevel=0.001))
    p.append(add_cyl("DPad", (0.013, 0.0, 0.028), 0.010, 0.004, m["rubber"], "X", verts=20))
    for by in (-0.014, 0.014):
        p.append(add_cyl(f"KBtn_{by}", (0.013, by, 0.014), 0.0042, 0.004, m["black"], "X", verts=16))
    return p


def parts_dope_book(m: dict[str, bpy.types.Material]) -> list[bpy.types.Object]:
    p: list[bpy.types.Object] = []
    # Back cover + stacked pages block
    p.append(add_box("BackCover", (0.0, 0.0, 0.002), (0.150, 0.110, 0.003), m["fde"], bevel=0.001))
    p.append(add_box("PageBlock", (0.003, 0.0, 0.011), (0.142, 0.102, 0.015), m["paper"], bevel=0.0008))
    # Front waterproof cover with EXACT 0..1 UV mapping for T_OW_DopeCover_D.png!
    cover = add_box("FrontCover", (0.0, 0.0, 0.020), (0.150, 0.110, 0.0035), m["dope_cover"], bevel=0.001)
    uv_planar_top(cover, -0.075, 0.075, -0.055, 0.055)
    p.append(cover)
    # Spiral wire binding rings along spine
    for i in range(9):
        ry = -0.046 + i * 0.0115
        p.append(add_cyl(f"Spiral_{i}", (-0.076, ry, 0.011), 0.0125, 0.003, m["steel"], "Y", verts=18, bevel=0.0))
    # Clipped tactical pen on side
    p.append(add_cyl("PenBody", (0.005, 0.064, 0.012), 0.0055, 0.132, m["black"], "X", verts=18))
    p.append(add_cone("PenTip", (0.077, 0.064, 0.012), 0.0055, 0.001, 0.014, m["steel"], "X", verts=16))
    p.append(add_box("PenClip", (-0.032, 0.064, 0.018), (0.038, 0.004, 0.003), m["steel"], bevel=0.0005))
    return p


def parts_sandbag_berm(m: dict[str, bpy.types.Material]) -> list[bpy.types.Object]:
    """Curved 2-tier stack of 9 sculpted organic burlap sandbags."""
    p: list[bpy.types.Object] = []
    def one_bag(name: str, loc, yaw_deg: float, seed: int) -> bpy.types.Object:
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=3, radius=1.0, location=loc)
        b = bpy.context.active_object
        b.name = name
        bm = bmesh.new()
        bm.from_mesh(b.data)
        for v in bm.verts:
            x, y, z = v.co.x * 0.14, v.co.y * 0.165, v.co.z * 0.082
            if z < -0.055:
                z = -0.055 + (z + 0.055) * 0.25
            z += 0.004 * math.sin(x * 38.0 + seed) * math.cos(y * 32.0 + seed)
            v.co = Vector((x, y, z))
        bm.to_mesh(b.data)
        bm.free()
        b.rotation_euler = Euler((0.0, 0.0, math.radians(yaw_deg)), "XYZ")
        return finish(b, m["cordura"], bevel=0.0)

    bottom = [(-0.58, -0.06, 14), (-0.29, 0.0, 6), (0.0, 0.02, 0), (0.29, 0.0, -6), (0.58, -0.06, -14)]
    for i, (by, bx, yaw) in enumerate(bottom):
        p.append(one_bag(f"SandbagB_{i}", (bx, by, 0.075), yaw, i * 17))
    top = [(-0.43, -0.03, 10), (-0.145, 0.01, 3), (0.145, 0.01, -3), (0.43, -0.03, -10)]
    for i, (by, bx, yaw) in enumerate(top):
        p.append(one_bag(f"SandbagT_{i}", (bx, by, 0.205), yaw, 99 + i * 23))
    return p


def render_showcase() -> None:
    """Render a clean 1024x576 CPU Cycles studio preview of the upgraded MRAD + Spotter Station."""
    clear_scene()
    m = init_materials()

    # Assemble full rifle on back-left
    rifle_parts = (
        parts_chassis(m)
        + parts_optic(m, obj_r=0.032, sunshade_len=0.02, tube_len=0.24, turret_h=0.032, z_off=0.098)
        + parts_barrel(m, x_off=0.14, z_off=0.018)
        + parts_suppressor(m, x_off=0.83, z_off=0.018)
        + parts_mag(m, x_off=0.058, z_off=-0.105)
        + parts_bipod(m, x_off=0.50, z_off=-0.016)
    )
    rifle = join_and_export(rifle_parts, "SM_OW_MRAD_Rifle", export=True)
    rifle.location = Vector((-0.15, 0.18, 0.24))

    # Place Spotter Station props neatly in foreground
    spot = join_and_export(parts_spotting_scope(m), "Showcase_Spot", export=False)
    spot.location = Vector((0.35, -0.26, 0.0))
    spot.rotation_euler = Euler((0.0, 0.0, math.radians(-22)), "XYZ")

    lrf = join_and_export(parts_lrf(m), "Showcase_LRF", export=False)
    lrf.location = Vector((0.02, -0.28, 0.0))
    lrf.rotation_euler = Euler((0.0, 0.0, math.radians(28)), "XYZ")

    kestrel = join_and_export(parts_kestrel(m), "Showcase_Kestrel", export=False)
    kestrel.location = Vector((-0.20, -0.28, 0.0))
    kestrel.rotation_euler = Euler((0.0, 0.0, math.radians(-35)), "XYZ")

    book = join_and_export(parts_dope_book(m), "Showcase_Book", export=False)
    book.location = Vector((-0.44, -0.24, 0.0))
    book.rotation_euler = Euler((0.0, 0.0, math.radians(16)), "XYZ")

    bag = join_and_export(parts_shooting_bag(m), "Showcase_Bag", export=False)
    bag.location = Vector((-0.58, 0.18, 0.0))

    # Dark studio tabletop
    add_box("StudioFloor", (0.0, 0.0, -0.02), (3.2, 2.2, 0.04), m["rubber"], bevel=0.0)

    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 28
    scene.cycles.use_denoising = False
    scene.render.resolution_x = 1024
    scene.render.resolution_y = 576
    scene.render.image_settings.file_format = "PNG"

    world = bpy.data.worlds.new("ShowcaseWorld")
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.02, 0.024, 0.030, 1.0)
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.7

    cam_pos = Vector((0.08, -1.28, 0.62))
    target = Vector((-0.04, -0.02, 0.14))
    bpy.ops.object.camera_add(location=cam_pos)
    cam = bpy.context.active_object
    cam.data.lens = 45.0
    cam.rotation_euler = (target - cam_pos).to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam

    bpy.ops.object.light_add(type="AREA", location=(1.1, -0.8, 1.4))
    key = bpy.context.active_object
    key.data.energy = 260.0
    key.data.size = 1.4
    key.data.color = (1.0, 0.80, 0.54)
    key.rotation_euler = (target - key.location).to_track_quat("-Z", "Y").to_euler()

    bpy.ops.object.light_add(type="AREA", location=(-1.2, -0.7, 0.9))
    fill = bpy.context.active_object
    fill.data.energy = 110.0
    fill.data.size = 1.6
    fill.data.color = (0.60, 0.76, 0.98)
    fill.rotation_euler = (target - fill.location).to_track_quat("-Z", "Y").to_euler()

    out = RENDER_DIR / "render_ow_gunsmith_showcase.png"
    scene.render.filepath = str(out)
    bpy.ops.render.render(write_still=True)
    print(f"Saved gunsmith showcase render -> {out}")


def main() -> None:
    jobs = [
        ("SM_OW_Chassis", lambda m: parts_chassis(m)),
        ("SM_OW_Optic_10x", lambda m: parts_optic(m, obj_r=0.025, sunshade_len=0.0, tube_len=0.19, turret_h=0.022)),
        ("SM_OW_Optic_3_18x", lambda m: parts_optic(m, obj_r=0.028, sunshade_len=0.01, tube_len=0.22, turret_h=0.028)),
        ("SM_OW_Optic_5_25x", lambda m: parts_optic(m, obj_r=0.032, sunshade_len=0.025, tube_len=0.24, turret_h=0.032)),
        ("SM_OW_Optic_7_35x", lambda m: parts_optic(m, obj_r=0.036, sunshade_len=0.085, tube_len=0.27, turret_h=0.038)),
        ("SM_OW_Suppressor", lambda m: parts_suppressor(m)),
        ("SM_OW_MuzzleBrake", lambda m: parts_muzzle_brake(m)),
        ("SM_OW_FlashHider", lambda m: parts_flash_hider(m)),
        ("SM_OW_Barrel_Heavy", lambda m: parts_barrel(m)),
        ("SM_OW_Mag_10rd", lambda m: parts_mag(m)),
        ("SM_OW_Bipod", lambda m: parts_bipod(m)),
        ("SM_OW_ShootingBag", lambda m: parts_shooting_bag(m)),
        ("SM_OW_SpottingScope", lambda m: parts_spotting_scope(m)),
        ("SM_OW_LRF", lambda m: parts_lrf(m)),
        ("SM_OW_Kestrel", lambda m: parts_kestrel(m)),
        ("SM_OW_DopeBook", lambda m: parts_dope_book(m)),
        ("SM_OW_SandbagBerm", lambda m: parts_sandbag_berm(m)),
    ]
    # `blender --background --python build_gunsmith_pack.py -- SM_OW_SpottingScope` rebuilds only the named meshes.
    import sys
    only = set(sys.argv[sys.argv.index("--") + 1:]) if "--" in sys.argv else set()
    for name, fn in jobs:
        if only and name not in only:
            continue
        clear_scene()
        m = init_materials()
        join_and_export(fn(m), name, export=True)

    # Finally export complete assembled hero rifle + render showcase preview
    if not only:
        render_showcase()


if __name__ == "__main__":
    main()
