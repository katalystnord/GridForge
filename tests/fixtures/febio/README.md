# FEBio's own files

`gel/`: examples/swelling-gel on a coarse mesh of straight tetrahedra (`maxSize` 30, `order` 1), as a job folder:
`job.json`, `mesh/mesh.vtu`, `work/job.feb` as GridForge wrote it and `work/job.xplt` as FEBio 4.13.0 did
(github.com/katalystnord/FEBio at ed2f1ca, its solver MUMPS; 2027-01-01). Known by hand (docs/febio.md): at the end
the far corner has moved 0.6784568, 2.0977191 and 3.1465787 mm, and the stress along x is -0.02 MPa everywhere.
