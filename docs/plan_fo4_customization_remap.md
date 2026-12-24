# Plan: plain nifs free of face bones, and FO4's CustomizationRemap blocks (discussion #411)

**Status, 2026-12-24:**
- **Step 1 is DONE and on main** (build 90): plain nifs without face bones, FO4 and Starfield.
  Tests: TEST_FACEBONES_PLAIN_NIF_HAS_NO_FACE_BONES and TEST_SF_FACEBONES_PLAIN_NIF_HAS_NO_FACE_BONES.
  The full suite passed (406/406). Bad Dog: "This fix is real."
- **Steps 2-3 (the FO4 blocks) are PARKED** until he's out of the current Starfield work. They don't
  ship until he has smoke-tested them in game.

The earlier answers and the evidence are in the appendix.

## Motivation

1. **A real bug in both games.** When a mesh weighted to face bones is exported, the plain nif
   gets the face bones too.
   - **FO4:** a BaseFemaleHead_faceBones round trip writes a plain `head.nif` that skins to all 68
     bones, the `skin_bone_*` ones under their Blender names (`skin_bone_Eye.L`). Vanilla's plain
     head has HEAD 1.0 on vertex 100; ours has HEAD 0.074.
   - **Starfield:** the export code works the same way, and it shows in FSF. 5 of the 883 plain
     nifs paired with a `_facebones` in `Mods/FSF/meshes` skin to `faceBone_*` bones: Bob_M,
     business_m, FSFCanine_cornrows_hairmesh_m, Cropped_M and cropped_bang_m (21 to 26 face bones
     each). Vanilla Starfield has none: all 284 skinned plain nifs are clean.
