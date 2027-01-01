"""The reading animations: posed and keyed by hand on the control rig (rig.py), 30 frames a second, at the speed the mod plays them.
blender -b --factory-startup -P clips.py [-- names]  ->  out/<name>.blend (to look at and change) and out/<name>.glb (for the mod)
Directions: x to the reader's right, y ahead, z up. A hand: where the wrist is, where the fingers point, where the palm looks."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rig import *


def lay(at, tilt, yaw=0, roll=0, about=(0, 0, 0)):
    """an item leaning back by tilt, a point of it at a place"""
    R = axang([0, 0, 1], math.radians(yaw)) @ axang([1, 0, 0], math.radians(tilt)) @ axang([0, 0, 1], math.radians(roll))
    return rigid(R, np.array(at, float) - R @ np.array(about, float))


def hand(at, fingers, palm):
    return rigid(hand_axes(fingers, palm), at)


def grip(name):
    return np.array(G[name]["hand"])


def curl(name):
    return np.array(G[name]["pose"])


def held(name, H):
    """the item in a hand that is somewhere"""
    return H @ np.linalg.inv(grip(name))


def shape(k, m, spread=0.0, thumb=(0, 0, 0)):
    """loose fingers: the little one bends the most"""
    out = []
    for i in range(4):
        out += [k * (0.8 + 0.14 * i), m * (0.8 + 0.14 * i), spread * (i - 1.4)]
    return np.array(out + list(thumb), float)


SHEET = 0.1           # the letter's middle layer, in front of its own plane
SPINE_AT = (SPINE_X, 0, 0)
LOOSE = shape(0.32, 0.55, 0.0, (0.2, 0.0, 0.15))
OPEN_HAND = shape(0.1, 0.2, 0.04, (-0.1, -0.1, 0.0))
REACH = shape(0.18, 0.3, 0.03, (0.0, 0.0, 0.1))

# ---- where things are while they're read
def vee(at, tilt, yaw, up, roll=0):
    """the open book, its spine at a place, the right half raised by so many degrees"""
    return lay(at, tilt, yaw, roll) @ rigid(axang([0, 1, 0], math.radians(-up))) @ rigid(None, (-SPINE_X, 0, 0))


BOOK = vee((-3.0, 28.5, 96.5), 37, 2, -6)         # the left hand below its spine, the right side a little lower
SHUT = lay((-2.5, 26.5, 97.0), 55, 6, 0)
LETTER = lay((1.8, 27.0, 101.5), 60, 0, 0)
READ = dict(spine=(0.5, 0, 0), chest=(6, 5, 0), neck=(18, 2, 0), head=(29, 0, 0), hips=(0.8, -3, -1.5), shoulders={"R": (8, 0), "L": (8, 0)})
READ_NOTE = dict(spine=(0.5, 0, 0), chest=(5.5, 1, 0.5), neck=(16, -2, 0), head=(26, -3, 1), hips=(0.8, -3, -1.5), shoulders={"R": (9, 0.5), "L": (2, -1)})
STAND = dict(spine=(0, 0, 0), chest=(1, 0, 0), neck=(6, 0, 0), head=(3, 0, 0), hips=(0.8, -2, -1.0), shoulders={"R": (0, -1), "L": (0, -1)})

# ---- free hands
SIDE_R = hand((18.0, -1.0, 69.5), (0.05, 0.2, -1), (-0.8, -0.58, -0.15))
SIDE_L = hand((-18.0, -1.0, 69.5), (-0.05, 0.2, -1), (0.8, -0.58, -0.15))


def set_(at, y, z, about=(0, 0, 0)):
    """an item by its axes: where its upper edge points and where its front looks, a point of it at a place"""
    y = unit(np.asarray(y, float)); z = np.asarray(z, float); z = unit(z - y * (z @ y))
    R = np.stack([np.cross(y, z), y, z], 1)
    return rigid(R, np.array(at, float) - R @ np.array(about, float))


def body(s, f, base, **more):
    """a pose of the body, some of it changed: tuples are added"""
    p = {k: v for k, v in base.items()}
    for k, v in more.items():
        p[k] = {**p[k], **v} if isinstance(v, dict) else tuple(a + b for a, b in zip(p[k], v))
    s.body(f, **p)


def between(a, b, t):
    out = {}
    for k in a:
        out[k] = {d: tuple(x + (y - x) * t for x, y in zip(a[k][d], b[k][d])) for d in "RL"} if k == "shoulders" else tuple(x + (y - x) * t for x, y in zip(a[k], b[k]))
    return out


def on(s, d, name, f=0):
    """a hand holds the item from this frame on"""
    s.move(s.grip[d], f, grip(name)); s.weight(d, "Grip", f, 1); s.fingers(d, f, curl(name))


def free(s, d, f, H, pose=None):
    s.move(s.free[d], f, H)
    if pose is not None:
        s.fingers(d, f, pose)


def thumb_off(pose, much=1.0):
    """the thumb lifted out of the way"""
    p = np.array(pose, float)
    p[12] += -0.75 * much; p[13] += 0.35 * much; p[14] += -0.2 * much
    return p


# ---- one pose
L_ELBOW = (-42, -14, 58)          # the left one while that hand carries the book


def BookRead(s):
    s.elbow("L", 0, L_ELBOW)
    s.move(s.item, 0, BOOK); s.cover_angle(0, 1)
    body(s, 0, READ)
    on(s, "R", "BookOpenR"); on(s, "L", "BookOpenL")
    for n in ("Slider Holds R", "Slider Holds L", "Slider Opened", "Slider Behind R"):
        s.slide(n, 0, 1)


def NoteRead(s):
    s.move(s.item, 0, LETTER)
    body(s, 0, READ_NOTE)
    on(s, "R", "NoteR")
    free(s, "L", 0, SIDE_L, LOOSE)
    s.slide("Slider Holds R", 0, 1); s.slide("Slider Holds L", 0, 0)


# ---- the book: it hangs behind the back, the right hand brings it round to the front; the whole upper body turns after it
BEHIND = hand((9.5, -18.0, 84.0), (-0.35, -0.12, -0.93), (-0.93, -0.05, 0.35))
BEHIND_UP = hand((9.0, -18.5, 90.0), (-0.45, -0.12, -0.88), (-0.88, -0.05, 0.45))
BEHIND_OUT = hand((16.0, -17.0, 91.5), (-0.2, -0.2, -0.95), (-0.95, -0.1, 0.25))
WIDE = hand((29.0, -5.0, 92.0), (0.05, 0.9, -0.4), (-0.5, -0.42, -0.75))          # the elbow high, the book hangs from the hand
COME = lay((13.0, 22.0, 94.0), 60, -38, 20)
TURNED = dict(spine=(3, -16, 1), chest=(10, -46, 3), neck=(20, -50, 2), head=(32, -54, 3), hips=(0.6, -1.4, -1.2), shoulders={"R": (-12, 2), "L": (10, -1)})
L_FRONT = hand((1.0, 19.5, 68.5), (0.1, 0.45, -0.88), (0.35, -0.9, -0.2))       # where the left hand swings to meanwhile


def BookOut(s):
    END, TAKE = 50, 18
    free(s, "R", 0, SIDE_R, LOOSE)
    free(s, "R", 6, hand((22.5, 5.0, 74.0), (0.35, 0.45, -0.82), (-0.75, -0.35, -0.5)), REACH)
    free(s, "R", 12, hand((24.0, -7.0, 90.5), (0.3, 0.88, -0.35), (-0.85, 0.3, -0.45)), REACH)
    free(s, "R", 15, hand((19.0, -11.0, 82.0), (-0.1, -0.15, -0.98), (-0.95, 0.1, 0.1)), REACH)
    free(s, "R", TAKE, BEHIND, REACH)
    s.move(s.grip["R"], 0, grip("BookClosedR")); s.weight("R", "Grip", TAKE, 0); s.weight("R", "Grip", TAKE + 1, 1); s.fingers("R", TAKE + 1, curl("BookClosedR"))
    for f, H in ((TAKE, BEHIND), (22, BEHIND_UP), (26, BEHIND_OUT), (31, WIDE)):
        s.move(s.item, f, held("BookClosedR", H))
    s.move(s.item, 37, COME); s.move(s.item, 43, SHUT @ rigid(None, (2.2, 0.5, 0.6))); s.move(s.item, END, SHUT)
    s.cover_angle(0, 0)
    for f, e in ((0, (40, -30, 70)), (12, (30, -65, 90)), (18, (15, -90, 105)), (25, (22, -80, 118)), (31, (38, -66, 142)), (35, (45, -22, 104)), (39, (46, -12, 72)), (45, (38, -12, 62))):
        s.elbow("R", f, e)
    free(s, "L", 0, SIDE_L, LOOSE); free(s, "L", 7, hand((-15.5, 6.0, 69.0), (0.02, 0.3, -0.95), (0.7, -0.68, -0.1)), LOOSE)
    free(s, "L", 14, hand((-7.0, 14.0, 68.0), (0.1, 0.45, -0.88), (0.45, -0.85, -0.2))); free(s, "L", 19, L_FRONT); free(s, "L", 24, hand((-5.0, 15.0, 68.0), (0.1, 0.42, -0.9), (0.45, -0.85, -0.15)))
    free(s, "L", 32, hand((-18.5, 5.0, 69.5), (0, 0.28, -0.95), (0.75, -0.62, -0.1))); free(s, "L", 40, SIDE_L, LOOSE); free(s, "L", END, SIDE_L, LOOSE)
    body(s, 0, STAND)
    body(s, 6, STAND, spine=(0.5, -3, 0), chest=(1, -9, 1), neck=(3, -14, 0), head=(9, -20, 0), shoulders={"R": (4, 0)})
    body(s, 13, between(STAND, TURNED, 0.8), shoulders={"R": (-2, 0)})
    body(s, 19, TURNED); body(s, 25, between(STAND, TURNED, 0.95))
    body(s, 32, between(STAND, TURNED, 0.3), neck=(0, -8, 0), head=(2, -10, 0), shoulders={"R": (6, 5)})
    body(s, 39, between(STAND, READ, 0.7), neck=(-2, -5, 0), head=(-2, -7, 0))
    body(s, END, READ, chest=(-1, -1, 0), neck=(-1, -1, 0), head=(0, -1, 0))
    s.slide("Slider Holds R", TAKE - 1, 0); s.slide("Slider Holds R", TAKE, 1); s.slide("Slider Holds L", 0, 0); s.slide("Slider Opened", 0, 0); s.slide("Slider Behind R", 0, 1); s.slide("Slider Book Time", 0, 0)
    return TAKE, 999


COVER = [(17, 0), (20, 0.05), (23, 0.22), (26, 0.29), (29, 0.42), (32, 0.56), (35, 0.73), (38, 0.88), (42, 1.0)]        # frame, how far open


def through(keys, f):
    """hand-set values joined by a smooth line that never overshoots"""
    F, V = [k[0] for k in keys], [np.array(k[1:], float) for k in keys]
    if f <= F[0]:
        return V[0]
    if f >= F[-1]:
        return V[-1]
    i = max(k for k in range(len(F)) if F[k] <= f); h = F[i + 1] - F[i]; t = (f - F[i]) / h

    def slope(k):
        if k in (0, len(F) - 1):
            return V[0] * 0
        a, b = (V[k] - V[k - 1]) / (F[k] - F[k - 1]), (V[k + 1] - V[k]) / (F[k + 1] - F[k])
        return np.where(a * b > 0, 2 * a * b / np.where(a + b == 0, 1, a + b), 0)
    return (2*t**3 - 3*t**2 + 1) * V[i] + (t**3 - 2*t**2 + t) * h * slope(i) + (3*t**2 - 2*t**3) * V[i + 1] + (t**3 - t**2) * h * slope(i + 1)


CLOSE = [(0, 1.0), (2, 0.94), (4, 0.85), (6, 0.67), (8, 0.46), (10, 0.2), (12, 0.05), (14, 0.0)]


def moment(opened, course=None):
    """when the model's own opening is so far open"""
    a, b = 0.0, 1.0
    if opened <= 0 or opened >= 1:
        return float((opened > 0) == (course is None))
    for _ in range(30):
        m = (a + b) / 2
        a, b = (m, b) if (opening_cover(m) < opened if course is None else course(m) > opened) else (a, m)
    return a


