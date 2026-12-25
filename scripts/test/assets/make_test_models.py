#!/usr/bin/env python3
"""Writes small test models for the editor tests: the same 2 x 1 x 0.5 m box
(Blender axes, meters) as a .glb, as a .gltf with its .bin and pictures
beside it, as an .obj with an .mtl, and as an ASCII .fbx in centimeters. usage: make_test_models.py <folder> [length]"""
import json, struct, base64, zlib, os, sys, math
out = sys.argv[1]
os.makedirs(os.path.join(out, "sub"), exist_ok=True)
# Blender-space box: 2 m along X, 1 m along Y, 0.5 m tall; glTF stands Y up: (x, z, -y)
def b2g(p): return (p[0], p[2], -p[1])
X,Y,Z = float(sys.argv[2]) if len(sys.argv)>2 else 2.0, 1.0, 0.5
corners = [(x,y,z) for x in (0,X) for y in (0,Y) for z in (0,Z)]
faces = [ (0,1,3,2), (4,6,7,5), (0,4,5,1), (2,3,7,6), (0,2,6,4), (1,5,7,3) ]
pos=[];uv=[];idx=[]
for f in faces:
    base=len(pos)
    for k,c in enumerate(f):
        pos.append(b2g(corners[c])); uv.append([(0,0),(1,0),(1,1),(0,1)][k])
    idx += [base,base+1,base+2, base,base+2,base+3]
