# A heated ball inside a sphere, solved by CalculiX

A ball of 10 mm radius makes 2000 mW of heat. It hangs inside a hollow sphere,
20 mm inside and 26 mm outside, held at 300 K. Nothing touches the ball, so all
its heat has to leave by radiation: from face to face, in a closed cavity named
`Between`. The ball's emissivity is 0.8, the sphere's 0.6.

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

It takes about half a minute. CalculiX first works out what the faces see of each
other; GridForge fits that so that no heat is lost on the way; CalculiX solves:

    cavity Between: its faces saw 97.8 % of all round in each other; closed, so fitted to 100 %, ...
    Shell outside, held at 26.85 °C: 2000.01 mW out of the part
    Ball surface, in cavity Between: 2000 mW radiated away
    Shell inside, in cavity Between: 2000.01 mW radiated in

## By hand

Between two such spheres Q = s A1 (T1^4 - T2^4) / (1/e1 + (A1/A2) (1/e2 - 1)),
s the Stefan-Boltzmann constant, 1 the ball. The wall takes Q / (4 pi k) (1/20 -
1/26) = 0.04 K to pass the heat on, and the ball's middle is Q / (8 pi k 10) =
0.16 K hotter than its surface.

| | by hand | solved |
|---|---|---|
| the ball's middle | 467.90 K | 467.96 K |
| out through the sphere | 2000 mW | 2000.01 mW |

How the fitting works, and how much heat CalculiX's own view factors lose or gain
here, is in [docs/heat.md](../../docs/heat.md). The part is `ball.step`, made from
`ball.geo` by Gmsh. A cavity has to be whole: CalculiX does not see the other half
of one cut at a plane of symmetry.