def under(cover, much=0.45):
    """the left hand that carries the book from below, by the spine: it turns a part of the way with the cover (item space)"""
    left = min((1 - cover) * 180, 90) * much
    deep = float(smooth((0.75 - cover) / 0.6))
    H = grip("BookOpenL"); H[:3, :3] = axang([0, 0, 1], math.radians(-24 * deep)) @ H[:3, :3]
    return rigid(None, (4.8 * deep, -0.4 * deep, -1.1 * deep)) @ rigid(None, SPINE_AT) @ rigid(axang([0, 1, 0], math.radians(left))) @ rigid(None, (-SPINE_X, 0, 0)) @ H


def BookOpen(s):
    A, Z, END = COVER[0][0], COVER[-1][0], 44        # the cover starts to move; it lies; everything rests
    c = lambda f: float(through(COVER, f)[0])
    on(s, "R", "BookClosedR")
    s.fingers("R", A, curl("BookClosedR")); s.fingers("R", A + 5, thumb_off(curl("BookClosedR"), 0.35)); s.fingers("R", A + 12, thumb_off(curl("BookOpenR"), 0.35)); s.fingers("R", A + 18, curl("BookOpenR"))
    s.move(s.grip["R"], A, grip("BookClosedR")); s.move(s.grip["R"], A + 12, grip("BookOpenR"))
    sh = (SHUT @ np.array([SPINE_X, 0, 0, 1]))[:3]
    # the spine's place, lean, yaw, the right half raised, roll: it comes down nearly flat, opens like a V while it rises again
    way = [(0, *sh, 55, 6, 0, 0), (5, sh[0], sh[1] + 0.4, sh[2] - 0.6, 52, 6, 0, 0), (11, -11.0, 27.0, 95.0, 46, 6, 0, 1), (17, -10.5, 27.8, 92.0, 36, 6, 0, 2), (20, -9.0, 28.2, 89.0, 23, 6, 9, 1), (23, -6.0, 28.5, 84.5, 14, 5, 40, 0),
           (26, -4.0, 28.5, 83.5, 13, 4, 63, 0), (29, -3.0, 28.5, 86.5, 18, 3, 56, 0), (32, -2.8, 28.5, 90.5, 25, 2, 42, 0), (37, -2.9, 28.5, 95.8, 34, 2, 17, 0), (Z, -3.0, 28.5, 96.6, 37, 2, -4, 0), (END, -3.0, 28.5, 96.5, 37, 2, -6, 0)]
    for f in sorted({k[0] for k in way} | set(range(A, Z, 2))):
        v = through(way, f); s.move(s.item, f, vee(v[:3], v[3], v[4], v[5], v[6]))
    # the left hand from the side to below the spine; the cover comes down into it
    free(s, "L", 0, SIDE_L, LOOSE); free(s, "L", 5, hand((-18.0, 11.0, 75.0), (0.25, 0.75, -0.6), (0.85, -0.3, 0.35)), REACH)
    free(s, "L", 9, SHUT @ rigid(None, (-7.0, -5.0, -3.0)) @ under(0, 0.1), OPEN_HAND)
    s.weight("L", "Grip", 7, 0); s.weight("L", "Grip", 12, 1); s.fingers("L", 12, curl("BookOpenL"))
    s.move(s.grip["L"], 0, rigid(None, (-5, -4.5, -2.5)) @ under(0, 0.1)); s.move(s.grip["L"], 7, rigid(None, (-4, -4, -2)) @ under(0, 0.1)); s.move(s.grip["L"], 11, under(0, 0.1))
    for f in range(A, Z + 1):
        if f == Z or (f - A) % 2 == 0:
            s.cover_angle(f, c(f)); s.move(s.grip["L"], f, under(c(f), 0.1 + 0.35 * float(ease(f, A, A + 9))))
    s.cover_angle(0, 0); s.cover_angle(END, 1); s.move(s.grip["L"], END, under(1))
    s.elbow("L", 0, (-38, -20, 66)); s.elbow("L", 12, L_ELBOW); s.elbow("L", END, L_ELBOW)
    s.elbow("R", 0, (38, -12, 62)); s.elbow("R", 24, (48, -8, 76)); s.elbow("R", END, (36, -12, 62))
    for f in [0, *range(A, Z + 1), END]:
        s.slide("Slider Book Time", f, moment(c(f)), True)
    s.slide("Slider Opened", A, 0); s.slide("Slider Opened", A + 14, 1)
    s.slide("Slider Holds R", 0, 1); s.slide("Slider Behind R", 0, 1); s.slide("Slider Holds L", 8, 0); s.slide("Slider Holds L", 13, 1)
    body(s, 0, READ, chest=(-1, -1, 0), neck=(-1, -1, 0), head=(0, -1, 0))
    body(s, 11, READ, chest=(1, -3, 0), neck=(1, -1, 0), head=(2, -3, 0), shoulders={"L": (12, 0)})
    body(s, 24, READ, chest=(1.5, -1, 0), neck=(2, 0, 0), head=(5, 0, 0))
    body(s, END, READ)


def BookClose(s):
    Z, END = CLOSE[-1][0], 29
    c = lambda f: float(through(CLOSE, f)[0])
    on(s, "R", "BookOpenR")
    s.fingers("R", 0, curl("BookOpenR")); s.fingers("R", 5, thumb_off(curl("BookOpenR"), 0.8)); s.fingers("R", 11, thumb_off(curl("BookClosedR"), 0.8)); s.fingers("R", 15, curl("BookClosedR"))
    s.move(s.grip["R"], 2, grip("BookOpenR")); s.move(s.grip["R"], 13, grip("BookClosedR"))
    s.elbow("L", 0, L_ELBOW); s.elbow("L", 10, L_ELBOW); s.elbow("L", 24, (-38, -20, 66))
    # the left hand below lifts the cover over, the book dips and turns towards it
    s.move(s.item, 0, BOOK)
    s.move(s.item, 3, vee((-5.2, 28.3, 95.6), 34, 13, 3)); s.move(s.item, 6, vee((-6.0, 28.0, 92.5), 31, 10, 10, -2)); s.move(s.item, 9, vee((-7.6, 27.5, 89.5), 32, 6, 27, -5))
    s.move(s.item, 12, vee((-10.0, 27.0, 88.5), 38, 4, 17, -8)); s.move(s.item, 16, vee((-10.5, 26.6, 92.0), 41, 5, 3, 3)); s.move(s.item, 20, vee((-10.8, 26.5, 94.8), 47, 6, 0, 3))
    s.move(s.item, 24, SHUT @ rigid(None, (0, 0.4, 0.2))); s.move(s.item, END, SHUT)
    for f in range(0, Z + 1):
        s.cover_angle(f, c(f))
    s.cover_angle(END, 0)
    s.weight("L", "Grip", 0, 1); s.weight("L", "Grip", 11, 1); s.weight("L", "Grip", 16, 0)
    s.fingers("L", 0, curl("BookOpenL")); s.fingers("L", 12, curl("BookOpenL")); s.fingers("L", 18, REACH)
    for f in range(0, 11, 2):
        s.move(s.grip["L"], f, under(c(f), 0.45))
    s.move(s.grip["L"], 12, under(0, 0.3)); s.move(s.grip["L"], 16, rigid(None, (-6, -4, -2)) @ under(0, 0.2))
    free(s, "L", 11, hand((-19.0, 17.0, 84.0), (0.5, 0.8, 0.0), (0.7, -0.3, 0.6))); free(s, "L", 16, hand((-20.0, 11.5, 75.5), (0.3, 0.75, -0.6), (0.9, -0.25, 0.25))); free(s, "L", 20, hand((-19.5, 5.0, 70.5), (0.05, 0.45, -0.9), (0.9, -0.4, 0.05)), LOOSE); free(s, "L", 26, SIDE_L, LOOSE); free(s, "L", END, SIDE_L, LOOSE)
    for f in [*range(0, Z + 1), END]:
        s.slide("Slider Book Time", f, moment(c(f), closing_cover), True)
    s.slide("Slider Opened", 2, 1); s.slide("Slider Opened", 11, 0)
    s.slide("Slider Holds R", 0, 1); s.slide("Slider Behind R", 0, 1); s.slide("Slider Holds L", 11, 1); s.slide("Slider Holds L", 15, 0)
    body(s, 0, READ)
    body(s, 9, READ, chest=(1, -1, 0), neck=(1, 0, 0), head=(2, 0, 0))
    body(s, 17, READ, chest=(0.5, -3, 0), neck=(0, -2, 0), head=(1, -3, 0), shoulders={"L": (4, 0)})
    body(s, END, READ, chest=(-1, -1, 0), neck=(-1, -1, 0), head=(0, -1, 0))


