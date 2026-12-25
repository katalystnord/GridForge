# Heat and thermal stress

ROADMAP, Release 1.0, item 9. Plan, 2026-12-22. Built so far: the thermal
values read from material cards; the two steps, their loads and the deck
(study spec 4.11), held to hand answers; and the window: Heat and Thermal
stress in Add Step, Temperature, Heat flux and Film on picked faces, the
results in degrees Celsius; the heat through each held face, in the Job
log and results.json; and a worked example (examples/tube-heat: a thick
tube, hot inside, its hoop stress within 0.1 % of the formula); and a
heat source from the window: pick a face of the solid, Heat source, and
give the heat it makes in all or per volume, as FreeCAD's Body Heat Source
takes a total power too.

## The heat through a held face (corrected 2026-12-23)

ccx's RFL at a held node leaves out the heat a source, a flux or a film
puts in at that same node. GridForge summed RFL alone and so said too
little wherever one of them met a held face. Now it adds that heat back,
summed at ccx's own Gauss points. Against hand answers, ccx 2.23:

| case | by hand | RFL alone | said now |
|---|---|---|---|
| a ball, 2000 mW made in it, held all over | 2000 mW out | 1558 | 2000 |
| the column, 0.1 mW/mm3, its base held | 2000 out | 1995 | 2000 |
| the column, 0.25 mW/mm2 in at its sides | 2000 out | not looked at | 2000 |
| the column as a cooling fin, 0.01 mW/(mm2 K) on its sides | 4229.0 in | not looked at | 4228.8 |

## Over time (built 2026-12-24, for after 1.0)

A heat or a thermal stress step over time: how long, the longest step, what is
kept, in the same words as a flow over time (study spec 4.11), set in the
step's Properties. The temperatures and stresses are drawn against time in the
Over Time tab.