def png(w,h,rgba):
    raw=b''.join(b'\x00'+bytes(rgba)*w for _ in range(h))
    def chunk(t,d): return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d)&0xffffffff)
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(raw))+chunk(b'IEND',b'')
col=png(4,4,(200,120,60,255)); mr=png(4,4,(255,128,0,255)); nrm=png(4,4,(128,128,255,255))
posb=b''.join(struct.pack('<3f',*p) for p in pos); uvb=b''.join(struct.pack('<2f',*t) for t in uv); idxb=b''.join(struct.pack('<H',i) for i in idx)
def pad(b): return b+b'\x00'*((4-len(b)%4)%4)
mins=[min(p[i] for p in pos) for i in range(3)]; maxs=[max(p[i] for p in pos) for i in range(3)]
def doc(images_inline):
    d={"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0,"name":"Box"}],
       "meshes":[{"primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1},"indices":2,"material":0}]}],
       "materials":[{"name":"Crate Wood.001","pbrMetallicRoughness":{"baseColorTexture":{"index":0},"metallicRoughnessTexture":{"index":1},"metallicFactor":1,"roughnessFactor":1},"normalTexture":{"index":2}}],
       "textures":[{"source":0},{"source":1},{"source":2}],
       "accessors":[{"bufferView":0,"componentType":5126,"count":len(pos),"type":"VEC3","min":mins,"max":maxs},
                    {"bufferView":1,"componentType":5126,"count":len(uv),"type":"VEC2"},
                    {"bufferView":2,"componentType":5123,"count":len(idx),"type":"SCALAR"}]}
    return d
# GLB
bin_=b''; views=[]
for b in (posb,uvb,idxb):
    views.append({"buffer":0,"byteOffset":len(bin_),"byteLength":len(b)}); bin_+=pad(b)
imgs=[]
for name,b in (("col",col),("mr",mr),("nrm",nrm)):
    views.append({"buffer":0,"byteOffset":len(bin_),"byteLength":len(b)}); imgs.append({"bufferView":len(views)-1,"mimeType":"image/png","name":name}); bin_+=pad(b)
d=doc(True); d["bufferViews"]=views; d["images"]=imgs; d["buffers"]=[{"byteLength":len(bin_)}]
js=json.dumps(d).encode(); js+=b' '*((4-len(js)%4)%4)
glb=struct.pack('<III',0x46546C67,2,12+8+len(js)+8+len(bin_))+struct.pack('<II',len(js),0x4E4F534A)+js+struct.pack('<II',len(bin_),0x004E4942)+bin_
open(os.path.join(out,'Wooden Crate.glb'),'wb').write(glb)
# glTF + external bin + pictures (one with a space in its name)
geo=b''; gviews=[]
for b in (posb,uvb,idxb):
    gviews.append({"buffer":0,"byteOffset":len(geo),"byteLength":len(b)}); geo+=pad(b)
open(os.path.join(out,'sub','crate.bin'),'wb').write(geo)
open(os.path.join(out,'sub','my col.png'),'wb').write(col)
open(os.path.join(out,'sub','mr.png'),'wb').write(mr)
d=doc(False); d["bufferViews"]=gviews; d["buffers"]=[{"uri":"crate.bin","byteLength":len(geo)}]
d["images"]=[{"uri":"my%20col.png"},{"uri":"mr.png"},{"uri":"data:image/png;base64,"+base64.b64encode(nrm).decode()}]
open(os.path.join(out,'sub','crate.gltf'),'w').write(json.dumps(d))
# OBJ the way Blender writes it (Y up: x, z, -y) with an .mtl
with open(os.path.join(out,'crate_obj.obj'),'w') as f:
    f.write("mtllib crate_obj.mtl\no Box\n")
    for c in corners:
        g=b2g(c); f.write("v %f %f %f\n"%g)
    f.write("vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nusemtl Crate Wood.001\n")
    for fc in faces:
        f.write("f "+" ".join("%d/%d"%(c+1,k+1) for k,c in enumerate(fc))+"\n")
open(os.path.join(out,'crate_obj.mtl'),'w').write("newmtl Crate Wood.001\nNs 250.0\nKd 0.8 0.5 0.3\nmap_Kd my col.png\n")
open(os.path.join(out,'my col.png'),'wb').write(col)

# FBX the way an exporter writes it in centimeters, Y up (ASCII FBX 7.4), the box placed
# by its node 100 cm along +X then moved back by its geometry so it lands at the origin
cm = [tuple(v*100.0 for v in b2g(c)) for c in corners]
pvi = []
for fc in faces:
    pvi += [fc[0], fc[1], fc[2], -fc[3]-1]
def arr(vals): return ",".join(("%g" % v) for v in vals)
fbx = """; FBX 7.4.0 project file
FBXHeaderExtension:  {
	FBXHeaderVersion: 1003
	FBXVersion: 7400
}
GlobalSettings:  {
	Version: 1000
	Properties70:  {
		P: "UpAxis", "int", "Integer", "",1
		P: "UpAxisSign", "int", "Integer", "",1
		P: "FrontAxis", "int", "Integer", "",2
		P: "FrontAxisSign", "int", "Integer", "",1
		P: "CoordAxis", "int", "Integer", "",0
		P: "CoordAxisSign", "int", "Integer", "",1
		P: "UnitScaleFactor", "double", "Number", "",1
	}
}
Objects:  {
	Geometry: 100, "Geometry::Box", "Mesh" {
		Vertices: *%d {
			a: %s
		}
		PolygonVertexIndex: *%d {
			a: %s
		}
		GeometryVersion: 124
		LayerElementUV: 0 {
			Version: 101
			Name: "UVMap"
			MappingInformationType: "ByPolygonVertex"
			ReferenceInformationType: "IndexToDirect"
			UV: *8 {
				a: 0,0,1,0,1,1,0,1
			}
			UVIndex: *24 {
				a: %s
			}
		}
		LayerElementMaterial: 0 {
			Version: 101
			Name: ""
			MappingInformationType: "AllSame"
			ReferenceInformationType: "IndexToDirect"
			Materials: *1 {
				a: 0
			}
		}
		Layer: 0 {
			Version: 100
			LayerElement:  {
				Type: "LayerElementUV"
				TypedIndex: 0
			}
			LayerElement:  {
				Type: "LayerElementMaterial"
				TypedIndex: 0
			}
		}
	}
	Model: 200, "Model::Box", "Mesh" {
		Version: 232
		Properties70:  {
			P: "Lcl Translation", "Lcl Translation", "", "A",100,0,0
			P: "GeometricTranslation", "Vector3D", "Vector", "",-100,0,0
		}
	}
	Material: 300, "Material::Crate Wood.001", "" {
		Version: 102
		ShadingModel: "phong"
		Properties70:  {
			P: "DiffuseColor", "Color", "", "A",0.8,0.5,0.3
		}
	}
	Texture: 400, "Texture::col", "" {
		Type: "TextureVideoClip"
		Version: 202
		TextureName: "Texture::col"
		FileName: "my col.png"
		RelativeFilename: "my col.png"
	}
}
Connections:  {
	C: "OO",100,200
	C: "OO",200,0
	C: "OO",300,200
	C: "OP",400,300, "DiffuseColor"
}
""" % (len(cm)*3, arr([v for c in cm for v in c]), len(pvi), arr(pvi), arr([0,1,2,3]*6))
open(os.path.join(out,'crate_fbx.fbx'),'w').write(fbx)
# A skinned stick figure, 1.67 m tall (Blender axes, meters): a box along each bone, each
# box bound to its bone. The skin is named apart from the armature and leaves out
# "skeleton", as some exporters do, so the importer has to find the root itself.
bones = [  # name, parent, Blender position
    ("Hips", None, (0, 0, 1.0)), ("Spine", "Hips", (0, 0, 1.15)), ("Chest", "Spine", (0, 0, 1.35)),
    ("Neck", "Chest", (0, 0, 1.57)), ("Head", "Neck", (0, 0, 1.67)),
    ("L_Arm", "Chest", (0.2, 0, 1.45)), ("L_Fore", "L_Arm", (0.5, 0, 1.45)), ("L_Hand", "L_Fore", (0.75, 0, 1.45)),
    ("R_Arm", "Chest", (-0.2, 0, 1.45)), ("R_Fore", "R_Arm", (-0.5, 0, 1.45)), ("R_Hand", "R_Fore", (-0.75, 0, 1.45)),
    ("L_Thigh", "Hips", (0.1, 0, 0.95)), ("L_Shin", "L_Thigh", (0.1, 0, 0.5)), ("L_Foot", "L_Shin", (0.1, 0, 0.08)), ("L_Toe", "L_Foot", (0.1, -0.15, 0.0)),
    ("R_Thigh", "Hips", (-0.1, 0, 0.95)), ("R_Shin", "R_Thigh", (-0.1, 0, 0.5)), ("R_Foot", "R_Shin", (-0.1, 0, 0.08)), ("R_Toe", "R_Foot", (-0.1, -0.15, 0.0)),
]
names = [b[0] for b in bones]
gpos = {n: b2g(p) for n, _, p in bones}
fpos=[]; fj=[]; fw=[]; fidx=[]
for j, (n, parent, p) in enumerate(bones):
    kids = [b for b in bones if b[1] == n]
    a = gpos[n]; e = gpos[kids[0][0]] if kids else (a[0], a[1] + 0.1, a[2])
    t = 0.04
    lo = [min(a[i], e[i]) - t for i in range(3)]; hi = [max(a[i], e[i]) + t for i in range(3)]
    cs = [(x, y, z) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])]
    for f in faces:
        base = len(fpos)
        for c in f:
            fpos.append(cs[c]); fj.append((j, 0, 0, 0)); fw.append((1.0, 0, 0, 0))
        fidx += [base, base+1, base+2, base, base+2, base+3]
