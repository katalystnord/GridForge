# The material window: the plan

The next step after the homework (docs/homework.md), set by David on
2026-12-14: "lets do our homework first, and the new features". The
material window comes first, then the Windows installer with CalculiX
inside (unsigned).

Questions answered by David on 2026-12-19 (see the end). Resume from
the first open step in the status table.

## Why

David found the Add Material form hard to use (2026-12-14). Reading its
code gave six faults:

1. Young's modulus and Poisson's ratio say "from the card" before any
   card is chosen.
2. Choosing a card shows nothing: the Name stays empty and the values
   are not shown until after "Add material".
3. Choose... opens a bare file dialog in no particular folder; you must
   know where FreeCAD keeps its cards (deep inside a Flatpak).
4. Card and typed values sit side by side with no word on which wins
   (a typed value does).
5. No density (modal and buckling need it), no plastic curve.
6. The card's path is cut short, so you cannot read which is chosen.

## What others do

Surveyed in docs/survey/materials.md: sections 1 to 3 (libraries and
assignment, 2026-12-14) and section 4 (the chooser itself, twelve
programs, 2026-12-15). In short:

- Common: the shipped library is read only and changing it means a
  copy; the study keeps its own copy of the values; search by name only,
  or none (FreeCAD, PrePoMax, ElmerGUI, Abaqus, Mecway).
- Worth taking:
  - search by property range (ANSYS Mechanical, sliders) and by
    standard number such as UNS, DIN, ASTM, AISI (COMSOL);
  - side-by-side comparison of ticked materials (ANSYS Mechanical only;
    FreeCAD users ask for it, issue 10901);
  - the study's material marked as matching its library card, differing
    from it or its card missing, with refresh and break link (ANSYS; COMSOL
    the same with a read-only linked node);
  - favourites and the last few picks, kept across sessions (ANSYS,
    FreeCAD, COMSOL);
  - a material the analysis cannot use marked, with the reason (Fusion).
- Not done anywhere:
  - the source of each value, rather than of the material as a whole;
  - which values the chosen solver will actually read.
- Choosing the material and its bodies: one step in Onshape; a table
  with one row per part, several rows set at once, in Fusion; separate
  steps in ANSYS, Abaqus, PrePoMax and COMSOL. COMSOL puts the first
  material on every domain and settles overlaps by tree order.
- FreeCAD's own picker faults (issues 19996, 25802, 25804): editing
  values is hard, saving over a custom card hides the original, small
  values become 0. Its cards are our main library, so read them with
  care for units.

## The proposal

Two parts, as David described: a separate window for choosing, and
Properties for what the study does with the choice.

The material window (a dialog, opened by "Change..." in Properties and
by Add Material):

- Left: the libraries as a tree, grouped as FreeCAD groups them (Metal,
  Steel, ...), plus the user's own cards, Favourites and Recent.
  The window depends on no one install and no one platform's folders
  (David, 2026-12-19): the reader takes a list of folders, whatever
  holds them; FreeCAD's folders, wherever FreeCAD is installed on
  Linux, Windows or macOS, are only some of the entries, and GridForge
  works with no FreeCAD at all. Which folders it finds, and the user's
  own, are in the settings.
- Above the tree: one search box, by name, by standard number where the
  card gives one, and by a property range ("E 190 to 210 GPa").
- Right: the chosen card's values, each with its unit and where it came
  from (card file, line or model), and a mark on the values the current
  solver will read and on any it needs that the card lacks.
- Tick two or more to compare them in columns.
- OK puts the choice in the study; Cancel changes nothing. Library cards
  are never written from here; "Save as my card..." makes a copy.

