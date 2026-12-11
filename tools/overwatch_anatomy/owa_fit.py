"""
OVERWATCH anatomy, step 3 (any Python 3 with numpy - Blender's bundled one works): fit the extracted atlas parts to each
body's bind pose and write what the game reads.

  python -I owa_fit.py <extract out dir> <skel dir> <content dir>

The atlas stands in the anatomical position (arms straight down, palms forward); the game's bodies stand in an A-pose. Each
part rides one bone rigidly (bones are rigid; the torso organs sit on the spine bone level with them), so the fit is a
transform per part per body, relative to its bone:
  - trunk, neck and head: one similarity for the whole body (scaled by hip-to-skull-base height, the width by shoulder and
    hip span), so the ribcage, the organs and the spine keep their relationships;
  - each limb segment: the trunk map, then a swing-and-twist that lays the atlas bone along the body's own bone (two axes:
    the bone's line and a second reference - forward for the leg and upper arm, up for the foot, the palm's knuckle line
    for the forearm and hand) and stretches it to the body's bone length.
Long structures that run past several spine bones (cord, aorta, cava, oesophagus, trachea, colon, carotids, jugulars) are
cut where the body's spine bones hand over, so each piece rides the bone it lies against.

Writes <content>/anatomy.txt (name|label|class|bone), <content>/fit_<body>.txt (mesh path, then one line per part:
name tx ty tz qx qy qz qw sx sy sz, relative to its bone in UE cm / quaternion) and <extract>/final/<name>.bin.
"""
import json
import os
import struct
import sys

import numpy as np

EXT, SKEL, CONTENT = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(os.path.join(EXT, "final"), exist_ok=True)
os.makedirs(CONTENT, exist_ok=True)

CHAIN = ["pelvis", "spine_01", "spine_02", "spine_03", "spine_04", "spine_05", "neck_01", "neck_02", "head"]


def qmat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def matq(m):
    t = np.trace(m)
    if t > 0:
        s = np.sqrt(t + 1.0) * 2
        w, x, y, z = 0.25 * s, (m[2, 1] - m[1, 2]) / s, (m[0, 2] - m[2, 0]) / s, (m[1, 0] - m[0, 1]) / s
    elif m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        s = np.sqrt(1.0 + m[0, 0] - m[1, 1] - m[2, 2]) * 2
        w, x, y, z = (m[2, 1] - m[1, 2]) / s, 0.25 * s, (m[0, 1] + m[1, 0]) / s, (m[0, 2] + m[2, 0]) / s
    elif m[1, 1] > m[2, 2]:
        s = np.sqrt(1.0 + m[1, 1] - m[0, 0] - m[2, 2]) * 2
        w, x, y, z = (m[0, 2] - m[2, 0]) / s, (m[0, 1] + m[1, 0]) / s, 0.25 * s, (m[1, 2] + m[2, 1]) / s
    else:
        s = np.sqrt(1.0 + m[2, 2] - m[0, 0] - m[1, 1]) * 2
        w, x, y, z = (m[1, 0] - m[0, 1]) / s, (m[0, 2] + m[2, 0]) / s, (m[1, 2] + m[2, 1]) / s, 0.25 * s
    q = np.array([x, y, z, w])
    return q / np.linalg.norm(q)


def basis(primary, secondary):
    e1 = primary / np.linalg.norm(primary)
    e2 = secondary - e1 * np.dot(secondary, e1)
    e2 /= np.linalg.norm(e2)
    return np.c_[e1, e2, np.cross(e1, e2)]


def read_bin(path):
    with open(path, "rb") as f:
        assert f.read(4) == b"OWA1"
        nv, nt = struct.unpack("<II", f.read(8))
        v = np.frombuffer(f.read(nv * 12), np.float32).reshape(-1, 3).astype(np.float64)
        t = np.frombuffer(f.read(nt * 12), np.uint32).reshape(-1, 3)
    return v, t


def write_bin(path, v, t):
    with open(path, "wb") as f:
        f.write(b"OWA1")
        f.write(struct.pack("<II", len(v), len(t)))
        f.write(v.astype(np.float32).tobytes())
        f.write(t.astype(np.uint32).tobytes())


