# Thin films

Begun 2027-01-01 (David: plastic films, with stresses in all directions and
unlike skins and cores). On branch `films`. The set-up's words are in
[the study spec](specs/study-v1.md): `film` in the mesh step, and a
material's `shrinkage`.

## What works

- **A film is known as one**: one solid with two smooth sides one thickness
  apart, flat, holed, bent or rolled. What is not a film is refused, with why.
- **It is meshed as one**: a side covered with triangles, each carried straight
  through as 15-node prisms. 20 x 20 x 0.05 mm at 1 mm: 936 prisms, under a
  second. As tetrahedra, two through the thickness, it was unfinished after
  50 seconds and 4.3 GB.
- **A CAD surface is enough**: one in no solid is given its thickness, and lies
  in the film's middle or on either side.
- **Layers**: skin, core, skin, each with its thickness and elements. Each is a
  solid of its own, so materials, directions and results go by layer.
- **Stress frozen in**: a layer's material may say how much it would shrink
  along its own X and Y. The film curls, or is stressed where it is held.

## How far it can be trusted

Solved with CalculiX 2.24 (`ccx_presses_and_curls_films_as_by_hand`):

| Case | By hand | GridForge |
|---|---|---|
| Square film held round its rim, pressed (0.5 mm elements over 20 mm) | plate theory | 99.0 % |
| Skin shrinking on a core, small curl, along X and along Y | laminate theory | 100.00 % |
| The same, rolled up by 0.77 of a radian (1 mm) | 7.310 mm down | 7.284 |
| A tube of film ringing oval, free | Rayleigh, 412.6 Hz | 414.7 |

What decides it is the size along the film:

- **Between supports**, a fortieth of the width or finer. A twentieth is 2 to
  5 % too stiff, a tenth 16 % and more.
- **Where it is curved or will bend**, size^2 below the radius times the
  thickness. The mesher sees to it on faces already curved; how far a flat film
  will bend, the user must think of. At 3 times that it is 3 % off, at 16 times
  45 %.
- **Held solid at a rim**, the film cannot thin there, and one element spreads
  that over its own width: about 1 % at a fortieth.

20-node bricks were tried in the prisms' place and did no better for their nodes.

## Still to come

Large pulls both ways, shear, and peeling stress
between layers, by layer and at both faces; wrinkles; the window.

## Where this is going: tape on a wet cardboard box

David, 2027-01-01. It needs, beyond the list above:

1. **A film on a thick part**: the tape's prisms meeting the board's elements.
   Today a film is a part alone.
2. **Board as layers**: two liners, and the fluting between them as one even
   layer with the stiffness of the waves, by direction. Both exist already.
3. **Water**: for each layer, swelling (`shrinkage`, below 0) and a stiffness
   that falls with the moisture. MatterSense's card has moisture noted for
   later. The liner swells more across its fibers than along them.
4. **Glue that lets go**: OpenCourant has laws for it (116, 117, 169), not tried
   here. None is known to us in CalculiX.
5. **Time**: a tape on a box creeps off under a steady pull. That is the hardest,
   and a later matter.

First check by hand: Kendall's peel, force per width = G / (1 - cos(angle)) for
a tape that hardly stretches. Then a test on real board: ASTM D2860 is tape on
fiberboard, pulled at 90 degrees by a steady load until it lets go, with dry
and damp board side by side. Wet board mostly fails in the paper, not in the
glue, so the liner's own strength through its thickness has to be known too.
