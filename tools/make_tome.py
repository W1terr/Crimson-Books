r"""Builds what a spell tome glows and falls apart with (src/Tome.cpp poses it):
  res/meshes/CrimsonBooks/Tome.nif      skinned shapes. Quads, each on a bone of its own: "Dust0".. (specks), "Rays0".. (shafts of
                                        light, standing on their bones, Y up), "Glow" (round glows). Curtains of light out of the
                                        gutter, each on a bone too: "Veil0", "Veil1". Sheets that lie on the two open pages, a bone
                                        for every line across them, so they bend with the paper: "Seam" (the light between the
                                        pages), "Flow0", "Flow1" (light running over them), "Runes" (what is written there)
  res/textures/CrimsonBooks/*.dds       white, the shape in the alpha channel
The numbers of shapes, quads and lines are read from src/Tome.h.
usage: python make_tome.py   (its NIF writer, nif.py, has to be on PYTHONPATH; needs numpy and Pillow)
"""
import re
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

import nif as N  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
MESHES = ROOT / "res" / "meshes" / "CrimsonBooks"
TEXTURES = ROOT / "res" / "textures" / "CrimsonBooks"
HEADER = (ROOT / "src" / "Tome.h").read_text(encoding="utf-8")

# effect shader flags
SKINNED, VERTEX_ALPHA, ZBUFFER_TEST = 1 << 1, 1 << 3, 1 << 31
DOUBLE_SIDED, VERTEX_COLORS, NO_FADE = 1 << 4, 1 << 5, 1 << 3
ADDITIVE = 0x000D  # blend on, src = SRC_ALPHA, dst = ONE
ALWAYS_DRAWN = 1 << 11


def number(name):
    return int(re.search(rf"{name} = (\d+)", HEADER).group(1))


COLUMNS = [float(x) for x in re.findall(r"([\d.]+)f", re.search(r"kColumns\[\]\{(.*?)\}", HEADER).group(1))]


# ---------------------------------------------------------------- textures

def grid(n):
    x = (np.arange(n) + 0.5) / n * 2 - 1
    return np.meshgrid(x, x)


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def speck(n, seed):
    """a scrap of burning paper: a few straight, uneven edges, in a faint glow"""
    rng = np.random.default_rng(seed)
    x, y = grid(n)
    r = np.hypot(x, y)
    inside = np.full_like(x, 1.0)
    for a in np.cumsum(rng.uniform(0.8, 1.7, 5)):
        inside = np.minimum(inside, rng.uniform(0.16, 0.44) - (x * np.cos(a) + y * np.sin(a)))
    flake = smoothstep(-0.03, 0.09, inside) * (0.75 + 0.25 * np.cos(4 * x + seed) * np.cos(5 * y))
    return np.clip(0.95 * flake + 0.25 * np.exp(-(r / 0.4) ** 2), 0, 1) * (1 - smoothstep(0.8, 1.0, r))


def dot(n):
    x, y = grid(n)
    r = np.hypot(x, y)
    return np.clip(np.exp(-(r / 0.22) ** 2) + 0.35 * np.exp(-(r / 0.45) ** 2), 0, 1) * (1 - smoothstep(0.8, 1.0, r))


def dust(n=64):
    """four specks: a round one and three flakes"""
    return np.block([[dot(n), speck(n, 3)], [speck(n, 8), speck(n, 21)]])


def ray(w=64, h=256):
    """a shaft of light: a bright thread in a soft beam, wider and wider, gone at the top"""
    x = (np.arange(w) + 0.5) / w * 2 - 1
    up = (1 - (np.arange(h) + 0.5) / h)[:, None]     # (the texture's V runs down)
    along = np.clip(1 - up, 0, 1) ** 1.3 * smoothstep(0.0, 0.2, up)
    wide = 0.12 + 0.62 * up
    beam = np.exp(-(x / (wide * 0.6)) ** 2) * (0.8 + 0.2 * np.cos(x * 11 / (0.4 + up) + 0.7))
    thread = np.exp(-(x / (wide * 0.13)) ** 2)
    return np.clip(along * (0.6 * beam + 0.4 * thread), 0, 1) * (1 - smoothstep(0.8, 1.0, np.abs(x)))


def halo(n=128):
    x, y = grid(n)
    r = np.hypot(x, y)
    return (0.55 * np.exp(-(r / 0.24) ** 2) + 0.45 * np.exp(-(r / 0.5) ** 2)) * (1 - smoothstep(0.7, 1.0, r))