How others do it: FreeCAD has one switch, thermo-mechanical steady state, and
its own tutorial turns it off for results over time
([its wiki](https://wiki.freecad.org/Transient_FEM_analysis/it)); ccx takes a
step as over time unless it is told STEADY STATE, and then needs the specific
heat ([its manual](https://web.mit.edu/calculix_v2.7/CalculiX/ccx_2.7/doc/ccx/node211.html));
Abaqus lets the steps be set by the largest change of temperature in one
([DELTMX](https://abaqus-docs.mit.edu/2017/English/SIMACAEKEYRefMap/simakey-r-heattransfer.htm)),
and warns that a step can be too short for the size of a quadratic element
([its guide](https://classes.engineering.wustl.edu/2009/spring/mase5513/abaqus/docs/v6.5/books/usb/pt03ch06s05at17.html)).

Tried in ccx 2.23 on the 200 mm steel column, 5 mm quadratic elements, its base
100 K hotter from the first moment, against the exact series; the largest error
at any node, in K:

| steps | 100 s | 500 s | 2000 s | coldest, below its start |
|---|---|---|---|---|
| ccx's own, no longest one, from 1 s | 2.6 | 2.1 | 5.7 | 0 |
| at most 20 K a step (DELTMX) | 2.6 | 2.2 | 5.0 | 10.6 |
| at most 5 K a step | 1.2 | 1.0 | 1.7 | 14.0 |
| at most 50 s, the first 5 | 2.8 | 1.0 | 0.8 | 0 |
| at most 20 s, the first 2 | 2.0 | 0.4 | 0.3 | 0 |
| at most 5 s, the first 0.5 | 0.7 | 0.1 | 0.1 | 0 |

So GridForge gives ccx a longest step, whose halving halves the error, and not
a largest change: that one begins with steps of thousandths of a second, for
which the elements are too large (14 K colder than it can be), and does not
hold the error later. Asked for
at most 1 K a step, ccx stopped at its first one, "increment size smaller than
minimum". The
sizes that go with a step are not worked out beforehand; a part colder or hotter
than it can be is told afterwards.

The energy: from the second step on, the heat ccx says goes in at the held face
is what the part has taken up, to five digits. In the first it leaves out what
warms the held nodes themselves, 3.9e4 of 6.0e5 mJ there.

The stress: the column between two walls, unevenly warm, pushes on each by
E A alpha times its average rise (exact, by Betti's theorem): within 1e-6 at
all four times kept. The mesh check compares the largest stress over the times
kept, the average rise and the heat then going in at each held face. Its time step
stays as given, and it says so: on the column its three meshes settle at 918 mW
within 0.04 %, where the exact answer is 906. Refining by the stress error is refused over time: it goes
by the last moment.

Loads that change over time, built the same day: a table of the values
themselves against time, in degrees Celsius in the window, pasted as a
measurement gives them. Ansys and SimScale take such tables of actual values, a
film's coefficient among them
([Ansys](https://ansyshelp.ansys.com/public/Views/Secured/corp/v251/en/wb_sim/bc_tables_convection_load.html),
[SimScale](https://www.simscale.com/docs/simulation-setup/boundary-conditions/convective-heat-flux/));
PrePoMax multiplies the load's value by its table, and for temperatures its forum
advises a value of 1 with the temperatures in the table
([thread](https://prepomax.discourse.group/t/transient-heat-transfer-with-temperature-bc-magnitude-varying-along-time/923)).
An inlet's table holds shares; a share of a temperature in kelvin would mean
nothing. Held to exact answers in ccx 2.23: a base warmed 100 K in 2000 s, within
0.22 K of its series everywhere; a power up to 5000 mW and back to 0, whose heat
stays behind to 0.04 K of 34.6.

From a steady state, the same day, for a part that cools when its heater stops:
the steady state of the loads' first moment is a step of its own before, and the
heat's loads are given anew after it. A column cooling from its own: within 0.062
K of 20 of the exact series. A thermal stress step so made was stopped by ccx
until an energy was asked for in the first step; settled and with nothing changed,
it now stays, by 0.01 K.

## Radiation (2026-12-24, on the branch for after 1.0)

To what is around the face, at one temperature: an emissivity and that
temperature, which is what Ansys asks for as
[To Ambient](https://ansyshelp.ansys.com/public/views/secured/corp/v252/en/wb_sim/ds_Radiation.html)
(all of it exchanged with the surroundings) and what ccx's
[*RADIATE](https://web.mit.edu/calculix_v2.7/CalculiX/ccx_2.7/doc/ccx/node234.html) takes. Radiation from face to face, inside a
cavity, is below.

Tried in ccx 2.23, on the column, against exact answers:

| | by hand | ccx |
|---|---|---|
| base at 1000 K, the top radiating (0.8) to 293.15 K: the top | 888.34 | 888.34 |
| the same with a film of 0.05 mW/(mm2 K) on it | 816.20 | 816.20 |
| 1 mW/mm3 made in it, the top the only way out: the top | 1449.65 | 1449.65, from a good start only |
| one temperature throughout, 1000 K, facing 1 K: after 4000 s | 829.24 | 829.46, by steps of 20 s |

The third is the one to know about. From 293 K ccx gave up ("too many
cutbacks") and left 5883 K in its file; smaller first increments and loads
brought on by a ramp changed nothing. From anywhere between 0.7 and 1.5 times
the right temperature it was there in one increment. So a steady heat step with
nothing held starts at the temperature at which the whole part would balance. In a
thermal stress step the start is where the part is free of strain, and stays; if
ccx gives up there, the Job log says to take the step over time.

## Radiation from face to face (2026-12-25, on the branch for after 1.0)

Faces that see each other are given one cavity, by name. Ansys asks for the same
as [an enclosure](https://ansyshelp.ansys.com/public/views/secured/corp/v252/en/wb_sim/ds_Radiation.html):
"Perfect", closed, with no temperature around it, or "Open", with one. ccx has
both in [*RADIATE](https://web.mit.edu/calculix_v2.7/CalculiX/ccx_2.7/doc/ccx/node234.html)
(`RnCR`, `CAVITY`; closed by a temperature below absolute zero).

Tried on a ball of 10 mm, emissivity 0.8, heated by 2000 mW inside a sphere of
20 mm, 0.6, held at 300 K. The ball's surface is at 467.73 K by hand. ccx 2.23:

| faces | ccx, closed | heat into the sphere | ccx, open to 300 K | heat into the sphere |
|---|---|---|---|---|
| 502 | 469.58 | 2329 | 466.44 | 1792 |
| 732 | 468.81 | 2192 | 466.84 | 1859 |
| 1764 | 468.35 | 2109 | 467.21 | 1916 |
| 2482 | 468.05 | 2055 | 467.40 | 1948 |

The temperature is good; the heat is not kept. ccx looks from one point of each
flat triangle, and closes a cavity by scaling each face's views to 1 by
themselves, so that what one gives another is not what that one takes. Ansys
says the same of its "Perfect". Others mend this before they solve:
[NASA compared ways to](https://ntrs.nasa.gov/citations/19950020932),
[AcuSolve does it by default](https://help.altair.com/hwcfdsolvers/acusolve/topics/acusolve/training_manual/acusolve_enclosure_radiation_r.htm),
[Sandia's Aria offers it](https://www.sandia.gov/files/sierra/Aria_Users_5_24/command_summary/enclosure_radiation.html).

So here. ccx writes its view factors in a first run (`*VIEWFACTOR, WRITE ONLY`);
each pair's area times factor is made one number for both; in a closed cavity all
are scaled together, a number to each face, till every face sees 1 in all; and
ccx solves with those (`*VIEWFACTOR, READ`). On the coarsest mesh above that gave
467.67 K and 1994 mW, on the third 467.73 K and 2000 mW. Through GridForge:

| | by hand | GridForge |
|---|---|---|
| 2000 mW, the sphere 6 mm thick: the ball's surface | 467.74 | 467.80 |
| 200 W | 1412.87 | 1413.04 |
| the sphere cooled by a film, held nowhere | 474.58 | 474.63 |
| over time from its steady state, 4000 s | 467.74 | 467.96 |

An open cavity is made alike both ways and no more: a view ccx missed and a real
opening look the same. The ball's sphere called open lost 2.7 % of its heat. The
Job log says how much of all round the faces saw. Where an opening is small, a
face put over it at the temperature outside, and the cavity closed, keeps the
heat.

Told besides: what each group gives or takes in its cavity; a cavity said to be
closed whose faces leave edges of the mesh open. ccx does not mirror a cavity cut
at a plane of symmetry, so it has to be whole. Time and memory go with the square
of the number of faces: 2482 took 16 s and 0.4 GB; over 15000 is refused.

From 300 K ccx gave up on the 200 W ball, as it does with radiation to what is
around. A steady heat step therefore starts each solid where its heat in and out
would balance were it all at one temperature, with every cavity taken as one
common middle its faces look into.

## Heat across a contact (2026-12-25, on the branch for after 1.0)

A contact pair may be given a conductance: the heat that passes per area and per
degree between its two sides. Abaqus and ccx have it as
[*GAP CONDUCTANCE](https://web.mit.edu/calculix_v2.7/CalculiX/ccx_2.7/doc/ccx/node209.html);
[Ansys](https://ansyshelp.ansys.com/public/views/secured/corp/v252/en/wb_sim/ds_Contact_Advanced.html)
as Thermal Conductance, by itself a high one, near perfect. ccx without one passes
no heat at all and says nothing, so here a heat step refuses a pair that has none.

Tried on ccx 2.23. Two bars end to end, 10 x 10 x 20 mm each, 50 mW/(mm K), 400 and
300 K at their far ends, 1 mW/(mm^2 K) between them: 5555.6 mW by hand. And a rod
in a sleeve, one round face on the other: 51513 mW by hand.

| | faces free to part | tied |
|---|---|---|
| bars, touching | 5555.6 | 5555.6 |
| bars 0.0001 mm apart | 0 | 5555.4 |
| bars 5 mm apart | not tried | 5555.3 |
| rod in sleeve, two meshes on the round | 39812 | 51507 |
| bars, heat and stress solved together (*COUPLED) | 4284 | 5555.6 |
| mortar | ccx stops: "NOT supported yet" | |

ccx passes heat only where a contact spring is, and faces free to part have one only
where they are into each other: two meshes of one round face are not, everywhere.
So:

- A heat step moves nothing, and writes every pair tied, whatever it is meant to be
  for the forces. Its stiffness changes nothing (tried from 1 to 1e7).
- A thermal stress step takes tied pairs only and refuses the others, by name. The
  temperatures alone can still be had by a heat step.

Tied faces pass heat however far they are apart, so the Job log says how far that
is, with how much of the one is across from the other. What crosses is worked out
from the temperatures on both sides, as ccx's own nodal heat is zero there (it counts
the contact as part of the body).

examples/rod-in-sleeve: 113609 mW by hand, 113587 in at the bore, 113643 across.

How large it is depends on the finish and the pressure.
[SolidWorks' table](https://help.solidworks.com/2012/english/SolidWorks/cworks/Thermal_Contact_Resistance.htm)
gives, in W/(m^2 K), for metal pressed together in air by 1 to 10 atmospheres: stainless steel
2000 to 3700, aluminum 2200 to 12000, copper 10000 to 25000. A thousandth of that
in mW/(mm^2 K). Not yet: a conductance that changes with the pressure or the
temperature, which ccx has.

## Values that change with temperature (2026-12-24, on the branch for after 1.0)

PrePoMax has taken them for every property it supports
[since 1.1.0](https://prepomax.fs.um.si/version-1-1-0/), SimScale by
[a file of temperatures and values](https://www.simscale.com/forum/t/defining-temperature-dependent-material/22562),
and Ansys holds the end values
[beyond the table](https://innovationspace.ansys.com/forum/?p=164624), as ccx does.
So here: a table for conductivity, specific heat, expansion and Young's modulus,
typed or pasted in degrees Celsius beneath the material's values.

Tried in ccx 2.23, on the column, against exact answers:

- conductivity 60 at 300 K to 25 at 1000 K, between those two temperatures:
  within 0.12 K of the bent profile;
- specific heat rising by 43 % over 100 K, a steady power for 2000 s: 26.188 K
  warmer by steps of 20 s, 26.201 by hand;
- ends held apart at 593.15 K, stiffness and expansion both by tables: -742.5 MPa,
  which says that ccx takes an expansion by temperature as the mean from
  `ZERO` and not as the slope there (-668), and the stiffness at the temperature
  found. Started from 273.15 K with `ZERO` at 293.15: -782.1, as by hand.

`ZERO` is 20 degrees C for a table, for that is what data sheets count from; for
one value it makes no difference and stays the start temperature.

## How others do it (looked at 2026-12-22)

- **FreeCAD FEM** (1.1, its code read: `write_step_equation.py`,
  `write_femelement_material.py`, `write_constraint_temperature.py`): one
  analysis type "thermomech", of three kinds: coupled (the first in the
  list), uncoupled, pure heat transfer; steady state on to start with.
  Constraints: a temperature, a heat flux, an initial temperature. The
  material's conductivity, specific heat, expansion and its reference
  temperature (0 K if the card has none). The deck is in kelvin.
- **PrePoMax** (3.0.0 manual): three step kinds: heat transfer, uncoupled
  and coupled temperature-displacement, each steady or transient. Loads:
  concentrated, surface and body flux, convective film (sink temperature
  and film coefficient), radiation (to a sink, or inside a cavity). Its
  unit systems are in degrees Celsius.
- **SimScale**: its pages could not be read today; not relied on here.

## What ccx 2.23 does (tried on the 10 x 10 x 200 mm column)

Conductivity 50 W/(m K), expansion 1.2e-5 /K, E 210000 MPa.

| case | by hand | ccx |
|---|---|---|
| ends held at 20 and 120: the temperature along it | a straight line | within 0.0005 |
| the heat flux | 25 mW/mm2 | 25 |
| the heat in at the hot end | 2500 mW | 2500 |
| free, 100 hotter throughout: its growth, its stress | 0.24 mm, 0 | 0.24 mm, 3e-11 MPa |
| base at 120, a film of 1000 W/(m2 K) to 20 on top: the top | 40 | 40 |
| base at 120, 5 mW/mm2 in at the top: the top | 140 | 140 |
| base at 120, 0.1 mW/mm3 throughout: the top | 160 | 160 |

- Held at both ends in the same straight-line temperature, its stress is
  -111 to -141 MPa around the -126 of the simple formula, which takes the
  stress as even across it; why was not looked into. The release's check
  should be a bar uniformly hot between its ends, where the formula is
  exact.
- Coupled and uncoupled gave the same answers here.
- Nothing holding the temperature (a flux alone): ccx reached 6e11 degrees
  and stopped, "too many cutbacks". To be refused by GridForge first.
- No conductivity: ccx stops. To be refused by name, as a density is.

## Proposed for 1.0

- Steady only. (Over time since 2026-12-24, on the branch for after 1.0.)
- On faces: a temperature, a heat flux, a film (coefficient and the
  temperature around it). In a solid: heat per volume.
- Material: conductivity, and expansion for the stress; from FreeCAD's
  cards (their Thermal model) as the elastic values are.
- One temperature for the whole part before it is heated, where it is free
  of thermal stress: 20 degrees C to start with, always shown.
- Results: temperature, heat flux, the heat through each held face, and
  the displacement and stress the expansion causes.

Left out: temperature-dependent values, and radiation. Two
users report cavity radiation in ccx off from their hand answers
(calculix.discourse.group 1241, prepomax.discourse.group 1979); not checked.

## Settled by David (1 and 2: 2026-12-24)

1. **Kelvin in the files, degrees Celsius in the window.** The first
   recommendation was Celsius everywhere; David asked why not the SI unit.
   FreeCAD's decks and COMSOL's SI system are in kelvin, and radiation,
   when it comes, needs absolute temperatures.
2. **Two kinds**, "heat" and "thermal stress" (study spec 4.11). The coupled
   form matters only where the deformation changes the heat's path, and can
   come later.
