"""
OVERWATCH anatomy, step 2 (Blender 4.2, headless): pull the structures the wound model needs out of the Z-Anatomy atlas
(CC BY-SA 4.0, derived from BodyParts3D, CC BY-SA 2.1 JP), clean them up and write them as raw triangle soups plus the
anatomical landmarks the fit step needs.

  blender -b --factory-startup <Z-Anatomy Startup.blend> --python za_extract.py -- <out dir>

Never opened with -y: the atlas's own scripts do not run. Z-Anatomy's inner ear (CC BY-NC-SA) and Lissie Cowley's kidney
(CC BY-NC) are not taken: nothing below reaches the inner ear, and the kidneys are the BodyParts3D Kidney.l / Kidney.r scans.

Output (all positions in UE axes: cm, +X = the body's left, +Y = its front, +Z = up, the atlas's own placement):
  parts/<name>.bin   'OWA1', u32 verts, u32 tris, f32 xyz * verts, u32 * 3 * tris
  manifest.json      [{name, label, cls, ride, pivot, verts, tris, sources}]
  landmarks.json     joint centres and axes read off the bones
"""
import bmesh
import bpy
import json
import math
import os
import re
import struct
import sys

import numpy as np

argv = sys.argv[sys.argv.index("--") + 1:]
OUT = argv[0]
ONLY = set(argv[1].split(",")) if len(argv) > 1 and argv[1] else None
os.makedirs(os.path.join(OUT, "parts"), exist_ok=True)

MARKER = re.compile(r"\.(o|e|i|j|t|s|g)\d*[lr]?$")   # Z-Anatomy's label, insertion and group helper objects
NUM = ["first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth", "ninth", "tenth", "eleventh", "twelfth"]
RIB = ["First", "Second", "Third", "Fourth", "Fifth", "Sixth", "Seventh", "Eighth", "Ninth", "Tenth", "Eleventh", "Twelfth"]


def P(name, label, cls, ride, src=(), colls=(), side=None, voxel=0.0, tris=2000, exclude=()):
    return dict(name=name, label=label, cls=cls, ride=ride, src=list(src), colls=list(colls), side=side, voxel=voxel, tris=tris, exclude=list(exclude))


def pair(name, label, cls, ride, src=(), colls=(), voxel=0.0, tris=2000, exclude=()):
    out = []
    for s, S, w in (("l", "L", "left"), ("r", "R", "right")):
        out.append(P(name.format(s=s.upper()), label.format(side=w, S=S), cls, ride.format(s=s), [x.format(s=s) for x in src],
                     colls, s, voxel, tris, exclude))
    return out


FING = ["first", "second", "third", "fourth", "fifth"]
HAND = [f"{b} bone.{{s}}" for b in ("Scaphoid", "Lunate", "Triquetrum", "Pisiform", "Trapezium", "Trapezoid", "Capitate", "Hamate")]
HAND += [f"{n.capitalize()} metacarpal bone.{{s}}" for n in FING]
HAND += [f"{p} phalanx of {n} finger of hand.{{s}}" for p in ("Proximal", "Middle", "Distal") for n in FING if not (p == "Middle" and n == "first")]
FOOT = [f"{b}.{{s}}" for b in ("Talus", "Calcaneus", "Navicular bone", "Cuboid bone", "Medial cuneiform bone", "Intermediate cuneiform bone", "Lateral cuneiform bone")]
FOOT += [f"{n.capitalize()} metatarsal bone.{{s}}" for n in FING]
FOOT += [f"{p} phalanx of {n} finger of foot.{{s}}" for p in ("Proximal", "Middle", "Distal") for n in FING if not (p == "Middle" and n == "first")]

PARTS = []
# ---- head
PARTS.append(P("Skull", "skull", "bone", "head", colls=["Bones of cranium"], tris=16000,
               exclude=["Mandible", "Hyoid bone", "Malleus", "Incus", "Stapes"]))
PARTS.append(P("Mandible", "mandible", "bone", "head", src=["Mandible"], tris=5000))
PARTS.append(P("Brain", "brain", "brain", "head", colls=["Brain"], voxel=0.004, tris=16000))
# ---- spine
for i in range(1, 8):
    nm = {1: "Atlas (C1)", 2: "Axis (C2)"}.get(i, f"Vertebra C{i}")
    PARTS.append(P(f"Vert_C{i}", f"C{i} vertebra", "bone", "auto", src=[nm], tris=1000))
