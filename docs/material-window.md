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
  Two libraries: GridForge's own (shipped) and the user's
  (<data>/GridForge/materials). GridForge looks in no other program's
  folders (David, 2026-12-19); cards from elsewhere, FreeCAD's
  included, come in by "Import cards...", which copies them into the
  user's library.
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
   (the reader knows no platform and no install), both elastic models,
   units, into a list with groups,
   standard numbers where given, and each value's source. Fixtures: a
   few cards copied into tests/fixtures with known values.
1b. Importing cards: copy chosen cards or folders, unchanged, into the
   user's library; each import recorded (where from, checksum, when);
   a name already taken renamed, an identical card not copied twice; a
   card that cannot be read refused with the reason.
2. Search: name, standard number and property range, as a pure
   function over that list.
3. The window: tree, search, values pane, compare, Favorites and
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
   Mecway ships none).
5. No looking in FreeCAD's folders: an import instead (David,
   2026-12-19: finding other programs' folders "is just going to grow
   into a problem"). It is how the surveyed programs take in another's
   materials: PrePoMax copies into the model, renamed on a clash;
   SolidWorks and Fusion copy into a custom library. A copy cannot
   change or vanish under a study when FreeCAD is updated (tenet 10).
   A finder by FreeCAD's rules was written and taken out the same day
   (commit 43c90d1 has it).

## FreeCAD's cards (checked 2026-12-19)

- Pinned to FreeCAD 26.3 (tag, commit bdfd04f951df, 2026-12-03), its
  latest release; FreeCAD now numbers releases by year. Its
  `Resources/Materials/Standard` and `Fluid` hold 146 cards, the same
  files as the 26.3 Flatpak.
- Licenses, each card's `General.License`: 121 LGPL (2.0 or 2.1, or
  later), 21 CC-BY (3.0 and 4.0), 4 CC-BY-SA-4.0. All may be shipped;
  the CC ones need attribution (README and NOTICE, by the attribution
  policy).
- 121 cards name a parent under `Inherits`. Every parent is one of
  FreeCAD's appearance cards (`Materials/Appearance`: Steel, Aluminum,
  Copper and seven more), which hold colors only and no `Models`: so
  inheritance gives no value a solver reads. (First written here as "no
  parent exists", from a search of Standard and Fluid only; corrected
  the same day, after reading FreeCAD's whole library.) GridForge does
  not ship the appearance cards; a missing parent is noted, and FreeCAD
  itself only logs one. A user's card may inherit from a shipped one:
  followed when the parent is found.
- FreeCAD's whole System library also holds appearance and hatch
  pattern cards with no `Models`: read as cards with no values, not
  refused (fixed 2026-12-19, test first).
- Every card gives a density: 135 inside the LinearElastic model (which
  inherits FreeCAD's Density model), 5 in the Density model, 6 in the
  Fluid model. GridForge's reader missed it in LinearElastic (fixed
  2026-12-19, test first; that commit says 133, a regex count that
  missed the cards whose key is "Linear Elastic", with a space; read by
  a YAML parser, 135). Units used: MPa, GPa, kg/m^3, m^2/s.
- Two cards write a value that is not a plain number. PC-Molded's
  "2200,00 MPa": FreeCAD's quantity lexer reads a lone comma as the
  decimal point, and so does GridForge. Argon's kinematic viscosity
  "13.59-6 m^2/s": FreeCAD's grammar reads 13.59 minus 6, 7.59 m^2/s,
  half a million times argon's (about 1.3e-5 m^2/s), without a word;
  GridForge refuses the card and says why. Worth an issue to FreeCAD
  (David's to raise, by FreeCAD's AI policy).
- Standard numbers: `MaterialStandard.StandardCode` (112 cards, such as
  "EN 10025") and `MaterialNumber` (97, such as "1.0037"); no UNS.

## Left for the window (found in step 1)

- Read on this machine (2026-12-19): FreeCAD's Flatpak System library
  (208 cards: its 146 plus appearance and hatch pattern cards with no
  values) and the Woods workbench's library (247 cards, all read), so
  importing either works.
- Cards with no value a solver reads (FreeCAD's appearance and pattern
  cards) are not offered for a study; refused cards (Argon) are shown
  with the reason.
- The window's "Import cards..." starts at the user's home; it does not
  look for FreeCAD.

## Report (2026-12-20)

All six steps are done. Add Material opens the material window; the
chosen card becomes a material, the first on every solid; its row in
Properties shows the card in full, its link to the library card,
where it is used, and the values typed over the card's, each with a
way back. A walkthrough case takes a card from the window to the deck.

The choices made along the way are under the three headings below,
each with where it stands in the field; overturn any. The plastic
curve was left open, then done on 2026-12-22 (its own heading below).
The deck names each value's
source but not the library card the study's copy came from. **David
decided against naming it (2026-12-22):** the solver needs only the
values; the deck is written from the study's own copy of the card and
already names that copy, so a library card that changes, is missing or
has another name changes nothing in the deck; the study keeps the link
for the card's state (step 5).

## Choices made overnight (2026-12-19, for David to overturn)

- **Ranges are typed, from and to, not sliders.** ANSYS is the only one
  surveyed that searches property ranges, with sliders (docs/survey/
  materials.md). Typed numbers say exactly where the bound is, which a
  slider over six orders of magnitude cannot; not checked against
  any program that types them.
- **Values shown in the study's units** (MPa and t/mm^3 in a millimetre
  study), with the card's own value and unit in "From". PrePoMax
  converts to the model's units this way; FreeCAD and COMSOL show the
  card's units.
