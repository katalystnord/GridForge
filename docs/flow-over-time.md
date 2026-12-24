# Flows that change over time: the plan

After 1.0. Today a flow is steady: OpenFOAM® is run until nothing changes, and
one picture is kept. This adds flows that start, stop, pulse or shed eddies.
Planned 2026-12-24; steps 1 to 6 are built, and turbulent flows after them.

## How others do it

- **SimScale**: an end time, a time step that by default adjusts itself to a
  largest Courant number, a largest step it may not exceed, and how often
  results are written
  ([simulation control](https://www.simscale.com/docs/simulation-setup/simulation-control-fluid/)).
  Its advice allows Courant numbers above 1 for a single fluid
  ([time step](https://www.simscale.com/knowledge-base/time-step-transient-cfd-simulation/)).
- **Ansys Fluent**: a fixed or adaptive time step, vortex shedding named as the
  typical case
  ([time-dependent calculations](https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/flu_ug/flu_ug_sec_solve_calc_time.html)).
- **OpenFOAM 14**: the same solver module as the steady one, another time
  scheme and loop (its tutorials incompressibleFluid/pitzDaily, TJunction and
  cylinder: Euler or backward in time, one outer pass, two pressure passes).

## A trial by hand

The water pipe of `examples/pipe-flow` (radius 5 mm, 200 mm long), at rest,
then driven by a constant pressure drop, against Szymanski's series (1932) for
the flow rate at every time. `trials/pipe-from-rest.py` was the first trial.

**Its first reading was wrong**, and is taken back here: it had Euler as the
better scheme and two outer passes as 11 % off, with the steady solve's
relaxation (0.9) thought not to act. It did act. The same again without
relaxation, the fluid a hundred times as thick, on 0.7 mm, in steps of 0.5 ms,
as measured the same day:

| in time | outer passes | relaxed | 1 ms | 2 ms | 4 ms | 16 ms | 64 ms |
|---|---|---|---|---|---|---|---|
| Euler | 1 | 0.9 | -13.6 % | -13.3 % | -12.6 % | -10.8 % | -6.5 % |
| Euler | 2 | no | -0.8 % | -0.4 % | +0.0 % | +0.4 % | +0.1 % |
| backward | 1 | no | +1.0 % | +1.0 % | +0.9 % | +0.7 % | +0.2 % |
| backward | 2 | no | -21.3 % | -11.1 % | -4.8 % | -0.3 % | +0.2 % |
| backward, the first step a tenth | 2 | no | -2.7 % | -1.0 % | +0.1 % | +0.8 % | +0.3 % |

- Nothing may be relaxed in time.
- Backward with two passes starts half a step late when a flow is set off at
  once, and stays so. A first step a tenth as long, growing by a fifth from
  one to the next, mends it.
- The pipe alone cannot choose the scheme: its flow does not carry itself
  along. The cylinder below does, and chose backward, each step gone over
  until it settles.
- Our mesh, conditions and reading of results do as they are.
- The largest Courant number was 5 to 14 in the first trial, in the thin cells
  at the wall, and a limit of 1 would have asked for steps ten times as short
  for nothing. The limit offered must be the user's, and what it was is said.

## The shedding cylinder, by hand

A cylinder 0.1 m across in a channel 0.41 m high, at a Reynolds number of 100:
[benchmark 2D-2](https://wwwold.mathematik.tu-dortmund.de/~featflow/en/benchmarks/cfdbenchmarking/flow/dfg_benchmark2_re100.html)
of Schaefer and Turek (1996). What it should give, by
[their table 4](https://www2.karlin.mff.cuni.cz/~hron/NMMO403/dfg_benchmark_results.pdf):
the largest drag coefficient 3.22 to 3.24, the largest lift 0.99 to 1.01, the
Strouhal number 0.295 to 0.305. A thin slab in 3D, tetrahedra, solved on the
dual; measured 2026-12-24.

| nodes | step | in time | passes | drag | lift | Strouhal |
|---|---|---|---|---|---|---|
| 7381 | 4 ms | Euler | 1 | 3.198 | 0.966 | 0.212 |
| 7381 | 4 ms | Euler | until 1e-3 (4.7) | 3.095 | 0.612 | 0.284 |
| 7381 | 4 ms | backward | 1 | 3.265 | 1.166 | 0.215 |
| 7381 | 4 ms | backward | 2 | 3.224 | 1.021 | 0.275 |
| 7381 | 4 ms | backward | 4 | 3.196 | 0.935 | 0.290 |
| 7381 | 4 ms | backward | until 1e-3 (3.9) | 3.196 | 0.934 | 0.290 |
| 7381 | 4 ms | backward | until 1e-5 (8.8) | 3.194 | 0.931 | 0.291 |
| 7381 | 2 ms | backward | 2 | 3.204 | 0.964 | 0.286 |
| 16721 | 3 ms | backward | 2 | 3.225 | 1.020 | 0.286 |
| 16721 | 1.5 ms | backward | 2 | 3.209 | 0.973 | 0.295 |
| **25787** | 2 ms | backward | until 1e-3 (4.8) | **3.229** | **0.999** | **0.296** |
| 25787 | 2 ms | backward | until 1e-4 (8.8) | 3.224 | 0.985 | 0.301 |

**As built, on 25787 nodes, all three are inside the benchmark's bounds**; solved
ten times stricter, the lift is half a percent below its own.

- **Euler loses a third of the lift** at the same step (0.612 against 0.934,
  both solved to the end), so backward it is.
- **A right number is no proof.** Two passes of backward, or one of Euler, come
  near the benchmark's drag and lift on the coarse mesh by one fault making up
  for another; the frequency gives it away. Solved to the end, the same mesh and
  step are 6 to 8 % low in lift.
- The passes go on until a step starts from what it ends in: residuals of 1e-3
  for the speed, 1e-2 for the pressure. A hundred times stricter moves the lift
  by 0.4 % on the coarse mesh, ten times stricter by 1.4 % on the fine one, and
  either takes 1.6 to 2 times as long. At most 20; steps left before that are
  counted and said.
- Each OpenFOAM has its own name for that control (`outerCorrectorResidualControl`,
  OpenCFD's `residualControl`) and passes over the other's in silence.

## Steps, each with its test first

1. **An inlet at a pressure**, as well as at a speed, for the steady flow too.
   Test: the steady pipe against Hagen and Poiseuille. Built 2026-12-24: the
   total pressure, that of the still fluid it comes from, which is what
   SimScale's inlet takes
   ([boundary conditions](https://www.simscale.com/docs/simulation-setup/boundary-conditions/pressure-inlet-and-pressure-outlet/))
   and Fluent's
   ([pressure inlet](https://wwwafs.portici.enea.it/project/neptunius/docs/fluent/html/ug/node239.htm)).
2. **A flow step over time** in the study file: how long, the time step (or a
   largest Courant number), how often results are kept, from rest. An addition
   to the format; older studies read as before. Built 2026-12-24 (study spec
   4.10). Starting from a steady solve waits for step 6: with nothing at the
   inlet that changes, there is little to see.
3. **The toolkit**: OpenFOAM's case for it, progress by time reached, every
   kept time in the results file, and the pressure drop, flow rates and forces
   at every step as a table. Test: the pipe from rest within 1 % of the series.
   Built 2026-12-24: from 0.016 R^2/nu on within 0.8 % at every step by the
   Foundation's foamRun, 1.1 % by OpenCFD's pimpleFoam.
4. **The window**: the step's values, the times played as a solid's are, and a
   quantity drawn against time. Built 2026-12-24: an Over Time tab, there only
   with such a flow: one quantity of the table, the times kept as dots, a line
   at the time the view shows, as ParaView marks it
   ([its marker](https://vtk.org/Bug/view.php?id=10999)); a click goes to the
   nearest time kept. SimScale draws its forces so too, while it runs
   ([forces and moments](https://www.simscale.com/docs/simulation-setup/result-control/forces-and-moments/));
   ours is drawn when the solve has ended. A flow set off at once starts with
   a spike of pressure that would flatten the rest: it is left off the scale,
   and that is said.
5. **A flow that will not settle**: the cylinder in a channel at Re 100, the
   DFG benchmark 2D-2
   ([its reference values](https://wwwold.mathematik.tu-dortmund.de/~featflow/en/benchmarks/cfdbenchmarking/flow/dfg_benchmark2_re100.html)):
   drag, lift and how often it sheds. It needs an inlet whose speed varies
   across it.
   Built 2026-12-24: `examples/cylinder-shedding` and its test, and what
   repeats is told with its frequency, least, most and mean, in the report and
   beside the plot. The benchmark takes any one cycle of a developed flow; ours
   looks for the cycles itself, where an exercise for Fluent has the user pick
   the window ([lab sheet](https://arche.univ-lorraine.fr/pluginfile.php/680111/mod_resource/content/1/lab_exercise_fluent_2.pdf)).
6. **An inlet that varies in time**, from a table. The study's part built
   2026-12-24: a share over time beside the inlet's speed or total pressure,
   straight between its points, held after the last or repeating. SimScale
   takes a table of times and values
   ([its tables](https://www.simscale.com/docs/simulation-setup/boundary-conditions/tables/)),
   and OpenFOAM's tables are straight between points too
   ([its guide](https://doc.cfd.direct/openfoam/user-guide-v11/derived-boundary-conditions));
   ours is a share, so that a sweep can still vary the value. Test: the pipe
   under a pressure that pulses ten times a second, by Womersley's exact
   solution (1955) a flow that lags it by 65 degrees and swings by 141 mm^3/s
   where a slow pulse's would by 393: within 0.27 % of the mean at every step
   on 0.7 mm in steps of 1 ms by the Foundation's; 1.5 % on 1 mm in steps of
   2 ms, by it and by OpenCFD's. A fully developed inlet keeps its shape and
   follows its table; a fast pulse in a long pipe would really have
   Womersley's shape, which this is not. The window has the table in the
   inlet's form, rows pasted from a spreadsheet, and its curve beneath it, as
   the plastic curve's. Starting from the steady flow of the
   first moment, as Ansys recommends for CFX
   ([initial conditions](https://ansyshelp.ansys.com/public/Views/Secured/corp/v271/en/cfx_mod/i1302199.html)),
   is built too: the steady flow is solved first, in a case of its own on the
   same mesh, and its speeds and pressures are where the run begins. Test: the
   pressure halved at once, the flow falls to half as Szymanski's series has it,
   within 1.4 % on the coarse mesh by either OpenFOAM.

## Turbulent flows over time

Built 2026-12-24, with the model the steady flow has (k-omega SST, Spalding's
law at the walls). What the flow does as a whole is solved in time, the large
swirls it sheds among it; its turbulence is modelled, as in a steady flow.

**Tried by hand first.** The turbulent pipe of `examples/pipe-turbulent`,
carried on over time from its steady flow, has to stay there. It did, within
0.01 % of its pressure drop solved strictly, 0.3 % in its first step and 0.05 %
after it as built. Without `relaxationFactors { equations { ".*" 1; } }` it blew
up in the first step: a factor of 1 relaxes nothing, but it is what makes
OpenFOAM keep each equation solvable.

**The turbulence is solved in every pass**, where OpenFOAM solves it in the last
alone unless told otherwise (`turbOnFinalIterOnly`). Behind the square cylinder
below, the last alone gave periods that went between 0.553 and 0.591 s; every
pass, 0.577 to 0.582 s.

**An inlet that varies** brings its turbulence with it: k with the square of its
share, omega with the share, so that the swirls coming in keep the size the duct
before the inlet gives them, and the same part of the speed. That is what the
usual pair of an intensity and a length means, as the study below sets it; a
fixed ratio of viscosities would have them shrink as the flow slows.

**The wall law** is made for a flow along a wall. Where the flow turns back
behind a body, y+ goes through every value down to nothing, whatever the mesh.
The least, the average and the most over all the times kept are said, and the
warning goes by the average, as in a steady flow. What the law costs there is
not measured.

**The benchmark** is a square cylinder in a water channel at a Reynolds number
of 21400, measured by Lyn and Rodi
([ERCOFTAC case 43](http://cfd.mace.manchester.ac.uk/ercoftac/doku.php?id=cases%3Acase043)):
it sheds 1.77 +/- 0.05 times a second, a Strouhal number of 0.132 +/- 0.004.
Its mean drag coefficient is 2.1, as
[a study with OpenFOAM](https://naoce.sjtu.edu.cn/upload/150970233258234.pdf)
quotes it (table 2), which got 2.06 and 0.138 with the same model on 77670 flat
cells, the lift's rms 1.49.

| | mean drag | lift, rms | Strouhal |
|---|---|---|---|
| measured | 2.1 | | 0.128 to 0.136 |
| the study, 77670 flat cells | 2.06 | 1.49 | 0.138 |
| 7130 cells, 4 ms | 2.26 | 1.53 | 0.129 |
| 7130 cells, 4 ms, OpenCFD's | 2.27 | | 0.129 |
| 18169 cells, 3 ms | 2.34 | 1.62 | 0.129 |

The frequency is inside the measured bounds; the drag is 8 to 11 % over, and the
finer mesh does not mend that. At y+ 10 to 16 on average the bar's sides are
under the wall law's 30 on both; the study's mesh went down to 2.4 to 3.7.
Whether that is the difference is not measured.

**It ran away first, unsaid.** On the finer mesh omega went to 1e20 in some
cells inside the wake at 0.18 s. OpenFOAM's residuals, taken relative to that,
fell to 1e-23; it took the turbulence as solved and never solved it again, and
every step ended "converged". The sheddings came unevenly and the drag was 2.5.
The coarse mesh looked right all along. Each of these alone stopped it: the
correction for skewed cells limited in k and omega, those two first order in
time, or upwind. The first two are built in; on the coarse mesh they move the
drag by 0.1 % and the Strouhal number as little. Upwind as well was no
better. And the solve now looks: omega comes from walls and inlets only, so
where it is a hundred times what those have, the results are refused and the
reason given.

**Averages.** What repeats has its mean over whole periods. The drag of a
turbulent wake does not repeat alike, crest for crest: it is averaged over the
periods of the lift on the same wall, in the report and beside the plot. That
is the usual advice, a whole number of sheddings with the start left out
([CFD Online](https://cfd-online.com/Forums/openfoam-solving/213206-determination-time-period-averaging-velocity-field-periodic-flow.html)).