for i in range(1, 13):
    PARTS.append(P(f"Vert_T{i}", f"T{i} vertebra", "bone", "auto", src=[f"Vertebra T{i}"], tris=1000))
for i in range(1, 6):
    PARTS.append(P(f"Vert_L{i}", f"L{i} vertebra", "bone", "auto", src=[f"Vertebra L{i}"], tris=1100))
PARTS.append(P("Sacrum", "sacrum", "bone", "pelvis", src=["Sacrum", "Coccyx"], tris=4000))
PARTS.append(P("SpinalCord", "spinal cord", "cord", "split", src=["White matter of spinal cord", "Anterior horn of spinal cord", "Posterior horn of spinal cord"], voxel=0.0025, tris=4000))
# ---- thorax
for i in range(12):
    PARTS += pair(f"Rib{i + 1:02d}_{{s}}", f"{{side}} {NUM[i]} rib", "bone", "auto", src=[f"{RIB[i]} rib.{{s}}"], tris=1400)
PARTS += pair("CostalCart_{s}", "{side} costal cartilages", "cartilage", "spine_04",
              src=[f"Costal cartilage of {n} rib.{{s}}" for n in NUM[:10]], tris=3000)
PARTS.append(P("Sternum", "sternum", "bone", "auto", src=["Manubrium of sternum", "Body of sternum", "Xiphoid process"], tris=3000))
# ---- shoulder girdle and arms
PARTS += pair("Clavicle_{s}", "{side} clavicle", "bone", "clavicle_{s}", src=["Clavicle.{s}"], tris=1500)
PARTS += pair("Scapula_{s}", "{side} scapula", "bone", "clavicle_{s}", src=["Scapula.{s}"], tris=4000)
PARTS += pair("Humerus_{s}", "{side} humerus", "bone", "upperarm_{s}", src=["Humerus.{s}"], tris=3500)
PARTS += pair("Radius_{s}", "{side} radius", "bone", "lowerarm_{s}", src=["Radius.{s}"], tris=1500)
PARTS += pair("Ulna_{s}", "{side} ulna", "bone", "lowerarm_{s}", src=["Ulna.{s}"], tris=1500)
PARTS += pair("Hand_{s}", "{side} hand bones", "bone", "hand_{s}", src=HAND, tris=5000)
# ---- pelvis and legs
PARTS += pair("HipBone_{s}", "{side} hip bone", "bone", "pelvis", src=["Hip bone.{s}"], tris=4000)
PARTS += pair("Femur_{s}", "{side} femur", "bone", "thigh_{s}", src=["Femur.{s}"], tris=3800)
PARTS += pair("Patella_{s}", "{side} patella", "bone", "calf_{s}", src=["Patella.{s}"], tris=300)
PARTS += pair("Tibia_{s}", "{side} tibia", "bone", "calf_{s}", src=["Tibia.{s}"], tris=2200)
PARTS += pair("Fibula_{s}", "{side} fibula", "bone", "calf_{s}", src=["Fibula.{s}"], tris=1200)
PARTS += pair("Foot_{s}", "{side} foot bones", "bone", "foot_{s}", src=FOOT, tris=5000)
# ---- organs
PARTS.append(P("Heart", "heart", "heart", "auto", src=["Left atrium", "Left ventricle", "Right atrium", "Right ventricle"], voxel=0.003, tris=8000))
PARTS.append(P("Lung_L", "left lung", "lung", "auto", src=["Superior lobe of left lung", "Inferior lobe of left lung"], voxel=0.004, tris=6000))
PARTS.append(P("Lung_R", "right lung", "lung", "auto", src=["Superior lobe of right lung", "Middle lobe of right lung", "Inferior lobe of right lung"], voxel=0.004, tris=6000))
PARTS.append(P("Trachea", "trachea", "airway", "split", src=["Trachea", "Left main bronchus", "Right main bronchus"], voxel=0.002, tris=3000))
PARTS.append(P("Oesophagus", "oesophagus", "gut", "split", src=["Oesophagus"], tris=2000))
PARTS.append(P("Diaphragm", "diaphragm", "muscle", "auto", src=["Diaphragm"], tris=5000))
PARTS.append(P("Liver", "liver", "liver", "auto", src=["Liver"], tris=6000))
PARTS.append(P("Stomach", "stomach", "gut", "auto", src=["Stomach"], tris=3000))
PARTS.append(P("Spleen", "spleen", "spleen", "auto", src=["Spleen"], tris=2000))
PARTS.append(P("Pancreas", "pancreas", "pancreas", "auto", src=["Pancreas"], tris=2500))
PARTS += pair("Kidney_{s}", "{side} kidney", "kidney", "auto", src=["Kidney.{s}"], tris=2500)
PARTS.append(P("SmallBowel", "small bowel", "bowel", "auto", src=["Duodenum", "Jejunum"], voxel=0.004, tris=8000))
PARTS.append(P("LargeBowel", "large bowel", "bowel", "split", src=["Ascending colon", "Transverse colon", "Descending colon", "Sigmoid colon"], voxel=0.004, tris=6000))
PARTS.append(P("Bladder", "bladder", "bladder", "pelvis", src=["Urinary bladder"], tris=1500))
# ---- vessels
PARTS.append(P("Aorta", "aorta", "artery", "split", colls=["Aortic arch", "Descending aorta"], src=["Thoracic aorta", "Abdominal aorta"],
               tris=4000, exclude=["Brachiocephalic trunk"]))
