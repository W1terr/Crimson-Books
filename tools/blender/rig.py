"""The control rig, in Blender. Skyrim's skeleton with:  Item, Cover (what is held), Hand R / L (where the hands go: 'Free' in the room or 'Grip' on
the item, Holds blends), Elbow and Knee poles, feet that stand, fingers and spine as bones to turn."""
import bpy, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mathutils import Matrix, Quaternion, Vector
from common import *
import glb

ITEM_REST = rigid(None, [0.0, 30.0, 100.0])
COVER_REST = ITEM_REST @ rigid(None, [SPINE_X, 0, 0])
SLIDERS = ["Slider Holds R", "Slider Holds L", "Slider Opened", "Slider Book Time", "Slider Behind R"]
RISE = 10.0
HANDR, HANDL = B("Hand", "R"), B("Hand", "L")
SPINE = [B("Spine"), B("Spine1"), B("Spine2"), B("Neck"), B("Head")]
G = json.load(open(os.path.join(HERE, "data", "grips.json")))


def slider_rest(i):
    return rigid(None, [45.0 + 6 * i, 0.0, 60.0])


def figure(kind):
    """the exported skeleton: bones, their own axes (y along the bone) and the boxes to look at"""
    r = glb.Rig("Reader")
    p = {n: REST[n][:3, 3] for n in BONES}
    kids = {n: [k for k in BONES if PARENT[k] == n] for n in BONES}
    ends = {}
    for n in BONES:
        follow = {B("Pelvis"): SPINE[0], SPINE[2]: SPINE[3]}.get(n)
        for s in "LR":
            follow = {B("Hand", s): B("Finger20", s), B("Forearm", s): B("Hand", s)}.get(n, follow)
        follow = follow or (kids[n][0] if kids[n] else None)
        if n in (BONES[0], B("COM")):
            ends[n] = p[n] + [0, 0, 8.0]
        elif n == SPINE[4]:
            ends[n] = p[n] + [0, 0, 12.0]
        elif "Twist" in n:
            ends[n] = p[n] + (p[B("Hand", n[4])] - p[PARENT[n]]) / 3
        elif follow:
            ends[n] = p[follow]
        else:
            ends[n] = p[n] + REST[n][:3, :3] @ [0, 0, 1.9 if "Finger" in n else 5.0]
        r.bone(n, PARENT[n], REST[n], ends[n])
    side = lambda n: "Left side" if n.startswith("NPC L ") else "Right side" if n.startswith("NPC R ") else "Body"
    sizes = {"Spine [": (16, 10), "Spine1": (18, 11), "Spine2": (21, 12), "Neck": (6, 6), "Clavicle": (4, 4), "UpperArm": (6, 6), "Forearm": (5, 5), "Thigh": (9, 9), "Calf": (7, 7), "Foot": (6, 5), "Toe": (6, 3)}
    for n in BONES:
        if n in (BONES[0], B("COM")) or "Twist" in n:
            continue
        if n == SPINE[4]:
            r.box(n, REST[n], [-4.5, -4.5, 0], [4.5, 6.5, 12.5], "Skin")
            r.box(n, REST[n], [-1, 6.5, 4], [1, 8, 7], "Skin")
        elif "Pelvis" in n:
            r.box(n, rigid(None, p[n]), [-8.5, -6, -5], [8.5, 5, 5], "Body")
        elif "Hand" in n:
            r.box(n, REST[n], [-3.2, -.9, 0], [3.2, .9, 8], "Skin")
        elif "Finger" in n:
            r.limb(n, p[n], ends[n], 1.25, 1.1, "Skin")
        else:
            r.limb(n, p[n], ends[n], *next(v for k, v in sizes.items() if k in n), side(n))
    r.bone("Item", None, ITEM_REST, ITEM_REST[:3, 3] + [0, 11, 0])
    if kind == "book":
        r.bone("Book Cover", "Item", COVER_REST, COVER_REST[:3, 3] + [0, 11, 0])
        high = 11.7
        for bone, a, b in (("Item", 0, PAGE), ("Book Cover", -PAGE, 0)):
            e = .5 if bone == "Item" else -.5
            r.box(bone, COVER_REST, [min(a, a + e), -high, -1.6], [max(b, b + e), high, -1.3], "Leather")
            r.box(bone, COVER_REST, [a, -high + .4, -1.3], [b, high - .4, 1.0], "Paper")
    else:
        wide, high = (11.1, 8.4) if kind == "map" else (8.4, 11.1)
        r.box("Item", ITEM_REST, [-wide, -high, 0], [wide, high, .08], "Paper")
        r.box("Item", ITEM_REST, [-wide, -high, -.08], [wide, high, 0], "Paper back")
    for i, n in enumerate(SLIDERS if kind == "book" else SLIDERS[:2]):
        r.bone(n, None, slider_rest(i))
        r.box(BONES[0], slider_rest(i), [-.3, -.3, 0], [.3, .3, RISE], "Rail")
        r.box(n, slider_rest(i), [-1.5, -1, -.6], [1.5, 1, .6], "Slider")
    return r