def BookIn(s):
    END, GONE = 46, 21
    s.cover_angle(0, 0)
    on(s, "R", "BookClosedR")
    s.move(s.item, 0, SHUT); s.move(s.item, 4, lay((1.0, 27.0, 97.0), 54, -2, 4)); s.move(s.item, 8, lay((17.5, 20.5, 94.0), 58, -36, 20))
    AWAY = hand((5.0, -19.0, 85.0), (-0.2, 0.0, -0.97), (-0.97, -0.1, 0.2))
    for f, H in ((11, hand((30.0, 9.0, 94.0), (0.05, 0.95, -0.2), (-0.5, -0.25, -0.83))), (14, hand((22.0, -6.0, 85.0), (0.0, 0.75, -0.65), (-0.45, -0.55, -0.7))), (17, hand((13.0, -17.0, 84.0), (-0.25, 0.2, -0.94), (-0.88, -0.42, 0.15))), (GONE, AWAY)):
        s.move(s.item, f, held("BookClosedR", H))
    s.weight("R", "Grip", GONE, 1); s.weight("R", "Grip", GONE + 1, 0)
    free(s, "R", GONE, AWAY); s.fingers("R", GONE, curl("BookClosedR")); s.fingers("R", GONE + 4, REACH)
    free(s, "R", 26, hand((13.0, -14.5, 80.0), (-0.2, -0.1, -0.97), (-0.95, 0, 0.2))); free(s, "R", 31, hand((22.5, -3.5, 73.0), (0.05, 0.05, -1), (-0.95, -0.2, 0))); free(s, "R", 36, hand((21.0, 1.0, 69.5), (0.15, 0.25, -0.95), (-0.85, -0.5, -0.15)), LOOSE); free(s, "R", END, SIDE_R, LOOSE)
    for f, e in ((0, (38, -12, 62)), (5, (44, -12, 74)), (8, (48, -18, 92)), (11, (42, -35, 118)), (14, (28, -75, 110)), (18, (15, -90, 100)), (30, (34, -60, 85)), (END, (40, -30, 70))):
        s.elbow("R", f, e)
    free(s, "L", 0, SIDE_L, LOOSE); free(s, "L", 7, hand((-18.0, 3.0, 69.5), (0, 0.28, -0.95), (0.75, -0.62, -0.1))); free(s, "L", 14, hand((-7.0, 13.5, 68.0), (0.1, 0.45, -0.88), (0.45, -0.85, -0.2))); free(s, "L", 20, L_FRONT); free(s, "L", 25, hand((-4.0, 15.5, 67.5), (0.1, 0.42, -0.9), (0.4, -0.88, -0.15)))
    free(s, "L", 32, hand((-19.0, 4.0, 69.0), (-0.1, 0.28, -0.95), (0.75, -0.62, -0.1))); free(s, "L", END, SIDE_L, LOOSE)
    body(s, 0, READ, chest=(-1, -1, 0), neck=(-1, -1, 0), head=(0, -1, 0))
    body(s, 5, between(STAND, READ, 0.7), chest=(0, -5, 0), neck=(0, -10, 0), head=(0, -14, 0))
    body(s, 10, between(STAND, TURNED, 0.5), neck=(0, -10, 0), head=(0, -14, 0), shoulders={"R": (8, 5)})
    body(s, 16, TURNED); body(s, 21, TURNED, chest=(0, -2, 0)); body(s, 26, between(STAND, TURNED, 0.9))
    body(s, 32, between(STAND, TURNED, 0.3)); body(s, 38, STAND, chest=(0, 2, 0)); body(s, END, STAND)
    s.slide("Slider Holds R", GONE, 1); s.slide("Slider Holds R", GONE + 2, 0); s.slide("Slider Holds L", 0, 0); s.slide("Slider Opened", 0, 0); s.slide("Slider Behind R", 0, 1); s.slide("Slider Book Time", 0, 1)
    return -1, GONE


# ---- a spell tome: the hands let go, the open book hangs in the air by itself and is gone at the end
def TomeFloat(s):
    LET, AWAY, GONE, END = 7, 30, 108, 140          # the fingers let go; the hands rest beside it; nothing is left of the book; standing
    s.cover_angle(0, 1)
    on(s, "R", "BookOpenR"); on(s, "L", "BookOpenL")
    s.elbow("L", 0, L_ELBOW); s.elbow("R", 0, (36, -12, 62))
    # it lifts itself out of the hands, higher and a little further away, and sways
    at = np.array([-3.0, 28.5, 96.5])
    for f, d, tilt, yaw, up, roll in ((0, (0, 0, 0), 37, 2, -6, 0), (5, (0, 0, 0.25), 37, 2, -6, 0), (14, (0.1, 0.6, 2.4), 39, 2, -3.5, 0.5), (26, (0.1, 1.5, 5.6), 43, 1, -1.5, 1.2),
                                      (40, (0, 2.0, 7.6), 46, 0, -1, 0.4), (56, (0, 2.1, 7.3), 47, -0.5, -1, -0.8), (74, (0, 2.2, 8.3), 47, 0, -1, -0.3), (92, (0, 2.2, 8.8), 48, 0.5, -1, 0.6), (GONE, (0, 2.3, 9.8), 48, 0, -1, 0)):
        s.move(s.item, f, vee(at + d, tilt, yaw, up, roll))
    # the fingers open, the hands sink out from under it and part, the palms still up; when it is gone they go down
    for d, x in (("R", 1), ("L", -1)):
        g = "BookOpen" + d
        s.weight(d, "Grip", 3, 1); s.weight(d, "Grip", 12, 0)
        s.fingers(d, 2, curl(g)); s.fingers(d, LET, thumb_off(curl(g), 0.8)); s.fingers(d, 15, OPEN_HAND)
        lag = 0 if d == "R" else 2
        start = BOOK @ grip(g)
        low = start.copy(); low[:3, 3] += (x * 1.6, -0.6, -1.8)
        free(s, d, 3, start); free(s, d, 11, low)
        free(s, d, 19 + lag, hand((x * 17.0, 23.5, 87.5), (-x * 0.12, 0.93, 0.05), (-x * 0.62, -0.1, 0.78)))
        free(s, d, AWAY + lag, hand((x * 19.5, 20.0, 84.0), (x * 0.1, 0.97, -0.02), (-x * 0.55, -0.08, 0.84)), shape(0.16, 0.26, 0.05, (-0.12, -0.1, 0.0)))
        free(s, d, 62 + lag, hand((x * 20.3, 19.6, 84.9), (x * 0.14, 0.97, 0.03), (-x * 0.5, -0.05, 0.86)), shape(0.12, 0.2, 0.06, (-0.14, -0.1, 0.0)))
        free(s, d, 96 + lag, hand((x * 20.0, 19.2, 83.6), (x * 0.12, 0.97, -0.05), (-x * 0.55, -0.08, 0.83)), shape(0.18, 0.3, 0.04, (-0.05, -0.08, 0.05)))
        free(s, d, 112 + lag, hand((x * 20.0, 12.0, 75.0), (x * 0.06, 0.72, -0.68), (-x * 0.86, -0.3, 0.3)), LOOSE)
        free(s, d, 126 + lag, hand((x * 18.8, 2.5, 69.8), (x * 0.02, 0.32, -0.94), (-x * 0.82, -0.55, -0.1)), LOOSE)
        free(s, d, END, SIDE_R if d == "R" else SIDE_L, LOOSE)
        s.elbow(d, AWAY, (x * 40, -16, 60)); s.elbow(d, 96, (x * 40, -16, 60)); s.elbow(d, END, (x * 40, -30, 70))
        s.slide("Slider Holds " + d, 4, 1); s.slide("Slider Holds " + d, 11, 0)
    s.slide("Slider Opened", 0, 1); s.slide("Slider Behind R", 4, 1); s.slide("Slider Behind R", 11, 0)
    # the eyes follow it up
    body(s, 0, READ)
    body(s, 12, READ, chest=(-0.5, 0, 0), neck=(-1, 0, 0), head=(-2, 0, 0))
    body(s, 32, READ, spine=(-0.5, 0, 0), chest=(-4, -2, 0), neck=(-7, 0, 0), head=(-10, 0, 0), shoulders={"R": (-5, 0), "L": (-5, 0)})
    body(s, 70, READ, spine=(-0.5, 0, 0), chest=(-3.2, -3, 0), neck=(-7.5, 1, 0), head=(-12, 1, 0), shoulders={"R": (-4, 0), "L": (-4, 0)})
    body(s, 98, READ, spine=(-0.5, 0, 0), chest=(-4.5, -3, 0), neck=(-9.5, 0, 0), head=(-16, 0, 0), shoulders={"R": (-6, 0), "L": (-6, 0)})
    body(s, 118, STAND, chest=(0.8, -1, 0), neck=(1, 0, 0), head=(2, 0, 0)); body(s, END, STAND)
    return -1, GONE


# ---- the pages: the right hand turns them, forward and back, the left one keeps carrying the book
def fingers_(knuckle, middle, spread, thumb):
    return np.array([x for i in range(4) for x in (knuckle * (1 + 0.1 * i), middle * (1 + 0.1 * i), spread[i])] + list(thumb), float)


OPEN = fingers_(-0.04, -0.3, (-0.2, -0.06, 0.06, 0.17), (-0.6, -0.15, -0.1))
WIDE_OPEN = fingers_(-0.12, -0.4, (-0.24, -0.08, 0.08, 0.22), (-0.6, -0.2, -0.1))
HOOK = fingers_(0.05, 1.0, (-0.16, -0.05, 0.05, 0.14), (-0.15, 0.7, -0.5))
PULL = np.append(HOOK[:-3], (-0.1, 0.15, -0.4))        # the thumb under the page
LEAD = OPEN + np.array([-0.4, -0.15, 0, 0.05, 0.05, 0, 0.12, 0.1, 0, 0.15, 0.1, 0, 0, 0, 0])
LAY = fingers_(0.22, -0.2, (-0.16, -0.05, 0.05, 0.14), (-0.2, 0.1, 0.0)) + np.array([-0.1, -0.35, 0] + [0] * 12)
REST = fingers_(0.08, -0.25, (-0.2, -0.06, 0.06, 0.17), (-0.3, 0.05, 0.0)) + np.array([-0.05, -0.3, 0] + [0] * 12)


def turning(s, A, N, END, keys, sways, looks):
    s.elbow("L", 0, L_ELBOW)
    s.cover_angle(0, 1)
    on(s, "R", "BookOpenR"); on(s, "L", "BookOpenL")
    s.move(s.grip["R"], 1, grip("BookOpenR"))
    for f, H, pose in keys:
        s.move(s.grip["R"], f, H)
        if pose is not None:
            s.fingers("R", f, pose)
    s.move(s.grip["R"], END, grip("BookOpenR")); s.fingers("R", END, curl("BookOpenR"))
    for f in [0, *range(A, A + N + 1), END]:        # evenly: the page has its own way of moving (common.py)
        s.slide("Slider Book Time", f, min(max((f - A) / N, 0), 1), True)
    s.slide("Slider Opened", 0, 1); s.slide("Slider Holds L", 0, 1)
    s.move(s.item, 0, BOOK); s.move(s.item, END, BOOK)
    for f, at, tilt, yaw, roll in sways:
        s.move(s.item, f, vee(np.array([-3.0, 28.5, 96.5]) + at, 37 + tilt, 2 + yaw, -6, roll))
    body(s, 0, READ); body(s, END, READ)
    for f, more in looks:
        body(s, f, READ, **more)


