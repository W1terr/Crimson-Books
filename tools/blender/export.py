"""A scene of the control rig -> the .glb files the mod reads (after it was changed in Blender).
blender -b scenes/BookNext.blend -P export.py -- <folder of the mod's animations>"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from clips import *

folder = sys.argv[sys.argv.index("--") + 1]
name = os.path.splitext(os.path.basename(bpy.data.filepath))[0]
s = Scene.opened()
frames = s.bake((s.sc["shown from"], s.sc["shown to"]))
times = [i / FPS for i in range(len(frames))]
glb.write_glb(os.path.join(folder, name + ".glb"), s.fig, frames, times)
if name == "NoteFlip":        # and the same way back
    glb.write_glb(os.path.join(folder, "NoteUnflip.glb"), s.fig, frames[::-1], times)
print("written", name)
