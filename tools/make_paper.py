r"""Builds res/meshes/CrimsonBooks/PaperBones.nif: the bones a letter's sheet bends with (src/PaperMesh.h has the same grid).

Two small skinned sheets on a grid of 5 x 10 bones. Nothing of them is ever shown: the plugin takes the bones and the
skins and hangs the letter's own two sides (its vertices, its textures) on them.
usage: python make_paper.py   (its NIF writer, nif.py, has to be on PYTHONPATH)
"""
import re
from pathlib import Path

import numpy as np

import nif as N  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
TEXTURE = r"textures\clutter\books\Note02.dds"
TEXTURE_N = r"textures\clutter\books\Note02_n.dds"


def grid():
    """the bones' places, read from the header"""
    text = (ROOT / "src" / "PaperMesh.h").read_text(encoding="utf-8")
    columns = int(re.search(r"kColumns = (\d+)", text).group(1))
    half = float(re.search(r"kHalfWidth = ([\d.]+)f", text).group(1))
    middle = float(re.search(r"kMiddle = ([\d.]+)f", text).group(1))
    rows = [float(x) for x in re.findall(r"-?[\d.]+(?=f)", re.search(r"kRowAt\{([^}]*)\}", text).group(1))]
    return columns, [(-half + 2 * half * c / (columns - 1), y, middle) for y in rows for c in range(columns)]


def main():
    columns, rest = grid()
    n = len(rest)
    P = np.array(rest, dtype=np.float32)
    mesh = {"P": P, "UV": np.stack([(P[:, 0] + 8.4) / 16.8, 0.5 - P[:, 1] / 22.2], 1), "N": np.tile([0.0, 0.0, 1.0], (n, 1)),
            "T": np.tile([0.0, -1.0, 0.0], (n, 1)), "B": np.tile([1.0, 0.0, 0.0], (n, 1)), "C": np.ones((n, 4))}
    tris = []
    for r in range(n // columns - 1):
        for c in range(columns - 1):
            a = r * columns + c
            tris += [(a, a + 1, a + columns + 1), (a, a + columns + 1, a + columns)]
    weights = np.zeros((n, 4), np.float32)
    weights[:, 0] = 1.0
    indices = np.zeros((n, 4), int)
    indices[:, 0] = np.arange(n)

    f = N.File()
    root = f.add(N.BSFadeNode("PaperBones"))
    f.roots = [root]
    paper = f.add(N.NiNode("Paper"))
    root.children.append(paper)
    bones = []
    for i, at in enumerate(rest):
        bone = f.add(N.NiNode(f"Paper{i:02}", translation=at))
        paper.children.append(bone)
        bones.append(bone)
    for side in range(2):
        textures = f.add(N.BSShaderTextureSet(TEXTURE, TEXTURE_N))
        shader = f.add(N.BSLightingShaderProperty(textures, skinned=True, double_sided=False, specular=0.05, glossiness=10.0))
        shape = f.add(N.BSTriShape(f"PaperSide{side}", mesh, tris, shader))
        data = f.add(N.NiSkinData(np.array(rest), weights, indices, P))
        partition = f.add(N.NiSkinPartition(mesh, tris, weights, indices, n))
        shape.skin = f.add(N.NiSkinInstance(data, partition, paper, bones))
        root.children.append(shape)
    out = ROOT / "res" / "meshes" / "CrimsonBooks" / "PaperBones.nif"
    out.parent.mkdir(parents=True, exist_ok=True)
    print(f"{out}: {f.write(out)} bytes, {n} bones")


if __name__ == "__main__":
    main()