def BookNext(s):
    A, N, END = 9, 28, 63
    OFF = thumb_off(curl("BookOpenR"), 0.8)
    # the open hand comes to the page's upper corner, the thumb on the page, the fingers behind it
    keys = [(4, hand((15.6, -5.6, 1.6), (-0.12, 0.97, -0.15), (-0.95, -0.15, -0.15)), OFF), (8, hand((14.0, -0.6, 6.4), (-0.16, 0.93, -0.32), (-0.55, -0.35, -0.76)), OPEN),
            (11, hand((12.4, 1.6, 6.4), (-0.26, 0.9, -0.36), (-0.32, -0.42, -0.85)), OPEN), (14, hand((12.2, 1.8, 7.8), (-0.3, 0.89, -0.35), (-0.34, -0.42, -0.84)), OPEN), (18, hand((11.4, 1.0, 11.2), (-0.42, 0.85, -0.32), (-0.44, -0.42, -0.79)), OPEN)]
    # over the middle with it: the first finger points up, the others and the thumb lead the page
    keys += [(20, hand((9.6, 0.6, 13.0), (-0.48, 0.84, -0.25), (-0.52, -0.42, -0.74)), OPEN), (22, hand((7.4, -0.4, 14.2), (-0.48, 0.86, -0.17), (-0.6, -0.4, -0.68)), LEAD), (24, hand((4.6, -0.8, 14.6), (-0.5, 0.85, -0.15), (-0.62, -0.38, -0.68)), LEAD),
             (26, hand((1.0, -1.6, 14.8), (-0.55, 0.82, -0.16), (-0.5, -0.38, -0.76)), LEAD), (30, hand((-6.8, -1.8, 13.8), (-0.6, 0.73, -0.33), (-0.2, -0.5, -0.84)), LAY), (33, hand((-9.8, -4.0, 11.8), (-0.58, 0.73, -0.36), (-0.08, -0.5, -0.86)), LAY)]
    # it lies: the hand rests above it a moment and goes back, opening
    keys += [(38, hand((-7.8, -4.2, 11.2), (-0.6, 0.72, -0.35), (-0.05, -0.5, -0.86)), LAY), (41, hand((-5.8, -4.2, 11.8), (-0.66, 0.69, -0.3), (-0.05, -0.45, -0.89)), REST), (44, hand((-2.8, -5.0, 11.8), (-0.68, 0.7, -0.2), (-0.1, -0.4, -0.91)), REST),
             (46, hand((-0.2, -5.0, 11.2), (-0.62, 0.78, -0.1), (-0.18, -0.3, -0.93)), OPEN), (48, hand((4.2, -5.8, 9.4), (-0.52, 0.85, 0.0), (-0.36, -0.15, -0.92)), WIDE_OPEN), (51, hand((10.0, -6.4, 5.6), (-0.12, 0.98, 0.1), (-0.88, -0.1, -0.45)), WIDE_OPEN),
             (55, hand((14.4, -7.6, 1.4), (-0.14, 0.96, -0.2), (-0.96, -0.15, 0.0)), OPEN), (END - 4, hand((14.0, -8.6, 0.4), (-0.2, 0.9, -0.38), (-0.93, -0.15, 0.2)), OFF)]
    for f, v in ((0, 1), (3, 0), (END - 5, 0), (END - 1, 1)):
        s.slide("Slider Holds R", f, v); s.slide("Slider Behind R", f, v)
    sways = [(9, (0, 0, -0.6), 0, -4, 0.5), (22, (0.4, 0.2, -0.2), -1, -7, 1.5), (32, (0.6, 0, -1.0), -2, -11, 2.5), (40, (0.6, 0, -1.2), -2, -11, 2.5), (47, (0.4, 0, -0.8), -1, -7, 1.5), (55, (0.2, 0, -0.3), 0, -3, 0.5)]
    looks = [(10, dict(chest=(0, -2, 0), neck=(0, -4, 0), head=(0, -8, 0), shoulders={"R": (4, 1)})), (24, dict(chest=(-0.5, 2, 0), neck=(-1, 0, 0), head=(-2, -1, 0), shoulders={"R": (2, 3)})),
             (37, dict(chest=(0.5, 5, 0), neck=(0, 5, 0), head=(0, 7, 0), shoulders={"R": (4, 4)})), (50, dict(chest=(0, 1, 0), neck=(0, 1, 0), head=(-1, 2, 0), shoulders={"R": (5, 1)}))]
    turning(s, A, N, END, keys, sways, looks)
    for f, e in ((0, (36, -12, 62)), (10, (46, -8, 66)), (24, (42, -8, 56)), (32, (44, -4, 72)), (40, (46, -2, 82)), (50, (44, -8, 66)), (END, (36, -12, 62))):
        s.elbow("R", f, e)


def BookPrev(s):
    A, N, END = 15, 28, 61
    OFF = thumb_off(curl("BookOpenR"), 0.8)
    # reaching over the book, the thumb goes under the left page's edge, the fingers hook over it
    keys = [(3, hand((13.6, -5.6, 1.6), (-0.15, 0.97, -0.1), (-0.92, -0.15, -0.3)), OPEN), (6, hand((8.6, -4.0, 6.0), (-0.24, 0.96, 0.1), (-0.6, -0.1, -0.78)), OPEN), (9, hand((-4.6, -0.8, 12.6), (-0.65, 0.75, 0.05), (0.05, 0.0, -1)), HOOK),
            (12, hand((-11.6, 1.8, 12.2), (-0.64, 0.76, 0.0), (0.15, 0.1, -0.98)), HOOK), (A, hand((-15.6, 2.2, 9.4), (-0.55, 0.81, -0.16), (0.2, 0.0, -0.97)), HOOK), (18, hand((-15.8, 1.8, 7.6), (-0.58, 0.77, -0.24), (0.18, -0.08, -0.98)), HOOK)]
    # up and over with it, the wrist turning
    keys += [(21, hand((-13.8, 1.6, 9.2), (-0.6, 0.78, -0.08), (0.18, 0.05, -0.98)), PULL), (24, hand((-9.6, 0.8, 10.8), (-0.58, 0.78, 0.18), (0.16, 0.32, -0.92)), PULL), (27, hand((-5.0, 0.4, 12.2), (-0.5, 0.78, 0.36), (0.0, 0.5, -0.85)), PULL),
             (30, hand((0.2, 1.4, 11.6), (-0.4, 0.76, 0.5), (-0.3, 0.55, -0.76)), PULL), (33, hand((6.4, 2.2, 8.8), (-0.36, 0.8, 0.48), (-0.55, 0.42, -0.7)), PULL), (36, hand((9.6, -0.8, 6.2), (-0.26, 0.86, 0.42), (-0.78, 0.15, -0.55)), PULL * 0.7 + OPEN * 0.3)]
    # it lies down on the right, the hand slides along the edge back to its place
    keys += [(38, hand((11.5, -3.0, 4.6), (-0.2, 0.94, 0.28), (-0.88, 0.0, -0.42)), OPEN), (40, hand((12.8, -4.8, 3.0), (-0.16, 0.97, 0.1), (-0.94, -0.1, -0.22)), OPEN), (43, hand((13.6, -6.8, 0.8), (-0.16, 0.95, -0.25), (-0.95, -0.12, 0.08)), OFF),
             (45, hand((13.8, -7.6, 0.4), (-0.2, 0.9, -0.38), (-0.93, -0.15, 0.2)), OFF), (48, grip("BookOpenR"), curl("BookOpenR"))]
    for f, v in ((0, 1), (3, 0), (44, 0), (47, 1)):
        s.slide("Slider Holds R", f, v); s.slide("Slider Behind R", f, v)
    sways = [(8, (-0.4, 0, -0.4), 0, 0, 0.5), (16, (-0.8, 0, -0.8), 0, 0, 0), (22, (-1.0, 0.1, -0.4), 0, 2, 0.5), (27, (-2.1, 0.2, 0.2), -1, 6, 2), (31, (-2.7, 0.2, 0.8), -1, 9, 3.5), (36, (-2.8, 0.2, 1.0), -1, 8, 3.5), (42, (-1.4, 0.1, 0.4), 0, 4, 1.5), (50, (-0.2, 0, 0.0), 0, 1, 0.3)]
    looks = [(9, dict(chest=(0, 3, 0), neck=(0, 3, 0), head=(-1, 4, 0), shoulders={"R": (4, 3)})), (18, dict(chest=(1, 9, 0), neck=(0, 6, 0), head=(0, 8, 0), shoulders={"R": (5, 6)})),
             (30, dict(chest=(0, 4, 0), neck=(-1, 1, 0), head=(-2, 0, 0), shoulders={"R": (3, 5)})), (42, dict(chest=(0, -2, 0), neck=(0, -3, 0), head=(-1, -5, 0), shoulders={"R": (0, 3)}))]
    turning(s, A, N, END, keys, sways, looks)
    for f, e in ((0, (36, -12, 62)), (9, (52, -6, 82)), (18, (44, -6, 84)), (28, (46, -4, 80)), (40, (50, -8, 78)), (END, (36, -12, 62))):
        s.elbow("R", f, e)


# ---- the letter: folded in the back of the belt; one hand is enough for it


def turned(A, B, u, at):
    """a hand at a place, turned part of the way from one pose of it to another"""
    d = B[:3, :3] @ A[:3, :3].T
    a = math.acos(np.clip((np.trace(d) - 1) / 2, -1, 1))
    k = unit(np.array([d[2, 1] - d[1, 2], d[0, 2] - d[2, 0], d[1, 0] - d[0, 1]]))
    return rigid(axang(k, a * u) @ A[:3, :3], at)


WIDE_NOTE = hand((24.5, -7.0, 88.5), (-0.1, -0.4, -0.92), (-0.4, -0.82, 0.38))
IN_BACK = hand((16.5, -18.5, 87.5), (-0.3, -0.92, -0.2), (-0.67, 0.3, -0.6))
BACK = turned(IN_BACK, WIDE_NOTE, 0.3, (16.5, -18.5, 87.5))
PINCH = (6.0, -7.0, 0)           # where it is held
BESIDE = lay((19.5, 15.0, 88.5), 45, -20, 88, PINCH) @ grip("NoteR")          # out from behind, the letter still on its side
UNFOLD = (19, 36)     # frames of the taking out in which it opens
TOP = thumb_off(curl("NoteR"), 0.25)          # the thumb on the folded letter


