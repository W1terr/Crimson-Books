"""Skyrim's hand as something to pose: joint angles on top of the skeleton's own rest, and a solver that lays fingers on an item so that
they touch it and nothing goes through. The poses it starts from are written by hand (grips.py)."""
from common import *
HAND_MESH = next(i for i, m in enumerate(SKY["meshes"]) if m["name"] == "malehands_1")
BIG = 1e6


class Surface:
    """an item (or a part) as two height maps over its own x / y: front +z, back -z"""

    def __init__(s, parts, step=0.25):
        V, T, n = [], [], 0
        for v, t in parts:
            V.append(v); T.append(t + n); n += len(v)
        V, T = np.concatenate(V), np.concatenate(T)
        s.step, s.lo = step, V[:, :2].min(0) - step
        size = np.ceil((V[:, :2].max(0) + step - s.lo) / step).astype(int) + 1
        s.top, s.back = np.full(size, -BIG), np.full(size, BIG)
        u, v = np.meshgrid(np.linspace(0, 1, 81), np.linspace(0, 1, 81))
        ok = u + v <= 1.0001
        u, v = u[ok], v[ok]
        for a, b, c in T:
            p = V[a] * (1 - u - v)[:, None] + V[b] * u[:, None] + V[c] * v[:, None]
            i = np.round((p[:, :2] - s.lo) / step).astype(int)
            np.maximum.at(s.top, (i[:, 0], i[:, 1]), p[:, 2])
            np.minimum.at(s.back, (i[:, 0], i[:, 1]), p[:, 2])
        s.there = s.top > -BIG

    def at(s, p):
        q = (p[:, :2] - s.lo) / s.step
        n = np.array(s.top.shape)
        i = np.clip(np.floor(q).astype(int), 0, n - 2)
        f = np.clip(q - i, 0, 1)
        ok = np.all((q >= 0) & (q <= n - 1), 1)
        top = back = 0
        for a in (0, 1):
            for b in (0, 1):
                w = (f[:, 0] if a else 1 - f[:, 0]) * (f[:, 1] if b else 1 - f[:, 1])
                c = s.there[i[:, 0] + a, i[:, 1] + b]
                ok = ok & c
                top = top + w * np.where(c, s.top[i[:, 0] + a, i[:, 1] + b], 0)
                back = back + w * np.where(c, s.back[i[:, 0] + a, i[:, 1] + b], 0)
        return top, back, ok


