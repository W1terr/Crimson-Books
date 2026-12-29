"""Shared by the Blender scripts and the hand fitting: Skyrim's skeleton, small matrix helpers, how the book and the letter move."""
import json, math, os
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
SKY = json.load(open(os.path.join(HERE, "data", "skyrim.json")))
BONES, PARENT = SKY["bones"], SKY["parent"]
REST = {n: np.array(m) for n, m in SKY["rest"].items()}
FPS = 30.0
BOOK_SCALE = 0.96448  # the mod shows a book in this size in the hands
SPINE_X = -9.28 * BOOK_SCALE
PAGE = 18.23 * BOOK_SCALE
_mesh = None


def meshes():
    """preview meshes of the vanilla body, book and letter (dump.py; the game's own, not part of this repository)"""
    global _mesh
    if _mesh is None:
        _mesh = np.load(os.path.join(HERE, "data", "meshes.npz"))
    return _mesh


def B(name, side=None):
    """short name -> the skeleton's"""
    if side:
        if name.startswith("Finger"):
            return f"NPC {side} {name} [{side}F{name[6:]}]"
        return next(n for n in BONES if n.startswith(f"NPC {side} {name} ["))
    return next(n for n in BONES if n.startswith(f"NPC {name} ["))


def unit(v):
    return v / np.linalg.norm(v)


def axang(axis, a):
    x, y, z = unit(np.asarray(axis, float))
    k = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + math.sin(a) * k + (1 - math.cos(a)) * k @ k


def rotvec(v):
    a = np.linalg.norm(v)
    return np.eye(3) if a < 1e-9 else axang(v / a, a)


def ypr(pitch=0, yaw=0, roll=0):
    """degrees, Skyrim's axes, for someone facing +y: pitch forward / down, yaw to the left, roll to the right"""
    p, y, r = np.radians([pitch, yaw, roll])
    return axang([0, 0, 1], y) @ axang([1, 0, 0], -p) @ axang([0, 1, 0], r)


def rigid(R=None, t=(0, 0, 0)):
    m = np.eye(4)
    if R is not None:
        m[:3, :3] = R
    m[:3, 3] = t
    return m


def hand_axes(fingers, palm):
    """the hand bone's rotation from where the fingers point and where the palm looks"""
    z = unit(np.asarray(fingers, float))
    y = -np.asarray(palm, float)
    y = unit(y - z * (y @ z))
    return np.stack([np.cross(y, z), y, z], 1)


