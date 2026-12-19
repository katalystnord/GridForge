# FreeCAD fixtures

What GridForge's FreeCAD macro hands over (docs/specs/groups-v1.md).

| file | what | known answer |
|---|---|---|
| `box.brep` | the 10 x 20 x 30 mm box at the origin, written by FreeCAD 1.1.4's `exportBrep` (`make.py`) | as `../step/box.step`: faces 1 to 6 are x = 0, x = 10, y = 0, y = 20, z = 0, z = 30 (600, 600, 300, 300, 200, 200 mm2); one solid of 6000 mm3 centred at (5, 10, 15) |
| `box.groups.json` | three groups on it, written by hand from those faces | Back: face 1; Ends: faces 5 and 6; Steel part: solid 1 |
| `user-material.cfg` | a FreeCAD `user.cfg` by hand, its Material part laid out as FreeCAD 26.3 writes it (checked against a real one, 2026-12-19) | the user folder switched off (`UseMaterialsFromConfigDir` 0); custom folder `/work/cards`; one module, Woods, at `/addons/Woods/Resources/Materials`; the Fem group's `CustomMaterialsDir` is another setting and not read |

FreeCAD's `Face1` to `Face6` on this box are those faces in that order
(checked in FreeCAD 1.1.4, 2026-11-18).
