# box-sized: a study meshed twice, the second time by the first solve's error

box-force's set-up (tests/fixtures/calculix/box-force: the box pulled by a
force of 126000 N) with the output "stress error" added, as a study of seven
steps: the box and a test's curve brought in (Zx3.vtp, a copy of
tests/fixtures/tensense/Zx3.vtp); the box meshed at size 5, quadratic
(box-force's own mesh, 508 nodes); solved; meshed again, sized by that
solve's stress error with a target of 5 %; solved again on the new mesh;
that solve compared with the test, as the CLI's compare test does.

The stand-in ccx (tests/fixtures/fake-ccx) replays ccx 2.23's own files
for box-force for both solves. In uniform tension ccx's estimate is
rounding (3.8e-13 % at most, weighted), so no node is over the target and
the second mesh keeps each node's size: what is tested with it is the run
(gf-study run, study spec 2.2), not the sizing (test_sizes_from_results).
The CLI test copies this folder before running, so the runs it makes
(steps/<id>/runs/<n>) never land here.
