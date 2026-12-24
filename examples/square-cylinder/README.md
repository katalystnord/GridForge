# A square cylinder in a turbulent stream, solved by OpenFOAM®

A square bar 40 mm across stands in a water channel 560 mm high, the water
coming at 0.535 m/s with 2 % of turbulence: a Reynolds number of 21400. The
flow behind it is turbulent and still sheds large swirls, one side after the
other. Lyn and Rodi measured it
([ERCOFTAC case 43](http://cfd.mace.manchester.ac.uk/ercoftac/doku.php?id=cases%3Acase043)).

The large swirls are solved in time; the turbulence among them is modelled, by
k-omega SST. The channel is a slab 10 mm thick between two planes of symmetry
(`channel.step`, from `channel.geo` by Gmsh), its top and bottom planes of
symmetry too. The turbulence comes in with swirls 0.07 of the bar's width in
size, as in [a study of the same flow](https://naoce.sjtu.edu.cn/upload/150970233258234.pdf)
with OpenFOAM: the viscosity ratio of 20 says that. It starts from rest and
runs for 6 s in steps of 4 ms: about five minutes.

    GF_FOAMRUN=/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun \
        ../../build-ninja/src/gf-study run .

The solve ends by saying what repeats, and what goes with it:

    force on Cylinder x is 0.1295 N on average over the last 4 periods of force on Cylinder y, from 0.1123 to 0.1441; ...
    force on Cylinder y repeats 1.724 times a second: from -0.1236 to 0.1288 N, 0.002276 on average (its last 4 periods)

## Against the measurements

The drag coefficient is the force over rho U^2 D h / 2 = 0.05725 N (D the
bar's width, h the slab's thickness), the Strouhal number the lift's frequency
times D / U.

| | mean drag | lift, rms | Strouhal |
|---|---|---|---|
| measured | 2.1 | | 0.128 to 0.136 |
| the study, 77670 flat cells | 2.06 | 1.49 | 0.138 |
| this example, 7130 cells | 2.26 | 1.53 | 0.129 |
| the same by OpenCFD's OpenFOAM | 2.27 | | 0.129 |
| finer, 18169 cells, steps of 3 ms | 2.34 | 1.62 | 0.129 |

The bar sheds as often as measured; the drag is about a tenth too high, and a
finer mesh does not mend that. The solve warns of the walls: y+ is 11 to 16 on
average on the bar, under the wall law's 30. Friction is hardly any of the
drag here (-0.0003 of 0.126 N at the end); what the walls do to the rest is not
measured. How the turbulence is solved over time, and the way it went wrong at
first, are in [docs/flow-over-time.md](../../docs/flow-over-time.md).