Properties (the material's row):

- The name, the card (in full, never cut short), "Change...".
- Where it is assigned (groups or solids).
- Each value shown as the card's ("200000 MPa, from Steel-Generic") or
  as typed over it, the override marked and with a button to go back
  to the card's value.
- Density and a plastic curve, in the same place.
- The card's state: matches the card, differs from it, card missing
  (if a link is kept, question 1).

Tenets this serves: 9 (say how far results can be trusted: each value's
source) and 10 (traceable: which card, which version, what was typed).

## Steps

Each step test first, as always; the window's logic in pure functions
over values, apart from its widgets.

1. Reading the library: read every card in a given list of folders
   (the reader knows no platform and no install), then, apart from it,
   find FreeCAD's card folders by FreeCAD's own rules on all three
   platforms, tested on all three; read every card (both elastic models, units) into a list with groups,
   standard numbers where given, and each value's source. Fixtures: a
   few cards copied into tests/fixtures with known values.
2. Search: name, standard number and property range, as a pure
   function over that list.
3. The window: tree, search, values pane, compare, Favourites and
   Recent (kept in the settings).
4. Properties: the material row as a form of its own (the homework's
   pattern: a Context of values, edits through core::StudyEdit), with
   overrides, density and the plastic curve; the old form removed,
   faults 1 to 6 with it.
5. The card's state (if question 1 is yes): a stored reference to the
   card and a fingerprint of its values, checked when the study opens.
6. The walkthrough: pick Steel-Generic, override E, run the box, read
   the deck.

## Questions for David

1. Should a study keep a link to its library card, so GridForge can say
   "matches, differs, missing" as ANSYS does, or only copy the values
   with their source written beside them?
2. Assigning: pick the material and its groups in one step (Onshape), a
   table with one row per part (Fusion), or pick here and assign in
   Properties (COMSOL, ANSYS)?
3. Fix the old form's faults 1, 2, 4 and 6 now, as a stopgap, or go
   straight to the window?

## Answers (David, 2026-12-19)

1. Keep a link: the study stores a reference to its card and a
   fingerprint of the card's values, and says "matches, differs,
   missing" when it opens (ANSYS, COMSOL).
2. Pick in the window, assign in Properties, as COMSOL, ANSYS, Abaqus
   and FreeCAD do. The first material goes on every solid, as in
   COMSOL. Overlaps are not ranked by order (COMSOL, Abaqus): every
   solid has exactly one material, as in SolidWorks, Fusion, Inspire
   and Onshape, and giving a solid to another material takes it from
   the old one, saying so ("moved from Steel-Generic"). The study model
   already holds this (Setup::assign, one material per group, checked).
3. No stopgap: straight to the window; the old form goes in step 4.
4. GridForge ships its own copy of FreeCAD's cards as its built-in
   library (David, 2026-12-19), as every program with a library ships
   its own (ANSYS, COMSOL, SolidWorks, PrePoMax, ElmerGUI, FreeCAD; only
   Mecway ships none). FreeCAD's installed folders and the user's own
   are further sources beside it, each marked with where it came from.

## FreeCAD's cards (checked 2026-12-19)

- Pinned to FreeCAD 26.3 (tag, commit bdfd04f951df, 2026-12-03), its
  latest release; FreeCAD now numbers releases by year. Its
  `Resources/Materials/Standard` and `Fluid` hold 146 cards, the same
  files as the 26.3 Flatpak.
- Licenses, each card's `General.License`: 121 LGPL (2.0 or 2.1, or
  later), 21 CC-BY (3.0 and 4.0), 4 CC-BY-SA-4.0. All may be shipped;
  the CC ones need attribution (README and NOTICE, by the attribution
  policy).
- 121 cards name a parent under `Inherits`, but no parent exists in the
  library; FreeCAD then only logs "parent not found", so inheritance
  adds no values to any shipped card. A user's card may inherit from a
  shipped one: follow it when the parent exists, say so when not.
- 133 cards keep their density inside the LinearElastic model, which
  inherits FreeCAD's Density model; GridForge's reader missed it there
  (fixed 2026-12-19, test first). Units used: MPa, GPa, kg/m^3, m^2/s.
- Standard numbers: `MaterialStandard.StandardCode` (112 cards, such as
  "EN 10025") and `MaterialNumber` (97, such as "1.0037"); no UNS.

## Status

| # | Step | Status |
|---|------|--------|
| 0 | Survey of how others pick a material | Done: docs/survey/materials.md section 4 |
| 1 | Reading the library | Next |
| 2 | Search | |
| 3 | The window | |
| 4 | Properties | |
| 5 | The card's state | |
| 6 | The walkthrough | |