PARTS.append(P("VenaCava", "vena cava", "vein", "split", src=["Superior vena cava", "Inferior vena cava (thoracic part)", "Inferior vena cava (abdominal part)"], tris=3000))
PARTS.append(P("CarotidA_R", "right carotid artery", "artery", "split", src=["Right common carotid artery", "Internal carotid artery.r", "External carotid artery.r"], tris=1500))
PARTS.append(P("CarotidA_L", "left carotid artery", "artery", "split", src=["Left common carotid artery", "Internal carotid artery.l", "External carotid artery.l"], tris=1500))
PARTS += pair("JugularV_{s}", "{side} internal jugular vein", "vein", "split", src=["Internal jugular vein.{s}"], tris=1200)
PARTS.append(P("SubclavianA_L", "left subclavian artery", "artery", "spine_05", src=["Left subclavian artery"], tris=800))
PARTS.append(P("SubclavianA_R", "right subclavian artery", "artery", "spine_05", src=["Right subclavian artery"], tris=800))
PARTS.append(P("SubclavianV_L", "left subclavian vein", "vein", "spine_05", src=["Left subclavian vein"], tris=800))
PARTS.append(P("SubclavianV_R", "right subclavian vein", "vein", "spine_05", src=["Right subclavian vein"], tris=800))
PARTS += pair("IliacA_{s}", "{side} iliac artery", "artery", "pelvis", src=["Common iliac artery.{s}", "External iliac artery.{s}"], tris=1000)
PARTS += pair("FemoralA_{s}", "{side} femoral artery", "artery", "thigh_{s}", src=["Femoral artery.{s}", "Deep femoral artery.{s}"], tris=1200)
PARTS += pair("FemoralV_{s}", "{side} femoral vein", "vein", "thigh_{s}", src=["Femoral vein.{s}"], tris=1000)

# ------------------------------------------------------------------------------------------------------------------ gather

dg = bpy.context.evaluated_depsgraph_get()


def coll_objects(cname, acc, seen):
    c = bpy.data.collections.get(cname)
    if not c or cname in seen:
        return
    seen.add(cname)
    for o in c.objects:
        acc.add(o.name)
    for k in c.children:
        coll_objects(k.name, acc, seen)


def side_ok(name, side):
    if side is None:
        return True
    return name.endswith(f".{side}")


def gather(spec):
    names = []
    for n in spec["src"]:
        if n in bpy.data.objects:
            names.append(n)
        else:
            print(f"OWA missing source '{n}' for {spec['name']}")
    acc = set()
    for c in spec["colls"]:
        coll_objects(c, acc, set())
    for n in sorted(acc):
        if MARKER.search(n) or n in names:
            continue
        if any(n.startswith(e) for e in spec["exclude"]):
            continue
        if spec["side"] and not side_ok(n, spec["side"]):
            continue
        names.append(n)
    return names