def NoteOut(s):
    END, TAKE = 44, 14
    free(s, "R", 0, SIDE_R, LOOSE); free(s, "R", 5, hand((19.5, -2.0, 71.0), (0.0, 0.1, -1), (-0.9, -0.4, 0)), LOOSE); free(s, "R", 9, hand((21.0, -9.0, 74.5), (-0.1, -0.2, -0.97), (-0.9, 0.4, 0)), REACH); free(s, "R", 13, BACK, REACH); free(s, "R", TAKE, BACK)
    s.move(s.grip["R"], 0, grip("NoteR")); s.weight("R", "Grip", TAKE, 0); s.weight("R", "Grip", TAKE + 1, 1); s.fingers("R", TAKE + 1, TOP); s.fingers("R", UNFOLD[0], TOP); s.fingers("R", UNFOLD[0] + 8, curl("NoteR"))
    for f, H in ((TAKE, BACK), (18, turned(BACK, WIDE_NOTE, 0.4, (19.0, -17.0, 88.5))), (22, turned(WIDE_NOTE, BESIDE, 0.05, (24.0, -9.0, 88.0))), (25, turned(WIDE_NOTE, BESIDE, 0.5, (25.0, 3.5, 88.6)))):
        s.move(s.item, f, held("NoteR", H))
    s.move(s.item, 28, lay((18.6, 17.0, 88.8), 45, -18, 64, PINCH)); s.move(s.item, 31, lay((14.2, 22.4, 91.0), 50, -10, 32, PINCH)); s.move(s.item, 34, lay((10.6, 24.8, 93.0), 56, -4, 12, PINCH)); s.move(s.item, 38, LETTER @ rigid(None, (0.2, -0.5, -0.4))); s.move(s.item, END, LETTER)
    for f, e in ((0, (40, -30, 70)), (13, (34, -60, 92)), (18, (34, -62, 98)), (23, (40, -60, 108)), (27, (46, -40, 98)), (31, (46, -16, 78)), (39, (36, -12, 62))):
        s.elbow("R", f, e)
    free(s, "L", 0, SIDE_L, LOOSE); free(s, "L", 15, hand((-18.3, 1.0, 69.8), (0, 0.25, -0.96), (0.8, -0.58, -0.1)), LOOSE); free(s, "L", END, SIDE_L, LOOSE)
    body(s, 0, STAND)
    body(s, 13, STAND, spine=(0.5, -5, 1), chest=(2, -11, 2), neck=(8, -8, 1), head=(16, -16, 2), shoulders={"R": (-12, 2)})
    body(s, 20, STAND, spine=(0.5, -4, 1), chest=(2, -9, 2), neck=(8, -7, 1), head=(16, -16, 2), shoulders={"R": (-6, 4)})
    body(s, 30, between(STAND, READ_NOTE, 0.6), neck=(0, -5, 0), head=(4, -8, 0), shoulders={"R": (2, 3)})
    body(s, 38, READ_NOTE, head=(1, -1, 0)); body(s, END, READ_NOTE)
    s.slide("Slider Holds R", TAKE - 2, 0); s.slide("Slider Holds R", TAKE, 1); s.slide("Slider Holds L", 0, 0)
    return TAKE, 999


def NoteIn(s):
    END, GONE = 32, 17
    on(s, "R", "NoteR")
    s.move(s.item, 0, LETTER); s.move(s.item, 3, lay((11.6, 23.6, 91.6), 48, -5, 9, PINCH)); s.move(s.item, 5, lay((15.4, 20.3, 90.0), 45, -11, 29, PINCH)); s.move(s.item, 7, lay((18.4, 14.8, 88.8), 45, -18, 64, PINCH))
    for f, H in ((9, turned(BESIDE, WIDE_NOTE, 0.3, (25.2, 5.6, 88.6))), (12, turned(WIDE_NOTE, BACK, 0.08, (23.5, -7.0, 88.0))), (14, turned(WIDE_NOTE, BACK, 0.5, (20.5, -14.5, 87.8))), (GONE, BACK)):
        s.move(s.item, f, held("NoteR", H))
    s.weight("R", "Grip", GONE, 1); s.weight("R", "Grip", GONE + 1, 0); free(s, "R", GONE, BACK); s.fingers("R", 3, curl("NoteR")); s.fingers("R", 8, TOP); s.fingers("R", GONE, TOP); s.fingers("R", GONE + 4, REACH)
    free(s, "R", 20, hand((19.5, -11.5, 73.5), (-0.2, -0.25, -0.95), (-0.9, 0.4, 0))); free(s, "R", 25, hand((21.0, -2.5, 70.5), (0.1, 0.15, -0.98), (-0.9, -0.4, 0)), LOOSE); free(s, "R", END, SIDE_R, LOOSE)
    for f, e in ((0, (36, -12, 62)), (4, (46, -16, 78)), (8, (46, -40, 98)), (11, (40, -60, 108)), (14, (34, -62, 98)), (18, (34, -60, 92)), (END, (40, -30, 70))):
        s.elbow("R", f, e)
    free(s, "L", 0, SIDE_L, LOOSE); free(s, "L", 14, hand((-18.3, 1.0, 69.8), (0, 0.25, -0.96), (0.8, -0.58, -0.1)), LOOSE); free(s, "L", END, SIDE_L, LOOSE)
    body(s, 0, READ_NOTE)
    body(s, 7, between(STAND, READ_NOTE, 0.5), neck=(0, -5, 0), head=(2, -8, 0), shoulders={"R": (2, 3)})
    body(s, 15, STAND, spine=(0.5, -4, 1), chest=(2, -9, 2), neck=(5, -4, 1), head=(9, -10, 1), shoulders={"R": (-10, 2)})
    body(s, 24, STAND, neck=(2, -3, 0), head=(4, -4, 0)); body(s, END, STAND)
    s.slide("Slider Holds R", GONE, 1); s.slide("Slider Holds R", GONE + 2, 0); s.slide("Slider Holds L", 0, 0)
    return -1, GONE


OTHER = set_((-9.2, 26.6, 101.0), (0, 0.77, 0.64), (0, 0.64, -0.77), PINCH)        # turned over: the arm crossed in front
BACK_READ = dict(READ_NOTE, chest=(5.5, 5, 0.5), head=(26, 1, 1), shoulders={"R": (17, 1), "L": (2, -1)})


def NoteFlip(s):
    """it never leaves the hand: down a little, the forearm turns over with it and comes up on the other side"""
    END = 35
    on(s, "R", "NoteR")
    s.move(s.item, 0, LETTER)
    a = (LETTER @ np.array([*PINCH, 1]))[:3]
    for f, at, y, z in ((3, a + [-0.2, 0, -1.4], (-0.02, 0.58, 0.81), (0.04, -0.81, 0.58)), (6, a + [-0.6, 0, -4.4], (-0.04, 0.7, 0.71), (0.15, -0.7, 0.7)), (9, (6.0, 26.0, 90.0), (-0.08, 0.85, 0.52), (0.45, -0.45, 0.77)),
                        (12, (3.0, 25.5, 86.6), (-0.12, 0.96, 0.26), (0.76, -0.08, 0.64)), (15, (1.0, 25.8, 86.0), (-0.3, 0.74, 0.6), (0.92, 0.16, 0.34)), (18, (-2.8, 26.0, 88.0), (-0.04, 0.75, 0.66), (0.93, 0.28, -0.24)),
                        (21, (-6.2, 26.3, 92.8), (-0.05, 0.6, 0.8), (0.65, 0.58, -0.4)), (24, (-8.2, 26.5, 97.4), (0, 0.7, 0.71), (0.35, 0.65, -0.65)), (28, (-9.1, 26.6, 100.5), (0, 0.76, 0.65), (0.04, 0.65, -0.76))):
        s.move(s.item, f, set_(at, y, z, PINCH))
    s.move(s.item, END, OTHER)
    for f, e in ((0, (36, -12, 62)), (12, (40, -8, 55)), (24, (30, 6, 48)), (END, (30, 6, 48))):
        s.elbow("R", f, e)
    # (the sheet swivels between the thumb and the fingers: the wrist ends up below it)
    s.move(s.grip["R"], 7, grip("NoteR")); s.move(s.grip["R"], 24, grip("NoteBackR")); s.fingers("R", 7, curl("NoteR")); s.fingers("R", 24, curl("NoteBackR"))
    free(s, "L", 0, SIDE_L, LOOSE); free(s, "L", END, SIDE_L, LOOSE)
    s.slide("Slider Holds R", 0, 1); s.slide("Slider Holds L", 0, 0)
    body(s, 0, READ_NOTE)
    body(s, 10, READ_NOTE, chest=(0.5, -1, 0), neck=(1, 0, 0), head=(4, 1, 0))
    body(s, 21, READ_NOTE, chest=(0, 3, 0), head=(1, 3, 0), shoulders={"R": (7, 1)})
    body(s, END, BACK_READ)


def NoteBack(s):
    s.move(s.item, 0, OTHER)
    body(s, 0, BACK_READ)
    on(s, "R", "NoteBackR"); s.elbow("R", 0, (30, 6, 48))
    free(s, "L", 0, SIDE_L, LOOSE)
    s.slide("Slider Holds R", 0, 1); s.slide("Slider Holds L", 0, 0)


# ---- more than one sheet: the free hand draws the front one off to its side and puts it in behind (NotePrev: the same way back)
SHEETS_TURN, SHEETS_GAP = 2.2, 0.3        # how the sheet behind lies: turned about the hand that holds them, further back (Reader.cpp has the same)
TAKE, SLIP, IN = 15, 38, 45               # the free hand has the sheet .. lets it go, sticking out a little .. it lies behind


def mirrored(H):
    M = np.diag([-1.0, 1, 1, 1])
    return M @ H @ M


def drawn(x, y, z, yaw=0, roll=0):
    """the sheet drawn off, seen by the reader (its middle)"""
    return rigid(axang([0, 1, 0], math.radians(yaw)) @ axang([0, 0, 1], math.radians(roll)), (x, y, z))


# (the frame, where the drawn sheet is)
SHEET_WAY = ((TAKE, drawn(0, 0, 0)), (TAKE + 4, drawn(-3.0, 0.2, 0.5, 2)), (TAKE + 8, drawn(-9.6, 0.5, 1.8, 6, 1)), (TAKE + 12, drawn(-17.0, 0.4, 2.3, 11, 2)), (TAKE + 15, drawn(-18.8, 0.0, -1.6, 12, 1)),
             (TAKE + 19, drawn(-11.8, -0.2, -2.2, 6, 0)), (SLIP, drawn(-4.6, 0, -0.5, 1, 0)))


def spline(at, values, f):
    """smooth through all the values, still at both ends"""
    x, y = np.array(at, float), np.array(values, float)
    n, h = len(x), np.diff(np.array(at, float))
    A, b = np.zeros((n, n)), np.zeros_like(y)
    A[0, 0], A[0, 1], b[0] = 2 * h[0], h[0], 6 * (y[1] - y[0]) / h[0]
    A[-1, -1], A[-1, -2], b[-1] = 2 * h[-1], h[-1], -6 * (y[-1] - y[-2]) / h[-1]
    for i in range(1, n - 1):
        A[i, i - 1], A[i, i], A[i, i + 1] = h[i - 1], 2 * (h[i - 1] + h[i]), h[i]
        b[i] = 6 * ((y[i + 1] - y[i]) / h[i] - (y[i] - y[i - 1]) / h[i - 1])
    M = np.linalg.solve(A, b)
    i = min(max(int(np.searchsorted(x, f, "right")) - 1, 0), n - 2)
    u, v = (x[i + 1] - f) / h[i], (f - x[i]) / h[i]
    return y[i] * u + y[i + 1] * v + ((u ** 3 - u) * M[i] + (v ** 3 - v) * M[i + 1]) * h[i] ** 2 / 6


