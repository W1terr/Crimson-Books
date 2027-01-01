r"""Builds what the light spell over a page looks like (src/BookLight.cpp poses it), with the textures of the spell tomes:
  res/meshes/CrimsonBooks/Light.nif     skinned shapes, each quad on a bone of its own: "HandGlow", "WispGlow" (round glows),
                                        "HandRays" (shafts of light, standing on their bones, Y up), "Motes" (small sparks);
                                        "Swirl": round patches of the running threads
The numbers of quads are read from src/BookLight.h.
usage: python make_light.py   (make_tome.py beside it and its NIF writer, nif.py, have to be on PYTHONPATH; needs numpy and Pillow)
"""
import re

import numpy as np

import make_tome as T
import nif as N

HEADER = (T.ROOT / "src" / "BookLight.h").read_text(encoding="utf-8")


def number(name):
    return int(re.search(rf"{name} = (\d+)", HEADER).group(1))


def discs(count):
    """a grid each, bright in a ring round its middle and gone well before its edges"""
    steps = list(np.linspace(-0.5, 0.5, 13))

    def alpha(x, y):
        r = 2 * np.hypot(x, y)
        return float((0.35 + 0.65 * T.smoothstep(0.0, 0.45, r)) * (1 - T.smoothstep(0.45, 0.95, r)))

    return T.patch(count, steps, steps, alpha, lambda r, x, y: (0.5 * x + 0.37 * r, 0.5 * y + 0.21 * r), False)


def main():
    f = N.File()
    root = f.add(N.BSFadeNode("CrimsonBooksLight"))  # (the game reads from it how much of an effect shows)
    f.roots.append(root)
    whole, dot = (0, 0, 1, 1), (0, 0, 0.5, 0.5)
    for name, texture, cell, count, foot in (("HandGlow", "Glow", whole, number("kGlowsEach"), False), ("WispGlow", "Glow", whole, number("kGlowsEach"), False),
                                             ("HandRays", "Ray", whole, number("kHandRays"), True), ("Motes", "Dust", dot, number("kMotes"), False)):
        T.add(f, root, name, texture, T.quads([cell] * count, foot), count)
    T.add(f, root, "Swirl", "Flow", *discs(number("kSwirls")))
    out = T.MESHES / "Light.nif"
    print(f"{out}: {f.write(out)} bytes")


if __name__ == "__main__":
    main()
