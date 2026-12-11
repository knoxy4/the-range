# Inventory of the Z-Anatomy startup.blend: collections, mesh objects, vertex/tri counts, bounds (JSON).
import bpy, json, sys
argv = sys.argv[sys.argv.index("--") + 1:]
out = argv[0]
rows = []
for o in bpy.data.objects:
    r = {"name": o.name, "type": o.type, "colls": [c.name for c in o.users_collection], "parent": o.parent.name if o.parent else None}
    if o.type == 'MESH':
        me = o.data
        r["verts"] = len(me.vertices)
        r["tris"] = sum(len(p.vertices) - 2 for p in me.polygons)
        mw = o.matrix_world
        cs = [mw @ v.co for v in me.vertices] if len(me.vertices) < 400000 else []
        if cs:
            mn = [min(c[i] for c in cs) for i in range(3)]; mx = [max(c[i] for c in cs) for i in range(3)]
            r["min"] = mn; r["max"] = mx
        r["mods"] = [m.type for m in o.modifiers]
    rows.append(r)
colls = {c.name: {"children": [k.name for k in c.children], "n": len(c.objects)} for c in bpy.data.collections}
json.dump({"objects": rows, "collections": colls, "unit": bpy.context.scene.unit_settings.scale_length}, open(out, "w"), indent=1)
print("WROTE", out, len(rows))
