"""
OVERWATCH mud-brick building modules, generated headless: a compound wall run, a flat-roofed house and a squat tower, each
the soft, slumped, hand-plastered shape of sun-dried mud - rounded tops and corners, walls that lean and belly, rain-eaten
edges and pitting - instead of a sharp box. Centred on the origin like a unit cube (the game scales them to each box it
used to draw). Material comes from the game (ROLL's triplanar block master), so no UVs matter beyond a planar default.

    "C:\\Program Files\\Blender Foundation\\Blender 4.2\\blender.exe" -b --factory-startup -P build_mudbrick.py -- <out_dir>
"""

import math
import os
import sys

import bmesh
import bpy
import numpy as np

OUT = sys.argv[sys.argv.index("--") + 1] if "--" in sys.argv else os.path.join(os.path.dirname(__file__), "mud_out")
os.makedirs(OUT, exist_ok=True)


def noise3(rng, p, scale, octaves=3):
    """Cheap smooth 3D noise: a sum of random-direction sine waves (deterministic per rng)."""
    out = np.zeros(len(p))
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        for _ in range(4):
            d = rng.normal(size=3)
            d /= np.linalg.norm(d)
            ph = rng.uniform(0, 2 * math.pi)
            out += amp * np.sin(p @ d * (2 * math.pi / scale) * (2 ** o) + ph)
            tot += amp
        amp *= 0.5
    return out / tot


def build(name, size, seed, kind):
    rng = np.random.default_rng(seed)
    sx, sy, sz = size  # metres
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=(sx, sy, sz), verts=bm.verts)
    # Round every edge the way plaster slumps, then subdivide densely enough to carry the weathering.
    bmesh.ops.bevel(bm, geom=list(bm.edges), offset=min(sx, sy, sz) * 0.07, segments=3, affect="EDGES", profile=0.5)
    bmesh.ops.subdivide_edges(bm, edges=list(bm.edges), cuts=6, use_grid_fill=True)
    bmesh.ops.triangulate(bm, faces=list(bm.faces))
    co = np.array([v.co[:] for v in bm.verts])
    if kind == "house":
        # Parapet: the roof field sinks 45 cm inside a 30 cm rim, the way a flat mud roof is built up at its edge.
        inner = (co[:, 2] > sz / 2 - 0.05) & (np.abs(co[:, 0]) < sx / 2 - 0.3) & (np.abs(co[:, 1]) < sy / 2 - 0.3)
        co[inner, 2] -= 0.45
    nrm = np.array([v.normal[:] for v in bm.verts])
    z01 = (co[:, 2] + sz / 2) / sz
    # Belly and lean: walls bulge at mid-height and the top drifts a little off true.
    belly = np.sin(z01 * math.pi) * 0.04 * min(sx, sy)
    lxy = rng.uniform(-0.06, 0.06, 2)
    lean = (z01 ** 1.5) * min(sz, 3.0)
    co[:, 0] += nrm[:, 0] * belly + lean * lxy[0]
    co[:, 1] += nrm[:, 1] * belly + lean * lxy[1]
    # The top sags where rain sits; corners settle lower than the middle of a run on long walls.
    if kind == "wall":
        co[:, 2] -= (z01 > 0.7) * (0.12 + 0.18 * (noise3(rng, co, 3.5, 2) * 0.5 + 0.5)) * z01
    # Rain-eaten skin: soft lumps and pits along the normal, stronger near the top edge and the base.
    edge = np.clip(np.maximum(z01 - 0.75, 0.25 - z01) * 4.0, 0.0, 1.0)
    disp = noise3(rng, co, 1.6, 3) * 0.035 + noise3(rng, co, 0.35, 2) * 0.012 + edge * noise3(rng, co, 0.8, 2) * 0.05
    co += nrm * disp[:, None]
    for v, c in zip(bm.verts, co):
        v.co = c
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    uv = mesh.uv_layers.new(name="UVMap")
    lv = np.zeros(len(mesh.loops), dtype=np.int64)
    mesh.loops.foreach_get("vertex_index", lv)
    vco = np.array([v.co[:] for v in mesh.vertices])[lv]
    uv.data.foreach_set("uv", np.stack([(vco[:, 0] + vco[:, 1]) / 3.0, vco[:, 2] / 3.0], -1).reshape(-1).astype(np.float32))
    mesh.polygons.foreach_set("use_smooth", np.ones(len(mesh.polygons), dtype=bool))
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    for o in bpy.context.scene.objects:
        o.select_set(o == obj)
    bpy.context.view_layer.objects.active = obj
    path = os.path.join(OUT, name + ".fbx")
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, apply_unit_scale=True, apply_scale_options="FBX_SCALE_ALL",
                             axis_forward="-Y", axis_up="Z", mesh_smooth_type="FACE", add_leaf_bones=False, bake_anim=False)
    print(f"OW mud: {name} {len(mesh.vertices)} verts -> {path}")
    bpy.data.objects.remove(obj)
    bpy.data.meshes.remove(mesh)


bpy.ops.wm.read_factory_settings(use_empty=True)
build("SM_OW_MudWall", (10.0, 0.6, 3.0), 3, "wall")
build("SM_OW_MudHouse", (9.0, 6.5, 3.3), 5, "house")
build("SM_OW_MudTower", (4.2, 4.2, 7.2), 7, "tower")
print("OW mud: done")