nodes = [{"name": "Armature", "children": [1, 1 + len(bones)]}]
for n, parent, p in bones:
    local = [gpos[n][i] - (gpos[parent][i] if parent else 0.0) for i in range(3)]
    node = {"name": n, "translation": local}
    kids = [1 + names.index(b[0]) for b in bones if b[1] == n]
    if kids: node["children"] = kids
    nodes.append(node)
nodes.append({"name": "Body", "mesh": 0, "skin": 0})
ibm = b''.join(struct.pack('<16f', 1,0,0,0, 0,1,0,0, 0,0,1,0, -gpos[n][0], -gpos[n][1], -gpos[n][2], 1) for n in names)
parts = [b''.join(struct.pack('<3f', *v) for v in fpos), b''.join(struct.pack('<4H', *v) for v in fj),
         b''.join(struct.pack('<4f', *v) for v in fw), b''.join(struct.pack('<H', i) for i in fidx), ibm]
fbin = b''; fviews = []
for b in parts:
    fviews.append({"buffer": 0, "byteOffset": len(fbin), "byteLength": len(b)}); fbin += pad(b)
fmins = [min(p[i] for p in fpos) for i in range(3)]; fmaxs = [max(p[i] for p in fpos) for i in range(3)]
fd = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": nodes,
      "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "JOINTS_0": 1, "WEIGHTS_0": 2}, "indices": 3, "material": 0}]}],
      "materials": [{"name": "Figure", "pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.6, 0.4, 1]}}],
      "skins": [{"name": "Rig", "joints": list(range(1, 1 + len(bones))), "inverseBindMatrices": 4}],
      "accessors": [{"bufferView": 0, "componentType": 5126, "count": len(fpos), "type": "VEC3", "min": fmins, "max": fmaxs},
                    {"bufferView": 1, "componentType": 5123, "count": len(fj), "type": "VEC4"},
                    {"bufferView": 2, "componentType": 5126, "count": len(fw), "type": "VEC4"},
                    {"bufferView": 3, "componentType": 5123, "count": len(fidx), "type": "SCALAR"},
                    {"bufferView": 4, "componentType": 5126, "count": len(names), "type": "MAT4"}],
      "bufferViews": fviews, "buffers": [{"byteLength": len(fbin)}]}
fjs = json.dumps(fd).encode(); fjs += b' ' * ((4 - len(fjs) % 4) % 4)
open(os.path.join(out, 'Figure.glb'), 'wb').write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(fjs) + 8 + len(fbin)) + struct.pack('<II', len(fjs), 0x4E4F534A) + fjs + struct.pack('<II', len(fbin), 0x004E4942) + fbin)

