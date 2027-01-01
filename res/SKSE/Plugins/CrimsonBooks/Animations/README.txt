Crimson Books: the animations
=============================

Every animation is a .glb file (glTF 2.0). The mod reads them when the game starts.


Changing one in Blender
-----------------------
1. New file, delete everything in it. Output properties > Frame Rate: 30 fps. Set it BEFORE importing.
2. File > Import > glTF 2.0, open the .glb.
3. Select the armature, go to Pose Mode and change the poses / keys. Only the poses: don't move bones in Edit Mode,
   don't rename them, keep the figure's mesh.
4. File > Export > glTF 2.0, format glTF Binary (.glb), the same file name. The default options are right.
5. In the game: Crimson Books menu > Troubleshooting > Read the animation files again (or restart the game).
If a file can't be used, the menu and Documents\My Games\Skyrim Special Edition\SKSE\CrimsonBooks.log say why.
Keep a copy of the original files.


The body
--------
BookOut, NoteOut        taken out of the pocket
BookOpen                the book is opened
BookRead, NoteRead      read (one pose)
BookNext, BookPrev      the hand turns a page
NoteFlip, NoteUnflip    the letter is turned over, and back
NoteBack                its back is read (one pose)
NoteNext, NoteNextBack  a long letter, read on its front, on its back: the free hand draws the front sheet off and puts it
                        behind the other one (the way back is the same backwards)
MapOut, MapRead, MapIn  a wide fishing map in both hands: taken out, read (one pose), put away
TomeFloat               a spell tome: the hands let the open book go and it floats; it falls apart from 1.35 to 3.35 s
BookLight               a light spell: the right hand turns its palm up (the magic is there from 0.4 s), passes over the pages (they
                        are lit from 1.1 s), goes back (the magic is gone at 2.3 s)
NoteLight, NoteLightBack  the same with the free hand, a letter read from its front, from its back
MapLight                the same over a wide fishing map
BookClose               the book is closed
BookIn, NoteIn          put away
BookGripThin,           the hands on a thin and on a thick book. Four poses, one second apart: an ordinary book open,
BookGripThick           this book open, an ordinary book closed, this book closed. The difference is added to every animation.

Bones that aren't part of the body:
Item                    the book or letter. Scale 0.01 = still in the pocket (not shown), 1 = in the hand
Book Cover              the front cover, turned over from open to closed
Slider Holds R / L      up = that hand holds the item (the item follows the hands that hold it), down = the hand is free
Slider Opened           up = the hands hold an open book, down = a closed one
Slider Book Time        how far the book's own animation is: opening, closing, the page turning over
Slider Behind R         up = the right fingers are behind the book
A slider is moved straight up: 0 = the bottom of its rail, 10 units = the top.


The Book Menu's own book and letter
-----------------------------------
ModelBookOpen, ModelBookClose, ModelPageForward, ModelPageBack, ModelNoteOpen: the bones of the game's own models. Nearly
all books and letters have them. One second each.
Held Half (ModelNoteOpen) moves the whole letter, so that the half in the hand stays there while it unfolds.
