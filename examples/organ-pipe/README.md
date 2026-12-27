# An organ pipe: what it rings at, by hand

The air in a pipe 1 m long and 80 mm across (`pipe.geo`, through Gmsh into
`pipe.step`), open at one end and closed at the other. One acoustic resonance
step (study spec 4.18), meshed at 15 mm, quadratic, solved by openCFS. Sound
goes at 343 m/s, as in air at 20 degrees Celsius.

Open the folder in GridForge, mesh and Run; or without a window:

    tools/build-opencfs.sh      # once, from the repository's top
    GF_CFS=build-opencfs/install/bin/cfs build-ninja/src/gf-study run examples/organ-pipe

## The hand answers

A quarter of a wave fits the pipe, or three quarters, or five: it rings at
c / 4L = 85.75 Hz and its odd multiples. With the opening deleted, half waves
fit: c / 2L = 171.5 Hz and all its multiples. Across the pipe nothing rings
below 2500 Hz.

A real pipe's open end carries some air outside along, and rings as if 0.61 of
its radius longer, 24.5 mm here: at 83.7 Hz ([docs/sound.md](../../docs/sound.md)).

## What it gave (2026-12-27, openCFS 26.12, 5914 elements, 10742 nodes)

| resonance | open at one end, by hand | GridForge with openCFS | closed at both, by hand | GridForge with openCFS |
|---|---|---|---|---|
| 1 | 85.75 Hz | 85.75 (-0.0000 %) | 171.5 Hz | 171.5 (-0.0000 %) |
| 2 | 257.25 Hz | 257.25 (+0.0000 %) | 343 Hz | 343 (-0.0000 %) |
| 3 | 428.75 Hz | 428.75 (+0.0000 %) | 514.5 Hz | 514.5 (+0.0000 %) |
| 4 | 600.25 Hz | 600.25 (+0.0001 %) | 686 Hz | 686.001 (+0.0001 %) |
| 5 | 771.75 Hz | 771.752 (+0.0002 %) | 857.5 Hz | 857.502 (+0.0003 %) |
| 6 | 943.25 Hz | 943.254 (+0.0005 %) | 1029 Hz | 1029.01 (+0.0006 %) |
