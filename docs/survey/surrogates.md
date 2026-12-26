# AI surrogates for FEM (survey, 2026-12-11)

What could stand in for a solve, or speed one up, and how GridForge could
take a first honest step. Asked for by David on 2026-12-11 ("time to look
for AI solver solutions, like ANN for FEM replacement"). The door is
already there: a `solve` toolkit with `"trust": "surrogate"`, its
validity domain and held-out error in its results, labelled as a
prediction everywhere (toolkits spec, section 6).

Sources were read on 2026-12-11. Licences: from each repository's
licence file or GitHub's SPDX field, rechecked by hand for the ones
named in the recommendation. Marked *unverified* where nobody here has
checked.

## 1. Families of approach

**Graph networks on the mesh** (MeshGraphNets, Pfaff et al.,
arXiv 2010.03409). The mesh's nodes and edges are the graph; messages
pass along edges a fixed number of times. They read an unstructured
tetrahedral mesh as it is, a mesh of its own per sample, which fits
GridForge's data best. Their weakness is reach: elasticity couples the
whole part, and a few hops of messages see only a neighbourhood.
Reported: 2.6 to 3.5 % relative L2 on parametric 3D I-beams with graph
models, 13 % for the best 3D U-Net (arXiv 2510.15750); on 2D plates with
holes of unseen shapes, R² of 0.97 for von Mises stress in the best case
only (arXiv 2606.08287).

**Neural operators** learn a map between functions: FNO (2010.08895,
needs a grid), DeepONet (1910.03193), Geo-FNO (2207.05209, the geometry
deformed to a grid), GINO (2309.00583), Transolver (2402.02366: 0.64 %
relative L2 on the 2D "Elasticity" point-cloud benchmark, against
2.29 % for Geo-FNO), Transolver++ and Transolver-3 (meshes of millions
of cells, shown on cars and aircraft). No 3D linear-elastic benchmark
with varying geometry was found among them.

**Physics-informed networks** (PINNs) fit one solution to the equations'
residual by optimisation. Known to fail as coefficients grow
(2109.01050) and from badly balanced loss terms (2007.14527); "Can
PINNs beat the finite element method?" (2302.04107) found they did not,
in time or accuracy, on the problems tried. Not a fast surrogate unless
parametrised, and then harder still to train.

**Reduced-order models with learning.** A POD basis from solved
snapshots, a regression from the parameters to its coefficients. Needs
nodes that correspond across samples; MMGP (Safran, 2305.12871) morphs
every mesh onto one and regresses with a Gaussian process, which gives
each prediction an uncertainty. For tens to a few hundred solves of one
parametric part, the strongest and most honest family.

**Hybrid solvers** keep the classical solver and its trust: a learned
preconditioner or first guess changes how fast it converges, never what
to (HINTS, 2208.13273; a graph network with incomplete Cholesky on 3D
structural problems, 24.8 % fewer iterations, 2412.07127). Out of reach
for ccx as GridForge runs it (a process, unchanged); for a solver
GridForge owns, later.

A caution for the whole field: of 76 machine-learning-for-PDE papers
claiming to beat a numerical method, 60 compared against a weak baseline
(McGreivy and Hakim, 2407.07218). GridForge's numbers must come from its
own held-out solves against ccx.

## 2. Frameworks

| Framework | Licence | Notes |
|---|---|---|
| NVIDIA PhysicsNeMo | Apache-2.0 | MeshGraphNet and Transolver; a `deforming_plate` example. PyTorch, in practice a CUDA GPU (CPU use unverified). PhysicsNeMo-Sym is archived. |
| DeepXDE | LGPL-2.1 | PINNs and DeepONet. |
| neuraloperator | MIT | FNO, GINO. |
| PyTorch Geometric | MIT | To build a MeshGraphNet on. |
| torch-fem | MIT | A differentiable FEM in PyTorch: a residual to fine-tune against, not a replacement for ccx. |
| Transolver | MIT | Research code. |
| PLAID (Safran) | BSD-3-Clause | A data model for meshes with fields, and benchmarks. |
| ONNX Runtime | MIT | Runs a trained network from C++ without Python; CPU and CUDA builds. |
| NumPy, SciPy, scikit-learn | BSD-3-Clause | Enough for POD and a Gaussian process. |

Unverified: whether PyTorch Geometric's message passing exports cleanly
to ONNX (scatter operations are the usual trouble).

## 3. Public datasets

Corrected on 2026-12-12: there is one. SFEM holds about 16,000 CAD
parts, each meshed and solved for linear elastic stress, under the MIT
licence (huggingface.co/datasets/cmudrc/SFEM; Ezemba, McComb and Tucker,
2025). The parts are generated rather than real components, the STEP
files come with them, and every part is loaded by a point force and held
on chosen faces. All of them share one material, which matters less than
it sounds: under forces, a linear elastic part's stress does not depend
on its stiffness, and its displacement simply scales with it. The real
limit is the point loads, because the stress under a point load is
infinite at the point, while our studies load by pressures and spread
forces. The set is split by part, so it measures how a model does on
shapes it has never seen.

Otherwise: DeepMind's `deforming_plate`
states no data licence (unverified); SimJEB is CC BY-NC-SA 4.0
(non-commercial); DeepJEB's card says both ODC-By and "as SimJEB"
(unsettled); PLAID's Tensile2d and Rotor37 are CC BY-SA 4.0. Any of
them would go through `katalystnord/policy-on-training-and-extraction.md`
first. GridForge's own CalculiX solves avoid the question.

## 4. Accuracy and its limits

In the training domain the best published models reach about 0.5 to 3 %
relative L2. That is a whole-field average: it hides the peak stress at
a notch, which is what an engineer reads, and no source read reported
peak error apart. Outside the domain a network gives no sign of it; its
answer looks as plausible as inside. Ways to say how far a prediction
holds:

1. the training parameters' box (exact, for a parametric part);
2. a Gaussian process's own variance (POD with GP, MMGP);
3. deep ensembles: several networks, their spread (1612.01474);
4. conformal prediction: held-out solves turned into intervals of a
   stated coverage (2402.01960), which is the spec's "held-out error";
5. a distance to the training set, for free-form geometry (unverified
   on structural meshes).

## 5. Recommended first step

The plate with a hole (`examples/plate-hole-refine`), in linear
elasticity, its hole's radius (and perhaps thickness and load) varied.
It has a third answer besides ccx and the surrogate: Heywood's stress
concentration factor, already used there.

1. **Training set:** a parameter study, 100 to 200 ccx solves sampled
   through the box, every deck, mesh and result kept and traced
   (tenet 10); about a fifth held out for the error said; a few solves
   outside the box, kept to show what the model does there.
2. **Model:** POD of the displacement and stress fields on one
   reference mesh, every sample mapped onto it, a Gaussian process from
   the parameters to the coefficients (MMGP's way). Trains in seconds on
   a CPU from about a hundred samples; its domain is checked exactly
   before predicting; each prediction carries its variance.
3. **Running it:** prediction is a kernel vector, stored weights and the
   basis: plain C++, no machine-learning runtime, so the surrogate
   toolkit runs where GridForge runs (GridForge runs without Python).
   Training belongs to the optional Python toolkit (NumPy, SciPy,
   scikit-learn).
4. **Said beside the real solve:** relative L2 of displacement and von
   Mises stress, and apart from it the peak von Mises error at the
   hole, on the held-out solves; the outside-the-box solves showing the
   error grow while the box check flags them.

GridForge needs parameter studies first (study spec: parameter values,
each run kept; "Later" in the roadmap).

Then, when geometry is no longer one part's parameters: a mesh graph
network (PyTorch Geometric or PhysicsNeMo), an ensemble for its
uncertainty, calibrated on held-out ccx solves, exported to ONNX and run
by a small C++ toolkit on ONNX Runtime. A separate line, later: a
learned preconditioner for a solver GridForge owns.

## 6. The aim, as David put it (2026-12-12)

David's words: "The whole idea of the AI surrogates is to have models
that, for a given problem, give an indication with significantly less a
priori expertise or knowledge, knowing that they will not give the same
level of correctness."

That asks for a general model rather than one trained for a single part:
give it a new part with its supports and loads, and it gives back a
rough picture of the stresses in seconds, labelled as a prediction. It
would save the user the meshing and the solver settings. It would not
save them saying where the part is held and loaded; that stays in the
set-up, as now.

**Is there one we can download?** Not for structures. The closest is
GMP, from TU Munich and Stuttgart (NeurIPS 2026, Apache-2.0), which
publishes models already trained on the shapes of many 3D parts, so that
far fewer solved examples are needed to teach them a new kind of
problem. It has only been shown on airflow so far. Starting from GMP and
teaching it solids with SFEM and our own CalculiX solves is a research
project, not a matter of plugging it in.

**Can the meshing be skipped altogether?** For airflow, yes. NVIDIA's
CANTO (2026) reads the curved surfaces of a CAD file directly and
predicts the flow around a car or a wing with no mesh at all, and two
other models (AB-UPT and NVIDIA's DoMINO) do the same from points sampled
on the CAD surface. For solids nothing like it was found. The nearest
work does linear elasticity without a meshing step, but an ordinary
solver still does the solving; the network only describes the shape.

Two things would make a mesh-free model for solids a realistic project
for GridForge. Every such model is trained on meshed, solved examples,
and GridForge makes exactly those automatically, each one traced. And
the surfaces these models read are what a STEP file already holds,
which OpenCASCADE gives us directly.

These findings come from the papers' abstracts and the projects'
licence and README files; the full papers have not been read.

## 7. PhysicsNeMo away from NVIDIA: a trial (2026-12-13)

David asked whether PhysicsNeMo, the first candidate (ROADMAP, Release
1.0, "After 1.0"), runs on other hardware than NVIDIA's, and on the CPU
alone. Tried here, in a throwaway environment outside the repository:
PhysicsNeMo 2.3.0, MeshGraphNet and Transolver, each trained 30 steps on
a block of 10000 nodes and 110250 edges (about a small part's mesh) to
learn a smooth field, then exported to ONNX and run in ONNX Runtime 1.32.

**The CPU alone: yes, for training and prediction.** With PyTorch 2.15's
CPU build, both models train and learn the field. MeshGraphNet took
about 2.3 s a training step, Transolver about 0.09 s, on 12 threads of a
Ryzen 9 5900X while GridForge's sanitized suite ran beside it (slower
than on a quiet machine). NVIDIA's own pieces are optional in the code:
Transformer Engine is imported only if present, CUDA graphs are off by
default, and MeshGraphNet leaves NVIDIA's layer norm when there is no
CUDA. NVIDIA's Warp, a required dependency, ships for Linux (x86 and
ARM), Windows and macOS and runs on the CPU.

**Prediction without Python: yes.** Both models export to ONNX and run
in ONNX Runtime on the CPU, within 7e-7 of PyTorch; a MeshGraphNet
prediction on that mesh took 1.1 to 1.6 s. Transolver needed PyTorch's
older exporter (`dynamo=False`): the newer one fails on a clamp in its
attention that mixes a whole number and a float. Since 2026-12-24 the
newer one does it too, with that clamp said in tensors (section 8). ONNX Runtime ships for Linux,
Windows and macOS, x86 and ARM.

**AMD's RX 9070 (gfx1201): yes.** PyTorch built for ROCm 10.2 (David's
own build) sees the card, and both models train on it: about 0.10 s a
step for MeshGraphNet and 0.015 s for Transolver, with other work on the
card at the same time. PyTorch's published ROCm 7.2 build sees the card
too. The GPU is David's and often busy: run on it only when he says so.

**The one native piece: torch_scatter.** MeshGraphNet needs PyTorch
Geometric and torch_scatter, a compiled extension (2.1.2, from 2023), for
one call: summing or averaging edge values onto nodes. It has no wheels
for Windows or macOS for this PyTorch (built from source here for the
CPU), and it does not build for ROCm 10.2: its GPU code calls warp
functions newer HIP has dropped. A ten-line stand-in on PyTorch's own
scatter_reduce (kept in `scatter-standin/torch_scatter.py`) gave the
same sums and means bit for bit and let MeshGraphNet run on the AMD card. For GridForge that one call is the
only obstacle to every platform; the way through is a small patch to
PhysicsNeMo or such a stand-in, offered upstream. Transolver needs
neither.

**Data.** The Well (Polymathic AI, CC-BY-4.0, 15 TB) is not what
GridForge's surrogates need: astrophysics, plasma, turbulence in
periodic boxes, nearly all on regular grids, no solid mechanics and no
flow round engineering geometry. PLAID (Safran, BSD-3-Clause, 1.1.0 of
2026-12-11) is a data model for such datasets: meshes in CGNS, fields
and scalars named as inputs or outputs, the problem's splits; packaged
for Linux, Windows and macOS. Recommended as the form GridForge exports
its traced studies in for training, rather than a format of its own.
Its datasets are 2D (VKI-LS59: 839 RANS solves of a turbine blade
cascade under geometric variation, compressible, CC-BY-SA-4.0); useful
to try a training pipeline on, through the training policy first.

**Training data to start on (David, 2026-12-13).** For the PhysicsNeMo
work, before GridForge's own studies make data of their own, two public
sets, each matching one of 1.0's two paths:

- For CalculiX: SFEM (Carnegie Mellon, huggingface.co/datasets/cmudrc/SFEM,
  MIT). About 16000 CAD geometries (STEP files kept, 3 GB), meshed with
  tetrahedra by Gmsh and solved in linear elasticity by FEniCSx (DOLFINx;
  E = 2.303 GPa, nu = 0.4002) under random point loads of 200, 2000 and
  20000 N, 50 realisations per geometry and load; 15 % of the geometries
  held out for validation; processed for graph networks (about 7 GB to
  train on). The only set seen that is 3D solid mechanics on real meshes;
  for MeshGraphNet first.
- For OpenFOAM: downforce-airfoils (Ratio Labs,
  huggingface.co/datasets/ratiolabs/downforce-airfoils, CC-BY-4.0). 907
  inverted-camber NACA 4-digit airfoils at 11 angles of attack from -10
  to 0 degrees, Re 4.66e6, Mach 0.2; steady incompressible 2D RANS by
  OpenFOAM's simpleFoam with k-omega SST, the solver and turbulence model
  of 1.0's flow path; structured C meshes of about 276k cells; 860
  geometries to train on, 47 held out, and 55 non-NACA shapes to test
  how far it generalises. 2D, but the physics and solver are ours.

Both still go through katalystnord/policy-on-training-and-extraction.md
before use. Looked at and set aside the same day: DrivAerNet++ (CC BY-NC
4.0: non-commercial), the CAE ML sets (AhmedML, WindsorML, DrivAerML,
HiLiftAeroML: unsteady scale-resolving runs of 3 to 67 TB, beyond 1.0's
steady flow; AhmedML the only one of a practical size), DeepMind's
MeshGraphNets sets (no data licence stated), EAGLE (2D unsteady, Ansys
Fluent, licence "Creative common" without a version), Emma Lejeune's
mechanics sets (mostly 2D or idealised; Mechanical MNIST CC-BY-SA-4.0).

## 8. A network trained on GridForge's own solves (2026-12-24)

PhysicsNeMo's Transolver, on the processor alone, on CalculiX solves
GridForge made. Two trials: one part whose dimensions vary, and many parts
of different kinds. An error below is the median over parts the network
was not trained on; "nine in ten under" is the 90th percentile.

**One part: as good as the Gaussian process, not better.** The plate with a
hole, 508,000 weights, 40 minutes, on the solves the small model learns
from. Displacement 0.22 % off, the von Mises field 0.62 %, the peak 0.34 %
(worst 0.86); the Gaussian process gives 0.35 % (worst 0.84) after seconds.
Outside the range it was trained in, the peak is 12.5 % off (worst 53). For
one part with dimensions, the Gaussian process stays.

**Many parts: useful for the kinds it knows.** 958 made parts, each of its
own shape, mesh and load: plates with holes, brackets, stepped shafts and
beams to learn from (737) and to be tried on (121), and 100 forks kept apart
as a kind it never saw. 631,000 weights, one hour.

| tried on | displacement | von Mises field | high stress (99th percentile) |
|---|---|---|---|
| 121 new parts of the four kinds | 9.8 % | 18.0 % | 3.9 % (nine in ten under 12) |
| 100 forks | 46 % | 53 % | 33 % (nine in ten under 59) |

The yardstick for the high stress is a beam formula times the kind's own
median ratio, which needs no network: plates 7.1 % (nine in ten under 18),
brackets 14.5 (61), shafts 24 (155), beams 5.8 (23). The network gives 5.2
(12), 2.7 (12), 4.2 (12) and 2.5 (11). A second network from another start
gives 4.7 % (14) on the 121, and 29 % (55) on the forks.

**It does not know when it is wrong.** On a third of the forks the
stress is too low, on a tenth by 42 % or more: the dangerous way. Four signs that
might say so without a solve were tried, each with a limit that lets 95 % of
the known kinds through:

| sign | forks it stops |
|---|---|
| the part's shape is unlike those learnt (spread of its features) | 3 % |
| the stress at a free surface does not vanish there | 3 % |
| the stresses at the held face do not carry the load | 18 % |
| the two networks disagree | 7 % |

None can be relied on. The last is the usual one (deep ensembles): on forks
the two networks are 4 % apart and both about 30 % wrong. Only two networks
were compared, where five are usual, and the signs are simple ones.

**What it means for the aim in section 6.** A model given a part of a kind
it has learnt answers without a solve, closely enough to choose between shapes.
A model given just any part is not in reach with a thousand parts and an
hour, and nothing here would warn the user. So, if such a model is shipped:
it names the kinds it was trained on, the user says which one the part is,
and the peak is solved before it is relied on. Not tried: more kinds (four
is few), more parts, longer training, contact, plasticity, flow.

**Without Python: yes.** The plate's network exported with PyTorch's newer
exporter is a 2.4 MB ONNX file of standard operators that takes a mesh of any
size, within 5e-7 of PyTorch, 0.13 to 0.29 s on four threads.

**A gain on the side.** Making a thousand parts found faults in the mesher
that no example had shown (a shaft's small shoulder not meshed, a sliver of
a face ending the program, a folded element CalculiX refuses); all are
mended, on main.

## 9. Where a surrogate would earn its place (2026-12-26)

David asked for a larger study after 1.0. Two of its questions had to be
measured first: does a network beat a cheap real solve, and does anything warn
when it is wrong? Everything below ran on this computer's processor.

**How others do it.** Ansys SimAI and Altair PhysicsAI both train on the
user's own earlier runs. SimAI says 30 to 100 results
are typically needed; Altair says at least 10, and dozens or hundreds for some
uses. Each shows how close a new part lies to the training parts, and Ansys
says its score is "not a proxy to estimate the quantitative error of the
model". Altair's was called a confidence score and is now a similarity score.
SimScale's first foundation model is for one kind of machine, centrifugal
pumps. No model with open weights that predicts stress in any CAD part was
found.

**NVIDIA's own trial (2612.12282, 8 December 2026)** came out as ours in section 8
did. On engineers' own bracket designs, the peak stress of its best model is off by a
median of 13 % and too low in 81 % of cases; the spread between repeated
predictions was too narrow there. A distance measured inside the network ranked the error. It
advises training on many well-made designs, checking new ones by that
distance, and adapting the model with solved designs of the new kind.

**That distance, on our parts: not enough.** Both forms of it, at four depths of
section 8's network, with a limit that lets 95 % of the known kinds through:
the best stops 12 % of the forks. It does rank the error (0.60 over all parts).

**A coarse solve beats the network, on every kind.** The 221 test parts of
section 8 solved again by CalculiX with elements twice as large (one through
the wall, quadratic), compared with the same full solves (high stress is the 99th percentile, as in
section 8):

| | network: high stress | coarse solve: high stress | coarse: displacement | coarse: von Mises field |
|---|---|---|---|---|
| 121 parts of known kinds | 3.9 % (nine in ten under 12) | 0.4 % (2) | 0.3 % | 4.8 % |
| 100 forks | 33 % (59) | 1.9 % (5) | 1.3 % | 9.6 % |

None of the 221 failed. Mesh, solve and results took 1.6 s (median of 20 parts, one at a
time; the longest 7.0 s) against 2.8 s (41 s) for the full solve. Linear elements
at that size are useless: 55 to 57 % off on 20 forks. The full solves are a yardstick, not the truth:
their own error is not in these numbers. So for strength in the linear range,
a surrogate for one solve has nothing to win. PRECAST (SSRN 7524756; only a search
extract was read) feeds a coarse solve to a network; worth a try only
where the coarse solve falls short, at the sharpest peaks.

**Flow: a better start, and the solver still finishes.** A network's guess can
be OpenFOAM's starting field instead of the answer, so the result stays a real
solve. Papers report about 2 times or more (2312.11842) and 2 to 4 times (2611.01240).
Tried on six of the 25 turbulent pipe flows of an earlier parameter
study (about 720 to 750 iterations, some 160 s each), each begun five ways:

| start | iterations | times faster (geometric mean) |
|---|---|---|
| still fluid, as GridForge does | 716 to 746 | 1 |
| uniform stream, or potentialFoam (the same in a straight pipe) | 613 to 662 | 1.15 |
| nearest solved case, scaled by the speed | 320 to 438 | 1.95 |
| the same, with the flow through the cell faces (`phi`) | 178 to 430 | 2.6 |
| its own answer: the most any start could give | 12 to 19 | about 50 |

The force on the wall stays within 0.05 % of the cold start's. No training is
involved: the neighbor start is what a network has to beat, and on NASA's
model aircraft 2611.01240's network did. Limits: one shape and mesh, six cases, and each had
24 solved neighbors to choose from; a study's first cases have fewer.

**Data for flow.** AeroZoo (2611.17152, NVIDIA; dataset public): 3,815 solved flow
problems with inlets, outlets and walls given as a solver gets them, seven
families of bodies, 1.48 TB in all. CC BY 4.0, its CAD parts Apache-2.0, and the
car bodies taken from WindsorML and AhmedML CC BY-SA 4.0, as the paper says; the dataset's own
page is still to be read, and the training policy followed, before any use. Its best model
errs by 6.8 % of the inlet speed on kinds it knows, and 6.8 to 8.8 times as much with
an enclosure or a layout of inlets it has not seen: the same lesson again.

**Recommended, in this order:**

1. Parameter studies of a flow start each case from the nearest solved one,
   with the start said and kept (tenets 9 and 10). About twice as fast here, no
   AI.
2. A quick look for strength: the coarse solve, labelled as coarse. No AI.
3. The small model of one part's parameter study (the Gaussian process) stays
   the surrogate GridForge ships: it is accurate, and it knows its range.
4. A network only where solves are slow and many: a learned start for flows
   whose shape varies, held against 1. Then plasticity and contact, not
   measured yet.
5. No model for any part whatever: nobody ships one, and nothing tried here
   tells the user when it is wrong.

## Sources

arXiv: 2010.03409 (MeshGraphNets), 2010.08895 (FNO), 1910.03193
(DeepONet), 2207.05209 (Geo-FNO), 2309.00583 (GINO), 2402.02366
(Transolver), 2502.02414 (Transolver++), 2602.04940 (Transolver-3),
2109.01050 and 2007.14527 (PINN failures), 2302.04107 (PINNs against
FEM), 2407.07218 (weak baselines), 2305.12871 (MMGP), 2505.02974
(PLAID), 2208.13273 (HINTS), 2412.07127 and 2511.21491 and 2510.27517
(learned preconditioners and solvers), 2510.15750 (I-beams),
2606.08287 (plates with holes), 2610.03363 (GMP), 2609.36806 (CANTO),
2502.09692 (AB-UPT), 2507.03087 (INR mechanics), 1612.01474 (deep ensembles), 2402.01960
(conformal prediction for operators), 2406.09047 (DeepJEB), 2612.12282
(guardrails, SimJEB and DeepJEB), 2312.11842 and 2611.01240 (learned starts
for flows), 2611.17152 (AeroZoo).

Makers' pages, read or searched 2026-12-26:
[SimAI's confidence score](https://ansyshelp.ansys.com/public/Views/Secured/SimAI/v000/en/SimAI_ug/SimAI_ug/C_UG_SAI_confidence_score.html),
[SimAI](https://www.ansys.com/products/simai),
[PhysicsAI's similarity score](https://help.altair.com/hwdesktop/hwx/topics/reference/extensions/physicsai_confidence_score_r.htm),
[PhysicsAI's questions and answers](https://community.altair.com/discussion/33338/13-frequently-asked-questions-about-altair-physicsai),
[SimScale's pump model](https://www.businesswire.com/news/home/20250318043077/en).

Repositories: github.com/NVIDIA/physicsnemo, lululxvi/deepxde,
neuraloperator/neuraloperator, pyg-team/pytorch_geometric,
meyer-nils/torch-fem, microsoft/onnxruntime, thuml/Transolver,
PLAID-lib/plaid, google-deepmind/deepmind-research (meshgraphnets);
huggingface.co/PLAID-datasets; dspace.mit.edu/handle/1721.1/140435
(SimJEB).
