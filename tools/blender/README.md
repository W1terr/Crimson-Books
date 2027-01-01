# The animations

All of the mod's animations are made here, in Blender, from keys and poses written for this mod. They are heavily inspired by Crimson Desert.

**Changing one:** open its scene in `scenes` (Blender 5). The empties are the controls: the hands, elbows, knees, the item and its
cover. Move them, set keys, save, then write the mod's files:

    blender -b scenes/BookNext.blend -P export.py -- "<mod folder>/SKSE/Plugins/CrimsonBooks/Animations"

`NoteFlip` also writes `NoteUnflip`, the same movement backwards. `NoteNext` and `NoteNextBack` (another sheet of a long letter, read on its
front or its back) are played backwards by the mod itself. `MapOut`, `MapRead` and `MapIn` are for the wide fishing maps, held in both hands.
`TomeFloat` is the end of a spell tome: the hands let it go and it hangs in the air.
`BookLight`, `NoteLight`, `NoteLightBack` and `MapLight`: a hand with a light spell passes over what is read.

**From the scripts:**

    blender -b --factory-startup -P clips.py -- BookNext     (one or more names, or none for all: the scene and .glb in out)
    python models.py ../../src/Skeleton.h                    (the book's and letter's own movement, and the mod's bone list)

| File | |
| --- | --- |
| `clips.py` | the keys of every animation |
| `rig.py` | the control rig |
| `grips.py`, `hands.py` | how the hands hold a book, a page, a letter (fitting them again needs meshes of the game, which are not included; the result is in `data`) |
| `models.py`, `common.py` | the book and the letter: opening, turning a page, unfolding |
| `glb.py` | writes the .glb files |
