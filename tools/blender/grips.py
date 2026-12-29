"""How the hands hold the things: every pose is written here by hand (where the wrist is on the item, where the fingers point, where the palm
looks, how far each finger is bent), then hands.solve lays it on Skyrim's own book / letter.   py grips.py -> data/grips.json"""
import json
from hands import *

HANDS = {s: Hand(s) for s in "RL"}


def fingers(knuckle, middle, spread=(0, 0, 0, 0), thumb=(0, 0, 0)):
    k = knuckle if np.ndim(knuckle) else [knuckle] * 4
    m = middle if np.ndim(middle) else [middle] * 4
    return np.array([x for i in range(4) for x in (k[i], m[i], spread[i])] + list(thumb), float)


def book_surface(cover, back=0.0, only=None, kind="book"):
    parts = [(v, t) for n, v, t in model_mesh(kind, book_pose(cover))]
    if only == "right":
        parts = [(v, t[(v[t][:, :, 0] > SPINE_X + 0.5).all(1)]) for v, t in parts]
    if only == "left":
        parts = [(v, t[(v[t][:, :, 0] < SPINE_X - 0.5).all(1)]) for v, t in parts]
    out = []
    for v, t in parts:
        v = v.copy()
        v[v[:, 2] < -0.3, 2] -= back      # a thicker book: its back further away
        if len(t):
            out.append((v, t))
    return Surface(out)


def letter_surface():
    return Surface([(v, t) for n, v, t in model_mesh("letter", letter_pose(1.0))])


FRONT, BACK = 1, -1
HOLD = {-1: 0, 0: FRONT, 1: BACK, 2: BACK, 3: BACK, 4: BACK}
CRADLE = {k: BACK for k in range(-1, 5)}
TOUCH = {0: 1.0, 1: 0.8, 2: 1.0, 3: 0.9, 4: 0.5}

# ---- written by hand
# a book's outer edge in the right hand: the forearm comes along beside it, the thumb on the page's margin, the fingers round the edge and behind
BOOK_WRIST = np.array([14.0, -10.0, 0.8])
BOOK_THUMB = np.array([5.8, 1.2, 2.0])     # its tip on the right page's margin
BOOK_FINGERS = [-0.22, 0.88, -0.42]
BOOK_PALM = [-0.93, -0.15, 0.2]
BOOK_CURL = fingers([0.45, 0.5, 0.55, 0.6], [0.6, 0.6, 0.6, 0.65], (-0.06, -0.02, 0.03, 0.08), (0.25, 0.0, 0.1))
# the left hand carries it from below, by the spine: the palm up against the cover, the fingers across the back, the thumb behind as well
CRADLE_WRIST = np.array([-16.0, -12.2, -4.8])
CRADLE_THUMB = np.array([-15.2, 1.6, -1.9])
CRADLE_FINGERS = [0.8, 0.6, 0.0]
CRADLE_PALM = [0.0, 0.0, 1.0]
CRADLE_CURL = fingers([0.05, 0.05, 0.1, 0.15], [0.1, 0.1, 0.12, 0.15], (-0.12, -0.04, 0.05, 0.14), (-0.1, 0.1, 0.0))
# a letter between the thumb and the first fingers, by its lower right edge, the forearm level
NOTE_WRIST = np.array([12.4, -14.4, 3.2])
NOTE_THUMB = np.array([4.6, -5.8, 0.7])
NOTE_FINGERS = [-0.3, 0.76, -0.56]
NOTE_PALM = [-0.9, -0.1, 0.35]
NOTE_CURL = fingers([0.45, 0.6, 0.75, 0.85], [0.6, 0.75, 0.9, 1.0], (-0.05, 0, 0.03, 0.05), (0.25, 0.1, 0.15))

# the same letter turned over (seen from its front, which looks away from the reader now): the wrist below it, the thumb up along it, the fingers round its edge
BACK_WRIST = np.array([1.6, -16.4, 2.8])
BACK_THUMB = np.array([7.4, -6.6, 0.7])
BACK_FINGERS = [0.9, 0.42, -0.1]
BACK_PALM = [-0.1, 0.15, -1.0]
BACK_CURL = fingers([0.55, 0.7, 0.8, 0.85], [1.0, 1.1, 1.15, 1.2], (-0.05, 0, 0.03, 0.05), (0.1, 0.1, 0.1))


def make():
    out, rep = {}, {}

    def keep(name, side, res):
        H, p, r, c = res
        out[name] = dict(side=side, hand=H.tolist(), pose=p.tolist())
        rep[name] = (r, round(c, 2))
        return H, p

    R, L = HANDS["R"], HANDS["L"]
    opened, closed = book_surface(1.0), book_surface(0.0)
    start = rigid(hand_axes(BOOK_FINGERS, BOOK_PALM), BOOK_WRIST)
    ro = keep("BookOpenR", "R", solve(R, start, BOOK_CURL, [opened], HOLD, TOUCH, [(0, BOOK_THUMB, 0.8)]))
    keep("BookClosedR", "R", solve(R, ro[0], ro[1], [closed], HOLD, TOUCH, [(0, BOOK_THUMB + [0.3, 0, 0.9], 0.8)], hold=1.5))
    keep("BookOpenL", "L", solve(L, rigid(hand_axes(CRADLE_FINGERS, CRADLE_PALM), CRADLE_WRIST), CRADLE_CURL, [opened], CRADLE, TOUCH, [(0, CRADLE_THUMB, 0.6)], hold=1.5))
    for name, back in (("Thin", -1.0), ("Thick", 2.0)):   # Clips::kThinBack / kThickBack against kFitBookBack
        for grip, side, surf in (("OpenR", "R", 1.0), ("ClosedR", "R", 0.0), ("OpenL", "L", 1.0)):
            h, g = HANDS[side], out["Book" + grip]
            H, p = np.array(g["hand"]), np.array(g["pose"])
            thumb = h.pads(h.verts(H, p), 0)               # (the front doesn't change: the thumb stays)
            keep(name + grip, side, solve(h, H, p, [book_surface(surf, back)], CRADLE if side == "L" else HOLD, TOUCH, [(0, thumb, 1.5)], hold=0.6))
    sheet = letter_surface()
    n = keep("NoteR", "R", solve(R, rigid(hand_axes(NOTE_FINGERS, NOTE_PALM), NOTE_WRIST), NOTE_CURL, [sheet], HOLD, {0: 1.0, 1: 1.0, 2: 0.9, 3: 0.4, 4: 0.1}, [(0, NOTE_THUMB, 0.8)]))
    keep("NoteBackR", "R", solve(R, rigid(hand_axes(BACK_FINGERS, BACK_PALM), BACK_WRIST), BACK_CURL, [sheet], {**HOLD, -1: FRONT}, {0: 1.0, 1: 0.6, 2: 0.3}, [(0, BACK_THUMB, 0.6)], hold=1.8, free=2.0))
    return out, rep


if __name__ == "__main__":
    out, rep = make()
    for n, r in rep.items():
        print(n, r, 'wrist', np.round(np.array(out[n]["hand"])[:3, 3], 1), 'pose', np.round(out[n]["pose"], 2).tolist())
    json.dump(out, open("data/grips.json", "w"), indent=1)
