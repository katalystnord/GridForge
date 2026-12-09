# Netgen: what to improve, for GridForge (2026-11-18)

Two reviews of Netgen at our pin of the time (7420b2f9, then upstream
master; our fork, `gridforge-dev`, carried no commits of its own). One read the
code against `src/mesh/Mesher.cpp` and ran small experiments; the other
read upstream's commits, issues, pull requests and forum. Each finding
below is marked **checked** (by us, since) or **reported** (by the review,
with its source, not yet checked by us).

## Fixed

1. **A STEP file with several roots lost all but the first, silently.**
   Netgen's `LoadOCCInto` keeps `step_shapes.Value(1)` only
   (`libsrc/occ/occgeom.cpp:1654`). **Checked**: two cubes, one root
   each, gave 28 tetrahedra against 84 for the same cubes as one FreeCAD
   assembly. Fixed at our call site (OpenCASCADE's `STEPControl_Reader`,
   every root as one shape), with the fixture `tworoots.step`. The same
   change stops Netgen reading mesh sizes stored in the file
   (`netgen_geometry_properties`, `occgeom.cpp:2565`), an input nobody saw.

## Open, from the code review

2. **OpenCASCADE errors can pass our catch.** `Standard_Failure` does not
   derive from `std::exception` (`Standard_Failure.hxx:30`), and the mesher
   catches only `std::exception`; a raw OpenCASCADE throw from the STEP
   reader, BOPAlgo (our join) or BRepMesh would end the window.
   **Reported**: follows from the types; no file that triggers it yet, so
   no failing test yet. Contained 2026-11-18: the window meshes in a
   process of its own (`gf-study mesh-worker`, core/MeshRun), so any
   throw or crash there ends that process, and the window says so.
   Two real crashes were found on the way, both ending the program
   before: a solid whose surface does not close (Netgen freed memory
   twice; now refused first, naming the open faces) and a ball (our own
   edge code asked a pole, an edge with no curve, for points; fixed).
3. **Thin walls get one element through the thickness.** Done
   2026-11-18: `throughWall` in the mesh recipe (study spec 2.1), default
   2. Learned on the way: Netgen takes a face's size along its edges only,
   and at half a wall's thickness still spans it with one tetrahedron, so
   points across the face ask for a third. The review's words: Netgen's OCC
   sizing has no face to face proximity; `closeedgefac` is off by
   default (`meshtype.hpp:1844`). Reported: on a 1.5 mm wall at maxh 5,
   4854 of 4862 tetrahedra have no interior node. For bending this is the
   case a tet mesh gets wrong. A wall thickness pass of ours, fed back as
   per-face maxh or `meshsize_points`.
4. **Every sizing parameter on a hidden default.** Done 2026-11-18 for
   the provenance: each is now set by GridForge and named with the mesh,
   with OpenCASCADE's version. Making them choosable in study.json is a
   spec addition, still to be proposed. The review's words: We set only `maxh`:
   `grading` 0.3, `curvaturesafety` 2, `optsteps3d` 3, `nthreads` 4 and
   others run as Netgen defaults (`meshtype.hpp:1804-1909`). State each in
   the recipe and the provenance. Local size per solid, face, edge and
   vertex exists (`ShapeProperties::maxh`, `basegeom.hpp:26`).
5. **Second-order elements are never validated.** `ValidateSecondOrder`
   is commented out (`secondorder.cpp:421`); its repair straightens middle
   nodes until elements are valid. Reported: 0 bad elements on the
   benchmark models today, so insurance.
   Not insurance after all (2026-12-09): a slender ring (the fixture
   `torus.step`, R 10, tube 1.2) folded one element at every size, with
   thin walls handled; a 0.5 mm tube and shell without them folded 8 to
   294. Mended in the fork (`Refinement::RepairSecondOrder`), each
   element on its own: middle nodes inside straight first, then those on
   the surface drawn towards straight, no further than needed; GridForge
   says in the provenance how far they moved from the geometry (the
   ring: 0.039; the 0.5 mm tube at size 8: 0.497). Every case tried came
   out with none folded.
6. **Reproducibility across machines is not covered by our tests.**
   Reported: bit-identical meshes at 1, 4 and 16 threads (the parallel
   searches sort their candidates; smoothing goes colour by colour). What
   can still differ is OpenCASCADE's own triangulation, run in parallel,
   which sizes curved faces: the OpenCASCADE version and build matter.
   Name `OCC_VERSION_COMPLETE` in the provenance; set `nthreads`; commit
   mesh hashes of the benchmark models. Done 2026-11-18. Settled the same
   day (David): meshes that differ a little between processors are not
   an error; the hashes hold a mesh to itself on one machine, and
   another machine's differences are noted, not chased.
7. **A failed mesh gives no reason.** Netgen prints the failing face to
   stdout and returns 1 (`basegeom.cpp:1080`, `1657`). Name the faces
   left without surface elements. A cancel through
   `multithread.terminate` returns 0 with a partial mesh
   (`basegeom.cpp:1611`): any Cancel must check that flag itself.
   Partly done 2026-11-18: an open surface is found before Netgen and
   its faces named; Stop ends the worker process, never using the flag.
   Done 2026-12-09: when Netgen fails, the faces are named: those whose
   triangles pass through each other (a thin spherical shell meshed
   coarsely with nothing through its wall, the fixture `shell.step`:
   "the triangles of faces 1 and 2 pass through each other ... keeps them
   apart"), and those Netgen could not cover with triangles (its
   facemeshstatus; no file found yet that does it, so untested). Netgen's
   own lines, elements by number, are kept off the terminal; the fork
   makes its last bare prints obey `printwarnings` (d2d48b40).