def soft(image, size):
    """blurred (Gauss; size: how far down, how far across), what leaves on one side comes back on the other"""
    down, across = (np.exp(-2 * (np.pi * np.fft.fftfreq(n) * s) ** 2) for n, s in zip(image.shape, size))
    return np.fft.ifft2(np.fft.fft2(image) * down[:, None] * across[None, :]).real


def look_up(image, y, x):
    """between the pixels, round the edges"""
    h, w = image.shape
    j, i = np.floor(y).astype(int), np.floor(x).astype(int)
    b, a = y - j, x - i
    at = lambda dj, di: image[(j + dj) % h, (i + di) % w]
    return (at(0, 0) * (1 - a) + at(0, 1) * a) * (1 - b) + (at(1, 0) * (1 - a) + at(1, 1) * a) * b


def noise(shape, size, seed):
    """soft noise without a seam at the edges, -1..1 or so; size: its grain (rows, columns)"""
    n = soft(np.random.default_rng(seed).normal(size=shape), size)
    return n / n.std() / 2


def strands(shape, size, thin, seed):
    """bright threads where a noise goes through zero, bent by another one"""
    h, w = shape
    y, x = np.mgrid[0:h, 0:w].astype(float)
    bend = [noise(shape, (h / 14, w / 14), seed + k) * h / 26 for k in (1, 2)]
    n = look_up(noise(shape, size, seed), y + bend[0], x + bend[1])
    return np.exp(-np.abs(n) / thin)


def seam(w=256, h=256):
    """the light between the pages. Left: the gutter, right: the pages' edge; up and down it repeats"""
    u = ((np.arange(w) + 0.5) / w)[None, :]
    one = noise((h, 1), (h / 60, 0), 5) + 0.6 * noise((h, 1), (h / 160, 0), 6)
    reach = np.clip(1 + 0.45 * one, 0.35, 2.0)       # (it reaches further here and there)
    core = 0.75 * np.exp(-(u / 0.028) ** 2)
    light = 0.45 * np.exp(-u / (0.10 * reach)) + 0.22 * np.exp(-u / (0.34 * reach))
    return np.clip(core + light, 0, 1) * (1 - smoothstep(0.7, 1.0, u))


def flow(n=512):
    """light running over the paper: threads, longer the way they run (across)"""
    a = strands((n, n), (n / 60, n / 18), 0.10, 11) * (0.45 + 0.55 * smoothstep(-0.4, 0.5, noise((n, n), (n / 16, n / 9), 12)))
    b = strands((n, n), (n / 110, n / 30), 0.12, 21) * smoothstep(-0.1, 0.7, noise((n, n), (n / 20, n / 12), 22))
    return np.clip(0.8 * a + 0.5 * b, 0, 1)


def veil(w=256, h=256):
    """a curtain of light: many thin rays side by side (it repeats sideways), gone at the top"""
    up = (1 - (np.arange(h) + 0.5) / h)[:, None]
    fine = np.clip(0.5 + 0.6 * noise((1, w), (0, w / 110), 31) + 0.5 * noise((1, w), (0, w / 36), 32), 0, 1.4) ** 2
    tall = np.clip(0.62 + 0.3 * noise((1, w), (0, w / 40), 33), 0.25, 1.0)
    return np.clip(0.75 * fine * np.clip(1 - up / tall, 0, 1) ** 1.4 * smoothstep(0, 0.05, up), 0, 1)


# What is written on the pages. No letters of anybody's: a few strokes each, put together by the dice.
SPREAD = (36.5, 23.0)  # the two pages' size


def glyph(draw, dice, x, y, size, width):
    grid_x, grid_y = (0, 0.5, 1), (0, 0.33, 0.67, 1)

    def at(i, j):
        return x + size * 0.62 * grid_x[i], y + size * grid_y[j]

    stem = dice.integers(0, 3)
    draw.line([at(stem, 0), at(stem, 3)], fill=255, width=width)
    for _ in range(dice.integers(2, 4)):
        i, j = dice.integers(0, 3), dice.integers(0, 4)
        k, m = (i + dice.integers(1, 3)) % 3, np.clip(j + dice.integers(-1, 2), 0, 3)
        draw.line([at(i, j), at(k, m)], fill=255, width=width)
    if dice.random() < 0.35:
        c, r = at(dice.integers(0, 3), dice.integers(0, 4)), size * 0.09
        draw.ellipse([c[0] - r, c[1] - r, c[0] + r, c[1] + r], outline=255, width=width)