def way(places, turns=None):
    """how a hand or an item goes: its place through every key, its turn only through those of turns (frame, pose), so that it is spread evenly"""
    turns = turns or places
    q = [np.array(glb.quat(H[:3, :3]), float) for _, H in turns]
    for i in range(1, len(q)):
        q[i] = -q[i] if q[i] @ q[i - 1] < 0 else q[i]

    def at(f):
        x, y, z, w = unit(spline([k for k, _ in turns], q, f))
        R = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        return rigid(R, spline([k for k, _ in places], [H[:3, 3] for _, H in places], f))
    return at


def every(first, last, step=2):
    return sorted({*range(first, last, step), last})


def next_sheet(s, base, item, hold, elbow, up, swing, apart, back):
    """the right hand keeps the letter (base: how it is read) and moves it a little aside (apart: x, y, z, its turn), the left one does the rest: it comes to the
    sheet's outer edge from the side (up: how high, swing: so far its fingers point inwards), draws it off, puts it in behind"""
    END = 60
    on(s, "R", hold)
    if back:
        s.elbow("R", 0, (30, 6, 48))
    aside = lambda k: rigid(None, item[:3, 3] + np.array(apart[:3], float) * k) @ rigid(axang([0, 0, 1], math.radians(apart[3] * k)), (0, 0, 0)) @ rigid(None, -item[:3, 3]) @ item
    lies = way([(0, item), (4, item), (TAKE, aside(0.35)), (TAKE + 13, aside(1)), (SLIP + 2, aside(0.5)), (SLIP + 15, item), (END, item)])
    for f in every(0, END):
        s.move(s.item, f, lies(f))
    loose = thumb_off(curl(hold), 0.35)
    for f, p in ((TAKE - 1, curl(hold)), (TAKE + 4, loose), (TAKE + 12, loose), (TAKE + 18, curl(hold)), (END, curl(hold))):
        s.fingers("R", f, p)
    seen = rigid(None, (0, 0, SHEET)) @ rigid(np.diag([-1.0, 1, -1])) @ rigid(None, (0, 0, -SHEET)) if back else np.eye(4)
    G_L = rigid(None, (0, up, 0)) @ mirrored(grip("NoteR"))
    edge = np.array((-6.4, up - 7.0, 0))
    G_L = rigid(None, edge) @ rigid(axang([0, 0, 1], math.radians(-swing)), (0, 0, 0)) @ rigid(None, -edge) @ G_L
    held_ = np.array(curl("NoteR")); held_[:12] *= 0.92
    open_ = thumb_off(held_, 1.1)
    at = lambda f, sheet, *off: lies(f) @ seen @ sheet @ rigid(None, off or (0, 0, 0)) @ G_L
    still = drawn(0, 0, 0)
    came, left = at(TAKE - 3, still, -2.4, -0.8, 0.0), at(SLIP + 5, drawn(-2.7, 0, -0.35), -2.6, -0.9, 0.0)
    side = SIDE_L[:3, 3]
    over = lambda H, t, out: rigid(None, H[:3, 3] * t + side * (1 - t) + np.array(out, float))
    path = [(0, SIDE_L), (5, over(came, 0.26, (-4.0, 2.0, -2.0))), (9, over(came, 0.72, (-4.5, 0.5, -1.5))), (TAKE - 3, came), (TAKE, at(TAKE, still))]
    path += [(f, at(f, d)) for f, d in SHEET_WAY[1:]]
    path += [(SLIP + 3, at(SLIP + 3, drawn(-2.6, 0, -0.4), -0.7, 0, 0)), (SLIP + 6, left), (SLIP + 11, over(left, 0.68, (-4.0, 0.5, -1.0))), (SLIP + 16, over(left, 0.24, (-3.0, 1.5, -1.5))), (END, SIDE_L)]
    turns = [(0, SIDE_L), (TAKE - 1, at(TAKE - 1, still))] + [(f, at(f, d)) for f, d in SHEET_WAY] + [(SLIP + 4, at(SLIP + 4, drawn(-2.6, 0, -0.4))), (END, SIDE_L)]
    goes = way(path, turns)
    for f in every(0, END):
        s.move(s.free["L"], f, goes(f))
    for f, p in ((0, LOOSE), (4, LOOSE), (TAKE - 5, open_), (TAKE - 2, open_), (TAKE, held_), (SLIP, held_), (SLIP + 3, open_), (SLIP + 6, open_), (SLIP + 13, LOOSE), (END, LOOSE)):
        s.fingers("L", f, p)
    keys = ((0, (-36, -12, 62)), (TAKE - 4, elbow[0]), (TAKE + 12, elbow[1]), (SLIP + 4, elbow[0]), (END, (-36, -12, 62)))
    for f in every(0, END):
        s.elbow("L", f, tuple(spline([k for k, _ in keys], [e for _, e in keys], f)))
    s.slide("Slider Holds R", 0, 1)
    for f, v in ((4, 0), (TAKE, 1), (SLIP, 1), (SLIP + 11, 0)):
        s.slide("Slider Holds L", f, v)
    turn = -8 if back else 0        # (crossed in front: the left shoulder comes forward, else that arm is too short)
    body(s, 0, base)
    body(s, TAKE, base, chest=(0.5, 2.5 + turn * 0.6, 0), neck=(0, 1, 0), head=(1, 1, 0), shoulders={"L": (9, 1.5)})
    body(s, TAKE + 13, base, chest=(0, 4.5 + turn, -0.5), neck=(0, 2, 0), head=(0, 4, 0), shoulders={"L": (7, 2)})
    body(s, SLIP, base, chest=(0.5, 2.5 + turn * 0.6, 0), neck=(0, 1, 0), head=(1, 1, 0), shoulders={"L": (9, 1)})
    body(s, END, base)


def NoteNext(s):
    next_sheet(s, READ_NOTE, LETTER, "NoteR", ((-42, -10, 66), (-50, -8, 74)), 7.5, 38, (3.5, 0, 0, -3), False)


def NoteNextBack(s):
    next_sheet(s, BACK_READ, OTHER, "NoteBackR", ((-42, -10, 66), (-52, -8, 74)), 8.5, 38, (9.0, -5.0, -3.0, -5), True)


# ---- a map of the lakes: a wide sheet, the right hand brings it like a letter, both have it by its lower corners while it's read
MAP_HALF = (11.1, 8.4)
MAP_UP = 1.6                     # the hands: so much further up its sides than a letter's
MAP_R = rigid(None, (MAP_HALF[0] - 8.4, 11.1 - MAP_HALF[1] + MAP_UP, 0)) @ grip("NoteR")
MAP_L = mirrored(MAP_R)
MAP_PINCH = (PINCH[0] + MAP_HALF[0] - 8.4, PINCH[1] + 11.1 - MAP_HALF[1] + MAP_UP, 0)
MAP = lay((0.0, 26.5, 100.0), 58, 0, 0)
READ_MAP = dict(READ_NOTE, chest=(5.5, 0, 0), neck=(16, 0, 0), head=(26, 0, 0), hips=(0.8, -3, -1.5), shoulders={"R": (8, 0.5), "L": (8, 0.5)})
MAP_ELBOW = (38, -12, 62)
MAP_UNFOLD = (20, 37)
MAP_FOLD = (5, 17)


def map_left(s, back, first, last):
    """the left hand from its side to the map's corner over these frames (back: from there to its side)"""
    n = last - first
    t = lambda k: last - k * n if back else first + k * n
    held_ = np.array(curl("NoteR"), float); open_ = thumb_off(held_, 1.1)
    G = MAP @ MAP_L
    near = MAP @ rigid(None, (-2.4, -0.8, 0)) @ MAP_L
    side = SIDE_L[:3, 3]
    over = lambda k, off: rigid(None, near[:3, 3] * k + side * (1 - k) + np.array(off, float))
    first_key = lambda k: k[0]
    path = sorted([(t(0), SIDE_L), (t(0.33), over(0.26, (-4.0, 2.0, -2.0))), (t(0.62), over(0.72, (-4.0, 0.5, -1.5))), (t(0.84), near), (t(1), G)], key=first_key)
    turns = sorted([(t(0), SIDE_L), (t(1), G)], key=first_key)
    goes = way(path, turns)
    for f in every(first, last):
        s.move(s.free["L"], f, goes(f))
    for k, p in ((0, LOOSE), (0.28, LOOSE), (0.68, open_), (0.88, open_), (1, held_)):
        s.fingers("L", round(t(k)), p)
    e = (-MAP_ELBOW[0], *MAP_ELBOW[1:])
    keys = sorted([(t(0), (-36, -12, 62)), (t(1), e)], key=first_key)
    for f in every(first, last):
        s.elbow("L", f, tuple(spline([k for k, _ in keys], [x for _, x in keys], f)))


def MapRead(s):
    s.move(s.item, 0, MAP)
    body(s, 0, READ_MAP)
    for d, H in (("R", MAP_R), ("L", MAP_L)):
        s.move(s.grip[d], 0, H); s.weight(d, "Grip", 0, 1); s.fingers(d, 0, curl("NoteR")); s.slide(f"Slider Holds {d}", 0, 1)
    s.elbow("R", 0, MAP_ELBOW); s.elbow("L", 0, (-MAP_ELBOW[0], *MAP_ELBOW[1:]))


def MapOut(s):
    """as NoteOut, then the left hand comes up"""
    END, OUT, HOLD = 50, 14, 46
    free(s, "R", 0, SIDE_R, LOOSE); free(s, "R", 5, hand((19.5, -2.0, 71.0), (0.0, 0.1, -1), (-0.9, -0.4, 0)), LOOSE); free(s, "R", 9, hand((21.0, -9.0, 74.5), (-0.1, -0.2, -0.97), (-0.9, 0.4, 0)), REACH); free(s, "R", 13, BACK, REACH); free(s, "R", OUT, BACK)
    s.move(s.grip["R"], 0, MAP_R); s.weight("R", "Grip", OUT, 0); s.weight("R", "Grip", OUT + 1, 1); s.fingers("R", OUT + 1, TOP); s.fingers("R", MAP_UNFOLD[0], TOP); s.fingers("R", MAP_UNFOLD[0] + 8, curl("NoteR"))
    has = np.linalg.inv(MAP_R)
    for f, H in ((OUT, BACK), (18, turned(BACK, WIDE_NOTE, 0.4, (19.0, -17.0, 88.5))), (22, turned(WIDE_NOTE, BESIDE, 0.05, (24.0, -9.0, 88.0))), (25, turned(WIDE_NOTE, BESIDE, 0.5, (25.0, 3.5, 88.6)))):
        s.move(s.item, f, H @ has)
    for f, H in ((28, lay((18.6, 17.0, 88.8), 45, -18, 64, MAP_PINCH)), (31, lay((14.6, 22.0, 90.6), 50, -10, 32, MAP_PINCH)), (34, lay((11.4, 24.0, 92.6), 55, -4, 12, MAP_PINCH)), (39, MAP @ rigid(None, (0.2, -0.5, -0.4))), (HOLD, MAP), (END, MAP)):
        s.move(s.item, f, H)
    for f, e in ((0, (40, -30, 70)), (13, (34, -60, 92)), (18, (34, -62, 98)), (23, (40, -60, 108)), (27, (46, -40, 98)), (31, (46, -16, 78)), (40, MAP_ELBOW)):
        s.elbow("R", f, e)
    free(s, "L", 0, SIDE_L, LOOSE)
    map_left(s, False, 24, HOLD)
    s.move(s.grip["L"], 0, MAP_L); s.weight("L", "Grip", HOLD - 1, 0); s.weight("L", "Grip", HOLD, 1)
    body(s, 0, STAND)
    body(s, 13, STAND, spine=(0.5, -5, 1), chest=(2, -11, 2), neck=(8, -8, 1), head=(16, -16, 2), shoulders={"R": (-12, 2)})
    body(s, 20, STAND, spine=(0.5, -4, 1), chest=(2, -9, 2), neck=(8, -7, 1), head=(16, -16, 2), shoulders={"R": (-6, 4)})
    body(s, 30, between(STAND, READ_MAP, 0.6), neck=(0, -5, 0), head=(4, -8, 0), shoulders={"R": (2, 3)})
    body(s, 40, READ_MAP, head=(1, -1, 0)); body(s, END, READ_MAP)
    s.slide("Slider Holds R", OUT - 2, 0); s.slide("Slider Holds R", OUT, 1)
    s.slide("Slider Holds L", HOLD - 5, 0); s.slide("Slider Holds L", HOLD, 1)
    return OUT, 999


