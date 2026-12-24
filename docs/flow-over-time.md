# Flows that change over time: the plan

After 1.0. Today a flow is steady: OpenFOAM® is run until nothing changes, and
one picture is kept. This adds flows that start, stop, pulse or shed eddies.
Planned 2026-12-24; steps 1 to 4 are built.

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
then driven by a constant pressure drop. Szymanski's series (1932) gives the
mean speed at every time. `trials/pipe-from-rest.py` ran it; how far off the
mean speed was:

| mesh | in time | step | 0.4 s | 0.8 s | 2 s | 4 s | 10 s | took |
|---|---|---|---|---|---|---|---|---|
| 1 mm | Euler | 0.1 s | -0.3 % | +0.1 % | +0.6 % | +1.3 % | +0.8 % | 5 s |
| 1 mm | backward | 0.05 s | +1.1 % | +1.5 % | +2.3 % | +2.6 % | +1.4 % | 8 s |
| 0.6 mm | Euler | 0.05 s | +0.1 % | +0.0 % | +0.2 % | +0.3 % | +0.2 % | 37 s |
| 0.6 mm | backward | 0.025 s | +1.3 % | +1.4 % | +1.3 % | +1.1 % | +0.7 % | 74 s |

- Our mesh, conditions and reading of results do as they are. Only the time
  scheme, the loop and the writing change.
- Euler is the better here, though backward is of higher order: a flow set off
  at once is a hard start for backward. It has not been compared on a flow that
  repeats itself, where backward should gain.
- The largest Courant number was 5 to 14, in the thin cells at the wall, and
  the answer good. A limit of 1 would have asked for steps ten times as short
  for nothing. The limit offered must be the user's, and what it was is said.
- Two outer passes instead of one gave 11 % too little at 0.4 s. Why is not
  known; one pass is what is built until it is.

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
   Built 2026-12-24: within 0.2 % at every step from 0.016 R^2/nu on, by the
   Foundation's foamRun and by OpenCFD's pimpleFoam alike.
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
6. **An inlet that varies in time**, from a table.

Turbulent flows over time come after these: averages, and what a wall function
means in a flow that turns, are questions of their own.