def world_tris(objname):
    """Evaluated (modifiers, curve bevels) triangles of one object, in Blender world metres."""
    o = bpy.data.objects[objname]
    if o.type not in ("MESH", "CURVE"):
        return None, None
    ev = o.evaluated_get(dg)
    try:
        me = ev.to_mesh()
    except RuntimeError:
        return None, None
    if me is None or len(me.polygons) == 0:
        ev.to_mesh_clear()
        return None, None
    me.calc_loop_triangles()
    mw = np.array(ev.matrix_world)
    co = np.empty(len(me.vertices) * 3, np.float32)
    me.vertices.foreach_get("co", co)
    co = co.reshape(-1, 3)
    co = (np.c_[co, np.ones(len(co))] @ mw.T)[:, :3]
    tri = np.empty(len(me.loop_triangles) * 3, np.int32)
    me.loop_triangles.foreach_get("vertices", tri)
    ev.to_mesh_clear()
    return co, tri.reshape(-1, 3)


def build_object(name, chunks):
    vs, ts, off = [], [], 0
    for co, tri in chunks:
        vs.append(co)
        ts.append(tri + off)
        off += len(co)
    V = np.concatenate(vs)
    T = np.concatenate(ts)
    me = bpy.data.meshes.new(name)
    me.vertices.add(len(V))
    me.vertices.foreach_set("co", V.astype(np.float32).ravel())
    me.loops.add(len(T) * 3)
    me.loops.foreach_set("vertex_index", T.astype(np.int32).ravel())
    me.polygons.add(len(T))
    me.polygons.foreach_set("loop_start", np.arange(0, len(T) * 3, 3, dtype=np.int32))
    me.polygons.foreach_set("loop_total", np.full(len(T), 3, np.int32))
    me.update(calc_edges=True)
    me.validate()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def apply_mod(ob, kind, **kw):
    m = ob.modifiers.new("m", kind)
    for k, v in kw.items():
        setattr(m, k, v)
    ev = ob.evaluated_get(bpy.context.evaluated_depsgraph_get())
    me = bpy.data.meshes.new_from_object(ev)
    ob.modifiers.clear()
    old = ob.data
    ob.data = me
    bpy.data.meshes.remove(old)


def clean(ob, spec):
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.00005)
    bm.to_mesh(ob.data)
    bm.free()
    if spec["voxel"] > 0:
        apply_mod(ob, "REMESH", mode="VOXEL", voxel_size=spec["voxel"], adaptivity=0.0)
        apply_mod(ob, "SMOOTH", factor=0.5, iterations=2)
    n = len(ob.data.polygons)
    tris = sum(len(p.vertices) - 2 for p in ob.data.polygons)
    if tris > spec["tris"]:
        apply_mod(ob, "DECIMATE", decimate_type="COLLAPSE", ratio=max(spec["tris"] / tris, 0.01), use_collapse_triangulate=True)
    apply_mod(ob, "TRIANGULATE")


def mesh_arrays(ob):
    me = ob.data
    me.calc_loop_triangles()
    co = np.empty(len(me.vertices) * 3, np.float32)
    me.vertices.foreach_get("co", co)
    tri = np.empty(len(me.loop_triangles) * 3, np.int32)
    me.loop_triangles.foreach_get("vertices", tri)
    return co.reshape(-1, 3).astype(np.float64), tri.reshape(-1, 3)


def to_ue(co):
    """Blender metres (Z-Anatomy: +X left, -Y front, +Z up) -> UE cm with +X left, +Y front, +Z up."""
    return np.c_[co[:, 0] * 100.0, -co[:, 1] * 100.0, co[:, 2] * 100.0]


manifest = []
for spec in PARTS:
    if ONLY and spec["name"] not in ONLY:
        continue
    srcs = gather(spec)
    chunks = []
    for n in srcs:
        co, tri = world_tris(n)
        if co is not None:
            chunks.append((co, tri))
    if not chunks:
        print(f"OWA EMPTY {spec['name']} (sources {srcs})")
        continue
    ob = build_object(spec["name"], chunks)
    clean(ob, spec)
    co, tri = mesh_arrays(ob)
    bpy.data.objects.remove(ob)
    ue = to_ue(co)
    pivot = ue.mean(axis=0)
    rel = (ue - pivot).astype(np.float32)
    with open(os.path.join(OUT, "parts", spec["name"] + ".bin"), "wb") as f:
        f.write(b"OWA1")
        f.write(struct.pack("<II", len(rel), len(tri)))
        f.write(rel.tobytes())
        f.write(tri.astype(np.uint32).tobytes())
    manifest.append(dict(name=spec["name"], label=spec["label"], cls=spec["cls"], ride=spec["ride"], pivot=pivot.tolist(),
                         verts=int(len(rel)), tris=int(len(tri)), sources=srcs))
    print(f"OWA part {spec['name']:16s} {len(srcs):4d} sources  {len(tri):6d} tris")