LM = {k: np.array(v) for k, v in json.load(open(os.path.join(EXT, "landmarks.json"))).items()}
MAN = json.load(open(os.path.join(EXT, "manifest.json")))
RIBS = []
for _m in MAN:
    if _m["name"].startswith(("Rib", "Sternum")):
        _v, _t = read_bin(os.path.join(EXT, "parts", _m["name"] + ".bin"))
        RIBS.append(_v + np.array(_m["pivot"]))
RIBS = np.concatenate(RIBS)
_m = [m for m in MAN if m["name"] == "Skull"][0]
SKULL = read_bin(os.path.join(EXT, "parts", "Skull.bin"))[0] + np.array(_m["pivot"])
_rng = np.random.default_rng(7)
TRUNK, HEAD = [], []
for _m in MAN:
    _v = read_bin(os.path.join(EXT, "parts", _m["name"] + ".bin"))[0] + np.array(_m["pivot"])
    _v = _v[_rng.choice(len(_v), min(len(_v), 300), replace=False)]
    if _m["ride"] == "head":
        HEAD.append(_v)
    elif _m["ride"] in ("auto", "split", "pelvis", "spine_04", "spine_05") and not _m["name"].startswith(("Carotid", "Jugular", "SpinalCord")):
        TRUNK.append(_v)
TRUNK, HEAD = np.concatenate(TRUNK), np.concatenate(HEAD)
TRUNK = TRUNK[TRUNK[:, 2] > (LM["hip_l"][2] + 4)]
BODIES = {}
for fn in sorted(os.listdir(SKEL)):
    if fn.endswith("_bind.json"):
        d = json.load(open(os.path.join(SKEL, fn)))
        BODIES[fn[:-10]] = (d["mesh"], {k: (np.array(b["t"]), qmat(b["q"]), np.array(b["q"])) for k, b in d["bones"].items()})