def smooth(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def ease(t, a, b):
    """smoother step from a to b"""
    x = np.clip((t - a) / (b - a), 0, 1)
    return x ** 3 * (x * (6 * x - 15) + 10)


# ---- the Book Menu's models: the same bones in every vanilla book and letter. Closed and open are given by the models' shape (a cover
# lies flat), how they get there is made here.
def _locals(kind):
    m = SKY[kind]
    rest = {n: np.array(m["rest"][n]) for n in m["bones"]}
    par = {n: m["bones"][p] if p >= 0 else None for n, p in zip(m["bones"], m["parent"])}
    return m["bones"], par, rest


# a journal's strap: the models have it closed over the front cover; in the hands it is folded back behind the book, under the fingers
# (degrees about its bones' own z; Reader.cpp closes it again where the book lies in the world)
STRAP = {"Book Flap1": 192.0, "Book Flap2": 115.0, "Book Flap3": 52.0}


def _turn(kind, angles, moves=None):
    """bone -> degrees about its own y (the angle itself, not on top of the rest), the others as at rest; world matrices"""
    names, par, rest = _locals(kind)
    out = {}
    for n in names:
        L = rest[n] if par[n] is None else np.linalg.inv(rest[par[n]]) @ rest[n]
        if n in angles:
            L = L.copy()
            L[:3, :3] = axang([0, 1, 0], math.radians(angles[n]))
        if n in STRAP and kind != "letter":
            L = L.copy()
            L[:3, :3] = L[:3, :3] @ axang([0, 0, 1], math.radians(STRAP[n]))
        if moves and n in moves:
            L = L.copy()
            L[:3, 3] += moves[n]
        out[n] = L if par[n] is None else out[par[n]] @ L
    return out


OVER = (-82.0, -70.0, -39.0)  # a leaf on the left: round the gutter, then flat
LEAF = ["Book TurnPage%d" % i for i in range(1, 11)]
COVER_LEAF = ["Book CoverPage Turn1", "Book CoverPage Turn2", "Book CoverPage Turn3", "Book CoverPage Turn04", "Book CoverPage Turn05", "Book CoverPage Turn06"]


def book_pose(cover, bend=0.0, leaf=None):
    """cover: 0 closed .. 1 open; bend: how far the first page hangs behind the cover (degrees at its outer joints); leaf: the turning page's angles"""
    c = cover
    a = {"Book Front1": -36.1 - 94.9 * c, "Book Front2": 36.3 - 95.6 * c}
    for i, n in enumerate(COVER_LEAF):
        a[n] = OVER[i] * c + bend * (0.55, 0.3, 0.15)[i] if i < 3 else -bend * (0.4, 0.35, 0.25)[i - 3]
    if leaf is not None:
        a.update(zip(LEAF, leaf))
    return _turn("book", a, {"Book Pages": [-0.41 * float(smooth(c * 2)), 0, 0]})


def opening_cover(t):
    return float(0.93 * ease(t, 0.0, 0.8) + 0.07 * ease(t, 0.55, 1.0))


def closing_cover(t):
    return 1 - float(0.1 * ease(t, 0, 0.35) + 0.9 * ease(t, 0.06, 1.0))


def opening(t):
    """0..1 -> pose: the cover is lifted, swings over and lies down a little softer than it came"""
    return book_pose(opening_cover(t), 26 * math.sin(math.pi * float(ease(t, 0.05, 0.98))))


def closing(t):
    return book_pose(closing_cover(t), 7 * math.sin(math.pi * float(ease(t, 0.0, 0.95))))


def _leaf(t):
    """how far a turning page is over (0..1) and how far its outer half hangs behind (degrees, all joints together)"""
    over = 0.2 * float(ease(t, 0.0, 0.2)) + 0.8 * (0.6 * t + 0.4 * float(ease(t, 0.04, 1.0)))
    hang = 100.0 * float(ease(t, 0.0, 0.17) * (1 - 0.55 * ease(t, 0.2, 0.8) - 0.45 * ease(t, 0.6, 0.92)))
    return over, hang


HANG = np.array([0.18, 0.18, 0.17, 0.15, 0.13, 0.11, 0.08])        # which joint has how much of it


def leaf_forward(t):
    """the page's ten joints: it bows up in the middle, the edge under the fingers comes after it"""
    over, hang = _leaf(t)
    return [o * over for o in OVER] + list(hang * HANG)


def leaf_back(t):
    over, hang = _leaf(t)
    return [o * (1 - over) for o in OVER] + list(-hang * HANG)


def letter_pose(open_):
    """0 folded in half .. 1 open: the crease gives first, then the sheet's halves come apart and settle"""
    f = 1 - open_
    return _turn("letter", {"Note Fold1": -90.0 - 60.4 * f, "Note Fold2": -60.4 * f, "Note Fold3": -60.4 * f})


def unfolding(t):
    return letter_pose(float(0.12 * ease(t, 0, 0.35) + 0.94 * ease(t, 0.08, 0.82) - 0.06 * ease(t, 0.78, 1.0)))


def held_half(pose):
    """the letter's lower half is the one that swings in the model: how to move the whole letter so that this half stays in the hand"""
    return letter_pose(1.0)["Note Fold3"] @ np.linalg.inv(pose["Note Fold3"])


def skinned(k, bones, rest, pose):
    """vertices of preview mesh k on posed bones"""
    m = meshes()
    V, w, j = m[f"v{k}"], m[f"w{k}"], m[f"j{k}"]
    M = np.stack([pose[n] @ np.linalg.inv(rest[n]) for n in bones])
    P = np.c_[V, np.ones(len(V))]
    return sum(w[:, [i]] * np.einsum("nij,nj->ni", M[j[:, i]], P)[:, :3] for i in range(4))


def model_mesh(kind, pose):
    """[(name, vertices, triangles)] in the item's space (kind: book, thin, letter)"""
    names, _, rest = _locals(kind)
    out = []
    for k in SKY[kind]["shapes"]:
        v = skinned(k, names, rest, pose)
        if kind == "letter":
            h = held_half(pose)
            v = (v @ h[:3, :3].T + h[:3, 3]) * [-1, -1, 1]
        else:
            v = v * BOOK_SCALE
        out.append((SKY["meshes"][k]["name"], v, meshes()[f"t{k}"]))
    return out