def MapIn(s):
    """the left hand lets go, then as NoteIn"""
    END, WAIT, GONE = 38, 5, 22
    s.move(s.grip["R"], 0, MAP_R); s.weight("R", "Grip", 0, 1); s.fingers("R", 0, curl("NoteR"))
    s.move(s.item, 0, MAP); s.move(s.item, 3, MAP @ rigid(None, (0.1, -0.2, -0.2)))
    for f, H in ((WAIT + 3, lay((11.6, 23.0, 91.4), 48, -5, 9, MAP_PINCH)), (WAIT + 5, lay((15.4, 20.0, 89.9), 45, -11, 29, MAP_PINCH)), (WAIT + 7, lay((18.4, 14.8, 88.8), 45, -18, 64, MAP_PINCH))):
        s.move(s.item, f, H)
    has = np.linalg.inv(MAP_R)
    for f, H in ((WAIT + 9, turned(BESIDE, WIDE_NOTE, 0.3, (25.2, 5.6, 88.6))), (WAIT + 12, turned(WIDE_NOTE, BACK, 0.08, (23.5, -7.0, 88.0))), (WAIT + 14, turned(WIDE_NOTE, BACK, 0.5, (20.5, -14.5, 87.8))), (GONE, BACK)):
        s.move(s.item, f, H @ has)
    s.weight("R", "Grip", GONE, 1); s.weight("R", "Grip", GONE + 1, 0); free(s, "R", GONE, BACK); s.fingers("R", WAIT + 3, curl("NoteR")); s.fingers("R", WAIT + 8, TOP); s.fingers("R", GONE, TOP); s.fingers("R", GONE + 4, REACH)
    free(s, "R", GONE + 3, hand((19.5, -11.5, 73.5), (-0.2, -0.25, -0.95), (-0.9, 0.4, 0))); free(s, "R", GONE + 8, hand((21.0, -2.5, 70.5), (0.1, 0.15, -0.98), (-0.9, -0.4, 0)), LOOSE); free(s, "R", END, SIDE_R, LOOSE)
    for f, e in ((0, MAP_ELBOW), (WAIT + 4, (46, -16, 78)), (WAIT + 8, (46, -40, 98)), (WAIT + 11, (40, -60, 108)), (WAIT + 14, (34, -62, 98)), (WAIT + 18, (34, -60, 92)), (END, (40, -30, 70))):
        s.elbow("R", f, e)
    map_left(s, True, 0, 23)
    free(s, "L", END, SIDE_L, LOOSE)
    body(s, 0, READ_MAP)
    body(s, WAIT + 7, between(STAND, READ_MAP, 0.5), neck=(0, -5, 0), head=(2, -8, 0), shoulders={"R": (2, 3)})
    body(s, WAIT + 15, STAND, spine=(0.5, -4, 1), chest=(2, -9, 2), neck=(5, -4, 1), head=(9, -10, 1), shoulders={"R": (-10, 2)})
    body(s, WAIT + 24, STAND, neck=(2, -3, 0), head=(4, -4, 0)); body(s, END, STAND)
    s.slide("Slider Holds R", GONE, 1); s.slide("Slider Holds R", GONE + 2, 0)
    s.slide("Slider Holds L", 0, 1); s.slide("Slider Holds L", 4, 0)
    return -1, GONE


# ---- a light spell for the page: a hand turns its palm up, the magic gathers in it, then it passes over what is read, the palm down, and goes back
CUP = shape(0.3, 0.42, 0.05, (-0.25, 0.0, 0.05))          # the magic lies in it
SPREAD = fingers_(-0.02, -0.16, (-0.24, -0.08, 0.08, 0.22), (-0.55, -0.15, -0.05))


def BookLight(s):
    """the right hand lets go of the book, the left one keeps carrying it"""
    END = 88
    OFF = thumb_off(curl("BookOpenR"), 0.8)
    s.elbow("L", 0, L_ELBOW); s.cover_angle(0, 1)
    on(s, "R", "BookOpenR"); on(s, "L", "BookOpenL")
    s.move(s.grip["R"], 1, grip("BookOpenR"))
    # off the edge, the palm turns up beside the book, the magic gathers
    keys = [(5, hand((16.8, -7.6, 1.2), (-0.1, 0.97, -0.18), (-0.97, -0.12, 0.05)), OFF), (10, hand((15.8, -8.8, 7.6), (-0.2, 0.96, 0.1), (-0.72, -0.1, 0.68)), OPEN_HAND), (16, hand((10.6, -9.4, 11.6), (-0.34, 0.92, 0.18), (-0.34, -0.22, 0.92)), CUP),
            (24, hand((9.0, -9.0, 12.6), (-0.36, 0.91, 0.2), (-0.28, -0.24, 0.93)), CUP)]
    # it turns over and passes across both pages, slowly
    keys += [(29, hand((9.4, -6.8, 13.6), (-0.34, 0.93, 0.1), (-0.9, -0.3, 0.3)), OPEN_HAND), (34, hand((7.6, -4.6, 13.9), (-0.42, 0.89, -0.14), (-0.55, -0.38, -0.74)), SPREAD), (40, hand((4.0, -3.6, 13.4), (-0.5, 0.84, -0.2), (-0.24, -0.36, -0.9)), SPREAD),
             (47, hand((-4.0, -3.6, 13.2), (-0.56, 0.8, -0.22), (-0.12, -0.34, -0.93)), SPREAD), (54, hand((-10.4, -5.0, 12.4), (-0.6, 0.76, -0.24), (-0.06, -0.34, -0.94)), SPREAD)]
    # back along the lower lines and to its place
    keys += [(60, hand((-9.4, -7.4, 11.6), (-0.6, 0.77, -0.2), (-0.08, -0.3, -0.95)), SPREAD), (67, hand((-0.6, -8.0, 11.2), (-0.52, 0.84, -0.12), (-0.2, -0.24, -0.95)), SPREAD), (73, hand((8.0, -7.8, 8.6), (-0.34, 0.94, 0.0), (-0.52, -0.18, -0.84)), OPEN_HAND),
             (78, hand((14.0, -7.9, 3.6), (-0.15, 0.98, -0.08), (-0.9, -0.15, -0.4)), OPEN), (END - 4, hand((14.2, -8.4, 0.6), (-0.18, 0.92, -0.34), (-0.95, -0.15, 0.15)), OFF)]
    for f, H, pose in keys:
        s.move(s.grip["R"], f, H); s.fingers("R", f, pose)
    s.move(s.grip["R"], END, grip("BookOpenR")); s.fingers("R", END, curl("BookOpenR"))
    for f, v in ((0, 1), (4, 0), (END - 5, 0), (END - 1, 1)):
        s.slide("Slider Holds R", f, v); s.slide("Slider Behind R", f, v)
    s.slide("Slider Opened", 0, 1); s.slide("Slider Holds L", 0, 1); s.slide("Slider Book Time", 0, 0)
    for f, e in ((0, (36, -12, 62)), (12, (42, -12, 62)), (24, (43, -12, 62)), (36, (46, -8, 68)), (54, (46, -4, 80)), (68, (45, -8, 68)), (END, (36, -12, 62))):
        s.elbow("R", f, e)
    # the book gives way a little under it and comes back; the eyes go to the hand first, then along with it
    s.move(s.item, 0, BOOK); s.move(s.item, END, BOOK)
    for f, at, tilt, yaw, roll in ((12, (0, 0, -0.5), 0, 0, 0.5), (24, (0.1, 0, -0.5), 0, -2, 0.6), (38, (0.3, 0.1, -0.8), -1, -4, 1.0), (54, (0.4, 0, -1.0), -1, -6, 1.6), (68, (0.2, 0, -0.6), 0, -3, 0.8)):
        s.move(s.item, f, vee(np.array([-3.0, 28.5, 96.5]) + at, 37 + tilt, 2 + yaw, -6, roll))
    body(s, 0, READ); body(s, END, READ)
    for f, more in ((14, dict(chest=(0, -2, 0), neck=(0, -4, 0), head=(0, -9, 0), shoulders={"R": (2, 0)})), (25, dict(chest=(0, -2, 0), neck=(0, -4, 0), head=(-1, -8, 0), shoulders={"R": (3, 1)})),
                    (38, dict(chest=(-0.5, 1, 0), neck=(0, 0, 0), head=(-1, -1, 0), shoulders={"R": (3, 3)})), (54, dict(chest=(0.5, 5, 0), neck=(0, 3, 0), head=(0, 5, 0), shoulders={"R": (4, 4)})), (69, dict(chest=(0, 1, 0), neck=(0, 1, 0), head=(0, 1, 0), shoulders={"R": (4, 1)}))):
        body(s, f, READ, **more)


def note_light(s, base, item, hold, keys, elbows, looks):
    """the right hand keeps the letter, the free one comes up from the side. The keys: on the sheet as the reader sees it (x right, y up, z to the eyes)"""
    END = 80
    s.move(s.item, 0, item)
    on(s, "R", hold)
    s.slide("Slider Holds R", 0, 1); s.slide("Slider Holds L", 0, 0)
    seen = item @ rigid(None, (0, 0, SHEET)) @ rigid(np.diag([-1.0, 1, -1])) @ rigid(None, (0, 0, -SHEET)) if item is OTHER else item
    places = [(0, SIDE_L)] + [(f, seen @ H) for f, H, _ in keys] + [(END, SIDE_L)]
    goes = way(places)
    for f in every(0, END):
        s.move(s.free["L"], f, goes(f))
    s.fingers("L", 0, LOOSE); s.fingers("L", END, LOOSE)
    for f, _, pose in keys:
        s.fingers("L", f, pose)
    frames = [(0, (-36, -12, 62)), *elbows, (END, (-36, -12, 62))]
    for f in every(0, END):
        s.elbow("L", f, tuple(spline([k for k, _ in frames], [e for _, e in frames], f)))
    body(s, 0, base); body(s, END, base)
    for f, more in looks:
        body(s, f, base, **more)


