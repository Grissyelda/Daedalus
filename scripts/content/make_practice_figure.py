#!/usr/bin/env python3
"""Makes the practice figure, content/editor/samples/figure.glb: a jointed wooden
mannequin 1.78 m tall that stands, walks, waves and nods, for trying the Animation
panel without having a character of your own. Everything in it is made here.
usage: make_practice_figure.py [out.glb]"""
import json, math, os, struct, sys

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..", "content", "editor", "samples", "figure.glb")

# glTF's axes: Y up, the figure facing +Z, its left at +X; meters
L = {  # bone: parent, place
    "hips": (None, (0, 0.96, 0)), "spine": ("hips", (0, 1.08, 0)), "chest": ("spine", (0, 1.24, 0)),
    "neck": ("chest", (0, 1.48, 0)), "head": ("neck", (0, 1.57, 0)),
}
for side, s in (("left", 1), ("right", -1)):
    L[side + "_arm"] = ("chest", (0.19 * s, 1.42, 0)); L[side + "_forearm"] = (side + "_arm", (0.25 * s, 1.14, -0.01)); L[side + "_hand"] = (side + "_forearm", (0.285 * s, 0.89, 0.02))
    L[side + "_thigh"] = ("hips", (0.09 * s, 0.92, 0)); L[side + "_shin"] = (side + "_thigh", (0.10 * s, 0.50, 0.01)); L[side + "_foot"] = (side + "_shin", (0.105 * s, 0.09, -0.02))
names = list(L); index = {n: i for i, n in enumerate(names)}

meshes = {"figure_wood": ([], [], [], []), "figure_joints": ([], [], [], [])}  # places, normals, bones, triangles

def surface(material, bone, rings, around=20):
    """rings: (middle, one way, the other way, normal lean along) from one end to the other"""
    places, normals, bones, tris = meshes[material]
    base = len(places)
    for middle, u, v, lean, axis in rings:
        for i in range(around + 1):
            a = 2 * math.pi * i / around; c, s = math.cos(a), math.sin(a)
            places.append(tuple(middle[k] + u[k] * c + v[k] * s for k in range(3)))
            lu = math.sqrt(sum(x * x for x in u)) or 1e-6; lv = math.sqrt(sum(x * x for x in v)) or 1e-6
            n = [u[k] / lu * c / lu + v[k] / lv * s / lv for k in range(3)]
            ln = math.sqrt(sum(x * x for x in n)) or 1.0
            n = [n[k] / ln * math.sqrt(max(0.0, 1 - lean * lean)) + axis[k] * lean for k in range(3)]
            normals.append(tuple(n)); bones.append(index[bone])
    for r in range(len(rings) - 1):
        for i in range(around):
            a = base + r * (around + 1) + i; b = a + around + 1
            tris.extend((a, a + 1, b, a + 1, b + 1, b))

def frame(axis):
    side = (1, 0, 0) if abs(axis[0]) < 0.9 else (0, 0, 1)
    v = [axis[1] * side[2] - axis[2] * side[1], axis[2] * side[0] - axis[0] * side[2], axis[0] * side[1] - axis[1] * side[0]]
    l = math.sqrt(sum(x * x for x in v)); v = [x / l for x in v]
    u = [v[1] * axis[2] - v[2] * axis[1], v[2] * axis[0] - v[0] * axis[2], v[0] * axis[1] - v[1] * axis[0]]
    return u, v

def turned(material, bone, a, b, profile):
    """wood turned on a lathe from a to b: profile is (how far along, how wide, how deep)"""
    d = [b[k] - a[k] for k in range(3)]; length = math.sqrt(sum(x * x for x in d)); axis = [x / length for x in d]
    u, v = frame(axis); rings = []
    for i, (t, wide, deep) in enumerate(profile):
        before = profile[max(0, i - 1)]; after = profile[min(len(profile) - 1, i + 1)]
        run = (after[0] - before[0]) * length or 1e-6; rise = ((after[1] + after[2]) - (before[1] + before[2])) / 2
        lean = -rise / math.sqrt(run * run + rise * rise)
        rings.append(([a[k] + d[k] * t for k in range(3)], [x * max(wide, 1e-4) for x in u], [x * max(deep, 1e-4) for x in v], lean, axis))
    surface(material, bone, rings)