def M4(m):
    return Matrix([list(map(float, x)) for x in m])


def N4(m):
    return np.array([list(x) for x in m])


class HandShape:
    """the joint angles of hands.py as bone rotations (needs no meshes)"""

    def __init__(s, side):
        import hands
        s.h = hands.Hand(side, skin=False)

    def basis(s, pose):
        """bone -> 3x3 on top of its rest, in Skyrim's bone axes"""
        F = s.h.bend(pose)
        out = {}
        for k, n in enumerate(s.h.fingers):
            up = np.eye(4) if k % 3 == 0 else F[k - 1]
            L = np.linalg.inv(up) @ F[k]
            out[n] = s.h.local[k][:3, :3].T @ L[:3, :3]
        return out


SHAPES = {s: HandShape(s) for s in "RL"}


class Scene:
    @classmethod
    def opened(cls):
        """the rig in the file that is open in Blender (export.py)"""
        s = cls.__new__(cls)
        s.sc = bpy.context.scene
        s.arm = bpy.data.objects["Reader"]
        s.kind = s.sc.get("kind") or ("book" if "Book Cover" in s.arm.pose.bones else "note")
        s.fig = figure(s.kind)
        s.end = s.sc.frame_end - 1
        return s

    def __init__(s, kind):
        s.kind = kind
        bpy.ops.wm.read_factory_settings(use_empty=True)
        s.sc = bpy.context.scene
        s.sc.render.fps = 30
        s.sc["kind"] = kind
        s.col = s.sc.collection
        s.fig = figure(kind)
        s.end = 0
        s._armature()
        s._mesh()
        s._controls()

    # ---- building
    def _armature(s):
        a = bpy.data.armatures.new("Reader")
        s.arm = bpy.data.objects.new("Reader", a)
        s.col.objects.link(s.arm)
        bpy.context.view_layer.objects.active = s.arm
        bpy.ops.object.mode_set(mode="EDIT")
        for n in s.fig.bones:
            e = a.edit_bones.new(n)
            e.head, e.tail = (0, 0, 0), (0, 5, 0)
            e.matrix = M4(s.fig.bind[n])
            kid = s.fig.ends.get(n) if hasattr(s.fig, "ends") else None
        for n in s.fig.bones:
            if s.fig.parent[n]:
                a.edit_bones[n].parent = a.edit_bones[s.fig.parent[n]]
        # (an IK chain needs the bones' true length)
        for sd in "LR":
            for x, y in (("UpperArm", "Forearm"), ("Forearm", "Hand"), ("Thigh", "Calf"), ("Calf", "Foot")):
                a.edit_bones[B(x, sd)].length = float(np.linalg.norm(REST[B(y, sd)][:3, 3] - REST[B(x, sd)][:3, 3]))
        for n in s.fig.bones:
            if "Finger" in n or "Slider" in n:
                a.edit_bones[n].length = 2.0
        bpy.ops.object.mode_set(mode="POSE")
        a.display_type = "STICK"
        for p in s.arm.pose.bones:
            p.rotation_mode = "QUATERNION"

    def _mesh(s):
        V, F, W, mats = [], [], [], []
        for bone, f, lo, hi, mat in s.fig.boxes:
            b = len(V)
            for i in range(8):
                p = np.array([(hi if i >> k & 1 else lo)[k] for k in range(3)])
                V.append(f[:3, :3] @ p + f[:3, 3]); W.append(bone)
            for q in ((0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)):
                F.append([b + k for k in q]); mats.append(mat)
        me = bpy.data.meshes.new("Reader figure")
        me.from_pydata([tuple(map(float, v)) for v in V], [], F)
        names = list(glb.MATERIALS)
        for k in names:
            m = bpy.data.materials.new(k); m.diffuse_color = (*glb.MATERIALS[k], 1); me.materials.append(m)
        me.polygons.foreach_set("material_index", [names.index(k) for k in mats])
        o = bpy.data.objects.new("Reader figure", me)
        s.col.objects.link(o)
        for i, n in enumerate(W):
            (o.vertex_groups.get(n) or o.vertex_groups.new(name=n)).add([i], 1.0, "REPLACE")
        o.modifiers.new("Armature", "ARMATURE").object = s.arm
        o.hide_select = True

    def empty(s, name, parent=None, size=3.0, shape="ARROWS"):
        o = bpy.data.objects.new(name, None)
        o.empty_display_type, o.empty_display_size = shape, size
        o.rotation_mode = "QUATERNION"
        s.col.objects.link(o)
        if parent:
            o.parent = parent
        return o

    def follow(s, bone, control):
        """a bone that goes where a control (in Skyrim's axes) is"""
        rest = {"Item": ITEM_REST, "Book Cover": COVER_REST}.get(bone)
        rest = REST[bone] if rest is None else rest
        e = s.empty(control.name + " bone", control, 0.5, "SPHERE")
        e.matrix_local = M4(np.linalg.inv(rest) @ s.fig.bind[bone])
        e.hide_viewport = True
        return e

    def _controls(s):
        pb = s.arm.pose.bones
        s.item = s.empty("Item", None, 8)
        c = pb["Item"].constraints.new("COPY_TRANSFORMS"); c.target = s.follow("Item", s.item)
        if s.kind == "book":
            s.cover = s.empty("Cover", s.item, 5)
            s.cover.location = (SPINE_X, 0, 0)
            c = pb["Book Cover"].constraints.new("COPY_TRANSFORMS"); c.target = s.follow("Book Cover", s.cover)
        s.hand, s.free, s.grip, s.lid, s.pole = {}, {}, {}, {}, {}
        for d in "RL":
            s.free[d] = s.empty(f"Free {d}", None, 4)
            s.grip[d] = s.empty(f"Grip {d}", s.item, 4)
            s.lid[d] = s.empty(f"Cover Grip {d}", s.cover, 4) if s.kind == "book" else None
            h = s.hand[d] = s.empty(f"Hand {d}", None, 6, "CUBE")
            for t in (s.free[d], s.grip[d], s.lid[d]):
                if t:
                    k = h.constraints.new("COPY_TRANSFORMS"); k.name = t.name; k.target = t; k.influence = 1.0 if t is s.free[d] else 0.0
            s.pole[d] = s.empty(f"Elbow {d}", None, 3, "SPHERE")
            s.pole[d].location = (36 if d == "R" else -36, -12, 62)
            bone = s.follow(B("Hand", d), h)
            s._ik(B("UpperArm", d), B("Forearm", d), h, s.pole[d])
            k = pb[B("Hand", d)].constraints.new("COPY_ROTATION"); k.target = bone
            # (the forearm's twist: the exporter works it out exactly, this is for the eye)
        s.foot, s.knee = {}, {}
        for d in "RL":
            f = s.foot[d] = s.empty(f"Foot {d}", None, 5, "CUBE")
            x = 1 if d == "R" else -1
            yaw = ypr(0, 10 if d == "R" else 14)        # the rest turns them out by about 15 degrees already
            m = rigid(yaw @ REST[B("Foot", d)][:3, :3], [x * 8.6, -5.5 if d == "R" else -1.5, REST[B("Foot", d)][2, 3]])
            if d == "L":
                m[:3, :3] = ypr(0, -10) @ REST[B("Foot", d)][:3, :3]
            s.put(f, m)
            s.knee[d] = s.empty(f"Knee {d}", None, 3, "SPHERE"); s.knee[d].location = (x * 13, 45, 40)
            bone = s.follow(B("Foot", d), f)
            s._ik(B("Thigh", d), B("Calf", d), f, s.knee[d])
            k = pb[B("Foot", d)].constraints.new("COPY_ROTATION"); k.target = bone
        s._straighten()

    def _ik(s, upper, lower, target, pole):
        p = s.arm.pose.bones[lower]
        k = p.constraints.new("IK")
        k.target, k.pole_target, k.chain_count, k.use_stretch = target, pole, 2, False
        k.iterations = 500
        p.lock_ik_y = p.lock_ik_z = True
        return k

    def put(s, o, m):
        q = M4(m).to_quaternion()
        o.location, o.rotation_quaternion = M4(m).to_translation(), q

    def _straighten(s):
        """the pole's angle: so that the joint bends about its own hinge (the bones' x axis)"""
        for d in "RL":
            s.put(s.free[d], rigid(hand_axes([0, 1, 0.1], [0, 0, 1]), [14 if d == "R" else -14, 20, 90]))
        for d in "RL":
            for a, b, c in (("UpperArm", "Forearm", "Hand"), ("Thigh", "Calf", "Foot")):
                u, l, e = B(a, d), B(b, d), B(c, d)
                k = next(x for x in s.arm.pose.bones[l].constraints if x.type == "IK")
                p0 = [REST[n][:3, 3] for n in (u, l, e)]
                hinge = np.cross(p0[1] - p0[0], p0[2] - p0[1])
                sign = np.sign(hinge @ s.fig.bind[l][:3, 0])
                for _ in range(3):
                    s.refresh()
                    pb = s.arm.pose.bones
                    A, Bm, C_ = (N4(pb[n].matrix) for n in (u, l, e))
                    y = unit(Bm[:3, 3] - A[:3, 3])
                    want = np.cross(y, unit(N4(s.hand[d].matrix_world)[:3, 3] - Bm[:3, 3]) if a == "UpperArm" else unit(N4(s.foot[d].matrix_world)[:3, 3] - Bm[:3, 3]))
                    # the plane the pole asks for, not where a wrong roll has put it
                    pole = np.array((s.pole if a == "UpperArm" else s.knee)[d].location)
                    end = N4((s.hand if a == "UpperArm" else s.foot)[d].matrix_world)[:3, 3]
                    want = unit(np.cross(pole - A[:3, 3], end - A[:3, 3])) * 1.0
                    have = (Bm[:3, 0]) * sign
                    have = unit(have - y * (have @ y)); w = unit(want - y * (want @ y))
                    err = math.atan2(np.cross(have, w) @ y, have @ w)
                    k.pole_angle += err
                s.refresh()

    def refresh(s):
        bpy.context.view_layer.update()

    # ---- keying (frames from 0)
    def key(s, o, path, f, index=-1):
        o.keyframe_insert(path, frame=f + 1, index=index) if index >= 0 else o.keyframe_insert(path, frame=f + 1)
        s.end = max(s.end, f)

    def move(s, o, f, m):
        """a control to a place (4x4) at a frame"""
        q = M4(m).to_quaternion()
        last = s.__dict__.setdefault("_q", {}).get(o.name)
        if last is not None and last.dot(q) < 0:
            q.negate()
        s._q[o.name] = q.copy()
        o.location, o.rotation_quaternion = M4(m).to_translation(), q
        s.key(o, "location", f); s.key(o, "rotation_quaternion", f)

    def weight(s, d, which, f, v):
        """how much a hand is on the item ('Grip') or on the cover ('Cover Grip')"""
        c = s.hand[d].constraints[f"{which} {d}"]
        c.influence = v
        s.key(c, "influence", f)

    def turn(s, bone, f, basis):
        """basis: 3x3 on top of the rest, Skyrim's bone axes"""
        X = s.fig.bind[bone][:3, :3].T @ REST[bone][:3, :3]
        q = M4(rigid(X @ basis @ X.T)).to_quaternion()
        last = s.__dict__.setdefault("_q", {}).get(bone)
        if last is not None and last.dot(q) < 0:
            q.negate()
        s._q[bone] = q.copy()
        p = s.arm.pose.bones[bone]
        p.rotation_quaternion = q
        s.key(p, "rotation_quaternion", f)

    def body(s, f, spine=(0, 0, 0), chest=(0, 0, 0), neck=(0, 0, 0), head=(0, 0, 0), hips=(0, 0, 0), shoulders=None):
        """absolute turns (pitch forward, yaw left, roll right, degrees); shoulders {side: (forward, up)} degrees"""
        S0, S1, S2, NK, HD = SPINE
        mid = [(a + b) / 2 for a, b in zip(spine, chest)]
        D = {S0: ypr(*spine), S1: ypr(*mid), S2: ypr(*chest), NK: ypr(*neck), HD: ypr(*head)}
        up = {S0: np.eye(3), S1: D[S0], S2: D[S1], NK: D[S2], HD: D[NK]}
        for n in SPINE:
            s.turn(n, f, REST[n][:3, :3].T @ up[n].T @ D[n] @ REST[n][:3, :3])
        p = s.arm.pose.bones[B("COM")]
        p.location = Vector(s.fig.bind[B("COM")][:3, :3].T @ np.array(hips, float))
        s.key(p, "location", f)
        for d in "RL":
            fw, hi = (shoulders or {}).get(d, (0, 0))
            x = 1 if d == "R" else -1
            n = B("Clavicle", d)
            s.turn(n, f, REST[n][:3, :3].T @ ypr(0, x * fw) @ axang([0, 1, 0], math.radians(-x * hi)) @ REST[n][:3, :3])

    def fingers(s, d, f, pose):
        for n, b in SHAPES[d].basis(np.asarray(pose, float)).items():
            s.turn(n, f, b)

    def slide(s, name, f, v, straight=False):
        if name not in s.arm.pose.bones:
            return
        p = s.arm.pose.bones[name]
        i = SLIDERS.index(name)
        p.location = Vector(s.fig.bind[name][:3, :3].T @ np.array([0, 0, v * RISE]))
        if straight:
            edit = bpy.context.preferences.edit
            was, edit.keyframe_new_interpolation_type = edit.keyframe_new_interpolation_type, "LINEAR"
        s.key(p, "location", f)
        if straight:
            edit.keyframe_new_interpolation_type = was

    def elbow(s, d, f, at):
        s.pole[d].location = at
        s.key(s.pole[d], "location", f)

    def cover_angle(s, f, opened):
        a = (1 - opened) * math.pi
        s.cover.rotation_quaternion = Quaternion((math.cos(a / 2), 0, math.sin(a / 2), 0))
        s.key(s.cover, "rotation_quaternion", f)

    # ---- out of Blender
    def bake(s, shown=(0, 9999)):
        """per frame: bone -> world matrix in Skyrim's own axes"""
        out = []
        for f in range(s.end + 1):
            s.sc.frame_set(f + 1)
            pb = s.arm.pose.bones
            W = {}
            for n in s.fig.bones:
                m = N4(pb[n].matrix)
                m[:3, :3] /= np.linalg.norm(m[:3, 0])
                W[n] = m @ np.linalg.inv(s.fig.bind[n]) @ s.fig.rest[n]
            for d in "RL":
                fo, ha = B("Forearm", d), B("Hand", d)
                rel = REST[fo][:3, :3].T @ REST[ha][:3, :3]
                T = W[fo][:3, :3].T @ W[ha][:3, :3] @ rel.T
                ax = unit(np.linalg.inv(REST[fo])[:3, :3] @ (REST[ha][:3, 3] - REST[fo][:3, 3]))
                q = glb.quat(T)
                tw = 2 * math.atan2(np.array(q[:3]) @ ax, q[3])
                for i, share in ((1, .66), (2, .33)):
                    t = B(f"ForearmTwist{i}", d)
                    W[t] = W[fo] @ rigid(axang(ax, tw * share)) @ np.linalg.inv(REST[fo]) @ REST[t]
            if not shown[0] <= f <= shown[1]:
                small = np.diag([.01, .01, .01, 1.0])
                if "Book Cover" in W:
                    rel = np.linalg.inv(W["Item"]) @ W["Book Cover"]
                    W["Book Cover"] = W["Item"] @ small @ rel
                W["Item"] = W["Item"] @ small
            out.append(W)
        return out
