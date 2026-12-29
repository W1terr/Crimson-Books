"""Writes a figure of boxes on bones with an animation as a .glb (glTF 2), the way the mod and Blender read it."""
import json, math, os, struct
import numpy as np
from common import *

C = np.eye(4)  # Skyrim's axes (z up) -> glTF's (y up)
C[:3, :3] = [[1, 0, 0], [0, 0, 1], [0, -1, 0]]


def shift(p):
    return rigid(None, p)


def quat(m):
    """rotation matrix -> quaternion (x, y, z, w)"""
    t = np.trace(m)
    if t > 0:
        s = math.sqrt(t + 1.0) * 2
        q = [(m[2, 1] - m[1, 2]) / s, (m[0, 2] - m[2, 0]) / s, (m[1, 0] - m[0, 1]) / s, 0.25 * s]
    else:
        i = int(np.argmax(np.diag(m)))
        j, k = (i + 1) % 3, (i + 2) % 3
        s = math.sqrt(max(1.0 + m[i, i] - m[j, j] - m[k, k], 1e-12)) * 2
        q = [0.0] * 4
        q[i], q[j], q[k], q[3] = 0.25 * s, (m[j, i] + m[i, j]) / s, (m[k, i] + m[i, k]) / s, (m[k, j] - m[j, k]) / s
    q = np.array(q)
    q /= np.linalg.norm(q)
    return q if q[3] >= 0 else -q


class Rig:
    """bones at rest (Skyrim's space), with a frame of their own that points along the bone (Blender draws them so)"""

    def __init__(self, name):
        self.name, self.bones, self.parent, self.rest, self.bind = name, [], {}, {}, {}
        self.boxes = []

    def bone(self, name, parent, rest, to=None):
        """to: where the bone points (its end)"""
        self.bones.append(name)
        self.parent[name] = parent
        self.rest[name] = rest
        p = rest[:3, 3]
        y = (p + [0, 0, 5.0] if to is None else to) - p
        y = y / np.linalg.norm(y)
        side = rest[:3, 0] if abs(rest[:3, 0] @ y) < 0.9 else rest[:3, 1]
        z = np.cross(side, y)
        z /= np.linalg.norm(z)
        b = shift(p)
        b[:3, :3] = np.stack([np.cross(y, z), y, z], 1)
        self.bind[name] = b

    def box(self, bone, frame, low, high, material):
        """a box in a frame (Skyrim's space, at rest), rigid on a bone"""
        self.boxes.append((bone, frame, np.array(low, float), np.array(high, float), material))

    def limb(self, bone, a, b, wide, deep, material):
        """a box from a to b"""
        y = b - a
        n = np.linalg.norm(y)
        y = y / n
        x = np.cross(y, [0, 1, 0] if abs(y[1]) < 0.9 else [1, 0, 0])
        x /= np.linalg.norm(x)
        f = shift(a)
        f[:3, :3] = np.stack([x, y, np.cross(x, y)], 1)
        self.box(bone, f, [-wide / 2, 0, -deep / 2], [wide / 2, n, deep / 2], material)


MATERIALS = {"Body": (.38, .42, .5), "Skin": (.85, .62, .48), "Right side": (.72, .36, .3), "Left side": (.3, .45, .72), "Leather": (.36, .2, .1),
             "Paper": (.93, .88, .74), "Paper back": (.7, .62, .46), "Slider": (.95, .75, .1), "Rail": (.25, .25, .25)}