- **Recent keeps the last five, Favorites as many as are starred**, both
  branches at the top of the tree, kept in the settings with the window
  layout (materials/recent, materials/favorites). ANSYS Engineering Data
  keeps Favorites; ANSYS and FreeCAD keep five recent.
- **Ticking cards compares them** in a Compare tab, values in rows,
  cards in columns, "-" where a card gives none, as ANSYS Engineering
  Data compares.
- **Each value marked "needed" or "missing" for this study**, as COMSOL
  marks required and used properties. A card missing a needed value can
  still be chosen (the value is then typed in), and the window says so;
  a card that cannot be read cannot be chosen and says why, as Fusion
  flags a material it cannot use.
- **Appearance cards are not offered** (colors only, nothing a solver
  reads), as the plan said.
- **Two import buttons**, "Import cards..." and "Import a folder...",
  because one file dialog cannot pick both files and folders on every
  platform. Both start at the user's home.
- **Double-click chooses**, as in a file dialog (convention; not
  checked in each program surveyed).

## Choices made in step 4 (2026-12-20, for David to overturn)

- **A chosen card becomes a material at once**, named after the card
  ("Steel-Generic", then "Steel-Generic 2"); renaming waits for a need.
- **"Blank material"** in the window gives the form for typed values
  (elastic with density, or a hyperfoam), as COMSOL's Blank Material.
- **The first material goes on every solid**: the group holding every
  solid, or a new group Part; a later one shows "no solid yet" and is
  given a group in Properties ("Give it"), which takes the solids from
  the material they had and says so (answer 2). A group given a
  material that holds solids outside the new group is refused with the
  reason, as the study cannot split it.
- **Change card... replaces the material whole**: values typed over the
  old card are dropped and named, as COMSOL and ANSYS replace a
  material.
- **"Use the card's ..."** beside each typed value takes it back, as the
  plan's override mark; each field's hint names the card's value
  ("199900 MPa in tensense-ro.FCMat") or "not in" the card.
