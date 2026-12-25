# DRAFT for CalculiX's issue tracker: the search for the fastest wave takes minutes when all directions are alike

**Status:** drafted 2026-12-25; not filed. The open and closed issues
(https://github.com/Dhondtguido/CalculiX/issues) were read for other
matters the same day; none seen on this, but it was not searched for by name.

**Why it matters to GridForge:** an impact with a Johnson-Cook metal has
one `*STEP` for each time kept, and with 2.24 each took some 80 s before
its first increment. GridForge ships ccx with the repair
(`tools/ccx-patches/wave-speed.patch`).

---

**Title:** `anisomaxwavspd.f` follows rounding between equal wave speeds

**Summary.** At the start of a `*DYNAMIC, EXPLICIT` step the largest wave
speed is searched for in each element of an anisotropic or user material.
The search moves on while the next direction is faster at all
(`a.lt.distmin`). In a metal that is isotropic but reaches this routine, as
Johnson-Cook's does, every direction has the same speed but for its last
digits, and the search wanders among them.

**Seen.** A bar on a rigid block, Johnson-Cook, 2.24, Linux x86_64: some 80 s for
each step's start, 25 minutes for the run. With the comparison made
`a.lt.distmin*(1.d0-1.d-9)`: 67 s for the whole run, its dent as 2.23's.