def ball(material, bone, at, wide, tall, deep, steps=12):
    profile = [(0.5 - 0.5 * math.cos(math.pi * i / steps), wide * math.sin(math.pi * i / steps), deep * math.sin(math.pi * i / steps)) for i in range(steps + 1)]
    turned(material, bone, (at[0], at[1] - tall, at[2]), (at[0], at[1] + tall, at[2]), profile)

def limb(bone, end, r0, r1, gap=0.03):
    a = L[bone][1]; d = [end[k] - a[k] for k in range(3)]; length = math.sqrt(sum(x * x for x in d)); g = gap / length
    a = [a[k] + d[k] * g for k in range(3)]; b = [end[k] - d[k] * g for k in range(3)]
    turned("figure_wood", bone, a, b, [(0, 0.0, 0.0), (0.0, r0 * 0.7, r0 * 0.7), (0.06, r0, r0), (0.35, r0 * 1.08, r0 * 1.08), (0.94, r1, r1), (1.0, r1 * 0.7, r1 * 0.7), (1.0, 0.0, 0.0)])

def at(n): return L[n][1]
turned("figure_wood", "hips", (0, 0.86, 0), (0, 1.05, 0), [(0, 0.0, 0.0), (0.0, 0.08, 0.07), (0.25, 0.145, 0.10), (0.7, 0.14, 0.095), (1.0, 0.10, 0.075), (1.0, 0.0, 0.0)])
ball("figure_joints", "spine", (0, 1.09, 0), 0.085, 0.07, 0.07)
turned("figure_wood", "chest", (0, 1.13, 0), (0, 1.47, 0), [(0, 0.0, 0.0), (0.0, 0.09, 0.07), (0.2, 0.125, 0.09), (0.6, 0.165, 0.11), (0.85, 0.15, 0.09), (1.0, 0.06, 0.05), (1.0, 0.0, 0.0)])
ball("figure_joints", "neck", (0, 1.51, 0), 0.045, 0.06, 0.045)
turned("figure_wood", "head", (0, 1.545, 0.012), (0, 1.78, 0.0), [(0, 0.0, 0.0), (0.05, 0.045, 0.05), (0.3, 0.072, 0.085), (0.6, 0.08, 0.095), (0.85, 0.06, 0.07), (0.96, 0.03, 0.035), (1.0, 0.0, 0.0)])
ball("figure_joints", "head", (0, 1.655, 0.092), 0.012, 0.016, 0.014, 8)  # a nose, so it has a front
for side in ("left", "right"):
    s = 1 if side == "left" else -1
    ball("figure_joints", side + "_arm", at(side + "_arm"), 0.05, 0.05, 0.05); limb(side + "_arm", at(side + "_forearm"), 0.042, 0.034)
    ball("figure_joints", side + "_forearm", at(side + "_forearm"), 0.036, 0.036, 0.036); limb(side + "_forearm", at(side + "_hand"), 0.035, 0.026)
    hand = at(side + "_hand"); ball("figure_joints", side + "_hand", hand, 0.026, 0.026, 0.026)
    turned("figure_wood", side + "_hand", (hand[0], hand[1] - 0.02, hand[2]), (hand[0] + 0.01 * s, hand[1] - 0.18, hand[2] + 0.02), [(0, 0.0, 0.0), (0.1, 0.022, 0.018), (0.45, 0.024, 0.042), (0.85, 0.017, 0.032), (1.0, 0.0, 0.0)])
    ball("figure_joints", side + "_thigh", at(side + "_thigh"), 0.065, 0.065, 0.065); limb(side + "_thigh", at(side + "_shin"), 0.068, 0.05, 0.045)
    ball("figure_joints", side + "_shin", at(side + "_shin"), 0.052, 0.052, 0.052); limb(side + "_shin", at(side + "_foot"), 0.052, 0.034, 0.035)
    foot = at(side + "_foot"); ball("figure_joints", side + "_foot", foot, 0.036, 0.036, 0.036)
    turned("figure_wood", side + "_foot", (foot[0], 0.036, foot[2] - 0.07), (foot[0] + 0.015 * s, 0.028, foot[2] + 0.19), [(0, 0.0, 0.0), (0.08, 0.034, 0.028), (0.35, 0.046, 0.036), (0.75, 0.05, 0.026), (0.95, 0.03, 0.015), (1.0, 0.0, 0.0)])

