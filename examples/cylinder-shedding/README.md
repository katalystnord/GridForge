# A cylinder that sheds its swirls, solved by OpenFOAM®

A flow that never settles: a cylinder 100 mm across stands in a channel
410 mm high and 2200 mm long, 5 mm below its middle, and leaves its swirls
behind it, now from one side, now from the other. It is benchmark 2D-2 of
Schaefer and Turek (1996), as
[FEATFLOW describes it](https://wwwold.mathematik.tu-dortmund.de/~featflow/en/benchmarks/cfdbenchmarking/flow/dfg_benchmark2_re100.html):
the flow comes in fully developed at 1 m/s on average, the fluid's kinematic
viscosity 1000 mm^2/s and its density 1 kg/m^3, so the Reynolds number by the
cylinder is 100.

The benchmark is flat; GridForge's meshes are not, so the channel is a slab
10 mm thick between two planes of symmetry (`channel.step`, from `channel.geo`
by Gmsh). It starts from rest and runs for 8 s, in steps of 4 ms: about four
minutes.

    GF_FOAMRUN=/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun \
        ../../build-ninja/src/gf-study run .

The solve ends by saying what repeats:

    force on Cylinder x repeats 2.899 times a second: from 0.001569 to 0.001596 N, ...
    force on Cylinder y repeats 2.898 times a second: from -0.0004864 to 0.000466 N, ...

## Against the benchmark

The coefficients are the force over rho U^2 D h / 2 = 0.0005 N (U the mean
speed, D the diameter, h the slab's thickness), the Strouhal number the lift's
frequency times D / U. The bounds are
[table 4](https://www2.karlin.mff.cuni.cz/~hron/NMMO403/dfg_benchmark_results.pdf)'s.

| | largest drag | largest lift | Strouhal |
|---|---|---|---|
| the benchmark | 3.22 to 3.24 | 0.99 to 1.01 | 0.295 to 0.305 |
| this example, 7381 nodes | 3.19 | 0.93 | 0.290 |
| finer, 25787 nodes, steps of 2 ms | 3.229 | 0.999 | 0.296 |

The example is a coarse one, to be run in minutes: 1 % under in drag, 6 % in
lift, 2 % in frequency. The finer one is inside the bounds on all three (with
each step solved ten times as strictly its lift is 0.985, just under), and takes
half an hour: a slab 4 mm thick, 14 mm elements, 4 mm in the box behind
the cylinder and 1 mm on it. How the steps are solved, and why a coarse mesh
may look right by accident, is in
[docs/flow-over-time.md](../../docs/flow-over-time.md).
