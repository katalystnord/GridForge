# A small model of a flow in a pipe

The water pipe of `examples/pipe-flow` on a 4 mm mesh (its mesh step's
`maxSize`), its inlet speed from 4 to 20 mm/s and its viscosity from 0.6 to
1.6 mm2/s: 40 solves by OpenFOAM 14 (`plan.json`), 32 trained on and 8 held
out, by

    gf-study sweep plan.json -o DIR --jobs 6
    gf-study train DIR -o MODEL

(2026-12-24). The mesh is far too coarse for a true pressure drop; what the
test holds the model to is known without it: the flow goes by its Reynolds
number, so twice the speed and the viscosity together give four times the
pressure drop.
