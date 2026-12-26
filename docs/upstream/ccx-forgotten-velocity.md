# CalculiX: a modal dynamic step forgets the initial velocity

A draft for CalculiX's issue list, 2026-12-26. Not filed: that is David's to decide.

**Version**: 2.23 and 2.24 as released, both seen running; the source of 2.24 read.

A beam fixed at one end, 500 mm/s given to its other nodes by `*INITIAL CONDITIONS, TYPE=VELOCITY`, then
`*FREQUENCY, STORAGE=YES` and `*MODAL DYNAMIC` without a load: every displacement is 0 at every time, exit
code 0, no warning. By hand its end swings 0.6 mm.

**Why.** `dyna.c` does take the start's velocity apart into the modes ("velocity initial
conditions"), from `veold`. But a `*MODAL DYNAMIC` always follows the `*FREQUENCY` step that finds its modes, and
at the end of reading each step `ccx_2.24.c` frees `veold` unless the step is a dynamic one
(`nmethod` 4, 5, 8 or 9): the frequency step is 2. The next step allocates it again, all zeros.

**A repair** might keep `veold` through a `*FREQUENCY, STORAGE=YES` step, or at least warn where a velocity was
given and is dropped. None is made here: GridForge does without, by a short push on every bit of mass
([response over time](../response-over-time.md)).