8. **Global state.** A static XCAF application and a growing static
   property map (`occgeom.cpp:84-97`, `1617`) are the likely cause of the
   crash two concurrent meshes gave (not checked); keep the mutex, or
   mesh in a child process (crashes isolated, cancel real). Done
   2026-11-18: the window meshes in a child process, one per meshing,
   so no state is carried from one meshing to the next.

## Open, from upstream

9. **An external size field** (a callback or a VTK grid of sizes, taken
   as a minimum, and a size per solid): the interface for local
   refinement and later learned sizing; upstream users ask for the same
   ([#152](https://github.com/NGSolve/netgen/issues/152),
   [PR #230](https://github.com/NGSolve/netgen/pull/230)). Fork first.
   Done 2026-12-09, the fork's first commit (fe12de92):
   `MeshingParameters::meshsize_function`, sampled over the mesh-size
   tree after every other restriction, so edges, surfaces and volume all
   follow it; GridForge gives it the study's `regions` (a box or a ball
   at a size). A field seen only at samples must grow away from a region
   to be found from coarse boxes: measured, a slab at a box's end was
   missed without that, found with it. Still to come: a grid of sizes
   from a previous solve's results.
   A size per solid (upstream's #152), 2026-12-10: Netgen has one
   (`ShapeProperties::maxh` on a solid), and sized the solid's faces by
   it, but not the volume inside for a part of one solid or the last of
   several. Two bugs: `Mesh::MaxHDomain` tested `dom < size` and read
   `dom - 1`, so the last domain got 1e10 (and domain 0 would read
   before the array); and `DivideMesh`, for one domain, copied the
   parameters without the domain's size at all. Fixed in the fork (9da790fb): the
   box at 10, its solid asked 2, now 4660 tetrahedra against 4729 at 2
   throughout (3636 before); the last of two boxes 4559 against 4745
   (4201). GridForge's `refine` takes a group of solids for it.
10. **Cancel and progress per meshing call** in place of the global
    `multithread` ([#73](https://github.com/NGSolve/netgen/issues/73)).
    Cancel no longer needs it (2026-11-18: the worker process is ended);
    progress still would.
11. **15-node prisms for CalculiX** if layered meshes reach it: Netgen
    makes 12-node ones ([PR #243](https://github.com/NGSolve/netgen/pull/243)).
12. **On every pin bump, run the benchmark again**: upstream changed
    curvature sizing (6b346a65) and made OCC parsing parallel (0d2178c4)
    within the last months.
    2026-12-09: pinned at cf0b2238 (upstream master, 25 commits on:
    OpenCASCADE 8.1 compatibility, boundary-layer and curved-prism fixes,
    undefined behaviour in archiving empty vectors). The benchmark's five
    meshes and every committed fixture's mesh came out identical, node
    for node; the fixtures keep the name of the Netgen that made them.
13. **Wall layers** (later, for OpenFOAM): layers at re-entrant corners
    do not work upstream yet (`tests/pytest/test_boundarylayer.py`, its
    own "not working yet"). Measure first, fix in the fork what looks like
    a bug, write our own only for what remains.
14. **MMG**, linked as a library, for adaptation and metric remeshing
    (LGPL; its exact version not checked).

## Open, from our own measuring

15. **Netgen's fill of the shell around a core of cubes was chaotic**
    (2026-12-09; the main cause found and fixed). On the benchmark's
    duct, size 2, cubes of 2: the faces between cubes and tetrahedra are
    sound (47.8 degrees at most); every bad face was between two of the
    shell's tetrahedra, down to a smallest dihedral of 0.29 degrees
    (tetrahedra alone: 17.7). Sizes from 1.90 to 2.10 in steps of 0.02
    gave 0 to 405 faces over 70 degrees from square.
    - The bad runs were exactly those where the advancing front, after
      Delaunay, left open faces (14, in a cavity half a millimetre
      across) and Netgen recovered: 6 of 11 sizes, 267 to 405 faces over
      70; the others 0 to 74.
    - The cause: the recovery (FreeOpenElementsEnvironment) marks every
      element away from the cavity fixed, and nothing released them, so
      the volume optimisation after skipped them: 34075 of 34293
      elements. Fixed in the fork (736e4d81): released once the domain is
      meshed. The recovered sizes now give 0 to 2 faces over 70; meshes
      that needed no recovery, the benchmark's among them, are unchanged.
    - Ruled out on the way: the core's one-cube steps, points left fixed,
      the recovery's optimisation goal, Delaunay's lattice of inner
      points, Delaunay itself (without it, five times the tetrahedra).
    - The rest, at sizes with no recovery (1.96 and 2.06: 74 and 19
      faces over 70): no point of the bad cluster existed after Delaunay;
      the advancing front made them, with its rules for the hardest
      faces (quality class 4 to 6), which accept new points ever nearer
      to the front: a row 0.09 apart where the size was 1.96, against
      1.4 to the core and 1.6 to the surface. The volume optimisation
      cannot undo such slivers. Netgen's size guard (no element where
      the size is under 0.4 of the wanted, for classes up to 3) changed
      nothing when applied at every class. Fixed in the fork (84ac2ee3):
      a new point keeps 0.3 of the size from the points of the front,
      and where no rule passes the recovery takes over. At 18 sizes from
      1.80 to 3.00: at most 2 faces over 70, worst 73.0. Of the
      benchmark's plain parts four mesh exactly as before; the bracket
      has 39 fewer elements and a smallest dihedral of 16.45 against
      15.97 degrees.

## Contributing upstream

NGSolve asks for a signed CLA that lets TU Wien relicense
(`CONTRIBUTING.md`, `CLA.pdf` in their repository), and GitHub pull
requests can sit for years. So: keep our changes in the fork, small and
rebased, and offer them upstream without depending on them landing.
