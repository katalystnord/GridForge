# CalculiX: a Johnson-Cook metal stops at the start of an explicit step

A draft for CalculiX's issue list, 2026-12-26. Not filed: that is David's to decide.

**Version**: 2.24 as released; seen with 2.24, the same routine read. **Seen with**: several `*DYNAMIC, EXPLICIT`
steps, `*PLASTIC, HARDENING=JOHNSON COOK` and `*RATE DEPENDENT, TYPE=JOHNSON COOK` with C 0.014.

A shot into a plate at 400 m/s stops as the second step begins: "ERROR in umat_johnson_cook.f:
plasticity algorithm did not converge after 40 iterations", dtime=1.2357e-20, dep=-1.78e-3.

**Why.** At the start of a step `nonlingeo.c` calls `results` with a time increment of
1.23571113e-20 for the first accelerations. A point that last sprang back has a rate of 0 stored,
so its yield stress is taken lower than the stress it carries, and the routine looks for a plastic
increment. The first guess, the elastic one, is far too large for so short a time; the Newton step
from it lands below zero, where the strain hardening makes the yield stress negative, and it does
not come back.

**Repair** (`tools/ccx-patches/struck-metal.patch`): what is left over falls as the
increment grows, and ever less steeply, so a Newton step from an increment that is too small never
passes the answer. The search keeps the largest increment known to be too small, 0 at first, and
does not go below it. Where it did not go below before, nothing changes.