# The same figure with animations, named the ways exporters do: a walk that swings its legs
# and arms (1 s), a wave of its right arm (0.8 s), and one without a name (nodding, 0.5 s)
def quat(axis, degrees):
    s = math.sin(math.radians(degrees) / 2); q = [0, 0, 0, math.cos(math.radians(degrees) / 2)]
    q[axis] = s
    return tuple(q)
ad = json.loads(json.dumps(fd)); abin = fbin; ad["animations"] = []
def add_accessor(rows, kind, width):
    global abin
    ad["bufferViews"].append({"buffer": 0, "byteOffset": len(abin), "byteLength": len(rows) * 4 * width})
    abin += b''.join(struct.pack('<%df' % width, *r) for r in rows)
    acc = {"bufferView": len(ad["bufferViews"]) - 1, "componentType": 5126, "count": len(rows), "type": kind}
    if width == 1: acc["min"] = [min(r[0] for r in rows)]; acc["max"] = [max(r[0] for r in rows)]
    ad["accessors"].append(acc)
    return len(ad["accessors"]) - 1
def add_animation(name, seconds, turns):  # turns: bone -> (axis, degrees at evenly spaced times)
    anim = {"channels": [], "samplers": []}
    if name: anim["name"] = name
    for bone, (axis, degrees) in turns.items():
        times = add_accessor([(seconds * i / (len(degrees) - 1),) for i in range(len(degrees))], "SCALAR", 1)
        values = add_accessor([quat(axis, d) for d in degrees], "VEC4", 4)
        anim["samplers"].append({"input": times, "output": values, "interpolation": "LINEAR"})
        anim["channels"].append({"sampler": len(anim["samplers"]) - 1, "target": {"node": 1 + names.index(bone), "path": "rotation"}})
    ad["animations"].append(anim)
add_animation("Armature|Walk Cycle", 1.0, {"L_Thigh": (0, [0, 30, 0, -30, 0]), "R_Thigh": (0, [0, -30, 0, 30, 0]),
                                            "L_Arm": (2, [-75] * 5), "R_Arm": (2, [75] * 5)})
add_animation("Wave", 0.8, {"R_Arm": (2, [0, -60, -40, -60, 0]), "L_Arm": (2, [-75] * 5)})
add_animation(None, 0.5, {"Head": (0, [0, 25, 0])})
ad["buffers"][0]["byteLength"] = len(abin)
ajs = json.dumps(ad).encode(); ajs += b' ' * ((4 - len(ajs) % 4) % 4)
open(os.path.join(out, 'Walker.glb'), 'wb').write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(ajs) + 8 + len(abin)) + struct.pack('<II', len(ajs), 0x4E4F534A) + ajs + struct.pack('<II', len(abin), 0x004E4942) + abin)

# The same walker the way other programs write one, which must come out the same: hung from an
# armature on its side and a hundredth the size, its top bone called "origin", its bones listed
# from the last to the first, half its mesh in a second skin, a hat hanging from the head, the
# walk starting at 2 s and its keys leaving out what doesn't change
def qmul(a, b):
    return (a[3]*b[0] + a[0]*b[3] + a[1]*b[2] - a[2]*b[1], a[3]*b[1] - a[0]*b[2] + a[1]*b[3] + a[2]*b[0],
            a[3]*b[2] + a[0]*b[1] - a[1]*b[0] + a[2]*b[3], a[3]*b[3] - a[0]*b[0] - a[1]*b[1] - a[2]*b[2])
side = quat(0, -90); back = quat(0, 90)
def aside(v, by=100.0):  # a place in the world, as the armature has it
    return (v[0] * by, -v[2] * by, v[1] * by)
order = list(reversed(names)); at = {n: i for i, n in enumerate(order)}
onodes = [{"name": "Armature", "children": [1 + at["Hips"], 20, 21], "rotation": list(side), "scale": [0.01] * 3}]
for n in order:
    parent = [b[1] for b in bones if b[0] == n][0]
    node = {"name": "origin" if n == "Hips" else n, "translation": list(aside([gpos[n][i] - (gpos[parent][i] if parent else 0.0) for i in range(3)]))}
    kids = [1 + at[b[0]] for b in bones if b[1] == n]
    if n == "Head": kids.append(22)
    if kids: node["children"] = kids
    onodes.append(node)