class Fit:
    """One body's map from atlas space (UE axes, the atlas's placement) to that body's bind pose."""

    def __init__(self, bones, skin=None):
        self.b = bones
        T = lambda n: bones[n][0]
        hz = (LM["hip_l"] + LM["hip_r"]) / 2
        ht = (T("thigh_l") + T("thigh_r")) / 2
        s = (T("head")[2] - ht[2]) / (LM["atlas"][2] - hz[2])
        shoulder = np.linalg.norm(T("upperarm_l") - T("upperarm_r")) / (np.linalg.norm(LM["shoulder_l"] - LM["shoulder_r"]) * s)
        hips = np.linalg.norm(T("thigh_l") - T("thigh_r")) / (np.linalg.norm(LM["hip_l"] - LM["hip_r"]) * s)
        rx = float(np.clip((shoulder + hips) / 2, 0.85, 1.2))
        ry = (1 + rx) / 2
        dy = 0.0
        kh = 1.0
        self.how = "bones"
        self.s = s
        self.S = np.array([s * rx, s * ry, s])
        self.hz, self.ht = hz, ht
        self.head_off = np.zeros(3)
        if skin is not None:
            rx, ry, dy, kh = self.fit_to_skin(skin, T, s, rx, ry)
        self.S = np.array([s * rx, s * ry, s])
        self.dy = dy
        self.kh = kh
        self.limb = {}
        fwd, up = np.array([0, 1.0, 0]), np.array([0, 0, 1.0])
        for sd in ("l", "r"):
            pal_z = LM[f"pinkymc_{sd}"] - LM[f"idxmc_{sd}"]
            pal_t = T(f"pinky_metacarpal_{sd}") - T(f"index_metacarpal_{sd}")
            specs = [
                (f"thigh_{sd}", f"hip_{sd}", f"knee_{sd}", f"calf_{sd}", fwd, fwd),
                (f"calf_{sd}", f"knee_{sd}", f"ankle_{sd}", f"foot_{sd}", fwd, fwd),
                (f"foot_{sd}", f"ankle_{sd}", f"ball_{sd}", f"ball_{sd}", up, up),
                (f"clavicle_{sd}", f"clavmed_{sd}", f"shoulder_{sd}", f"upperarm_{sd}", fwd, fwd),
                (f"upperarm_{sd}", f"shoulder_{sd}", f"elbow_{sd}", f"lowerarm_{sd}", fwd, fwd),
                (f"lowerarm_{sd}", f"elbow_{sd}", f"wrist_{sd}", f"hand_{sd}", pal_z, pal_t),
                (f"hand_{sd}", f"wrist_{sd}", f"knuckle_{sd}", f"middle_01_{sd}", pal_z, pal_t),
            ]
            for bone, ja, jb, child, sec_z, sec_t in specs:
                dt = T(child) - T(bone)
                dz = LM[jb] - LM[ja]
                R = basis(dt, sec_t) @ basis(dz, sec_z).T
                # limbs scale uniformly (s, then stretched to the rig's bone); foot and hand: the joints read off the bones are not
                # where the rig puts its joints, so no stretch
                k = 1.0 if bone.startswith(("foot_", "hand_")) else float(np.clip(np.linalg.norm(dt) / (s * np.linalg.norm(dz)), 0.85, 1.15))
                self.limb[bone] = (R, k, LM[ja])
        self.atlas_g = self.G(LM["atlas"])

    def fit_to_skin(self, skin, T, s, rx0, ry0):
        """Grid search: the trunk's width, depth and front-back shift, then the head's scale and offset, that keep the most of
        the atlas inside this body's skin (1.5 cm margin, slab by slab), preferring the largest fit that stays inside."""
        def slabs(pts, lim):
            out = {}
            sel = pts[np.abs(pts[:, 0]) < lim]
            for zb in np.unique(np.floor(sel[:, 2] / 2.0)):
                q = sel[np.floor(sel[:, 2] / 2.0) == zb]
                if len(q) >= 12:
                    out[int(zb)] = (q[:, 0].min(), q[:, 0].max(), q[:, 1].min(), q[:, 1].max())
            return out

        def viol(P, sl, m=1.5, missing=0.0):
            zb = np.floor(P[:, 2] / 2.0).astype(int)
            tot, n = 0.0, 0
            for b in np.unique(zb):
                if b not in sl:   # past the skin's top or bottom: the head pays for it, the trunk's ends are the neck and pelvis
                    k = int((zb == b).sum())
                    tot += missing * k
                    n += k if missing > 0 else 0
                    continue
                x0, x1, y0, y1 = sl[b]
                q = P[zb == b]
                d = np.maximum.reduce([x0 + m - q[:, 0], q[:, 0] - (x1 - m), y0 + m - q[:, 1], q[:, 1] - (y1 - m), np.zeros(len(q))])
                tot += d.sum()
                n += len(q)
            return tot / max(n, 1)

        lim = np.linalg.norm(T("upperarm_l") - T("upperarm_r")) / 2 * 0.8
        trunk_sl = slabs(skin[(skin[:, 2] > self.ht[2] + 5) & (skin[:, 2] < T("neck_01")[2])], lim)
        want = (T("neck_01")[2] - self.ht[2] - 5) / 2.0
        if len(trunk_sl) < 0.7 * want:   # the dump has no trunk to fit against (GUY's: torso sections missing) - keep the bones' fit
            self.how = f"bones (skin covers {len(trunk_sl)}/{want:.0f} trunk slabs)"
            return float(rx0), float(ry0), 0.0, 1.0
        best = None
        for rx in np.arange(0.7, 1.31, 0.05):
            for ry in np.arange(0.7, 1.31, 0.05):
                for dy in np.arange(-10, 10.1, 1.0):
                    P = self.ht + np.array([s * rx, s * ry, s]) * (TRUNK - self.hz) + np.array([0, dy, 0])
                    v = viol(P, trunk_sl)
                    key = (v > 0.05, v if v > 0.05 else -rx * ry)
                    if best is None or key < best[0]:
                        best = (key, rx, ry, dy, v)
        _, rx, ry, dy, v = best
        # centre it front-to-back: the middle of the shifts that keep this size inside
        ok = [d for d in np.arange(-10, 10.1, 1.0) if viol(self.ht + np.array([s * rx, s * ry, s]) * (TRUNK - self.hz) + np.array([0, d, 0]), trunk_sl) <= max(v, 0.05) + 1e-9]
        if ok:
            dy = float((min(ok) + max(ok)) / 2)
        self.S = np.array([s * rx, s * ry, s])
        self.dy = dy
        if skin[:, 2].max() < T("head")[2] + 10:   # a MetaHuman body mesh stops at the neck: its head is the face mesh
            self.how = f"skin (trunk off {v:.2f} cm, shift {dy:+.0f}; head from bones)"
            return float(rx), float(ry), float(dy), 1.0
        head_sl = slabs(skin[skin[:, 2] > T("neck_02")[2]], 20.0)
        ag = self.G(LM["atlas"])
        hb = None
        for kh in np.arange(0.7, 1.26, 0.05):
            for hy in np.arange(-5, 5.1, 1.0):
                for hzz in np.arange(-5, 3.1, 1.0):
                    P = ag + kh * s * (HEAD - LM["atlas"]) + np.array([0, hy, hzz])
                    hv = viol(P, head_sl, 0.8, 3.0)
                    key = (hv > 0.03, hv if hv > 0.03 else -kh)
                    if hb is None or key < hb[0]:
                        hb = (key, kh, hy, hzz, hv)
        _, kh, hy, hzz, hv = hb
        self.head_off = np.array([0, hy, hzz])
        self.how = f"skin (trunk off {v:.2f} cm, shift {dy:+.0f}; head x{kh:.2f} off {hv:.2f} cm at {hy:+.0f},{hzz:+.0f})"
        return float(rx), float(ry), float(dy), float(kh)

    def G(self, p):
        return self.ht + self.S * (p - self.hz) + np.array([0.0, getattr(self, "dy", 0.0), 0.0])

    def world(self, ride, pivot, name=""):
        """(T, R, S) of a part's mesh (verts relative to its pivot) in this body's bind pose."""
        if ride in self.limb and not name.startswith(("Scapula", "Clavicle")):   # the shoulder girdle sits on the trunk's map
            R, k, ja = self.limb[ride]
            t = self.b[ride][0] + k * self.s * R @ (pivot - ja)
            return t, R, np.full(3, k * self.s)
        if ride == "head":
            ks = self.kh * self.s
            return self.atlas_g + ks * (pivot - LM["atlas"]) + self.head_off, np.eye(3), np.full(3, ks)
        return self.G(pivot), np.eye(3), self.S.copy()

    def rel(self, ride, pivot, name=""):
        t, R, S = self.world(ride, pivot, name)
        bt, bR, _ = self.b[ride]
        return bR.T @ (t - bt), matq(bR.T @ R), S