# animations: turns about the figure's own axes, in degrees, as functions of how far through it is
X, Y, Z = 0, 1, 2
def quat(axis, degrees):
    q = [0.0, 0.0, 0.0, math.cos(math.radians(degrees) / 2)]; q[axis] = math.sin(math.radians(degrees) / 2); return tuple(q)
def mul(a, b):
    return (a[3]*b[0] + a[0]*b[3] + a[1]*b[2] - a[2]*b[1], a[3]*b[1] - a[0]*b[2] + a[1]*b[3] + a[2]*b[0],
            a[3]*b[2] + a[0]*b[1] - a[1]*b[0] + a[2]*b[3], a[3]*b[3] - a[0]*b[0] - a[1]*b[1] - a[2]*b[2])
wave = lambda t, shift=0.0: math.sin(2 * math.pi * (t + shift))
def smooth(x): x = max(0.0, min(1.0, x)); return x * x * (3 - 2 * x)
def there_and_back(t, up=0.2, down=0.2): return smooth(t / up) * smooth((1 - t) / down)
def walk_leg(t):  # a leg's swing, its knee and its ankle, the foot landing at 0
    swing = -24 * math.cos(2 * math.pi * t) - 2
    knee = 8 + 6 * math.sin(4 * math.pi * t) + 48 * max(0.0, math.sin(2 * math.pi * (t - 0.5) - 0.2)) ** 2 * (1 if t > 0.5 else 0)
    ankle = -(swing + knee) * 0.55 + (10 if t < 0.08 else 0) * (1 - t / 0.08)
    return swing, knee, ankle
animations = {
    "idle": (3.0, 37, lambda t: {
        "spine": [(X, 0.8 * wave(t))], "chest": [(X, 1.4 * wave(t, -0.08))], "head": [(X, -1.6 * wave(t, -0.1)), (Y, 3 * wave(t, 0.2))],
        "left_arm": [(Z, 1.2 * wave(t))], "right_arm": [(Z, -1.2 * wave(t))], "left_forearm": [(X, -10 - wave(t))], "right_forearm": [(X, -10 - wave(t))]}, None),
    "walk": (1.0, 25, lambda t: {
        "hips": [(Y, 5 * math.cos(2 * math.pi * t)), (Z, 2 * wave(t))], "chest": [(Y, -9 * math.cos(2 * math.pi * t)), (X, 3)], "head": [(Y, 4 * math.cos(2 * math.pi * t))],
        "left_thigh": [(X, walk_leg(t)[0])], "left_shin": [(X, walk_leg(t)[1])], "left_foot": [(X, walk_leg(t)[2])],
        "right_thigh": [(X, walk_leg((t + 0.5) % 1)[0])], "right_shin": [(X, walk_leg((t + 0.5) % 1)[1])], "right_foot": [(X, walk_leg((t + 0.5) % 1)[2])],
        "left_arm": [(X, 24 * math.cos(2 * math.pi * t))], "left_forearm": [(X, -22 + 9 * math.cos(2 * math.pi * t))],
        "right_arm": [(X, -24 * math.cos(2 * math.pi * t))], "right_forearm": [(X, -22 - 9 * math.cos(2 * math.pi * t))]},
        lambda t: (0, -0.022 + 0.018 * -math.cos(4 * math.pi * t), 0)),
    "wave": (2.0, 49, lambda t: {
        "right_arm": [(Z, -118 * there_and_back(t))], "right_forearm": [(X, -10 * (1 - there_and_back(t))), (Z, (-38 + 24 * wave(t * 3)) * there_and_back(t))],
        "left_forearm": [(X, -10)], "chest": [(Z, 3 * there_and_back(t))], "head": [(Z, -5 * there_and_back(t)), (Y, -8 * there_and_back(t))]}, None),
    "nod": (1.2, 31, lambda t: {
        "head": [(X, 9 * (1 - math.cos(4 * math.pi * t)))], "neck": [(X, 3 * (1 - math.cos(4 * math.pi * t)))], "left_forearm": [(X, -10)], "right_forearm": [(X, -10)]}, None),
}