def write_glb(path, rig, frames, times):
    """frames: per frame bone -> world matrix (Skyrim's space, may have a scale); missing bones stay at rest"""
    blob, views, accessors = bytearray(), [], []

    def add(data, kind, target=None, bounds=False):
        data = np.asarray(data)
        while len(blob) % 4:
            blob.append(0)
        views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": data.nbytes, **({"target": target} if target else {})})
        code = {np.dtype("<f4"): 5126, np.dtype("<u2"): 5123, np.dtype("u1"): 5121}[data.dtype]
        a = {"bufferView": len(views) - 1, "componentType": code, "count": len(data), "type": kind}
        if bounds:
            d = data.reshape(len(data), -1)
            a["min"], a["max"] = d.min(0).tolist(), d.max(0).tolist()
        accessors.append(a)
        blob.extend(data.tobytes())
        return len(accessors) - 1

    names = rig.bones
    at = {n: i for i, n in enumerate(names)}
    # node 0: the armature, the bones after it, the mesh last
    nodes = [{"name": rig.name, "rotation": quat(C[:3, :3]).tolist(), "children": [1 + at[n] for n in names if rig.parent[n] is None]}]

    def locals_of(world):
        """bone -> its local matrix: moved from rest as the bone is"""
        moved = {n: (world[n] @ np.linalg.inv(rig.rest[n]) if n in world else np.eye(4)) @ rig.bind[n] for n in names}
        return {n: moved[n] if rig.parent[n] is None else np.linalg.inv(moved[rig.parent[n]]) @ moved[n] for n in names}

    def split(m):
        s = np.linalg.norm(m[:3, 0])
        return m[:3, 3], quat(m[:3, :3] / s), np.full(3, s)

    rest = locals_of({})
    for n in names:
        t, q, _ = split(rest[n])
        node = {"name": n, "translation": t.tolist(), "rotation": q.tolist()}
        kids = [1 + at[k] for k in names if rig.parent[k] == n]
        if kids:
            node["children"] = kids
        nodes.append(node)

    primitives = []
    for m, material in enumerate(MATERIALS):
        P, N, J, T = [], [], [], []
        for bone, f, low, high, mat in rig.boxes:
            if mat != material:
                continue
            for axis in range(3):
                for sign in (-1, 1):
                    u, v = [(axis + 1) % 3, (axis + 2) % 3][::sign]
                    base = len(P)
                    for a, b in ((0, 0), (1, 0), (1, 1), (0, 1)):
                        p = np.zeros(3)
                        p[axis] = (high if sign > 0 else low)[axis]
                        p[u] = (high if a else low)[u]
                        p[v] = (high if b else low)[v]
                        P.append(C[:3, :3] @ (f[:3, :3] @ p + f[:3, 3]))
                        N.append(C[:3, :3] @ f[:3, axis] * sign)
                        J.append([at[bone], 0, 0, 0])
                    T += [base, base + 1, base + 2, base, base + 2, base + 3]
        if P:
            W = np.zeros((len(P), 4), "<f4")
            W[:, 0] = 1
            primitives.append({"attributes": {"POSITION": add(np.array(P, "<f4"), "VEC3", 34962, True), "NORMAL": add(np.array(N, "<f4"), "VEC3", 34962),
                                              "JOINTS_0": add(np.array(J, "u1"), "VEC4", 34962), "WEIGHTS_0": add(W, "VEC4", 34962)},
                               "indices": add(np.array(T, "<u2"), "SCALAR", 34963), "material": m})
    inverse = add(np.array([np.linalg.inv(C @ rig.bind[n]).T.ravel() for n in names], "<f4"), "MAT4")
    nodes.append({"name": rig.name + " figure", "mesh": 0, "skin": 0})

    clock = add(np.array(times, "<f4"), "SCALAR", None, True)
    first = add(np.array(times[:1], "<f4"), "SCALAR", None, True)
    samplers, channels = [], []
    L = [locals_of(w) for w in frames]
    for n in names:
        t, q, s = (np.array(x) for x in zip(*(split(l[n]) for l in L)))
        for k in range(1, len(q)):
            if q[k] @ q[k - 1] < 0:
                q[k] *= -1
        for values, key, kind, limit in ((t, "translation", "VEC3", 2e-4), (q, "rotation", "VEC4", 2e-6), (s, "scale", "VEC3", 1e-4)):
            still = np.abs(values - values[0]).max() < limit
            if key == "scale" and still and abs(values[0, 0] - 1) < limit:
                continue
            values = values[:1] if still else values
            samplers.append({"input": first if still else clock, "output": add(values.astype("<f4"), kind),
                             "interpolation": "STEP" if key == "scale" else "LINEAR"})
            channels.append({"sampler": len(samplers) - 1, "target": {"node": 1 + at[n], "path": key}})
    while len(blob) % 4:
        blob.append(0)
    stem = os.path.splitext(os.path.basename(path))[0]
    doc = {"asset": {"version": "2.0", "generator": "Crimson Books"}, "scene": 0, "scenes": [{"name": stem, "nodes": [0, len(nodes) - 1]}],
           "nodes": nodes, "meshes": [{"name": rig.name + " figure", "primitives": primitives}],
           "materials": [{"name": k, "pbrMetallicRoughness": {"baseColorFactor": [*v, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.9}}
                         for k, v in MATERIALS.items()],
           "skins": [{"name": rig.name, "joints": [1 + i for i in range(len(names))], "inverseBindMatrices": inverse, "skeleton": 0}],
           "animations": [{"name": stem, "samplers": samplers, "channels": channels}],
           "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(blob)}]}
    text = json.dumps(doc, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(text) + 8 + len(blob)))
        f.write(struct.pack("<I4s", len(text), b"JSON") + text)
        f.write(struct.pack("<I4s", len(blob), b"BIN\0") + blob)
