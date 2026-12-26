# A part shaken over a range of frequencies

2026-12-25, on the branch for after 1.0. The step is `frequency response` (study spec
4.12), the example `examples/shaken-beam`.

## How others do it (looked at 2026-12-25)

- **Ansys**, [Harmonic Response](https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/wb_sim/ds_harmonic_analysis_type.html):
  by mode superposition unless told otherwise, the points clustered near each natural
  frequency, a damping ratio needed there; no movement imposed in that way of solving.
  [Its theory guide](https://ansyshelp.ansys.com/public/Views/Secured/corp/v251/en/ans_str/Hlp_G_STR4_MODESUPER.html)
  wants modes to about one and a half times the range.
- **Abaqus**, [mode-based steady-state dynamics](https://ceae-server.colorado.edu/v2016/books/usb/pt03ch06s03at13.html):
  the modes first, then the response as a sum of them, its points biased towards
  the natural frequencies.
- **CalculiX**, [*STEADY STATE DYNAMICS](https://web.mit.edu/calculix_v2.7/CalculiX/ccx_2.7/doc/ccx/node319.html):
  the same, after a `*FREQUENCY, STORAGE=YES`; from, to, points per interval and a bias.

## What GridForge does

- Add Step offers **Frequency response**. It is the study's one step: from, to, the
  damping, how many modes (20) and how many points from one natural frequency to the
  next, both counted (10). It starts at 10 to 1000 Hz and 2 % of critical, and says so:
  the damping alone decides how high a resonance goes, twice the damping being half
  the height. A single mode may have a damping of its own, under One mode's damping in the
  step's Properties (`"damping by mode": [[3, 0.05]]`), as [Abaqus](https://docs.software.vt.edu/abaqusv2024/English/SIMACAEKEYRefMap/simakey-r-modaldamping.htm)
  takes it by ranges of modes and [Ansys](https://ansyshelp.ansys.com/public/Views/Secured/corp/v252/en/ans_cmd/Hlp_C_MDAMP.html)
  mode by mode; the others keep the step's. (In ccx a mode on no line has no damping at all.)
- Its loads are a force, a moment, a pressure, an unbalance or gravity, each the most it reaches, coming
  and going together unless one is set to lag. Gravity is a shaken base: the acceleration of what the part
  stands on, added by Shake what it stands on in the step's Properties. The movement is then told against the base.
- **Largest acceleration**, in g (9.80665 m/s2), at each frequency: what a gauge on the part would read at the point that
  feels most, with the base's own where the base is shaken, as [Ansys' absolute result](https://innovationspace.ansys.com/forum/forums/topic/base-excitation-absolute-result/)
  has it. Not told where gravity acts on some of the solids alone.
- Refused by name: no damping, no load, a support that
  is moved, a material without a density, plastic materials and hyperfoams, mortar contact.
- The results are one time point per frequency, named "209.319 Hz". The first shown is
  the one the part moves most at.

### Loads out of step

**Lags by** (`"lags by"`, degrees) sets how far a load comes behind one that lags by nothing: a
quarter of the cycle is 90. A force along y and one along z, 90 behind, are one force that goes
round, as an unbalance does. MAPDL asks for
[the real and the imaginary part](https://ansyshelp.ansys.com/public/Views/Secured/corp/v251/en/ans_str/Hlp_G_STR4_5.html)
of such a load, worked out by hand; so does ccx (`LOAD CASE=2`), and GridForge works them out.

### An unbalance

A mass off the axis it goes round pulls with its mass times how far off it is times the square of
the speed: **Unbalance** on the faces that hold it, in g mm, about an axis, by the right hand
(`"unbalance": {"x": 5}`). GridForge makes it two forces square to the axis, the second a quarter
of a cycle behind, both by a table of the frequency (ccx's `AMPLITUDE`, straight between rows a
hundredth apart: within 3 in 100000). The frequency is then the speed: 50 Hz, 3000 turns a minute.

It starts at the direction after the axis' own in the round x, y, z, x: about x at y, about y at z,
about z at x. **Lags by** turns it from there, for two unbalances at different places round a shaft.

Beside another load on the same faces, the two are written as one, by the table of their sum:
ccx takes only one table at a node.

Ansys has a [Rotating Force](https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/wb_sim/ds_rotating_force.html)
that can be worked out from an unbalanced mass in the same way. Left out here: the part's own turning,
which stiffens it and, by its gyroscopic pull, splits its natural frequencies. So this is for what
holds a rotor (a bracket, a housing, a frame), or a shaft whose own turning matters little.

### Damped by the mass and the stiffness

Rayleigh's damping, for a part whose damping was measured at two of its natural frequencies: type
both, **Damping measured at two frequencies** in the step's Properties, and GridForge works out the share of the
mass and of the stiffness that give them (`"damping": {"mass": 10.4, "stiffness": 2.44e-5}`). Every other mode
then follows: less between the two, more outside them. One value typed at Damping, of critical takes
it back. The same goes for a [response over time](response-over-time.md).

From one frequency to another the share can grow or fall by no more than the ratio of the two; past that
one of the coefficients would be below 0 and feed the swing, and GridForge refuses. Modes it damps by more than
10 % of critical are told of: [Abaqus' guide](https://abaqus-docs.mit.edu/2017/English/SIMACAEGSARefMap/simagsa-c-dyndamping.htm)
no longer relies on it there. [Ansys](https://ansyshelp.ansys.com/public/Views/Secured/corp/v252/en/ans_str/Hlp_G_STR1D.html)
finds the two coefficients from a range of frequencies in the same way.

### Loads that change with the frequency

A force, a moment, a pressure or the shaking of what the part stands on may have a table: its
share at each frequency, typed or pasted, as a measured level gives it (**Over frequency**;
`"over frequency": [[20, 1], [500, 0.2]]`). Straight between the rows, held beyond both ends.
Abaqus takes loads in [this kind of step](https://ceae-server.colorado.edu/v2016/books/usb/pt03ch06s03at09.html)
by an amplitude of the frequency too. Levels given straight on a chart by powers of ten need
rows close enough together: between two of them the straight line is another.

### Shaken at random

Transport and flight tests give a spectrum, in g2/Hz against Hz, in place of one frequency at a time. In
the Properties of the gravity that shakes what the part stands on, choose **Random, in g2/Hz** and fill in the table, or
paste it. The results then open on **random, 1 sigma**: the root mean square of the stress, the movement
(against the floor) and the acceleration at each node, which is what
[Ansys](https://ansyshelp.ansys.com/public/Views/Secured/corp/v251/en/wb_sim/ds_spectral_analysis_type.html) gives for it too.

- CalculiX solves the frequency response as ever; GridForge sums it over the spectrum. Between two frequencies
  both go straight on scales of tens, as such a table is drawn. More points between the natural frequencies make it finer.
- The von Mises stress is Segalman's: found from the stresses' mean products, without a guess at how they go together.
- One direction at a time, and no other loads beside it.
- 1 sigma is no limit: the part goes past it often. What to hold against a strength is the test's or the
  standard's to say.

### A part already loaded

Static steps may come before the shaking: a part pulled or spun rings higher and swings less, one
pressed lower and more. The step then has `"preload": true`, set by itself in the window, where a
static step added to a shaken study goes before the shaking. What is told is the swing alone; the
loads' own movement and stress come on top of it, and a note says so. Ansys calls it a
[prestressed](https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/ans_str/Hlp_G_STR3_OtherModal.html)
analysis. The beam above, pulled along by 20 kN (125 MPa), against its equation with the pull in it:

| | by hand | solved |
|---|---|---|
| its first natural frequency, 208.9 Hz without the pull | 295.8 Hz | 296.1 Hz |
| 10 N across its end: the largest swing, 2.311 mm without the pull | 1.0573 mm | 1.0541 mm |
| the shock of [response over time](response-over-time.md): how far its end goes | 0.0727 mm | 0.0725 mm |

The first two are solved with a weight across the beam as well, 50 g: none of it is left in the swing.

### Bolted, or in contact

What presses the parts together goes in a static step before, as for [natural
frequencies](natural-frequencies.md). The faces that touch at its end are taken to stay so and the
others to stay apart, whatever the swing: right for one too small to part them, and the Job log
says so. A bolt keeps the length it was tightened to.

This needs the ccx that GridForge ships. As released, 2.23 and 2.24 alike, it reads the modes'
shapes back from the wrong place when there is contact, and gives wrong answers without a word
([the finding](upstream/ccx-contact-modes.md), [the repair](../tools/ccx-patches/README.md)).
GridForge asks a ccx which it is, and refuses this with one that lacks the repair.

`examples/bolted-joint`, tightened, then 20 N on its edge, far below its first natural frequency of
20 kHz (`ccx_shakes_a_bolted_joint_as_a_steady_pull_moves_it`):

| | the most it moves |
|---|---|
| between a steady 20 N and a steady 40 N | 0.0000436 mm |
| shaken at 5 Hz, made of 30 modes | 0.0000408 mm |
| shaken at 5 Hz, made of 100 modes | 0.0000417 mm |
| put on and left to settle, [over time](response-over-time.md), 30 modes | 0.0000408 mm |
| shaken at 5 Hz by ccx 2.24 as released | 0.0000030 mm |

A sum of some of the modes is always a little short. The steady answer is taken between two pulls
because the parts settle by some 0.000004 mm in the step after the tightening, whatever its load.

### What a cycle reaches

ccx gives two halves of each cycle, a quarter apart: DISP and DISPI, STRESS and STRESSI.
The part is at `DISP cos - DISPI sin`. DISP alone is misleading: at a resonance the
movement is a quarter of a cycle behind the load, and DISP is next to nothing. So
GridForge works out, at each node:

- the largest displacement in the cycle, and the largest von Mises stress in it, both
  exactly: their squares swing about a mean at twice the frequency;
- the shape at the moment the point that moves most is furthest out, which is what
  the window draws and Deform enlarges.

The two halves stay in the file for ParaView; the window does not offer them.

`results/over-frequency.csv` has both against the frequency. The window draws it by
powers of ten, in the dock Over Frequency; a click shows that frequency.

### What holds the part

With `reaction` among the step's output, as Add Step sets it, the most each support pushes back with in the cycle is a column of
`over-frequency.csv` and a curve in Over Frequency: what a mount or a bolt pattern must stand. After a
step that loads the part first, it is the swing's alone.

These forces need more modes than the movement does. A push that goes straight through a stiff part to its
support is carried by modes far above the range, and what is left out is missing at every
frequency alike. GridForge finds it from the balance of forces (the push, what the mass throws about, what holds it) and says how many
newtons it is, where the loads are forces, moments and gravity. The beam below, 10 N at its end:

| modes | left out | at 20 Hz; by hand 10.14 N | at the resonance; by hand 391.5 N |
|---|---|---|---|
| 20 | 0.72 N | 9.42 N | 391.1 N |
| 50 | 0.28 N | 9.86 N | 391.1 N |
| 150 | 0.10 N | 10.04 N | 391.1 N |

## Held to the answer by hand

A steel beam 200 x 10 x 16 mm, fixed at one end, 10 N across the other, 20 to 1500 Hz,
damping 0.02 (`ccx_shakes_a_beam_as_by_hand`), against Euler-Bernoulli's first four modes:

| | by hand | solved |
|---|---|---|
| first bending | 208.9 Hz | 209.3 Hz |
| the swing there | 2.311 mm | 2.302 mm |
| the stress at the root there | 213.3 MPa | 216.8 MPa |
| second bending | 1309 Hz | 1297 Hz |
| below 180 Hz, and from 240 to 1000 Hz | | within 1.5 % |
| its base shaken at 1 g, the swing there | 0.2230 mm | 0.2219 mm |
| that a quarter of a cycle behind 1 N at its end | 0.3211 mm | 0.3195 mm |
| 5 g mm going round at its end, the swing at the first natural frequency | 1.990 mm | 1.992 mm |
| the second bending damped 10 % in place of 2 %, the swing there | 0.01198 mm | 0.01208 mm |
| 2 % at the first bending and 10 % at the second, by mass and stiffness: the swing at the second | 0.01198 mm | 0.01219 mm |
| damped 10 % and pushed half as hard there, by a table from 600 to 1000 Hz | 0.00599 mm | 0.00604 mm |

The second bending is lower as solved because a beam 10 mm thick also shears.

The same beam's foot shaken at random, 0.01 g2/Hz from 100 to 400 Hz
(`ccx_shakes_a_beam_at_random_as_by_hand`), against its first bending alone:

| 1 sigma | by hand | solved |
|---|---|---|
| the end moves | 0.0798 mm | 0.0789 mm |
| the end feels | 14.11 g | 13.96 g |

On the springs below, 0.01 g2/Hz from 20 to 1000 Hz, it feels 5.35 g; by hand 5.32.

### On mounts

A machine on rubber or springs: [an elastic support](elastic-supports.md) that pulls as it pushes. With
`reaction` asked for, its column is what the springs give. A second one, **force passed on with
damping**, is all that goes through to what the part stands on: the push and what the mass throws about
together. Well below the natural frequency the two are alike; far above it the damping carries much of it, and
[how well a mount isolates](https://www.scribd.com/document/519575354/Sess-33-Transmissibility) is judged by both together.
It counts all the damping given as sitting in the mounts, and is told where the loads are forces,
moments and gravity.

The beam below on springs of 0.1 MPa/mm under all of it, 10 N evenly from above, damping 0.05
(`ccx_shakes_a_beam_on_springs_as_by_hand`), as one mass on one spring:

| | in the springs, by hand | solved | passed on, by hand | solved |
|---|---|---|---|---|
| 20 Hz | 10.125 N | 10.125 N | 10.126 N | 10.126 N |
| 179.6 Hz, its natural frequency | 100.00 N | 100.00 N | 100.50 N | 100.50 N |
| 1000 Hz | 0.3334 N | 0.3334 N | 0.3816 N | 0.3816 N |

Its floor shaken at 1 g instead, the beam feels 10.06 g at its natural frequency and 0.0382 g at 1000 Hz, by hand
10.05 and 0.0382.

What the modes leave out cannot be told from what the damping carries there, so no note says it.
[Over time](response-over-time.md) only the springs' force is given.

## Hung free

A part tapped on two strings, as a test laboratory hangs it, has no support: leave it out. The part then
moves and turns as one piece besides swinging. Those up to six movements are modes near 0 Hz, count
among the modes found, and are in the movements told, the largest at the lowest frequency. The window asks for
a support first, and says that nothing holds the part when you go on without one.

The same beam free, 10 N across one end (`ccx_shakes_a_free_beam_as_by_hand`):

| | by hand | solved |
|---|---|---|
| that end at 20 Hz | 10.06 mm | 10.06 mm |
| first bending, both ends free | 1329 Hz | 1318 Hz |

What it stands on cannot be shaken, for it stands on nothing; it can carry no loads from before the shaking; and
damping by mass is refused, as ccx leaves it out of the movements at 0 Hz.

## Left out for now

- Stress near a resonance counts on the modes found; far from all of them a stiff
  part's own static share is missing with too few. The Job log warns when they do not
  reach one and a half times the range.
- A part shaken by its supports. (With contact it would need more of ccx's file than is in it.)
- The share of the load the modes leave out is told, not made up for, as Ansys' residual vectors do.
