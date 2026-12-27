# A strip of piezo ceramic on steel: how far it bends

1 mm of PZT-4 bonded to 1 mm of steel, 2 mm wide and 20 mm long, held at one end
(`strip.geo`, through Gmsh into `strip.step`). The ceramic is poled along z; 200 V on its
top, 0 V at the bond. One piezoelectric step (study spec 4.20), solved by openCFS.

    tools/build-opencfs.sh      # once, from the repository's top
    GF_CFS=build-opencfs/install/bin/cfs build-ninja/src/gf-study run examples/piezo-strip

## The hand answer

Alone, the ceramic would lengthen by d31 V / t = 2.46e-5 of its length. Held back by
the steel, the pair bends: by Timoshenko's formula for two layers as thick as each other
(1925), with n the ratio of their stiffnesses along the strip, the curvature is
6 x 2.46e-5 x 4 / (2 t (12 + (1 + n)(1 + 1/n))), and the tip moves 3.479 um.

## What it gave (2026-12-27, openCFS 26.12)

The tip moves 3.428 um, 1.5 % less. The formula leaves out the end, where the clamp also keeps
the strip from widening.
