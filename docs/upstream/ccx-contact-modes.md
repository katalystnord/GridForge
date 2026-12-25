# DRAFT for CalculiX's issue tracker: modal steps after a frequency step with contact read the wrong mode shapes

**Status:** drafted 2026-12-25; not filed. Searched before drafting
(https://github.com/Dhondtguido/CalculiX/issues): no matching issue found.

**Why it matters to GridForge:** a bolted part, or parts in contact, cannot
be shaken (study spec 4.12 and 4.13): ccx gives wrong answers and no
message. GridForge refuses them. With the patch beside this file
(`ccx-contact-modes.patch`, against 2.23) the answers are right.

---

**Title:** `*STEADY STATE DYNAMICS` and `*MODAL DYNAMIC` after a
`*FREQUENCY, STORAGE=YES` step with contact silently use wrong mode shapes

**Summary.** With contact, `arpack.c` writes the stiffness and mass matrices
to the `.eig` file with the entries of the contact springs in them (its
`nzs`, after `remastructar`). `steadystate.c` and `dyna.c` read them back
with their own, smaller `nzs`. Everything after the matrices, the
eigenvectors, is then read from the wrong place. The eigenvalues come
before them and are right, so the run looks sound and ends without an
error.

**Version.** 2.23, Linux x86_64. The master branch of 2026-12-22 reads the
file in the same way (seen in the source, not run).

**Seen.** A bolted joint (`*STATIC` with a tightened bolt, then `*STEP,
PERTURBATION` with `*FREQUENCY, STORAGE=YES`, then the modal step), counts
printed on either side:

```
written (arpack.c):     neq=15375 nzs[1]=564952 nzs[2]=622880 nev=30
read (steadystate.c):   neq=15375 nzs[1]=533986 nzs[2]=589553 nev=30
```

20 N on one edge, far below the first natural frequency (20 kHz), mean
movement of that edge along the load:

| | mm |
|---|---|
| `*STATIC`, half the difference between +20 N and -20 N | 2.686e-5 |
| the 30 modes of the `.frd` file added up by hand | 2.581e-5 |
| `*STEADY STATE DYNAMICS` at 5 Hz, 2.23 as released | 4.92e-7 |
| the same, with the patch | 2.581e-5 |

`*MODAL DYNAMIC`, the load put on and left to settle: 8.7e-7 as released,
2.602e-5 with the patch, 2.602e-5 by hand (there the bolt's length is held,
which changes the modes a little).

**A repair.** The eigenvectors are the last thing in the file when the
problem is Hermitian, so they can be found from its end. Writing the two
`nzs` into the file and reading them back would be the cleaner way: the
matrices themselves are still read short with the patch, and
`steadystate.c` uses the mass matrix for prescribed motions (`opmain`).
