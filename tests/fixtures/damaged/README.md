# Damaged geometry files

Copies of this repository's own STEP and .brep files with a line removed or
a number or reference changed at random (2026-12-24). Each one ended the
program before core and mesher checked for it: OpenCASCADE 7.9.2 follows a
reference that is not there, or throws an exception that is no
std::exception, and Netgen takes an edge without a curve.

missing-direction.step and wrong-reference.step were damaged by hand: one
statement taken out, one reference changed. Files whose syntax is broken
are left out of what a test reads in its own process: OpenCASCADE 7.9.2
sometimes (1 time in 10) never ends on them
(StepData_StepReaderData::SetEntityNumbers). GridForge reads geometry in a
process of its own, with Cancel or Stop.