# ------------------------------------------------------------------------------------------------------------------ landmarks


def obj_ue(name):
    co, tri = world_tris(name)
    return to_ue(co) if co is not None else None


def ends(v, axis, frac=0.06, top=True):
    """Centroid of the verts within frac of the extent at one end along an axis (0..2)."""
    a = v[:, axis]
    lo, hi = a.min(), a.max()
    cut = hi - (hi - lo) * frac if top else lo + (hi - lo) * frac
    sel = v[a >= cut] if top else v[a <= cut]
    return sel.mean(axis=0)


def head_ball(v, top=True, frac=0.12):
    """A long bone's joint head at one end: the end slab's verts, the half nearest the midline (the head, not the trochanter / tubercle)."""
    a = v[:, 2]
    lo, hi = a.min(), a.max()
    sel = v[a >= hi - (hi - lo) * frac] if top else v[a <= lo + (hi - lo) * frac]
    ax = np.abs(sel[:, 0])
    sel = sel[ax <= np.median(ax)]
    return sel.mean(axis=0)


L = {}
for s in ("l", "r"):
    fem = obj_ue(f"Femur.{s}")
    L[f"hip_{s}"] = head_ball(fem, True)
    L[f"knee_{s}"] = ends(fem, 2, 0.04, False)
    L[f"ankle_{s}"] = obj_ue(f"Talus.{s}").mean(axis=0)
    mts = np.concatenate([obj_ue(f"{n} metatarsal bone.{s}") for n in ("First", "Second", "Third", "Fourth", "Fifth")])
    L[f"ball_{s}"] = ends(mts, 1, 0.08, True)
    hum = obj_ue(f"Humerus.{s}")
    L[f"shoulder_{s}"] = head_ball(hum, True, 0.1)
    L[f"elbow_{s}"] = ends(hum, 2, 0.04, False)
    rad = obj_ue(f"Radius.{s}")
    uln = obj_ue(f"Ulna.{s}")
    L[f"wrist_{s}"] = ends(np.concatenate([rad, uln]), 2, 0.03, False)
    L[f"knuckle_{s}"] = ends(obj_ue(f"Third metacarpal bone.{s}"), 2, 0.12, False)
    L[f"idxmc_{s}"] = obj_ue(f"Second metacarpal bone.{s}").mean(axis=0)
    L[f"pinkymc_{s}"] = obj_ue(f"Fifth metacarpal bone.{s}").mean(axis=0)
    cl = obj_ue(f"Clavicle.{s}")
    ax = np.abs(cl[:, 0])
    L[f"clavmed_{s}"] = cl[ax <= np.percentile(ax, 6)].mean(axis=0)
L["atlas"] = obj_ue("Atlas (C1)").mean(axis=0)
L["c7"] = obj_ue("Vertebra C7").mean(axis=0)
L["t12"] = obj_ue("Vertebra T12").mean(axis=0)
L["l5"] = obj_ue("Vertebra L5").mean(axis=0)
sk = np.concatenate([obj_ue(n) for n in ("Frontal bone", "Parietal bone.l", "Parietal bone.r", "Occipital bone")])
L["skulltop"] = sk[sk[:, 2] >= sk[:, 2].max() - 0.5].mean(axis=0)
with open(os.path.join(OUT, "landmarks.json"), "w") as f:
    json.dump({k: [float(x) for x in v] for k, v in L.items()}, f, indent=1)
old = []
mp = os.path.join(OUT, "manifest.json")
if ONLY and os.path.exists(mp):
    old = [m for m in json.load(open(mp)) if m["name"] not in ONLY]
with open(mp, "w") as f:
    json.dump(old + manifest, f, indent=1)
print(f"OWA done: {len(manifest)} parts, {sum(m['tris'] for m in manifest)} tris")
