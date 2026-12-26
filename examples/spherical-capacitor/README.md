# A spherical capacitor: its capacitance by hand

Two spheres about one middle, 10 and 20 mm in radius, empty space between
them; the inner at 1000 V, the outer grounded. An eighth of the gap is
modeled (`gap.geo`, through Gmsh into `gap.step`), cut at three planes of
symmetry, meshed at 1.5 mm, quadratic. One electric field step (study spec
4.16), solved by openCFS.

Open the folder in GridForge, mesh and Run; or without a window:

    tools/build-opencfs.sh      # once, from the repository's top
    GF_CFS=build-opencfs/install/bin/cfs build-ninja/src/gf-study run examples/spherical-capacitor

## The hand answers

With a and b the radii and e0 the permittivity of empty space:

- the capacitance of the whole is 4 pi e0 / (1/a - 1/b) = 2.22530 pF, an
  eighth of it here: 0.278163 pF;
- the field at the inner sphere is V b / (a (b - a)) = 200 V/mm.

## What it gave (2026-12-26, openCFS 26.12, 4304 elements, 7228 nodes)

| | by hand | GridForge with openCFS |
|---|---|---|
| capacitance, the whole | 2.22530 pF | 2.22537 (+0.0032 %) |
| charge, inner and outer, the eighth | 0.278163 nC | 0.278184 and -0.278174 |
| strongest field, in one element | 200 V/mm | 205.7 (+2.9 %) |

The field is the slope of the potential, so it is less exact than the
capacitance, and nears the hand answer as the mesh gets finer.
