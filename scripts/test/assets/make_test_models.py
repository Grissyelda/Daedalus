#!/usr/bin/env python3
"""Writes small test models for the editor tests: the same 2 x 1 x 0.5 m box
(Blender axes, meters) as a .glb, as a .gltf with its .bin and pictures
beside it, as an .obj with an .mtl, and as an ASCII .fbx in centimeters. usage: make_test_models.py <folder> [length]"""
import json, struct, base64, zlib, os, sys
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
print("ok")