onodes += [{"name": "Body1", "mesh": 0, "skin": 0}, {"name": "Body2", "mesh": 1, "skin": 1}, {"name": "Hat", "mesh": 2, "translation": [0, 0, 10]}]
obin = b''; oviews = []; oacc = []
def put(data, ctype, count, kind, **more):
    global obin
    oviews.append({"buffer": 0, "byteOffset": len(obin), "byteLength": len(data)}); obin += pad(data)
    oacc.append(dict({"bufferView": len(oviews) - 1, "componentType": ctype, "count": count, "type": kind}, **more))
    return len(oacc) - 1
def points(rows): return put(b''.join(struct.pack('<3f', *r) for r in rows), 5126, len(rows), "VEC3", min=[min(r[i] for r in rows) for i in range(3)], max=[max(r[i] for r in rows) for i in range(3)])
corners = [aside(v) for v in fpos]
osets = [names[:10], names[10:]]; oskins = []; omeshes = []
for which, some in enumerate(osets):
    picked = [i for i in range(len(fpos)) if names[fj[i][0]] in some]
    listed = [n for n in order if n in some]
    mats = b''.join(struct.pack('<16f', 1,0,0,0, 0,1,0,0, 0,0,1,0, *([-x for x in aside(gpos[n])] + [1])) for n in listed)
    oskins.append({"name": "Skin%d" % which, "joints": [1 + at[n] for n in listed], "inverseBindMatrices": put(mats, 5126, len(listed), "MAT4")})
    attributes = {"POSITION": points([corners[i] for i in picked]),
                  "JOINTS_0": put(bytes(b for i in picked for b in (listed.index(names[fj[i][0]]), 0, 0, 0)), 5121, len(picked), "VEC4"),
                  "WEIGHTS_0": put(bytes(b for i in picked for b in (255, 0, 0, 0)), 5121, len(picked), "VEC4", normalized=True)}
    omeshes.append({"primitives": [{"attributes": attributes, "material": 0, "indices": put(b''.join(struct.pack('<H', f * 4 + k) for f in range(len(picked) // 4) for k in (0, 1, 2, 0, 2, 3)), 5123, len(picked) // 4 * 6, "SCALAR")}]})
brim = [(x * 12.0, y * 12.0, z * 2.0) for f in faces for x, y, z in (((-1, 1)[c & 1], (-1, 1)[(c >> 1) & 1], (-1, 1)[(c >> 2) & 1]) for c in f)]
omeshes.append({"primitives": [{"attributes": {"POSITION": points(brim)}, "material": 0, "indices": put(b''.join(struct.pack('<H', f * 4 + k) for f in range(6) for k in (0, 1, 2, 0, 2, 3)), 5123, 36, "SCALAR")}]})
owalk = {"name": "Armature|Walk Cycle", "channels": [], "samplers": []}
for bone, (axis, degrees) in {"L_Thigh": (0, [0, 30, 0, -30, 0]), "R_Thigh": (0, [0, -30, 0, 30, 0]), "L_Arm": (2, [-75]), "R_Arm": (2, [75])}.items():
    turns = [qmul(back, qmul(quat(axis, d), side)) for d in degrees]
    when = [2.0 + i / 4.0 for i in range(len(turns))]
    owalk["samplers"].append({"input": put(struct.pack('<%df' % len(when), *when), 5126, len(when), "SCALAR", min=[when[0]], max=[when[-1]]),
                              "output": put(b''.join(struct.pack('<4f', *t) for t in turns), 5126, len(turns), "VEC4")})
    owalk["channels"].append({"sampler": len(owalk["samplers"]) - 1, "target": {"node": 1 + at[bone], "path": "rotation"}})
od = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": onodes, "meshes": omeshes, "materials": fd["materials"], "skins": oskins,
      "animations": [owalk], "accessors": oacc, "bufferViews": oviews, "buffers": [{"byteLength": len(obin)}]}
ojs = json.dumps(od).encode(); ojs += b' ' * ((4 - len(ojs) % 4) % 4)
open(os.path.join(out, 'Awkward.glb'), 'wb').write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(ojs) + 8 + len(obin)) + struct.pack('<II', len(ojs), 0x4E4F534A) + ojs + struct.pack('<II', len(obin), 0x004E4942) + obin)
print("ok")
