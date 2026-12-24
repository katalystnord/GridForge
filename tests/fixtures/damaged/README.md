# Damaged geometry files

Copies of this repository's own STEP and .brep files with a line removed or
a number or reference changed at random (2026-12-24). Each one ended the
program before core and mesher checked for it: OpenCASCADE 7.9.2 follows a
reference that is not there, or throws an exception that is no
std::exception, and Netgen takes an edge without a curve.
