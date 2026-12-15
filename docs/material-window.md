# The material window: the plan

The next step after the homework (docs/homework.md), set by David on
2026-12-14: "lets do our homework first, and the new features". The
material window comes first, then the Windows installer with CalculiX
inside (unsigned).

A DRAFT until David has answered the questions at the end. Resume from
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
- Choosing the material and its bodies: one step in COMSOL and
  Onshape; a table with one row per part, several rows set at once, in
  Fusion; separate steps in ANSYS, Abaqus and PrePoMax.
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
  FreeCAD's library is found where FreeCAD is installed (system, Flatpak,
  AppImage, Windows, macOS), and the user's own folder.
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

1. Reading the library: find FreeCAD's card folders on each platform,
   read every card (both elastic models, units) into a list with groups,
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
2. Assigning: pick the material and its groups in one step (COMSOL), a
   table with one row per part (Fusion), or pick here and assign in
   Properties?
3. Fix the old form's faults 1, 2, 4 and 6 now, as a stopgap, or go
   straight to the window?

## Status

| # | Step | Status |
|---|------|--------|
| 0 | Survey of how others pick a material | Done: docs/survey/materials.md section 4 |
| 1 | Reading the library | Waiting on the questions |
| 2 | Search | |
| 3 | The window | |
| 4 | Properties | |
| 5 | The card's state | |
| 6 | The walkthrough | |