def NoteLight(s):
    s.elbow("R", 0, (36, -12, 62))
    keys = [(11, hand((-18.6, -18.0, 0.0), (0.1, 0.72, 0.68), (0.6, -0.55, 0.55)), OPEN_HAND), (18, hand((-13.2, -13.8, 6.0), (0.3, 0.92, 0.2), (0.34, -0.3, 0.89)), CUP), (24, hand((-12.4, -13.0, 6.8), (0.32, 0.92, 0.22), (0.3, -0.3, 0.9)), CUP),
            (29, hand((-13.0, -9.2, 8.2), (0.38, 0.92, 0.05), (0.88, -0.4, 0.2)), OPEN_HAND), (35, hand((-11.8, -5.0, 8.8), (0.5, 0.85, -0.12), (0.45, -0.38, -0.8)), SPREAD), (42, hand((-8.0, -2.8, 8.4), (0.56, 0.81, -0.16), (0.14, -0.3, -0.94)), SPREAD),
            (49, hand((-3.2, -4.4, 8.0), (0.5, 0.85, -0.16), (0.08, -0.25, -0.96)), SPREAD), (55, hand((-5.2, -7.8, 7.8), (0.5, 0.86, -0.12), (0.12, -0.2, -0.97)), SPREAD), (61, hand((-12.4, -11.0, 6.6), (0.36, 0.93, 0.05), (0.5, -0.2, -0.84)), OPEN_HAND),
            (68, hand((-20.5, -18.5, -1.0), (0.1, 0.8, 0.58), (0.94, -0.3, 0.1)), LOOSE)]
    note_light(s, READ_NOTE, LETTER, "NoteR", keys, [(20, (-40, -12, 62)), (42, (-46, -8, 70)), (60, (-42, -10, 64))],
               [(16, dict(neck=(0, 3, 0), head=(0, 6, 0), shoulders={"L": (6, 1)})), (24, dict(neck=(0, 3, 0), head=(0, 5, 0), shoulders={"L": (7, 1.5)})), (44, dict(chest=(0, -2, 0), head=(0, 1, 0), shoulders={"L": (9, 3)})), (62, dict(shoulders={"L": (6, 1)}))])


def NoteLightBack(s):
    """the right arm lies across in front of it: the other hand stays above that one"""
    s.elbow("R", 0, (30, 6, 48))
    keys = [(11, hand((-19.6, -12.0, 0.5), (0.1, 0.75, 0.65), (0.6, -0.55, 0.55)), OPEN_HAND), (18, hand((-14.6, -5.0, 6.0), (0.42, 0.88, 0.2), (0.34, -0.36, 0.87)), CUP), (24, hand((-13.8, -4.2, 6.8), (0.44, 0.87, 0.22), (0.3, -0.36, 0.88)), CUP),
            (29, hand((-14.6, -1.2, 8.2), (0.6, 0.8, 0.05), (0.76, -0.62, 0.2)), OPEN_HAND), (35, hand((-13.2, 1.0, 8.8), (0.76, 0.64, -0.12), (0.36, -0.46, -0.81)), SPREAD), (42, hand((-9.4, 2.4, 8.6), (0.84, 0.52, -0.14), (0.12, -0.3, -0.94)), SPREAD),
            (49, hand((-5.4, 1.4, 8.2), (0.84, 0.52, -0.14), (0.08, -0.25, -0.96)), SPREAD), (55, hand((-7.4, 0.0, 8.2), (0.8, 0.58, -0.1), (0.12, -0.24, -0.96)), SPREAD), (61, hand((-14.0, -2.4, 7.0), (0.6, 0.8, 0.05), (0.5, -0.3, -0.81)), OPEN_HAND),
            (68, hand((-21.0, -13.0, -1.0), (0.12, 0.8, 0.58), (0.94, -0.3, 0.1)), LOOSE)]
    note_light(s, BACK_READ, OTHER, "NoteBackR", keys, [(20, (-46, -12, 66)), (42, (-52, -6, 80)), (60, (-47, -10, 68))],
               [(16, dict(chest=(0, -3, 0), neck=(0, 2, 0), head=(0, 4, 0), shoulders={"L": (8, 1.5)})), (24, dict(chest=(0, -4, 0), neck=(0, 2, 0), head=(0, 4, 0), shoulders={"L": (9, 1.5)})), (44, dict(chest=(0.5, -7, 0), neck=(0, 2, 0), head=(0, 4, 0), shoulders={"L": (11, 3)})), (62, dict(chest=(0, -2, 0), shoulders={"L": (7, 1)}))])


def MapLight(s):
    """as BookLight: the left hand keeps the map"""
    END = 84
    s.move(s.item, 0, MAP)
    for d, H in (("R", MAP_R), ("L", MAP_L)):
        s.move(s.grip[d], 0, H); s.weight(d, "Grip", 0, 1); s.fingers(d, 0, curl("NoteR")); s.slide(f"Slider Holds {d}", 0, 1)
    s.move(s.grip["R"], 2, MAP_R); s.fingers("R", 2, curl("NoteR"))
    held_ = np.array(curl("NoteR"), float); open_ = thumb_off(held_, 1.1)
    off = MAP_R @ rigid(None, (0, 0, 0)); off = rigid(None, (2.6, -1.0, 0.3)) @ off
    wide = rigid(None, (5.0, -3.0, 2.2)) @ MAP_R
    keys = [(5, off, open_), (10, turned(wide, hand((18.5, -10.0, 4.0), (-0.3, 0.92, 0.2), (-0.34, -0.3, 0.89)), 0.55, (19.0, -11.4, 2.8)), OPEN_HAND), (16, hand((14.2, -12.2, 6.4), (-0.3, 0.92, 0.2), (-0.34, -0.3, 0.89)), CUP), (23, hand((13.2, -11.4, 7.2), (-0.32, 0.92, 0.22), (-0.3, -0.3, 0.9)), CUP),
            (29, hand((13.2, -8.4, 8.4), (-0.38, 0.92, 0.05), (-0.88, -0.4, 0.2)), OPEN_HAND), (35, hand((10.8, -4.4, 8.8), (-0.5, 0.85, -0.12), (-0.45, -0.38, -0.8)), SPREAD), (42, hand((6.4, -3.0, 8.4), (-0.56, 0.81, -0.16), (-0.14, -0.3, -0.94)), SPREAD),
            (50, hand((-1.0, -4.0, 8.2), (-0.6, 0.78, -0.16), (-0.08, -0.25, -0.96)), SPREAD), (57, hand((1.0, -7.0, 7.8), (-0.54, 0.83, -0.12), (-0.12, -0.2, -0.97)), SPREAD), (65, hand((11.0, -9.4, 7.0), (-0.38, 0.92, 0.05), (-0.45, -0.2, -0.87)), OPEN_HAND),
            (72, turned(wide, hand((16.6, -6.6, 7.4), (-0.38, 0.92, 0.05), (-0.88, -0.4, 0.2)), 0.4, (17.8, -10.6, 3.2)), OPEN_HAND), (78, off, open_)]
    for f, H, pose in keys:
        s.move(s.grip["R"], f, H); s.fingers("R", f, pose)
    s.move(s.grip["R"], END - 1, MAP_R); s.fingers("R", END - 1, curl("NoteR")); s.move(s.grip["R"], END, MAP_R)
    for f, v in ((0, 1), (3, 1), (6, 0), (78, 0), (END - 1, 1)):
        s.slide("Slider Holds R", f, v)
    s.elbow("L", 0, (-MAP_ELBOW[0], *MAP_ELBOW[1:]))
    for f, e in ((0, MAP_ELBOW), (20, (42, -12, 62)), (44, (46, -6, 72)), (64, (43, -10, 64)), (END, MAP_ELBOW)):
        s.elbow("R", f, e)
    body(s, 0, READ_MAP); body(s, END, READ_MAP)
    for f, more in ((16, dict(neck=(0, -3, 0), head=(0, -7, 0))), (24, dict(neck=(0, -3, 0), head=(0, -6, 0))), (44, dict(chest=(0, 2, 0), neck=(0, 1, 0), head=(0, 1, 0), shoulders={"R": (2, 3)})), (64, dict(head=(0, -1, 0), shoulders={"R": (1, 1)}))):
        body(s, f, READ_MAP, **more)


# ---- other thicknesses: an ordinary book open, this one open, an ordinary one closed, this one closed
def grips(s, kind):
    s.elbow("L", 0, L_ELBOW)
    body(s, 0, READ)
    for f, (now, cover) in zip((0, 30, 60, 90), (("Book", 1), (kind, 1), ("Book", 0), (kind, 0))):
        s.move(s.item, f, BOOK if cover else SHUT); s.cover_angle(f, cover)
        r, l = now + ("OpenR" if cover else "ClosedR"), now + "OpenL"
        s.move(s.grip["R"], f, grip(r)); s.fingers("R", f, curl(r))
        s.weight("L", "Grip", f, cover)
        if cover:
            s.move(s.grip["L"], f, grip(l)); s.fingers("L", f, curl(l))
        else:
            free(s, "L", f, SIDE_L, LOOSE)
    s.weight("R", "Grip", 0, 1)


def BookGripThin(s):
    grips(s, "Thin")


def BookGripThick(s):
    grips(s, "Thick")


BOOKS = [BookOut, BookOpen, BookRead, BookNext, BookPrev, BookLight, BookClose, BookIn, TomeFloat, BookGripThin, BookGripThick]
NOTES = [NoteOut, NoteRead, NoteBack, NoteFlip, NoteNext, NoteNextBack, NoteLight, NoteLightBack, NoteIn]
MAPS = [MapOut, MapRead, MapLight, MapIn]


def save(name, fig, frames):
    glb.write_glb(os.path.join(HERE, "out", name + ".glb"), fig, frames, [i / FPS for i in range(len(frames))])


if __name__ == "__main__":
    wanted = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    os.makedirs(os.path.join(HERE, "out"), exist_ok=True)
    for make in BOOKS + NOTES + MAPS:
        name = make.__name__
        if wanted and name not in wanted:
            continue
        s = Scene("book" if make in BOOKS else "map" if make in MAPS else "note")
        shown = make(s) or (0, 9999)
        s.sc.frame_start, s.sc.frame_end = 1, s.end + 1
        s.sc["shown from"], s.sc["shown to"] = max(shown[0], 0), shown[1]
        frames = s.bake((s.sc["shown from"], s.sc["shown to"]))
        save(name, s.fig, frames)
        if name == "NoteFlip":           # and the same way back
            save("NoteUnflip", s.fig, frames[::-1])
        s.sc.frame_set(1)
        bpy.ops.wm.save_as_mainfile(filepath=os.path.join(HERE, "out", name + ".blend"), compress=True)
        print("MADE", name, len(frames), "frames", flush=True)
