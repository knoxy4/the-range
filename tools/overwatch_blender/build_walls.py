"""
OVERWATCH valley walls: sculpted cliff-band meshes, generated headless.

    "C:\\Program Files\\Blender Foundation\\Blender 4.2\\blender.exe" -b --factory-startup -P build_walls.py -- <out_dir>

Each piece is a rock face ~80-150 m wide and 35-70 m tall, leaning back like a real escarpment, built from one dense grid
pushed out of its plane by:
  - strata: sandstone beds 1.5-4 m thick, each undercut at its base and rounded at its lip (the ledge-and-step read of a
    layered desert wall from a kilometre off),
  - gullies: vertical runnels where water has cut the face, deeper toward the top,
  - blocks: jointing that breaks each bed into offset slabs (voronoi-ish cells), and fine fracture noise.
The edges roll back into the hill so a piece set into the slope shows no seam. UVs are planar in metres / 18 (the cliff
scan's tile). Output: FBX per piece, Z up, metres (the FBX exporter writes the unit scale; UE imports in cm).
Deterministic: the seeds below are the shapes.
"""

import math
import os
import sys

import bpy
import numpy as np

OUT = sys.argv[sys.argv.index("--") + 1] if "--" in sys.argv else os.path.join(os.path.dirname(__file__), "walls_out")
os.makedirs(OUT, exist_ok=True)

PIECES = [
    # name, seed, width m, height m, lean deg (from vertical), bed thickness m
    ("SM_OW_Wall_A", 11, 140.0, 55.0, 24.0, 2.6),
    ("SM_OW_Wall_B", 23, 110.0, 70.0, 18.0, 3.4),
    ("SM_OW_Wall_C", 37, 90.0, 38.0, 30.0, 1.8),
    ("SM_OW_Wall_D", 41, 150.0, 45.0, 26.0, 2.2),
    ("SM_OW_Wall_E", 59, 80.0, 62.0, 14.0, 3.9),
    ("SM_OW_Wall_F", 73, 120.0, 35.0, 34.0, 1.5),
]


def value_noise_1d(rng, n, scale):
    """Smooth 1D noise sampled at n points, period `scale` in samples."""
    k = max(2, int(n / scale) + 3)
    knots = rng.uniform(-1.0, 1.0, k)
    x = np.arange(n) / scale
    i = np.floor(x).astype(int)
    f = x - i
    f = f * f * (3 - 2 * f)
    return knots[i] * (1 - f) + knots[i + 1] * f


def value_noise_2d(rng, nx, nz, sx, sz):
    kx, kz = int(nx / sx) + 3, int(nz / sz) + 3
    g = rng.uniform(-1.0, 1.0, (kz, kx))
    x = np.arange(nx) / sx
    z = np.arange(nz) / sz
    ix, iz = np.floor(x).astype(int), np.floor(z).astype(int)
    fx, fz = x - ix, z - iz
    fx, fz = fx * fx * (3 - 2 * fx), fz * fz * (3 - 2 * fz)
    a = g[np.ix_(iz, ix)]
    b = g[np.ix_(iz, ix + 1)]
    c = g[np.ix_(iz + 1, ix)]
    d = g[np.ix_(iz + 1, ix + 1)]
    top = a * (1 - fx)[None, :] + b * fx[None, :]
    bot = c * (1 - fx)[None, :] + d * fx[None, :]
    return top * (1 - fz)[:, None] + bot * fz[:, None]


def fbm(rng, nx, nz, sx, sz, octaves=4):
    out = np.zeros((nz, nx))
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        out += amp * value_noise_2d(rng, nx, nz, sx / (2 ** o), sz / (2 ** o))
        tot += amp
        amp *= 0.5
    return out / tot


