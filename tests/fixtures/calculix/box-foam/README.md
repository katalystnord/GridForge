# box-foam: a foam crushed, against a known answer

The 10 x 20 x 30 mm box, symmetry planes as box-setup, Pulled moved
-3 mm along x (a stretch of 0.7), its sides free, in a hyperfoam of one
term: mu 0.164 MPa, alpha 8.88, nu 0.1. The values are chosen for the
test, not measured on a foam. Large displacements on by themselves (a
hyperfoam), 10 increments of 0.1. Written whole by GridForge
(`gf-study deck compression.json ../../step/box.step --size 5 --order 2`),
solved by ccx 2.23 (GridForge's own build, tools/build-ccx.sh) on
2026-11-27 with no warning.

## The hand answer

ccx's hyperfoam (hyperfoams.f and rubber.f in ccx 2.23's source, the
same energy as Abaqus's) stores, per term,

    U = 2 mu / alpha^2 (l1^alpha + l2^alpha + l3^alpha - 3 + (J^(-alpha beta) - 1) / beta),
    beta = nu / (1 - 2 nu), J = l1 l2 l3,

so the principal Cauchy stresses are

    s_i = 2 mu / (alpha J) (l_i^alpha - J^(-alpha beta)).

With the sides free, s2 = s3 = 0 gives l2^alpha = J^(-alpha beta), and
so l2 = l3 = l1^-nu (beta / (1 + 2 beta) is nu). At l1 = 0.7:

| quantity | by hand |
|---|---|
| l2 = l3 | 0.7^-0.1 = 1.0363112099 |
| J | 0.7517587 |
| Cauchy sxx | -0.0653733270 MPa |
| nominal stress (force over 600 mm2) | -0.0702070912 MPa |
| force on Pulled | -42.12425474 N |

## What ccx gives, and checked (test_mesh_to_ccx)

- The movement at the last increment: ux = -0.3 x, uy = 0.0363112099 y,
  uz = 0.0363112099 z, at every node to the .frd's digits (5e-6).
- The stress: sxx the hand answer at every node, 6.3e-7 MPa off at
  worst (1e-5 of it: ccx extrapolates from the integration points to the
  nodes); the other components below 1e-14.
- The force on Pulled: -42.12425 N, to 1e-4.

## ccx 2.23's N=1 has no stiffness

`*HYPERFOAM, N=1` stops ccx 2.23 with exit 255 and no message, after
factoring a zero matrix: rubber.f computes a foam's stress and stiffness
only for `kode < -15`, and N=1 is -15 (N=2 is -16, N=3 is -17). Seen on
one C3D8 element, 2026-11-27. N=2 with a second term of mu 0 (alpha 1,
nu 0) is the same energy, and solves; GridForge writes one term that way
and says so in the deck. Not checked: whether a later ccx has it fixed.

The order of ccx's numbers (mu1, alpha1, mu2, alpha2, [mu3, alpha3,]
nu1, nu2, and nu3 on a line of its own) was checked against the source
and by solving one element with three terms of different nu to its hand
answer (lateral stretch 1.0357542, nominal stress -0.1372085 MPa, both
as by hand).
