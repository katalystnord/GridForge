# Material cards from FreeCAD

GridForge's built-in material library (David, 2026-12-19;
docs/material-window.md). Copied unchanged from FreeCAD
(https://github.com/FreeCAD/FreeCAD), release 26.3, commit
`bdfd04f951df2520c80ef7229a83e37b1d89d4a2` (2026-12-03), folders
`src/Mod/Material/Resources/Materials/Standard` and `.../Fluid`: 146 cards,
the same files FreeCAD 26.3 installs. Installed to
`share/gridforge/materials/freecad`.

Each card names its own author and license in `General.Author` and
`General.License`. At this commit:

- 121 cards: LGPL (110 LGPL-2.0-or-later, 11 LGPL-2.1-or-later). The
  license text is `LICENSE` here, as FreeCAD ships it.
- 21 cards: Creative Commons Attribution, 18 CC-BY-3.0
  (https://creativecommons.org/licenses/by/3.0/) and 3 CC-BY-4.0
  (https://creativecommons.org/licenses/by/4.0/).
- 4 cards: CC-BY-SA-4.0 (https://creativecommons.org/licenses/by-sa/4.0/).

The Creative Commons cards, with their creators as each card names them
(all unchanged):

| card | name | author | license |
|---|---|---|---|
| `Standard/Aggregate/Concrete-EN-C35_45.FCMat` | Concrete-EN-C35/45 | Bernd Hahnebach | CC-BY-3.0 |
| `Standard/Aggregate/Concrete-Generic.FCMat` | Concrete | Yorik van Havre | CC-BY-3.0 |
| `Standard/Aggregate/Reinforcement-FIB-B500.FCMat` | Reinforcement-Harry | Bernd Hahnebach | CC-BY-3.0 |
| `Standard/Default.FCMat` | Default | David Carter | CC-BY-4.0 |
| `Standard/Glass/Glass-E-GlassFibre.FCMat` | Glass-E | DaviKaur | CC-BY-3.0 |
| `Standard/Glass/Glass-Generic.FCMat` | Glass | Przemo Firszt | CC-BY-3.0 |
| `Standard/Glass/Glass-S2-GlassFibre.FCMat` | Glass-S2 | DaviKaur | CC-BY-3.0 |
| `Standard/Metal/Aluminum/Aluminum-6061-T6.FCMat` | Aluminum 6061-T6 | FreeCAD | CC-BY-4.0 |
| `Standard/Metal/Aluminum/Aluminum-7075-T6.FCMat` | Aluminum 7075-T6 | FreeCAD | CC-BY-4.0 |
| `Standard/Metal/Steel/CalculiX-Steel.FCMat` | CalculiX-Steel | Juergen Riegel | CC-BY-3.0 |
| `Standard/Metal/Steel/Steel-Generic.FCMat` | Steel-Generic | Juergen Riegel | CC-BY-3.0 |
| `Standard/Thermoplast/ABS-Generic.FCMat` | ABS | Juergen Riegel | CC-BY-3.0 |
| `Standard/Thermoplast/Acrylic-Glass-Generic.FCMat` | Acrylic Glass | Przemo Firszt | CC-BY-3.0 |
| `Standard/Thermoplast/PA6-Generic.FCMat` | Polyamide 6 | Uwe Stöhr | CC-BY-3.0 |
| `Standard/Thermoplast/PC-Molded.FCMat` | PC-Molded | Michael Schloh von Bennewitz | CC-BY-3.0 |
| `Standard/Thermoplast/PEEK-Generic.FCMat` | PEEK-Generic | FreeCAD | CC-BY-SA-4.0 |
| `Standard/Thermoplast/PET-Generic.FCMat` | PET | Uwe Stöhr | CC-BY-3.0 |
| `Standard/Thermoplast/PLA-Generic.FCMat` | PLA | Uwe Stöhr | CC-BY-3.0 |
| `Standard/Thermoplast/PMMA-Generic.FCMat` | PMMA-Generic | FreeCAD | CC-BY-SA-4.0 |
| `Standard/Thermoplast/POM-Copolymer-Generic.FCMat` | POM-Copolymer-Generic | FreeCAD | CC-BY-SA-4.0 |
| `Standard/Thermoplast/POM-Homopolymer-Generic.FCMat` | POM-Homopolymer-Generic | FreeCAD | CC-BY-SA-4.0 |
| `Standard/Thermoplast/PP-Generic.FCMat` | Polypropylene | Uwe Stöhr | CC-BY-3.0 |
| `Standard/Thermoplast/PTFE-Generic.FCMat` | PTFE | Uwe Stöhr | CC-BY-3.0 |
| `Standard/Thermoplast/PVC-Generic.FCMat` | PVC | Uwe Stöhr | CC-BY-3.0 |
| `Standard/Wood/Wood-Generic.FCMat` | Wood | Bernd Hahnebach | CC-BY-3.0 |

What was checked in them (2026-12-19, docs/material-window.md): 121 cards
name a parent under `Inherits`, each one of FreeCAD's appearance cards
(`Materials/Appearance`), which hold colors only and are not copied here,
so inheritance adds no value a solver reads; 135 keep their density inside the
LinearElastic model; the units used are MPa, GPa, kg/m^3 and m^2/s.
Two cards write a value that is not a plain number: PC-Molded's
"2200,00 MPa" (a decimal comma, which FreeCAD reads and so does
GridForge) and Argon's kinematic viscosity "13.59-6 m^2/s", which FreeCAD
reads as 13.59 minus 6 and GridForge refuses, saying why.

To update: copy the two folders from a newer FreeCAD release, unchanged,
and change the release, commit, counts and table here and in NOTICE.
