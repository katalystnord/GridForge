# A material library for GridForge's tests

Two folders read as two libraries, `builtin` and `user`
(tests/test_material_library.cpp).

| file | from | known answer |
|---|---|---|
| `builtin/Standard/Metal/Steel/Steel-S235JR.FCMat` | FreeCAD 26.3's own card (commit bdfd04f951df), by M. Münch, LGPL-2.0-or-later, unchanged | E 210000 MPa (line 28), nu 0.3, density 7800 kg/m^3 (line 22); EN 10025, 1.0037; its parent is `Appearance/Steel` |
| `builtin/Appearance/Steel.FCMat` | FreeCAD 26.3's own card, by David Carter, CC-BY-4.0, unchanged | no `Models`: a card with no values; UUID 4b849c55-..., S235JR's parent |
| `builtin/Fluid/Water.FCMat` | FreeCAD 26.3's own card, by Qingfeng Xia, LGPL-2.1-or-later, unchanged | density 998 kg/m^3, kinematic viscosity 1.005e-6 m^2/s |
| `user/Mine/My-S235.FCMat` | by hand | inherits S235JR; its own E 205 GPa (line 14); density 7800 and nu 0.3 from S235JR |
| `user/Orphan.FCMat` | by hand | names a parent no folder holds; its own E 70 GPa, nu 0.33 |
| `user/Loop-A.FCMat`, `user/Loop-B.FCMat` | by hand | each inherits the other: both refused |
| `user/broken.FCMat` | a copy of `../materials/broken.FCMat` | not YAML: refused, the rest still read |