def seg_dist(p, a, b):
    ab = b - a
    u = np.clip(((p - a) @ ab) / max(ab @ ab, 1e-9), 0, 1)
    return np.linalg.norm(p - (a + np.outer(u, ab)), axis=1)


# The cuts and the auto rides use one body's spine (the MetaHuman's when it is there) mapped back into atlas space, so every
# body gets the same pieces.
canon_key = "guy" if "guy" in BODIES else sorted(BODIES)[0]   # the cuts stay on GUY's bones (never the borrowed full body)
canon = Fit(BODIES[canon_key][1])
cb = canon.b
pts = [cb[n][0] for n in CHAIN] + [cb["head"][0] + np.array([0, 0, 18.0])]
chain_za = [canon.hz + (p - canon.ht) / canon.S for p in pts]


def nearest_seg(P):
    D = np.stack([seg_dist(P, chain_za[i], chain_za[i + 1]) for i in range(len(CHAIN))], axis=1)
    return D.argmin(axis=1)


final = []
for m in MAN:
    v, t = read_bin(os.path.join(EXT, "parts", m["name"] + ".bin"))
    pivot = np.array(m["pivot"])
    P = v + pivot
    if m["ride"] == "auto":
        idx = np.bincount(nearest_seg(P), minlength=len(CHAIN)).argmax()
        ride = CHAIN[idx]
        write_bin(os.path.join(EXT, "final", m["name"] + ".bin"), v, t)
        final.append(dict(m, ride=ride))
    elif m["ride"] == "split":
        lab = nearest_seg(P[t].mean(axis=1))
        for i in np.unique(lab):
            sel = t[lab == i]
            if len(sel) < 24:   # a sliver at a cut goes with its neighbour
                continue
            used, inv = np.unique(sel.ravel(), return_inverse=True)
            sv = P[used]
            sp = sv.mean(axis=0)
            name = f"{m['name']}__{CHAIN[i]}"
            write_bin(os.path.join(EXT, "final", name + ".bin"), sv - sp, inv.reshape(-1, 3))
            final.append(dict(m, name=name, ride=CHAIN[i], pivot=sp.tolist(), tris=int(len(sel))))
    else:
        write_bin(os.path.join(EXT, "final", m["name"] + ".bin"), v, t)
        final.append(dict(m))