2. **Completeness, FO4 only (#411).**
   - 460 of 464 vanilla FO4 `_faceBones` nifs carry two NiBinaryExtraData blocks, and we never
     write them.
   - Starfield has nothing like them: none of its 289 vanilla facebones nifs carry NiBinaryExtraData.
   - Nobody knows what the FO4 game does with them.

## Your questions

**"FO4 is limited to 4 bone weights per vertex, so how does it handle several face bones and a
skeleton bone or two?"** Face bones and skeleton bones share the 4 slots, and in vanilla
`_faceBones` nifs the face bones often take most of them. Over all 578,088 vertices:

| skeleton bones on the vertex | vertices |
|---|---|
| 0 (face bones only) | 59,624 |
| 1 | 290,470 |
| 2 | 178,425 |
| 3 | 33,680 |
| 4 | 15,889 |

- 256,544 vertices use all 4 slots, and in 200,107 of them face bones share the slots.
- So the crowding you suspected is real in the `_faceBones` nif. It's by design there, because
  that nif is meant to follow the face.
- In the plain nif it's the bug: our export picks the 4 heaviest over all bones, face bones
  included, and only then writes the plain nif.
- The fix has to drop the face bones **before** choosing the 4 slots, then renormalize. A vertex
  with HEAD 0.074 plus three face bones then gets HEAD 1.0, as vanilla's does.
- Starfield allows up to 8 influences, so it crowds less, but the same order applies.

**"So the remap is a way for the facebones file to carry the plain skeleton's weights, for a
process that only has the facebones file? Does [Starfield] do this too? I'm betting not."**
- That reading fits everything I found: the remap is exactly the plain nif's weights, plus the
  binds of the bones the `_faceBones` list lacks.
- You win the bet. Starfield's facebones nifs carry no such data, so this half of the plan is
  FO4 only.

**"So cloth data is in the base nif only?"** No: the cloth itself is in both nifs. The 14 vanilla
hairs with cloth carry BSClothExtraData in the plain nif *and* the `_faceBones` nif; the other 450
pairs carry it in neither. What's only in the plain nif is the **cloth bones' skin weights**.
- The `_faceBones` hairs never skin to `Hair_*_Cloth*`; their remap brings those bones back
  through NewBonesData.
- So your workflow note holds for the weights. Importing only the `_faceBones` nif loses the
  cloth weighting, and importing only the plain nif loses the face weighting.
- Import both, copy the face weights onto the base mesh, and export splits them again: the plain
  nif drops the face bones, and the `_faceBones` nif keeps them.

## Proposed solution

Don't keep two weightings. Vanilla's difference between them is an artifact of their process.
Keep vanilla's one firm rule instead: **the remap is whatever plain weights we write.**

1. **Plain nif without face bones (FO4 and Starfield).** When the plain nif is written from a
   mesh with face-bone weights:
   - drop the face bones first, then take the heaviest 4 (FO4) or up to 8 (Starfield) of the rest,
     and renormalize to 1;
   - fold a vertex weighted only to face bones into its face bones' nearest non-face ancestors,
     which is HEAD as a rule, so every plain vertex has a skeleton weight;
   - write no face bones to the plain nif.

   The `_faceBones` nif is unchanged. It still takes its 4 heaviest over all the bones its armature
   has; vanilla leaves 10% of its vertices face-only, so it needs no skeleton weight.
2. **FO4: write the remap from those same weights** when the `_faceBones` nif is written.
   - Re-index the weights into the `_faceBones` shape's bone order, as nifly settles it.
   - Each bone they use that the `_faceBones` list lacks (cloth bones, `Neck`) goes into
     NewBonesData, with its bind and bounding sphere from the plain shape. We write zeros where
     vanilla has junk bytes.
   - A mesh with no face-bone weights writes neither block.
3. **FO4 import:** recognise the two blocks and drop them quietly, because export rebuilds them.
   That ends the "Unknown block type" warning. Nothing goes into Blender.
4. **Not built:** any way to give the two nifs different weights.

**One open point for you:**
- In your import-both workflow, the mesh has cloth groups as well as face groups. Whether the
  `_faceBones` nif skins to the cloth bones then depends on whether the facebones armature has
  them.
- Vanilla's `_faceBones` hairs don't skin to cloth bones; the remap covers them.
- I'd leave it as it is (the armature decides) and not add a rule. Say if you want a rule.

## Tests (written first)

- **FO4 head:** the plain nif has no `skin_bone_*` bones, every vertex sums to 1, and vertex 100 is
  HEAD 1.0.
- **FO4 head:** a face-only vertex folds to HEAD; the remap equals the plain nif we wrote, vertex
  for vertex; the import warning is gone.
- **FO4 hair with cloth groups:** the plain nif skins to the cloth bones; the remap's NewBonesData
  lists those the `_faceBones` nif lacks, with the plain shape's binds.
- **Starfield:** a hair with `faceBone_*` weights exports a plain nif with no `faceBone_*` bones.
  The 5 FSF hairs above are the real cases; the test carries its own fixture.
- **No face bones at all:** no blocks are written, and the plain nif is unchanged from today.

## Order of work

1. Step 1, both games, with its tests.
2. Steps 2 and 3 (FO4 blocks).
3. **In-game check, a blocker** (your call). Nothing merges until you've seen it:
   - FO4: a re-exported head and a cloth hair, in chargen with the face reshaped, and on an NPC;
   - Starfield: one of the 5 FSF hairs re-exported, in game.
4. Then re-export the 5 FSF hairs with the fix. That's your data; I'd do it only when you say.

[Do 1. Then stash this whole project. I won't be happy to ship it until I've smoke-tested in game and I don't want to interrupt current work for FO4. We'll implement this when I'm out of the weeds of the current SF work.]

## Appendix: earlier answers and evidence

Bad Dog, 2026-12-23:
- 0: bug to fix; the facebones weights may be crowding out the base skeleton's.
- 1: the weightings should be consistent apart from renormalizing.
- 2: write the blocks by the mesh's data.
- 3: test in game for completeness.

Bad Dog, 2026-12-24:
- Two different weightings aren't worth supporting; vanilla's difference is an artifact of their
  process.
- Steps 1-4 as proposed: yes.
- Face-only vertices must be weighted to something; folding is right.
- The in-game check comes after the work, and it's a blocker.

Evidence (scripts in `C:/Modding/Wright/fo4_customization_remap/`):
- `sibling.py`: the remap equals the plain nif, 479/479 shapes.
- `renorm.py`: dropping face bones and renormalizing matches 8/479; `fold.py`: folding into
  ancestors matches 8/479.
- `slots.py`: the influence counts above. `cloth.py`: BSClothExtraData in 14 pairs, always in both
  nifs.
- The format notes are in memory, `reference_fo4_customization_remap`.

| FemaleHair04 vertex | `_faceBones` nif | plain nif |
|---|---|---|
| 0 | HEAD .273, Head_skin .229, ForeheadMid .498 | HEAD .683, Head_skin .317 |
| 500 | HEAD .592, CheekBoneBack .094, R_Ear .201, R_Temple .114 | HEAD .388, Head_skin .357, Hair_R_Cloth00 .21, Hair_R_Cloth01 .044 |
| 4000 | HEAD .557, L_Ear .443 | HEAD .24, Head_skin .219, Hair_L_Cloth00 .274, Hair_L_Cloth01 .267 |
