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
- Refused by name: no damping, no load, nothing that holds the part, a support that
  is moved, a material without a density, plastic materials and hyperfoams, contact.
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

### Loads that change with the frequency

A force, a moment, a pressure or the shaking of what the part stands on may have a table: its
share at each frequency, typed or pasted, as a measured level gives it (**Over frequency**;
`"over frequency": [[20, 1], [500, 0.2]]`). Straight between the rows, held beyond both ends.
Abaqus takes loads in [this kind of step](https://ceae-server.colorado.edu/v2016/books/usb/pt03ch06s03at09.html)
by an amplitude of the frequency too. Levels given straight on a chart by powers of ten need
rows close enough together: between two of them the straight line is another.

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
| and pushed half as hard there, by a table from 600 to 1000 Hz | 0.00599 mm | 0.00604 mm |

The second bending is lower as solved because a beam 10 mm thick also shears.

## Left out for now

- A damping by the mass and the stiffness (Rayleigh's).
- Stress near a resonance counts on the modes found; far from all of them a stiff
  part's own static share is missing with too few. The Job log warns when they do not
  reach one and a half times the range.
- Contact and bolts, loaded or not: refused, for CalculiX 2.23 adds the modes up wrong there
  (it reads their shapes back from the wrong place: [the finding, and a
  repair](upstream/ccx-contact-modes.md)). The
  bolted joint of `examples/bolted-joint`, tightened and then shaken far below its first natural
  frequency, must move by what a small steady pull of 20 N does, 0.0000269 mm at its edge: it moved a 55th
  of that, or a million times that with the bolts held as in a static step. The modes themselves
  are right: added up by hand they come to 0.0000260 mm with 30 of them, 0.0000264 with 100.
- Reactions, and a part held nowhere: refused, not checked yet.