with open(os.path.join(CONTENT, "anatomy.txt"), "w", newline="\n") as f:
    f.write("# OVERWATCH anatomy parts (generated by tools/overwatch_anatomy/owa_fit.py): name|label|class|bone\n")
    f.write("# Z-Anatomy (CC BY-SA 4.0), from BodyParts3D (CC BY-SA 2.1 JP) - see Content/Overwatch/CREDITS.txt\n")
    for m in final:
        f.write(f"{m['name']}|{m['label']}|{m['cls']}|{m['ride']}\n")
def borrowed_skin(src_bones, dst_bones, skin):
    """A full MetaHuman body's skin carried onto another MetaHuman's bind pose, each vertex rigidly with its nearest bone segment
    (what leader-posing that mesh on this body does): GUY's own body mesh is culled under his outfit."""
    names = CHAIN + [f"{b}_{s}" for s in ("l", "r") for b in ("clavicle", "upperarm", "lowerarm", "hand", "thigh", "calf", "foot")]
    child = {n: CHAIN[i + 1] for i, n in enumerate(CHAIN[:-1])}
    child["head"] = None
    for s in ("l", "r"):
        child.update({f"clavicle_{s}": f"upperarm_{s}", f"upperarm_{s}": f"lowerarm_{s}", f"lowerarm_{s}": f"hand_{s}", f"hand_{s}": f"middle_01_{s}",
                      f"thigh_{s}": f"calf_{s}", f"calf_{s}": f"foot_{s}", f"foot_{s}": f"ball_{s}"})
    names = [n for n in names if n in src_bones and n in dst_bones]
    D = []
    for n in names:
        a = src_bones[n][0]
        b = src_bones[child[n]][0] if child.get(n) in src_bones else a + np.array([0, 0, 15.0])
        D.append(seg_dist(skin, a, b))
    near = np.stack(D, axis=1).argmin(axis=1)
    out = np.empty_like(skin)
    for i, n in enumerate(names):
        sel = near == i
        st, sR, _ = src_bones[n]
        dt, dR, _ = dst_bones[n]
        out[sel] = (dR @ sR.T @ (skin[sel] - st).T).T + dt
    return out


for key, (mesh, bones) in BODIES.items():
    if key == "tall":
        continue
    sp = os.path.join(SKEL, f"{key}_skin.bin")
    skin = read_bin(sp)[0] if os.path.exists(sp) else None
    if key == "guy" and "tall" in BODIES and os.path.exists(os.path.join(SKEL, "tall_skin.bin")):
        skin = borrowed_skin(BODIES["tall"][1], bones, read_bin(os.path.join(SKEL, "tall_skin.bin"))[0])
        write_bin(os.path.join(SKEL, "guy_shell_skin.bin"), skin, read_bin(os.path.join(SKEL, "tall_skin.bin"))[1])
    fit = Fit(bones, skin)
    with open(os.path.join(CONTENT, f"fit_{key}.txt"), "w", newline="\n") as f:
        f.write(f"mesh {mesh}\n")
        for m in final:
            t, q, s = fit.rel(m["ride"], np.array(m["pivot"]), m["name"])
            f.write(f"{m['name']} {t[0]:.4f} {t[1]:.4f} {t[2]:.4f} {q[0]:.6f} {q[1]:.6f} {q[2]:.6f} {q[3]:.6f} {s[0]:.5f} {s[1]:.5f} {s[2]:.5f}\n")
    print(f"fit {key}: scale {fit.S.round(4).tolist()} from {fit.how}  limbs " + " ".join(f"{b}:{v[1]:.2f}" for b, v in fit.limb.items() if b.endswith("_l")))
print(f"{len(final)} parts after cuts, {sum(m['tris'] for m in final)} tris")