class Hand:
    """pose: 4 fingers x (knuckle, middle joint, spread) and the thumb (closing, swing, tip), radians; +: curls to the palm"""

    def __init__(s, side, skin=True):
        s.side = side
        s.name = B("Hand", side)
        s.fingers = [B(f"Finger{i}{j}", side) for i in range(5) for j in range(3)]
        H = REST[s.name]
        back = np.linalg.inv(H)
        s.rel = [back @ REST[n] for n in s.fingers]                       # hand space, at rest
        s.local = [(np.linalg.inv(REST[PARENT[n]]) @ REST[n]) for n in s.fingers]
        pts = [m[:3, 3] for m in s.rel]
        across = unit(pts[3] - pts[12])                                   # little -> index knuckle
        along = unit(pts[6])
        s.palm = np.array([0, -1.0, 0])
        s.sign = []
        for k in range(15):
            ax = s.rel[k][:3, 0]
            tip = pts[k + 1] - pts[k] if k % 3 < 2 else pts[k] - pts[k - 1]
            s.sign.append(np.sign(np.cross(ax, tip) @ s.palm))
        # the thumb: closing brings it onto the fingers, the swing moves it along them
        d = unit(pts[2] - pts[0])
        to = unit((pts[4] + pts[7]) / 2 + s.palm * 2.0 - pts[2])
        s.close = unit(np.cross(d, to))
        s.swing = unit(np.cross(s.close, d)) * (1 if side == "R" else -1)
        if skin:
            s._skin(H)

    def _skin(s, H):
        """the vanilla hand's mesh, for the solver"""
        side, k = s.side, HAND_MESH
        m = meshes()
        V, w, j = m[f"v{k}"], m[f"w{k}"], m[f"j{k}"]
        mine = [s.name, B("Forearm", side), B("ForearmTwist1", side), B("ForearmTwist2", side)] + s.fingers
        idx = {BONES.index(n): i for i, n in enumerate(mine)}
        keep = np.array([any(a > 0 and b in idx for a, b in zip(w[q], j[q])) for q in range(len(V))])
        re = -np.ones(len(V), int); re[keep] = np.arange(keep.sum())
        T = re[m[f"t{k}"]]
        s.tri = T[(T >= 0).all(1)]
        s.w = w[keep]
        s.j = np.vectorize(lambda x: idx.get(x, 0))(j[keep])
        s.v = np.c_[(V[keep] - H[:3, 3]) @ H[:3, :3], np.ones(keep.sum())]
        s.v[:, :3] = s.v[:, :3]
        top = s.j[np.arange(len(s.j)), s.w.argmax(1)]
        s.group = np.where(top < 4, -1, (top - 4) // 3)
        s.joint = np.where(top < 4, -1, (top - 4) % 3)
        s.mine = mine

    def bend(s, p):
        """15 finger bones (4x4, hand space)"""
        out = []
        p = np.asarray(p, float)
        for i in range(5):
            up = np.eye(4)
            for j in range(3):
                L = s.local[3 * i + j].copy()
                if i == 0:
                    if j == 0:
                        L[:3, :3] = rotvec(s.swing * p[13]) @ rotvec(s.close * p[12] * 0.45) @ L[:3, :3]
                    else:
                        ax = s.rel[3 * i + j - 1][:3, :3].T @ s.close
                        L[:3, :3] = rotvec(ax * (p[12] * 0.55 if j == 1 else p[14])) @ L[:3, :3]
                else:
                    knuckle, middle, spread = p[3 * (i - 1):3 * i]
                    a = (knuckle, middle * 0.62, middle * 0.38)[j]
                    L[:3, :3] = L[:3, :3] @ axang([1, 0, 0], s.sign[3 * i + j] * a)
                    if j == 0:
                        L[:3, :3] = rotvec(s.palm * (spread if s.side == "R" else -spread)) @ L[:3, :3]
                up = up @ L
                out.append(up)
        return out

    def verts(s, H, p):
        F = s.bend(p)
        M = [np.eye(4)] * 4 + [f @ np.linalg.inv(r) for f, r in zip(F, s.rel)]
        M = np.stack(M)
        v = sum(s.w[:, [k]] * np.einsum("nij,nj->ni", M[s.j[:, k]], s.v)[:, :3] for k in range(4))
        return v @ H[:3, :3].T + H[:3, 3]

    def pads(s, v, g):
        return v[(s.group == g) & (s.joint == 2)].mean(0)


def solve(hand, H0, p0, surf, rule, touch, aim=(), steps=30, gap=0.05, hold=1.0, free=0.5):
    """H0, p0: the pose written by hand. rule {group: +1 in front, -1 behind, 0 whichever side is nearer}; touch {group: weight};
    aim [(group, point, weight)]"""
    x = np.zeros(21)

    def put(x):
        H = H0.copy()
        H[:3, 3] += x[:3]
        H[:3, :3] = rotvec(x[3:6]) @ H0[:3, :3]
        return H, p0 + x[6:]

    side = np.array([rule.get(k, 0) for k in range(-1, 5)])[hand.group + 1]

    def gaps(v):
        g = np.full(len(v), BIG)
        for sf in surf:
            top, back, ok = sf.at(v)
            f, b = v[:, 2] - top, back - v[:, 2]
            d = np.where(side > 0, f, np.where(side < 0, b, np.maximum(f, b)))
            g = np.where(ok, np.minimum(g, d), g)
        return g

    def residual(x):
        H, p = put(x)
        v = hand.verts(H, p)
        g = gaps(v)
        r = []
        for k, w in touch.items():
            q = g[(hand.group == k)]
            q = q[q < BIG / 2]
            r.append(w * 3 * np.clip((np.sort(q)[:4].mean() if len(q) else 2.0) - gap, -4, 4))
        for k in range(-1, 5):
            q = g[hand.group == k]
            q = np.minimum(q[q < BIG / 2] - gap * 0.4, 0)
            r.append(5 * np.sqrt((q * q).sum() / 5) if len(q) else 0.0)
        for k, pt, w in aim:
            r += list((hand.pads(v, k) - pt) * w)
        r += list(x[:3] * 0.12 * hold) + list(x[3:6] * 3.0 * hold) + list(x[6:18] * 1.0 * free) + list(x[18:] * 0.9 * free)
        # joints stay in what a finger can do
        q = p[:12].reshape(4, 3)
        r += list(np.maximum(-0.35 - q[:, 0], 0) * 8) + list(np.maximum(-0.28 - q[:, 1], 0) * 10) + list(np.maximum(q[:, 0] - 1.3, 0) * 8) + list(np.maximum(np.abs(q[:, 2]) - 0.25, 0) * 8)
        # neighbours bend alike
        r += list(np.diff(q[:, 0]) * 0.7) + list(np.diff(q[:, 1]) * 0.5)
        return np.array(r)

    lam, r = 1e-2, residual(x)
    c = r @ r
    for _ in range(steps):
        J = np.empty((len(r), 21))
        for k in range(21):
            d = np.zeros(21)
            d[k] = 1e-2 if k < 3 else 2e-3
            J[:, k] = (residual(x + d) - r) / d[k]
        A, b = J.T @ J, J.T @ r
        better = False
        for _ in range(7):
            dx = -np.linalg.solve(A + lam * np.diag(np.diag(A) + 1e-3), b)
            r1 = residual(x + dx)
            if r1 @ r1 < c:
                better = c - r1 @ r1 > 1e-5 * c
                x, r, c, lam = x + dx, r1, r1 @ r1, max(lam * 0.3, 1e-6)
                break
            lam *= 4
        if not better:
            break
    H, p = put(x)
    g = gaps(hand.verts(H, p))
    rep = {k: round(float(g[hand.group == k].min()), 2) for k in range(-1, 5) if (g[hand.group == k] < BIG / 2).any()}
    return H, p, rep, float(c)
