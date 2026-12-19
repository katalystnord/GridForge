# Material cards for GridForge's tests

| file | from | known answer |
|---|---|---|
| `Steel-Generic.FCMat` | FreeCAD 1.1.4's own card (its Flatpak, `Mod/Material/Resources/Materials/Standard/Metal/Steel/`), by Juergen Riegel, CC-BY-3.0, copied unchanged | IsotropicLinearElastic: E 200000 MPa, nu 0.3; Density 7900 kg/m^3 |
| `Steel-S235JR.FCMat` | FreeCAD 26.3's own card (`src/Mod/Material/Resources/Materials/Standard/Metal/Steel/` at commit bdfd04f951df, 2026-12-03), by M. Münch, LGPL-2.0-or-later, copied unchanged | LinearElastic: E 210000 MPa, nu 0.3, Density 7800 kg/m^3 (density inside the elastic model) |
| `appearance-Steel.FCMat` | FreeCAD 26.3's own `Materials/Appearance/Steel.FCMat` (commit bdfd04f951df), by David Carter, CC-BY-4.0, copied unchanged | no `Models`, only colors: read with no values, not refused |
| `comma-decimal.FCMat` | by hand | E "2200,50 MPa", nu "0,37": a decimal comma, read as FreeCAD reads it, 2200.5 MPa and 0.37 |
| `tensense-ro.FCMat` | written by TenSense 0.3.0 (its FreeCAD check, `build-ninja/freecad-check/ro.FCMat`), copied unchanged | LinearElastic: E 199.9 GPa; no Poisson's ratio, no density (a tensile test measures neither) |
| `tensense-ro-plastic.inp` | written by TenSense 0.3.0 with `tensense-ro.FCMat`, from the same curve, copied unchanged | a `*PLASTIC` block, true stress against true plastic strain, MPa: Rp0.2 301.05504 MPa at 0, hardening to 666.63175 MPa at 0.28429565 |
| `Water.FCMat` | FreeCAD's own card (`src/Mod/Material/Resources/Materials/Fluid/Water.FCMat` at commit c38cf7e637b6, 2026-12-13), by Qingfeng Xia, LGPL-2.1-or-later, copied unchanged | Fluid: Density 998 kg/m^3, KinematicViscosity 1.005e-6 m^2/s (1.005 mm^2/s) |
| `hand-units.FCMat` | by hand | E 70 GPa, nu 0.33, density 2.7 g/cm^3 (in the file's comments in every unit) |
| `odd-unit.FCMat` | by hand | E in psi: refused, not converted |
| `poisson-unit.FCMat` | by hand | Poisson's ratio "0.3 MPa": refused |
| `broken.FCMat` | by hand | not YAML: refused |

Steel-Generic.FCMat is Juergen Riegel's work for FreeCAD, licensed
CC-BY-3.0 (its `General.License`); it is here to test reading, unchanged.

Steel-S235JR.FCMat is M. Münch's work for FreeCAD, licensed
LGPL-2.0-or-later (its `General.License`); it is here to test reading,
unchanged.

appearance-Steel.FCMat is David Carter's work for FreeCAD, licensed
CC-BY-4.0 (its `General.License`); it is here to test reading, unchanged.

Water.FCMat is Qingfeng Xia's work for FreeCAD, licensed LGPL-2.1-or-later
(its `General.License`); it is here to test reading, unchanged.
