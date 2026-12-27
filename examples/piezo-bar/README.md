# A bar of piezo ceramic: what it rings at

PZT-4, 20 x 1 x 1 mm, poled across it along z, its top and bottom electrodes joined
(`bar.geo`, through Gmsh into `bar.step`); free, held by nothing. One piezoelectric
resonance step (study spec 4.20), solved by openCFS.

    tools/build-opencfs.sh      # once, from the repository's top
    GF_CFS=build-opencfs/install/bin/cfs build-ninja/src/gf-study run examples/piezo-bar

## The hand answers

Along its length a long thin bar rings at 1 / (2 l sqrt(rho s11)) = 82311 Hz with the electrodes
joined. With one left unconnected (`"unconnected": true`) it is stiffer, and rings where
tan(X) / X = -(1 - k^2) / k^2, X = pi f l sqrt(rho s11), k = 0.327 the coupling
between length and field: 86119 Hz.

## What it gave (2026-12-27, openCFS 26.12)

The tenth resonance is that one: 82286 Hz, 0.03 % low; 86094 Hz unconnected, 0.03 % low.
The nine below it bend and twist the bar; those are the same either way.