def ring(image, dice, center, radius, count, size, width):
    """signs round a circle, their feet to its middle"""
    for k in range(count):
        one = Image.new("L", (int(size * 1.6),) * 2)
        glyph(ImageDraw.Draw(one), dice, size * 0.45, size * 0.3, size, width)
        turn = 2 * np.pi * k / count
        one = one.rotate(-np.degrees(turn), Image.BICUBIC)
        c = center + radius * np.array([np.sin(turn), -np.cos(turn)])
        image.paste(255, (int(c[0] - one.width / 2), int(c[1] - one.height / 2)), one)


def runes(n=1024):
    """the whole spread: a circle of power on the left page, lines and a small sign on the right one"""
    unit = 64.0  # pixels for one of the pages' units, made smaller in the end
    w, h = (int(v * unit) for v in SPREAD)
    image, dice = Image.new("L", (w, h)), np.random.default_rng(77)
    draw = ImageDraw.Draw(image)

    def circle(c, r, width):
        r *= unit
        draw.ellipse([c[0] - r, c[1] - r, c[0] + r, c[1] + r], outline=255, width=width)

    def star(c, r, points, step, width, turn=0.0):
        way = [turn + 2 * np.pi * k * step / points for k in range(points + 1)]
        draw.line([tuple(c + r * unit * np.array([np.sin(a), -np.cos(a)])) for a in way], fill=255, width=width, joint="curve")

    c = np.array([8.9, 11.5]) * unit
    for r, width in ((7.4, 14), (7.05, 6), (5.45, 8), (2.1, 8), (1.75, 5)):
        circle(c, r, width)
    ring(image, dice, c, 6.25 * unit, 26, 0.95 * unit, 7)
    star(c, 5.4, 7, 3, 7)
    star(c, 5.4, 7, 2, 5)
    star(c, 2.1, 3, 1, 6)
    star(c, 2.1, 3, 1, 6, np.pi)
    circle(c, 0.5, 8)
    for k in range(7):
        circle(c + 5.42 * unit * np.array([np.sin(2 * np.pi * k / 7), -np.cos(2 * np.pi * k / 7)]), 0.32, 6)
    y = 2.6
    for line in range(13):
        x, end = 21.0, 34.2
        if line in (4, 12):
            end = 21.0 + 13.2 * (0.55 if line == 4 else 0.35)
        if line in (5, 6, 7, 8):
            x = 26.4                                  # (beside the small sign)
        while x < end:
            for _ in range(dice.integers(2, 7)):
                if x < end:
                    glyph(draw, dice, x * unit, y * unit, 0.82 * unit, 7)
                x += 0.74
            x += 0.5
        y += 1.42
    s = np.array([23.4, 12.5]) * unit
    for r, width in ((2.3, 9), (2.05, 5), (0.7, 6)):
        circle(s, r, width)
    star(s, 2.05, 5, 2, 6)
    big = np.asarray(image, float) / 255
    y, x = (np.mgrid[0:n, 0:n] + 0.5) * np.array([h, w])[:, None, None] / n - 0.5
    fine = look_up(soft(big, (h / n * 0.45, w / n * 0.45)), y, x)
    wide = n / SPREAD[1], n / SPREAD[0]
    shine = soft(fine, [0.13 * v for v in wide]) * 0.9 + soft(fine, [0.45 * v for v in wide]) * 0.7
    return np.clip(0.85 * fine + shine, 0, 1)


def mips(alpha):
    levels = [alpha]
    while max(levels[-1].shape) > 1:
        a = levels[-1]
        if a.shape[0] > 1:
            a = (a[0::2] + a[1::2]) / 2
        if a.shape[1] > 1:
            a = (a[:, 0::2] + a[:, 1::2]) / 2
        levels.append(a)
    return levels