- **The plastic curve was left for David** and is done since
  2026-12-22: see "The plastic curve" below. (Saying neither 1.0 path
  needs it was wrong: the strength path's plasticity is in release 1.0.)

## Choices made in step 5 (2026-12-20, for David to overturn)

- **The study's copy is the fingerprint.** The answer said a
  fingerprint of the card's values; the copy in inputs/ is already the
  whole card as chosen, so the link stores only the key and compares
  the copy with the library's card byte for byte. Any change counts,
  a comment as much as a value.
- **Update keeps the old copy** (tenet 10) and the typed values, as
  COMSOL's Reload keeps the material's place; Unlink is COMSOL's Break
  Link.
- **Libraries are keyed by an id** (`gridforge`, `user`), not their
  shown name, so a study made with FreeCAD 26.3's cards still finds its
  card when GridForge ships newer ones, and then says whether it
  changed. Recent and Favorites use the same keys.

## A material saved to My cards (2026-12-27)

"Save to my cards", beside Change card... in Properties, in the Study menu and
on a right-click in the tree, keeps the study's material as a card in the
user's library, for other studies (core/MaterialSave). COMSOL has it as
[Add to Library](https://doc.comsol.com/6.4/doc/com.comsol.help.comsol/comsol_ref_materials.25.58.html),
on the material too.

- The card is FreeCAD's `.FCMat`, in FreeCAD's own models: FreeCAD 26.3 read
  all ten values of one as written (2026-12-27).
- Its description says the study, the day and where each value came from; when
  the material was from a card, that card's author and license too.
- Nothing is written over: a taken name becomes "Steel 2" (`Steel-2.FCMat`),
  as an import's does, and the same values are not kept twice.
- A card has no place for the speed of sound, a plastic curve, values against
  temperature or the laws of an impact: Messages names what stays in the
  study. A foam's terms and a ceramic are no card's.
- The study's material stays as it was, not linked to the new card.

## The plastic curve (David chose the full pattern, 2026-12-22)

How programs take a plastic curve in, checked 2026-12-22 in their own
documentation (David asked for the check before any proposal):

- **A table on the material, everywhere**: true yield stress against
  true plastic strain, the first row at yield with plastic strain 0
  (ANSYS Engineering Data's multilinear isotropic hardening, Abaqus's
  Plastic, SolidWorks's Tables & Curves, PrePoMax's Plasticity, Mecway's
  plastic material, FreeCAD's MaterialMechanicalNonlinear yield points).
  No program keeps a link to an outside file: a file only fills the table.
- **Typed into**: all of them. **Pasted into**: PrePoMax documents it
  (space, comma or tab separated). **Read from a file into the table**:
  Abaqus/CAE (right-click, Read From File: spaces, tabs or commas),
  SimScale (a CSV), Altair SimSolid (Import CSV), COMSOL (an
  interpolation function from a file); ANSYS by scripting only.
- **Plotted**: PrePoMax plots a table (Ctrl+P).
- **True values expected**; the conversion from engineering values is
  left to the user, except SimSolid, which converts on reading.

Sources: ANSYS Workbench scripting, material tabular data (v25.2);
Abaqus/CAE "Entering tabular data" and "Defining plasticity" (2017 to
2024); COMSOL 6.4's elastoplastic plate; SolidWorks 2023's "Defining
Stress-Strain Curves"; PrePoMax 2.5.0's manual; SimScale's plastic
materials page; Altair SimSolid's stress versus strain curve; Mecway's
product page; FreeCAD's wiki, FEM MaterialMechanicalNonlinear.

What GridForge does (gui/MainWindow's showPlasticCurve,
core/PlasticCurve, core/StudyEdit's setMaterialPlastic):

- **A "Plastic curve" table in the material's Properties**, stress
  first, then plastic strain (ccx's, Abaqus's, PrePoMax's and FreeCAD's
  order; SimScale's and SimSolid's CSVs put strain first), the stress in
  the study's unit. Typed into, rows added and removed, rows pasted
  (Ctrl+V) from the current row down.
- **Read from file...**: a *PLASTIC block (TenSense's, or one cut from
  a ccx or Abaqus deck) or rows of two numbers separated by commas,
  semicolons, tabs or spaces, a first row of words taken as headings.
  Refused by name: a temperature column, hardening other than
  isotropic, another keyword.
- **The plot** of the rows beside the table, as they are edited.
- **The check**, as they are edited: no rows, a first plastic strain not
  0, a strain not rising, a stress not above 0 are problems, and Apply
  curve stays off; a falling stress (softening) is a warning: ccx takes
  it, ANSYS does not.
- **Apply curve** keeps it in the study as a *PLASTIC block,
  inputs/<name>-plastic.inp, which the deck includes as before. Another
  curve there before stays, and the new one is numbered beside it (as an
  updated card is). **Take it off** makes the material elastic again;
  the file stays.
- **Ours, for traceability (tenets 9 and 10)**: the block's comment
  lines say where it came from. TenSense's header is kept as it is;
  GridForge adds "Read by GridForge from <file> (SHA-256 ...)", "Typed in
  GridForge", or "Rows changed by hand in GridForge after the above",
  and the units. A curve stated in MPa read into an m-N-s study is
  converted to Pa, and a line says so.
- **Not converted**: engineering values. TenSense converts its test to
  true stress and plastic strain already.
- **Not yet**: kinematic and combined hardening (PrePoMax offers them;
  ccx takes them), and a curve per temperature.

A plastic file named in study.json by hand (or by a script) is
converted when the job is written, as the window converts what it reads
(David, 2026-12-22: "we can just convert"): a block stating MPa in an
m-N-s study goes into the job in Pa, its notes kept and one added for
the conversion; the study's own file is never changed. A file in the
study's units, or stating none, goes in byte for byte; one that is not a
plastic curve stops the job, naming the material and the file
(core/Job.cpp, tests/test_job.cpp).

## Status

| # | Step | Status |
|---|------|--------|
| 0 | Survey of how others pick a material | Done: docs/survey/materials.md section 4 |
| 1 | Reading the library | Done 2026-12-19: core/MaterialLibrary (any list of folders), FreeCAD 26.3's 146 cards shipped in resources/materials/freecad |
| 1b | Importing cards | Done 2026-12-19: core/MaterialImport, into <data>/GridForge/materials |
| 2 | Search | Done 2026-12-19: core/MaterialSearch (words over name, file, group, standard numbers; value ranges, bounds included) |
| 3 | The window | Done 2026-12-19 (overnight): core/MaterialChoice (what a study needs, a card's values in the study's units with their sources, why a card cannot be used, compare, Recent) and gui/MaterialWindow; the old form's Choose... opens it, step 4 replaces the form. Choices below. |
| 4 | Properties | Done 2026-12-20: Add Material opens the window (Blank material for typed values and foams); the first material goes on every solid; the material's row shows its card in full, Change card..., Used by and Give it (moving solids, said), Use the card's for each typed value, and the card's value in each field's hint. The old form's card row is gone. The plastic curve: done 2026-12-22 (below). |
| 5 | The card's state | Done 2026-12-20: a material keeps `"library"`, its card's key (study spec 4.3); Properties says matches, differs or not on this computer, with Update from the library (the old copy kept, the new one numbered) and Unlink; opening a study says which cards differ or are missing. |
| 6 | The walkthrough | Done 2026-12-20: a_card_picked_and_overridden_reaches_the_deck picks Steel-Generic, gives it the box's solid, types E 190000 over the card's, runs the box (the stand-in ccx) and reads the deck: E as entered in the study, nu and density from the card, the solid section on Steel-Generic. |
| 7 | The plastic curve | Done 2026-12-22: the table, Read from file..., paste, the plot, the check, Apply curve and Take it off (above); tests/test_plastic_curve.cpp and the walkthrough's a_plastic_curve_is_read_pasted_checked_and_applied. |
