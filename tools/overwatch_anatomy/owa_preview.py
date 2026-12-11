"""
OVERWATCH anatomy fit check (Blender, headless): one body's skin (an OWA1 dump from -run=OverwatchAnatomy -mode=dumpskin) with
every part placed by its fit table, rendered front and side so a part poking out of the skin shows.

  blender -b --factory-startup --python owa_preview.py -- <final bin dir> <content anatomy dir> <body key> <bind json> <skin.bin> <out prefix>
"""
import bpy
import json
import math
import os
import struct
import sys

import numpy as np

FINAL, CONTENT, KEY, BIND, SKIN, OUT = sys.argv[sys.argv.index("--") + 1:][:6]


def qmat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def read_bin(path):
    with open(path, "rb") as f:
        assert f.read(4) == b"OWA1"
        nv, nt = struct.unpack("<II", f.read(8))
        v = np.frombuffer(f.read(nv * 12), np.float32).reshape(-1, 3).astype(np.float64)
        t = np.frombuffer(f.read(nt * 12), np.uint32).reshape(-1, 3)
    return v, t


def add(name, v_ue, t, color, wire=False):
    v = np.c_[v_ue[:, 0], -v_ue[:, 1], v_ue[:, 2]] / 100.0
    me = bpy.data.meshes.new(name)
    me.from_pydata(v.tolist(), [], t.tolist())
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    ob.color = color
    if wire:
        ob.display_type = "WIRE"
    return ob


for o in list(bpy.data.objects):
    bpy.data.objects.remove(o)
bones = {k: (np.array(b["t"]), qmat(b["q"])) for k, b in json.load(open(BIND))["bones"].items()}
cls = {}
for line in open(os.path.join(CONTENT, "anatomy.txt")):
    if line.startswith("#") or not line.strip():
        continue
    n, lab, c, bone = line.strip().split("|")
    cls[n] = (c, bone)
COL = {"bone": (0.9, 0.86, 0.7, 1), "artery": (0.9, 0.1, 0.1, 1), "vein": (0.2, 0.2, 0.9, 1), "brain": (0.9, 0.6, 0.6, 1),
       "lung": (0.95, 0.55, 0.6, 1), "heart": (0.7, 0.05, 0.05, 1), "liver": (0.45, 0.1, 0.05, 1)}
fit_lines = open(os.path.join(CONTENT, f"fit_{KEY}.txt")).read().splitlines()
for line in fit_lines[1:]:
    f = line.split()
    name = f[0]
    if name not in cls:
        continue
    t = np.array([float(x) for x in f[1:4]])
    R = qmat([float(x) for x in f[4:8]])
    S = np.array([float(x) for x in f[8:11]])
    bt, bR = bones[cls[name][1]]
    v, tri = read_bin(os.path.join(FINAL, name + ".bin"))
    w = bt + (bR @ (t + (R @ (v * S).T).T).T).T
    add(name, w, tri, COL.get(cls[name][0], (0.8, 0.5, 0.4, 1)))
sv, st = read_bin(SKIN)
skin = add("skin", sv, st, (0.3, 0.6, 1, 1))

sc = bpy.context.scene
sc.render.engine = "BLENDER_WORKBENCH"
sc.display.shading.color_type = "OBJECT"
sc.display.shading.light = "STUDIO"
sc.display.shading.show_xray = True
sc.display.shading.xray_alpha = 0.55
sc.display.shading.show_object_outline = True
sc.render.resolution_x, sc.render.resolution_y = 900, 1600
cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
sc.collection.objects.link(cam)
cam.data.type = "ORTHO"
cam.data.ortho_scale = 2.0
sc.camera = cam
top = max(b[0][2] for b in bones.values()) / 100.0
for tag, loc, rot in (("front", (0, -4, top * 0.5), (math.radians(90), 0, 0)), ("side", (4, 0, top * 0.5), (math.radians(90), 0, math.radians(90))),
                      ("chest", (0, -4, top * 0.68), (math.radians(90), 0, 0)), ("chestside", (4, 0, top * 0.68), (math.radians(90), 0, math.radians(90)))):
    cam.location = loc
    cam.rotation_euler = rot
    cam.data.ortho_scale = 0.8 if tag.startswith("chest") else top * 1.15
    sc.render.filepath = f"{OUT}_{tag}.png"
    bpy.ops.render.render(write_still=True)
print("PREVIEW done", OUT)