def dds(alpha):
    """uncompressed B8G8R8A8, white, the values as alpha"""
    levels = mips(alpha)
    h, w = alpha.shape
    pixels = struct.pack("<II4sIIIII", 32, 0x41, b"\0\0\0\0", 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    header = struct.pack("<IIIIIII", 124, 0x2100F, h, w, w * 4, 0, len(levels)) + b"\0" * 44 + pixels
    header += struct.pack("<IIIII", 0x401008, 0, 0, 0, 0)
    body = bytearray()
    dice = np.random.default_rng(1)
    for level in levels:
        px = np.full(level.shape + (4,), 255, np.uint8)
        px[..., 3] = np.clip(np.floor(level * 255 + dice.random(level.shape)), 0, 255)  # (no steps where the light ends)
        body += px.tobytes()
    return b"DDS " + header + bytes(body)


def small(alpha):
    """the same as BC3 (a quarter of the size): for the big ones"""
    levels = [v for v in mips(alpha) if min(v.shape) >= 4]
    body = bytearray()
    for level in levels:
        h, w = level.shape
        cells = np.round(level * 255).astype(int).reshape(h // 4, 4, w // 4, 4).transpose(0, 2, 1, 3).reshape(-1, 16)
        high, low = cells.max(1), cells.min(1)
        flat = high == low
        high, low = np.where(flat, np.minimum(low + 1, 255), high), np.where(flat & (low == 255), 254, low)
        steps = np.stack([high, low] + [((7 - k) * high + k * low) // 7 for k in range(1, 7)], 1)
        which = np.abs(cells[:, :, None] - steps[:, None, :]).argmin(2).astype(np.uint64)
        bits = (which << (np.arange(16, dtype=np.uint64) * np.uint64(3))).sum(1, dtype=np.uint64)
        out = np.zeros((len(cells), 16), np.uint8)
        out[:, 0], out[:, 1] = high, low
        out[:, 2:8] = bits.astype("<u8").view(np.uint8).reshape(-1, 8)[:, :6]
        out[:, 8:12] = 255                            # (white in both of the colors)
        body += out.tobytes()
    h, w = alpha.shape
    header = struct.pack("<IIIIIII", 124, 0xA1007, h, w, w * h, 0, len(levels)) + b"\0" * 44
    header += struct.pack("<II4sIIIII", 32, 0x4, b"DXT5", 0, 0, 0, 0, 0) + struct.pack("<IIIII", 0x401008, 0, 0, 0, 0)
    return b"DDS " + header + bytes(body)


# ---------------------------------------------------------------- the mesh

class Shape(N.BSTriShape):
    """a skinned shape with a bounding sphere of its own"""

    def payload(self, f):
        data, head = super().payload(f), len(self.av(f))
        return data[:head] + struct.pack("<4f", 0, 0, 0, 512) + data[head + 16:]


def quads(cells, foot):
    """one quad of size 1 for each cell (u, v, width, height) of the texture; foot: standing on its bone, not around it"""
    n = len(cells) * 4
    P, UV, bones, tris = np.zeros((n, 3)), np.zeros((n, 2)), np.zeros((n, 4), int), []
    for k, (u, v, w, h) in enumerate(cells):
        for j, (x, y) in enumerate(((0, 0), (1, 0), (0, 1), (1, 1))):
            P[4 * k + j] = (x - 0.5, y - (0 if foot else 0.5), 0)
            UV[4 * k + j] = (u + x * w, v + (1 - y) * h)
            bones[4 * k + j, 0] = k
        a = 4 * k
        tris += [(a, a + 1, a + 2), (a + 1, a + 3, a + 2)]
    weights = np.zeros((n, 4))
    weights[:, 0] = 1
    mesh = {"P": P, "UV": UV, "N": np.tile([0.0, 0, 1], (n, 1)), "T": np.tile([0.0, -1, 0], (n, 1)), "B": np.tile([1.0, 0, 0], (n, 1)), "C": np.ones((n, 4))}
    return mesh, tris, weights, bones


def patch(rows, xs, ys, alpha, uv, lines):
    """grids of points: how much of each shows and its place on the texture, by (x, y). lines: a bone for every line of them (the
    bone says where that is), else one for the whole grid"""
    P, UV, C, bones, tris = [], [], [], [], []
    for r in range(rows):
        for i, x in enumerate(xs):
            for y in ys:
                P.append((0.0 if lines else x, y, 0.0))
                UV.append(uv(r, x, y))
                C.append((1, 1, 1, alpha(x, y)))
                bones.append(r * len(xs) + i if lines else r)
        for i in range(len(xs) - 1):
            for j in range(len(ys) - 1):
                a = (r * len(xs) + i) * len(ys) + j
                b = a + len(ys)
                tris += [(a, b, a + 1), (b, b + 1, a + 1)]
    n = len(P)
    weights, indices = np.zeros((n, 4)), np.zeros((n, 4), int)
    weights[:, 0], indices[:, 0] = 1, bones
    mesh = {"P": np.array(P, float), "UV": np.array(UV, float), "N": np.tile([0.0, 0, 1], (n, 1)), "T": np.tile([0.0, -1, 0], (n, 1)),
            "B": np.tile([1.0, 0, 0], (n, 1)), "C": np.array(C, float)}
    return (mesh, tris, weights, indices), max(bones) + 1


def sheet(uv, edge):
    """on the two pages (left, right): lines across them, x from the gutter (0) to the edge (1), y up the page. edge: where it
    starts to fade to the side"""
    return patch(2, COLUMNS, [-0.5, -0.46, -0.42, 0.0, 0.42, 0.46, 0.5],
                 lambda x, y: float((1 - smoothstep(edge, 1.0, x)) * (1 - smoothstep(0.4, 0.5, abs(y)))), uv, True)


def curtain(count):
    return patch(count, [-0.5, -0.45, -0.4, -0.3, 0.0, 0.3, 0.4, 0.45, 0.5], [0.0, 1.0],
                 lambda x, y: float(1 - smoothstep(0.3, 0.5, abs(x))), lambda r, x, y: (0.8 * x + 0.37 * r, 1 - y), False)


def add(f, root, name, texture, made, count):
    mesh, tris, weights, indices = made
    bones = [f.add(N.NiNode(f"{name}_{i:02}")) for i in range(count)]
    root.children += bones
    shader = f.add(N.BSEffectShaderProperty(
        rf"textures\CrimsonBooks\{texture}.dds", "", base_color=(1, 1, 1, 1), base_color_scale=1.0, soft_depth=0.0,
        flags1=SKINNED | VERTEX_ALPHA | ZBUFFER_TEST, flags2=DOUBLE_SIDED | VERTEX_COLORS | NO_FADE, falloff=(1, 1, 1, 1), lighting_influence=0))
    shape = f.add(Shape(name, mesh, tris, shader, f.add(N.NiAlphaProperty(flags=ADDITIVE, threshold=0))))
    shape.flags |= ALWAYS_DRAWN
    data = f.add(N.NiSkinData(np.zeros((count, 3)), weights, indices, mesh["P"]))
    shape.skin = f.add(N.NiSkinInstance(data, f.add(N.NiSkinPartition(mesh, tris, weights, indices, count)), root, bones))
    root.children.append(shape)


def main():
    TEXTURES.mkdir(parents=True, exist_ok=True)
    for name, image in (("Dust", dust()), ("Ray", ray()), ("Glow", halo()), ("Seam", seam()), ("Veil", veil())):
        (TEXTURES / f"{name}.dds").write_bytes(dds(image))
    for name, image in (("Flow", flow()), ("Runes", runes())):
        (TEXTURES / f"{name}.dds").write_bytes(small(image))
    f = N.File()
    root = f.add(N.BSFadeNode("CrimsonBooksTome"))  # (the game reads from it how much of an effect shows)
    f.roots.append(root)

    def single(name, texture, cells, foot=False):
        add(f, root, name, texture, quads(cells, foot), len(cells))

    quarter = [(0, 0, 0.5, 0.5), (0.5, 0, 0.5, 0.5), (0, 0.5, 0.5, 0.5), (0.5, 0.5, 0.5, 0.5)]
    for s in range(number("kDustShapes")):
        single(f"Dust{s}", "Dust", [quarter[k % 4] for k in range(number("kDustEach"))])
    for s in range(number("kRayShapes")):
        single(f"Rays{s}", "Ray", [(0, 0, 1, 1)] * number("kRaysEach"), foot=True)
    for s in range(number("kVeilShapes")):
        add(f, root, f"Veil{s}", "Veil", *curtain(number("kVeilsEach")))
    single("Glow", "Glow", [(0, 0, 1, 1)] * number("kHalos"))
    # (x is the texture's U on both pages: what moves along it runs away from the gutter on both)
    add(f, root, "Flow0", "Flow", *sheet(lambda r, x, y: (0.55 * x, 0.8 * y + 0.43 * r), 0.35))
    add(f, root, "Flow1", "Flow", *sheet(lambda r, x, y: (0.9 * x + 0.3, 1.3 * y + 0.21 + 0.37 * r), 0.2))
    add(f, root, "Runes", "Runes", *sheet(lambda r, x, y: (0.5 + (0.5 if r else -0.5) * min(x, 0.995), 0.5 - 0.99 * y), 0.94))
    add(f, root, "Seam", "Seam", *sheet(lambda r, x, y: (0.004 + 0.99 * x, 0.7 * y + 0.5 * r), 0.7))
    out = MESHES / "Tome.nif"
    print(f"{out}: {f.write(out)} bytes")


if __name__ == "__main__":
    main()
