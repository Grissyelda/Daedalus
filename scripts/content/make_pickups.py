"""Makes Daedalus's own pickup models: a health pack, an armor shard and a key card.

Simple solid shapes as Wavefront OBJ, so a project with no game data has pickups to place.
Each surface names its material (content/materials/pickups.mtr) with usemtl. Units are
DOOM 3 units, z up, sitting on z = 0 around the origin.

    python scripts/content/make_pickups.py
"""

import math
import os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "content", "models", "daedalus")


class Mesh:
    def __init__(self):
        self.v = []
        self.vn = []
        self.faces = []  # (material, [(vi, ni)...])

    def quad(self, material, a, b, c, d):
        self.poly(material, [a, b, c, d])

    def poly(self, material, points):
        # the normal from the winding (counter-clockwise seen from outside)
        ax, ay, az = points[0]
        bx, by, bz = points[1]
        cx, cy, cz = points[2]
        ux, uy, uz = bx - ax, by - ay, bz - az
        vx, vy, vz = cx - ax, cy - ay, cz - az
        nx, ny, nz = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
        length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
        self.vn.append((nx / length, ny / length, nz / length))
        n = len(self.vn)
        refs = []
        for p in points:
            self.v.append(p)
            refs.append((len(self.v), n))
        self.faces.append((material, refs))

    def box(self, material, x0, y0, z0, x1, y1, z1, top=None):
        top = top or material
        self.quad(top, (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1))
        self.quad(material, (x0, y1, z0), (x1, y1, z0), (x1, y0, z0), (x0, y0, z0))
        self.quad(material, (x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1))
        self.quad(material, (x1, y1, z0), (x0, y1, z0), (x0, y1, z1), (x1, y1, z1))
        self.quad(material, (x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1))
        self.quad(material, (x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1))

    def write(self, name):
        os.makedirs(ROOT, exist_ok=True)
        path = os.path.join(ROOT, name + ".obj")
        with open(path, "w", newline="\n") as f:
            f.write("# Daedalus pickup: made by scripts/content/make_pickups.py\n")
            f.write("o %s\n" % name)
            for x, y, z in self.v:
                f.write("v %.3f %.3f %.3f\n" % (x, y, z))
            f.write("vt 0 0\n")
            for x, y, z in self.vn:
                f.write("vn %.4f %.4f %.4f\n" % (x, y, z))
            current = None
            for material, refs in self.faces:
                if material != current:
                    f.write("usemtl %s\n" % material)
                    current = material
                f.write("f " + " ".join("%d/1/%d" % (vi, ni) for vi, ni in refs) + "\n")
        print("wrote", path)


def health():
    m = Mesh()
    m.box("daedalus/pickup_white", -10, -10, 0, 10, 10, 10)
    m.box("daedalus/pickup_red", -7, -2, 10, 7, 2, 11.5)
    m.box("daedalus/pickup_red", -2, -7, 10, 2, 7, 11.5)
    m.write("health")


def armor():
    # a shard: a flattened double pyramid standing up
    m = Mesh()
    mat = "daedalus/pickup_green"
    ring = [(math.cos(a) * 9, math.sin(a) * 4, 12) for a in [i * math.pi / 3 for i in range(6)]]
    top, bottom = (0, 0, 26), (0, 0, 0)
    for i in range(6):
        a, b = ring[i], ring[(i + 1) % 6]
        m.poly(mat, [a, b, top])
        m.poly(mat, [b, a, bottom])
    m.write("armor")


def key():
    # a card standing up, coloured by the thing's colour (_color)
    m = Mesh()
    m.box("daedalus/pickup_key", -7, -0.75, 2, 7, 0.75, 20)
    m.box("daedalus/pickup_white", -5, -0.9, 14, 5, 0.9, 17)
    m.write("key")


def pda():
    # a tablet lying tilted enough to see its lit screen: two boxes, the screen a little above the case
    m = Mesh()
    m.box("daedalus/pickup_dark", -7, -5, 2, 7, 5, 3.5)
    m.box("daedalus/pickup_screen", -5.5, -4, 3.5, 5.5, 4, 3.8)
    m.write("pda")


if __name__ == "__main__":
    health()
    armor()
    key()
    pda()