blob = b""; views = []; accessors = []
def put(data, ctype, count, kind, **more):
    global blob
    views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data)}); blob += data + b"\0" * (-len(data) % 4)
    accessors.append(dict({"bufferView": len(views) - 1, "componentType": ctype, "count": count, "type": kind}, **more)); return len(accessors) - 1
def floats(rows, kind, limits=False):
    more = {"min": [min(r[i] for r in rows) for i in range(len(rows[0]))], "max": [max(r[i] for r in rows) for i in range(len(rows[0]))]} if limits else {}
    return put(b"".join(struct.pack("<%df" % len(r), *r) for r in rows), 5126, len(rows), kind, **more)

primitives = []
for m, (places, normals, bones, tris) in enumerate(meshes.values()):
    primitives.append({"attributes": {"POSITION": floats(places, "VEC3", True), "NORMAL": floats(normals, "VEC3"),
                                      "JOINTS_0": put(b"".join(struct.pack("<4B", b, 0, 0, 0) for b in bones), 5121, len(bones), "VEC4"),
                                      "WEIGHTS_0": floats([(1.0, 0.0, 0.0, 0.0)] * len(bones), "VEC4")},
                       "indices": put(b"".join(struct.pack("<H", i) for i in tris), 5123, len(tris), "SCALAR"), "material": m})
nodes = [{"name": "Practice figure", "children": [1, 1 + len(names)]}]
for n in names:
    parent, place = L[n]; origin = L[parent][1] if parent else (0, 0, 0)
    node = {"name": n, "translation": [place[k] - origin[k] for k in range(3)]}
    kids = [1 + index[k] for k in names if L[k][0] == n]
    if kids: node["children"] = kids
    nodes.append(node)
nodes.append({"name": "Mannequin", "mesh": 0, "skin": 0})
inverse = floats([(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -L[n][1][0], -L[n][1][1], -L[n][1][2], 1) for n in names], "MAT4")
made = []
for name, (seconds, keys, pose, move) in animations.items():
    when = [i / (keys - 1) for i in range(keys)]; times = floats([(t * seconds,) for t in when], "SCALAR", True)
    anim = {"name": name, "samplers": [], "channels": []}
    def channel(bone, path, rows, kind):
        anim["samplers"].append({"input": times, "output": floats(rows, kind)})
        anim["channels"].append({"sampler": len(anim["samplers"]) - 1, "target": {"node": 1 + index[bone], "path": path}})
    for bone in pose(0.0):
        rows = []
        for t in when:
            q = (0.0, 0.0, 0.0, 1.0)
            for axis, degrees in pose(t)[bone]: q = mul(q, quat(axis, degrees))
            rows.append(q)
        channel(bone, "rotation", rows, "VEC4")
    if move: channel("hips", "translation", [tuple(L["hips"][1][k] + move(t)[k] for k in range(3)) for t in when], "VEC3")
    made.append(anim)
doc = {"asset": {"version": "2.0", "generator": "make_practice_figure.py"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": nodes,
       "meshes": [{"primitives": primitives}], "skins": [{"joints": list(range(1, 1 + len(names))), "inverseBindMatrices": inverse}],
       "materials": [{"name": "figure_wood", "pbrMetallicRoughness": {"baseColorFactor": [0.62, 0.42, 0.24, 1], "metallicFactor": 0, "roughnessFactor": 0.55}},
                     {"name": "figure_joints", "pbrMetallicRoughness": {"baseColorFactor": [0.05, 0.42, 0.30, 1], "metallicFactor": 0, "roughnessFactor": 0.4}}],
       "animations": made, "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(blob)}]}
text = json.dumps(doc, separators=(",", ":")).encode(); text += b" " * (-len(text) % 4)
with open(out, "wb") as f:
    f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(text) + len(blob)) + struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(blob), 0x004E4942) + blob)
print("%s: %d triangles, %d bones, %d animations, %d KB" % (os.path.basename(out), sum(len(m[3]) for m in meshes.values()) // 3, len(names), len(made), (28 + len(text) + len(blob)) // 1024))
