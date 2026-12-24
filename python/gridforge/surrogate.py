# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A small model trained on a parameter study's cases, which GridForge asks
in place of a solve (Run, Predict; gf-study predict):

    python3 -m gridforge.surrogate SWEEP -o MODEL

SWEEP is the folder gf-study sweep (or the window's Parameter Study) made,
MODEL a new folder. Every case must have the same mesh: forces, pressures,
stiffnesses and the like may vary, not the part's dimensions. The last time
point of the last solve is what is learnt: its displacement and stress.

The model: the main shapes of each field over the cases (POD), and for each
shape a Gaussian process from the varied values to how much of it there is,
which also says how sure it is. Every fifth case is held out: never shown to
the model, and what its error is measured on. How many shapes is chosen on
the other cases alone. On the processor; about a minute for fifty cases.

Needs numpy, VTK and scikit-learn.
"""
import argparse
import json
import os
import shutil
import sys
import warnings

from gridforge.toolkit import Refused, Results

LEAST = 10  # solved cases: 8 to learn from and 2 held out


def _packages():
    try:
        import numpy
        import sklearn.gaussian_process as gaussian
    except ImportError as e:
        raise Refused(f"training a model needs numpy and scikit-learn ({e}): python3 -m pip install numpy scikit-learn")
    return numpy, gaussian


def _json(*path):
    file = os.path.join(*path)
    try:
        with open(file, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError) as e:
        raise Refused(f"{file} cannot be read: {e}")


def _last_run(case, step):
    """The folder of a step's last run that was finished and repeated."""
    runs = os.path.join(case, "steps", step, "runs")
    for n in sorted((int(d) for d in os.listdir(runs) if d.isdigit()) if os.path.isdir(runs) else [], reverse=True):
        record = os.path.join(runs, str(n), "run.json")
        if os.path.isfile(record) and _json(record).get("repeated", {}).get("same", True):
            return os.path.join(runs, str(n))
    raise Refused(f"{case}: the step {step} has no finished run")


def von_mises(s):
    """Of stresses xx yy zz xy yz zx, along the last axis."""
    numpy, _ = _packages()
    d = (s[..., 0] - s[..., 1]) ** 2 + (s[..., 1] - s[..., 2]) ** 2 + (s[..., 2] - s[..., 0]) ** 2
    return numpy.sqrt(d / 2 + 3 * (s[..., 3:6] ** 2).sum(-1))


class Cases:
    """A sweep's solved cases: `x`, a row a case of its varied values, and
    `fields`, {"DISP": cases by nodes by 3, "STRESS": cases by nodes by 6}."""

    def __init__(self, folder, line=print):
        numpy, _ = _packages()
        self.record = _json(folder, "sweep.json")
        self.where = {p["name"]: p for p in self.record["plan"]["parameters"]}
        dimensions = [n for n, p in self.where.items() if "constant" in p]
        if dimensions:
            raise Refused(f"{', '.join(dimensions)}: a dimension of the part, which moves the mesh from case to case; "
                          "this trains only on cases that share one (examples/plate-hole-model shows how a part's "
                          "dimensions are done)")
        self.inputs = self.record.get("inputs")
        if not self.inputs:
            raise Refused(f"{folder}/sweep.json does not say what the study's own values are, as an older GridForge "
                          "left it: run the parameter study again (its cases are kept)")
        self.names = [i["name"] for i in self.inputs]
        solved = [c for c in self.record["cases"] if c["state"] == "solved"]
        if len(solved) < LEAST:
            raise Refused(f"{len(solved)} solved cases; a model needs {LEAST} at least")
        steps = _json(folder, solved[0]["folder"], "study.json")["steps"]
        solve = [s for s in steps if s["kind"] == "solve"][-1]
        mesh = solve["inputs"]["mesh"].split(".")[0]
        self.x = numpy.array([[c["parameters"][n] for n in self.names] for c in solved], dtype=float)
        self.fields = {"DISP": [], "STRESS": []}
        self.solvers = set()
        for c in solved:
            case = os.path.join(folder, c["folder"])
            run = _last_run(case, solve["id"])
            results = Results(os.path.join(run, "results", "results.vtkhdf"), _json(run, "results", "results.json"))
            self.solvers.add(results.report.get("solver", "a solver not named"))
            if not hasattr(self, "points"):
                self.points, self.cells = results.mesh.points, results.mesh.cells
                self.mesh = os.path.join(_last_run(case, mesh), "mesh.vtu")
                self._as_the_mesh_file(case)
            elif not self._same(results.mesh):
                raise Refused(f"case {c['case']}'s mesh is not the first case's: this trains only on cases that share one")
            last = results[-1]
            if any(results.names):
                raise Refused(f'the results are "{last.name}" and the like, not a load\'s: a model of them is not made here')
            for name, columns in (("DISP", 3), ("STRESS", 6)):
                if name not in last.fields or last.fields[name].shape != (len(self.points), columns):
                    raise Refused(f"case {c['case']} has no {name} at its nodes: a model is of a part's displacement and stress")
                if not numpy.isfinite(last.fields[name]).all():
                    raise Refused(f"case {c['case']}: its {name} has values that are no numbers")
                self.fields[name].append(last.fields[name].astype(numpy.float32))
        self.fields = {name: numpy.array(f) for name, f in self.fields.items()}
        self.low, self.high = self.x.min(0), self.x.max(0)
        still = [n for n, a, b in zip(self.names, self.low, self.high) if not a < b]
        if still:
            raise Refused(f"{', '.join(still)}: the same in every solved case, so nothing can be learnt of it")
        # To a thousandth of the range, outward: numbers to be read by people.
        step = 10.0 ** numpy.floor(numpy.log10(self.high - self.low) - 3)
        self.low, self.high = (numpy.array([float(f"{v:.12g}") for v in f(x / step) * step])
                               for f, x in ((numpy.floor, self.low), (numpy.ceil, self.high)))
        line(f"{len(solved)} solved cases of {len(self.record['cases'])}, {len(self.points)} nodes each")

    def _same(self, mesh):
        numpy, _ = _packages()
        return (mesh.points.shape == self.points.shape and numpy.array_equal(mesh.points, self.points)
                and mesh.cells.keys() == self.cells.keys()
                and all(numpy.array_equal(mesh.cells[k][1], self.cells[k][1]) for k in self.cells))

    def _as_the_mesh_file(self, case):
        """The model is on the mesh file's nodes, so they must be the results'."""
        numpy, _ = _packages()
        import vtk
        from vtk.util.numpy_support import vtk_to_numpy

        r = vtk.vtkXMLUnstructuredGridReader()
        r.SetFileName(self.mesh)
        r.Update()
        there = vtk_to_numpy(r.GetOutput().GetPoints().GetData())
        size = numpy.ptp(self.points, axis=0).max()
        if there.shape != self.points.shape or abs(there - self.points).max() > 1e-5 * size:
            raise Refused(f"{case}: the results are not on the mesh's own nodes, in its order")

    def unit(self, x):
        """The varied values with each range as 0 to 1."""
        return (x - self.low) / (self.high - self.low)


class Field:
    """One field: its mean, its main shapes, and a Gaussian process for each."""

    def __init__(self, q, y, keep):
        numpy, gaussian = _packages()
        from sklearn.exceptions import ConvergenceWarning

        k = gaussian.kernels
        flat = y.reshape(len(y), -1).astype(float)
        self.shape, self.mean = y.shape[1:], flat.mean(0)
        away = flat - self.mean
        # From the cases' products with each other: far fewer than nodes.
        w, v = numpy.linalg.eigh(away @ away.T)
        top = [i for i in numpy.argsort(w)[::-1][:keep] if w[i] > 1e-14 * w.max()]
        self.shapes = (v[:, top] / numpy.sqrt(w[top])).T @ away
        much = away @ self.shapes.T
        self.scale = much.std(0)
        self.processes = []
        for i in range(len(top)):
            kernel = (k.ConstantKernel(1, (1e-3, 1e5)) * k.RBF([1.0] * q.shape[1], (0.05, 100))
                      + k.WhiteKernel(1e-4, (1e-10, 1)))
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", ConvergenceWarning)
                self.processes.append(gaussian.GaussianProcessRegressor(kernel, n_restarts_optimizer=1, random_state=0)
                                      .fit(q, much[:, i] / self.scale[i]))

    def __call__(self, q):
        """The field at q, and one standard deviation of each shape's share."""
        numpy, _ = _packages()
        if not self.processes:
            return numpy.broadcast_to(self.mean, (len(q), self.mean.size)).reshape(len(q), *self.shape), numpy.zeros((len(q), 0))
        m, d = (numpy.array(a).T * self.scale for a in zip(*(g.predict(q, return_std=True) for g in self.processes)))
        return (self.mean + m @ self.shapes).reshape(len(q), *self.shape), d


def _errors(u, s, pu, ps):
    """A row a case, as fractions: displacement and von Mises stress over the
    whole part, and the peak von Mises stress."""
    numpy, _ = _packages()
    a, b = von_mises(s.astype(float)), von_mises(ps)
    flat = lambda f: f.reshape(len(f), -1)  # noqa: E731
    over = lambda d, f: numpy.linalg.norm(flat(d), axis=1) / numpy.linalg.norm(flat(f), axis=1)  # noqa: E731
    return numpy.column_stack([over(pu - u, u), over(b - a, a), b.max(1) / a.max(1) - 1])


def train(sweep, model, name=None, line=print):
    """Trains on the sweep in one folder and writes the model to another;
    returns what model.json says of its measured error."""
    numpy, _ = _packages()
    if os.path.exists(model) and (not os.path.isdir(model) or os.listdir(model)):
        raise Refused(f"{model} is there already and holds something: name a new folder")
    cases = Cases(sweep, line)
    q, u, s = cases.unit(cases.x), cases.fields["DISP"], cases.fields["STRESS"]
    held = numpy.arange(len(q)) % 5 == 4
    if not (abs(u).max() > 0 and von_mises(s).max(1).min() > 0):
        raise Refused("a case has no stress or displacement at all: nothing to learn")
    tq, tu, ts = q[~held], u[~held], s[~held]
    # How many shapes: each fifth of the training cases predicted from the
    # rest of them; the fewest within 2 % of the best.
    fold, score, spread = numpy.arange(len(tq)) % 5, {}, {}
    for n in (1, 2, 3, 4, 6, 8):
        if n > len(tq) * 4 // 5 - 1:
            break
        e = []
        for f in range(5):
            a, b = fold != f, fold == f
            e.append(_errors(tu[b], ts[b], Field(tq[a], tu[a], n)(tq[b])[0], Field(tq[a], ts[a], n)(tq[b])[0]))
        e = numpy.concatenate(e)
        score[n], spread[n] = e[:, :2].mean(0), float(numpy.sqrt((e[:, 2] ** 2).mean()))
        line(f"  {n} shapes, among the training cases: displacement {100 * score[n][0]:.3g} %, "
             f"von Mises stress {100 * score[n][1]:.3g} %")
    nu, ns = (min(n for n in score if score[n][k] <= 1.02 * min(v[k] for v in score.values())) for k in (0, 1))
    fu, fs = Field(tq, tu, nu), Field(tq, ts, ns)
    e = _errors(u[held], s[held], fu(q[held])[0], fs(q[held])[0])
    said = {"cases": len(e),
            "peak von Mises, mean %": 100 * abs(e[:, 2]).mean(), "peak von Mises, worst %": 100 * abs(e[:, 2]).max(),
            "von Mises, mean %": 100 * e[:, 1].mean(), "displacement, mean %": 100 * e[:, 0].mean()}
    line(f"trained on {(~held).sum()} cases: {len(fu.shapes)} shapes of displacement, {len(fs.shapes)} of stress")
    line(f"on the {len(e)} held out: displacement {said['displacement, mean %']:.3g} %, von Mises stress "
         f"{said['von Mises, mean %']:.3g} %, its peak {said['peak von Mises, mean %']:.3g} % "
         f"(worst {said['peak von Mises, worst %']:.3g})")
    _write(cases, model, name or os.path.basename(cases.record["study"]), tq, (("DISP", fu), ("STRESS", fs)), spread[ns], said)
    return said


def _write(cases, folder, name, q, fields, scatter, held_out):
    """As GridForge reads it (src/core/ReducedModel.h)."""
    numpy, _ = _packages()
    arrays = [cases.points] + [numpy.zeros_like(cases.points)] * len(cases.names)  # nothing moves
    listed = []
    for called, f in fields:
        arrays += [f.mean, *f.shapes]
        processes = []
        for g, scale in zip(f.processes, f.scale):
            amount, noise = g.kernel_.k1, g.kernel_.k2
            processes.append({"variance": float(amount.k1.constant_value),
                              "lengths": [float(v) for v in numpy.atleast_1d(amount.k2.length_scale)],
                              "noise": float(noise.noise_level), "scale": float(scale), "targets": g.y_train_.tolist()})
        listed.append({"name": called, "components": f.shape[1], "constant": 1, "powers": {}, "processes": processes})
    parameters = [{"name": i["name"], "unit": i["unit"], "range": [float(a), float(b)], "usual": i["value"],
                   "study": {k: cases.where[i["name"]][k] for k in ("item", "field")}}
                  for i, a, b in zip(cases.inputs, cases.low, cases.high)]
    os.makedirs(folder, exist_ok=True)
    shutil.copyfile(cases.mesh, os.path.join(folder, "mesh.vtu"))
    with open(os.path.join(folder, "arrays.bin"), "wb") as f:
        for a in arrays:
            f.write(numpy.asarray(a, dtype="<f4").tobytes())
    # Last, so that a folder with a model.json is a whole model.
    with open(os.path.join(folder, "model.json"), "w", encoding="utf-8") as f:
        json.dump({"format": "gridforge-reduced-model", "version": "1.0", "name": name,
                   "parameters": parameters, "factors": [],
                   "fixed": "everything of the study but these values",
                   "trained on": f"{len(q)} solves by {', '.join(sorted(cases.solvers))}, of a parameter study made by "
                                 f"{cases.record['made by']}",
                   "study fingerprint": cases.record["fingerprint"],
                   "measured error": {"held out": held_out}, "peak scatter": scatter,
                   "cases": q.tolist(), "fields": listed}, f, indent=1)


def main(arguments=None):
    ap = argparse.ArgumentParser(prog="python3 -m gridforge.surrogate", description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("sweep", metavar="SWEEP")
    ap.add_argument("-o", metavar="MODEL", required=True)
    ap.add_argument("--name", help="what the model is called (else the study's folder)")
    a = ap.parse_args(arguments)
    try:
        train(a.sweep, a.o, a.name, line=lambda text: print(text, flush=True))
    except Refused as e:
        print(f"gridforge.surrogate: {e}", file=sys.stderr)
        return 2
    print(f"wrote {a.o}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
