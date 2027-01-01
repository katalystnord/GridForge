# A gel that swells in salt water, and is pressed: by hand

A block of gel, 10 x 20 x 30 mm, free to slide on three planes of symmetry. Charges fixed in it draw water in from the bath
until its own stress holds against it; then a pressure of 0.02 MPa is laid on one end while it stays wet. Solved by FEBio
(study spec 4.3, "Swelling"; docs/febio.md).

Open the folder in GridForge, mesh and Run; or without a window:

    tools/build-febio.sh      # once, from the repository's top
    GF_FEBIO4=build-febio/install/bin/febio4 build-ninja/src/gf-study run examples/swelling-gel

## The hand answer

Each direction stretches by a number: x by a, y and z both by b, and the volume by J = a b b. With E = 0.5 MPa and
Poisson's ratio 0.2, Lame's constants are lambda = 0.138889 and mu = 0.208333 MPa.

- The water's pressure. Water is 0.8 of the volume at first, so the fixed charge, 200 mol/m3, thins out to
  c = 0.8 x 200 / (J - 1 + 0.8). By Donnan's equilibrium, with the bath s = 300 mol/m3, R = 8.314463 J/(mol K) and
  T = 293.15 K, the pressure is p = R T (sqrt(c c + s s) - s).
- The solid's stress. With the strains e = (a a - 1) / 2 and f = (b b - 1) / 2:
  along x, (lambda (e + 2 f) + 2 mu e) a / (b b); along y and z, (lambda (e + 2 f) + 2 mu f) / a.
- Along y and z nothing pushes: the solid's stress there is p. Along x it is p - 0.02 MPa.

Free, a = b = 1.09812135. Pressed, a = 1.06784568 and b = 1.10488596.

## What it gave (2027-01-01, FEBio 4.13 with MUMPS, 229 elements, 508 nodes)

| the far corner moves | by hand | GridForge with FEBio |
|---|---|---|
| swollen, before it is pressed (time 1) | 0.9812135, 1.9624269, 2.9436404 mm | the same |
| pressed (time 2) | 0.6784568, 2.0977191, 3.1465787 mm | the same |
| stress along x | -0.02 MPa | the same |
| the support's force | 14.64928 N | the same |