def build(name, seed, width, height, lean, bed):
    rng = np.random.default_rng(seed)
    res = 0.35  # metres per grid step: ~400 x 160 quads for a 140 x 55 m face
    nx = int(width / res) + 1
    nz = int(height / res) + 1
    xs = np.linspace(-width / 2, width / 2, nx)
    zs = np.linspace(0.0, height, nz)
    X, Z = np.meshgrid(xs, zs)

    # Strata: beds of uneven thickness (thin shaly runs between massive sandstone beds), dipping and pinching along the face.
    # Each bed juts at its base and is undercut at its lip, by an amount that wanders, so shadow lines break and rejoin.
    thick = bed * rng.lognormal(0.0, 0.55, 400)
    tops = np.concatenate([[-40.0], -40.0 + np.cumsum(thick)])
    dip = value_noise_1d(rng, nx, 70 / res)[None, :] * bed * 1.2 + X * rng.uniform(-0.05, 0.05)
    zz = Z + dip
    k = np.clip(np.searchsorted(tops, zz) - 1, 0, len(tops) - 2)
    frac = (zz - tops[k]) / (tops[k + 1] - tops[k])
    hard = rng.uniform(0.2, 1.0, len(tops))[k]                      # how proud this bed stands
    wander = 0.6 + 0.4 * fbm(rng, nx, nz, 25 / res, 12 / res, 2)
    strata = (0.9 * (1 - frac) ** 2.2 - 0.6 * np.exp(-((frac - 0.97) / 0.05) ** 2)) * thick[k] * hard * wander

    # Joints: sparse, wide-spaced vertical fractures, each a soft notch, offset bed to bed. Not bricks.
    cell = rng.uniform(10.0, 22.0)
    u = (X + k * cell * 0.61 + value_noise_1d(rng, nz, 6 / res)[:, None] * 2.0) / cell
    crack = np.abs(u % 1.0 - 0.5)
    joint = -np.exp(-(crack / 0.03) ** 2) * thick[k] * 0.5 * (rng.uniform(0, 1, len(tops))[k] > 0.7)

    # Gullies: vertical runnels, deeper and wider toward the top where the water gathers.
    gully = np.zeros_like(X)
    for _ in range(int(width / 18)):
        gx = rng.uniform(-width / 2 + 8, width / 2 - 8) + value_noise_1d(rng, nz, 15 / res)[:, None] * 5
        w = rng.uniform(3.0, 8.0) * (0.4 + Z / height)
        gully -= rng.uniform(3.0, 9.0) * np.exp(-((X - gx) / w) ** 2) * (0.25 + Z / height)

    # Big form: buttresses and bays (vertical ribs from an X-only noise), a broad belly, and fine fracture.
    ribs = value_noise_1d(rng, nx, 28 / res)[None, :] * 16.0 + value_noise_1d(rng, nx, 9 / res)[None, :] * 5.0
    form = ribs * (0.5 + 0.5 * Z / height) + fbm(rng, nx, nz, 60 / res, 40 / res, 2) * 6.0
    fine = fbm(rng, nx, nz, 1.6 / res, 1.2 / res, 3) * 0.3
    out = strata + joint + gully + form + fine   # metres out of the face (toward the valley)

    # Roll the edges back into the hill: sides and top lean away, the toe sinks, so no hard rim shows once it is set in.
    ex = np.clip((width / 2 - np.abs(X)) / 14.0, 0.0, 1.0)
    top = height - 6.0 - (value_noise_1d(rng, nx, 25 / res)[None, :] * 0.5 + 0.5) * height * 0.25   # a ragged skyline, not a ruler
    ez = np.clip((top - Z) / 8.0, 0.0, 1.0)
    edge = ex * ex * (3 - 2 * ex) * ez * ez * (3 - 2 * ez)
    out = out * edge - (1 - edge) * 12.0

    # Lean: the face rises away from the valley (+Y is into the hill; the face looks down -Y).
    lean_r = math.radians(lean)
    Y = -out + Z * math.tan(lean_r)

    verts = np.stack([X, Y, Z], axis=-1).reshape(-1, 3)
    faces = []
    for j in range(nz - 1):
        r0 = j * nx
        r1 = (j + 1) * nx
        for i in range(nx - 1):
            faces.append((r0 + i, r0 + i + 1, r1 + i + 1, r1 + i))

    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts.tolist(), [], faces)
    mesh.update()
    uv = mesh.uv_layers.new(name="UVMap")
    loops_v = np.zeros(len(mesh.loops), dtype=np.int64)
    mesh.loops.foreach_get("vertex_index", loops_v)
    co = verts[loops_v]
    uvs = np.stack([co[:, 0] / 18.0, co[:, 2] / 18.0], axis=-1).reshape(-1)
    uv.data.foreach_set("uv", uvs.astype(np.float32))
    mesh.polygons.foreach_set("use_smooth", np.ones(len(mesh.polygons), dtype=bool))
    mesh.update()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    for o in bpy.context.scene.objects:
        o.select_set(o == obj)
    bpy.context.view_layer.objects.active = obj
    path = os.path.join(OUT, name + ".fbx")
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, apply_unit_scale=True, apply_scale_options="FBX_SCALE_ALL",
                             axis_forward="-Y", axis_up="Z", mesh_smooth_type="FACE", add_leaf_bones=False, bake_anim=False)
    print(f"OW walls: {name} {len(verts)} verts {len(faces)} quads -> {path}")
    bpy.data.objects.remove(obj)
    bpy.data.meshes.remove(mesh)


bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.scene.unit_settings.system = "METRIC"
bpy.context.scene.unit_settings.scale_length = 1.0
for p in PIECES:
    build(*p)
print("OW walls: done")
