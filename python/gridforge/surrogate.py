# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A small model trained on a parameter study's cases, which GridForge asks
in place of a solve (Run, Predict; gf-study predict):

    python3 -m gridforge.surrogate SWEEP -o MODEL

SWEEP is the folder gf-study sweep (or the window's Parameter Study) made,
MODEL a new folder. Forces, pressures, stiffnesses and the like may vary,
and so may the part's dimensions: one case's mesh is then laid over all the
others (gridforge.morph). The last time point of the last solve is what is
learnt: a part's displacement and stress; or a flow's velocity and pressure,
and the numbers the study gave of it (its pressure drop, the forces on its
walls), each learnt for itself.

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

from gridforge.toolkit import Refused, Results, lacking

LEAST = 10  # solved cases: 8 to learn from and 2 held out


def _packages():
    try:
        import numpy
        import sklearn.gaussian_process as gaussian
    except ImportError as e:
        raise Refused(f"training a model: {lacking(e.name, 'numpy', 'scikit-learn', 'vtk')}") from e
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


# What is learnt of a part, and of a flow: the model's name for each field, how
# many components, and what the solvers' results call it (CalculiX, OpenFOAM).
PART = {"DISP": (3, ("DISP", "displacement")), "STRESS": (6, ("STRESS", "stress"))}
FLOW = {"velocity": (3, ("velocity",)), "pressure": (1, ("pressure",))}


class Cases:
    """A sweep's solved cases: `x`, a row a case of its varied values;
    `fields`, {"DISP": cases by nodes by 3, "STRESS": cases by nodes by 6} or
    a flow's; `numbers`, {"pressure drop": (unit, a value a case)}."""

    def __init__(self, folder, line=print):
        numpy, _ = _packages()
        self.record = _json(folder, "sweep.json")
        self.where = {p["name"]: p for p in self.record["plan"]["parameters"]}
        self.inputs = self.record.get("inputs")
        if not self.inputs or {i["name"] for i in self.inputs} != self.where.keys():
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
        # Every fifth is held out: never shown to the model.
        self.held = numpy.arange(len(solved)) % 5 == 4
        self.fields = None
        self.solvers = set()
        self.moves = None  # with a dimension: how each input moves the nodes
        self.scripts = {}  # and what draws the part
        if any("constant" in p for p in self.where.values()):
            self._one_mesh(folder, solved, mesh, line)
        peaks = []
        for k, c in enumerate(solved):
            case = os.path.join(folder, c["folder"])
            run = _last_run(case, solve["id"])
            results = Results(os.path.join(run, "results", "results.vtkhdf"), _json(run, "results", "results.json"))
            self.units = results.units  # one study's cases: all the same
            self.solvers.add(results.report.get("solver", "a solver not named"))
            if self.moves is not None:
                there = self._mesh_of(case, mesh)
                if not _same_nodes(there.points, results.mesh.points):
                    raise Refused(f"{case}: the results are not on the mesh's own nodes, in its order")
            elif not hasattr(self, "points"):
                self.points, self.cells = results.mesh.points, results.mesh.cells
                self.mesh = os.path.join(_last_run(case, mesh), "mesh.vtu")
                self._as_the_mesh_file(case)
            elif not self._same(results.mesh):
                raise Refused(f"case {c['case']}'s mesh is not the first case's: this trains only on cases that share one")
            last = results[-1]
            if any(results.names):
                raise Refused(f'the results are "{last.name}" and the like, not a load\'s: a model of them is not made here')
            if self.fields is None:
                self.flow = "velocity" in last.fields
                kind = FLOW if self.flow else PART
                self.fields = {name: [] for name in kind}
            found = []
            for name, (columns, called) in kind.items():
                f = next((last.fields[n] for n in called if n in last.fields), None)
                if f is None or f.size != len(results.mesh.points) * columns:
                    raise Refused(f"case {c['case']} has no {called[-1]} at its nodes: a model is of a part's displacement "
                                  "and stress, or of a flow's velocity and pressure")
                if not numpy.isfinite(f).all():
                    raise Refused(f"case {c['case']}: its {called[-1]} has values that are no numbers")
                found.append(f.reshape(-1, columns))
            peaks.append(0 if self.flow else von_mises(found[1].astype(float)).max())
            if self.moves is not None:
                from gridforge.morph import carried
                found = carried(there, found, self.at(self.x[k]))
            for name, f in zip(self.fields, found):
                self.fields[name].append(f.astype(numpy.float32))
        self.fields = {name: numpy.array(f) for name, f in self.fields.items()}
        self.peaks = numpy.array(peaks)  # each solve's own, on its own mesh
        gave = [c.get("results", {}) for c in solved]
        self.numbers = {n: (v["unit"], numpy.array([g[n]["value"] for g in gave], dtype=float))
                        for n, v in gave[0].items() if all(n in g for g in gave)}
        self.low, self.high = self.x.min(0), self.x.max(0)
        still = [n for n, a, b in zip(self.names, self.low, self.high) if not a < b]
        if still:
            raise Refused(f"{', '.join(still)}: the same in every solved case, so nothing can be learnt of it")
        # To a thousandth of the range, outward: numbers to be read by people.
        step = 10.0 ** numpy.floor(numpy.log10(self.high - self.low) - 3)
        self.low, self.high = (numpy.array([float(f"{v:.12g}") for v in f(x / step) * step])
                               for f, x in ((numpy.floor, self.low), (numpy.ceil, self.high)))
        line(f"{len(solved)} solved cases of {len(self.record['cases'])}, {len(self.points)} nodes each")

    def _mesh_of(self, case, step):
        from gridforge.morph import PartMesh

        return PartMesh(os.path.join(_last_run(case, step), "mesh.vtu"))

    def _one_mesh(self, folder, solved, step, line):
        """The mesh of the case nearest the middle, laid over every other; and
        how far each input moves each of its nodes, a straight line, found
        from the cases trained on alone."""
        numpy, _ = _packages()
        from gridforge.morph import Morph

        low, wide = self.x.min(0), numpy.ptp(self.x, axis=0)
        middle = abs((self.x - low) / numpy.where(wide > 0, wide, 1) - 0.5).max(1)
        first = int(numpy.where(self.held, numpy.inf, middle).argmin())
        case = os.path.join(folder, solved[first]["folder"])
        self.mesh = os.path.join(_last_run(case, step), "mesh.vtu")
        reference = self._mesh_of(case, step)
        morph = Morph(reference)
        line(f"laying case {solved[first]['case']}'s mesh over the other {len(solved) - 1}...")
        laid = []
        for c in solved:
            try:
                laid.append(morph.onto(self._mesh_of(os.path.join(folder, c["folder"]), step)))
            except Refused as e:
                raise Refused(f"case {c['case']}: {e}") from e
        laid = numpy.array(laid)
        moving = [k for k, n in enumerate(self.names) if "constant" in self.where[n]]
        by = numpy.column_stack([numpy.ones(len(self.x)), self.x[:, moving]])
        flat, train = laid.reshape(len(laid), -1), ~self.held
        fit, _, rank, _ = numpy.linalg.lstsq(by[train], flat[train], rcond=None)
        if rank < by.shape[1]:
            raise Refused("the dimensions change together in these cases: which moves what cannot be told")
        self.points = fit[0].reshape(-1, 3)
        self.moves = [numpy.zeros_like(self.points) for _ in self.names]
        for k, f in zip(moving, fit[1:]):
            self.moves[k] = f.reshape(-1, 3)
        away = numpy.linalg.norm((by @ fit - flat).reshape(laid.shape), axis=2)[:, morph.outside]
        worst = numpy.unravel_index((away / morph.sizes).argmax(), away.shape)
        line(f"  its nodes follow the dimensions within {away.max():.2g} mm")
        if away[worst] > 0.1 * morph.sizes[worst[1]]:
            raise Refused(f"the part's surface does not move evenly with its dimensions: in case {solved[worst[0]]['case']} "
                          f"it is {away[worst]:.2g} mm from where a straight line puts it, with sides of "
                          f"{morph.sizes[worst[1]]:.2g} mm there. An angle does that: vary it over less, or not at all")
        for c, x in zip(solved, self.x):
            if wrong := morph.upside_down(self.at(x)):
                raise Refused(f"case {c['case']}: {wrong} elements are turned inside out by laying one mesh over all: "
                              "the dimensions vary by too much for one model")
        for p in self.where.values():
            if "script" in p:
                kept = os.path.join(case, "geometry", os.path.basename(p["script"]))
                if not os.path.isfile(kept):
                    raise Refused(f"{kept} is not there: what drew the part")
                self.scripts[os.path.basename(p["script"])] = kept

    def at(self, x):
        """The mesh's nodes at these values."""
        return self.points + sum(v * m for v, m in zip(x, self.moves))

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
        if not _same_nodes(vtk_to_numpy(r.GetOutput().GetPoints().GetData()), self.points):
            raise Refused(f"{case}: the results are not on the mesh's own nodes, in its order")

    def unit(self, x):
        """The varied values with each range as 0 to 1."""
        return (x - self.low) / (self.high - self.low)


def _same_nodes(a, b):
    numpy, _ = _packages()
    return a.shape == b.shape and abs(a - b).max() <= 1e-5 * numpy.ptp(b, axis=0).max()


class Field:
    """One field: its mean, its main shapes, and a Gaussian process for each."""

    def __init__(self, q, y, keep):
        numpy, gaussian = _packages()
        from threadpoolctl import threadpool_limits  # scikit-learn's own need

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
        # On one thread: these matrices are small, and 24 threads took 25 s
        # and 17 times the work for what one does in 19 (2026-12-24).
        with threadpool_limits(1):
            self._fit(q, much, top, k)

    def _fit(self, q, much, top, k):
        _, gaussian = _packages()
        from sklearn.exceptions import ConvergenceWarning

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


def _error(name, solved, predicted):
    """A field's error over the whole model, a fraction a case; a stress's as
    its von Mises stress."""
    numpy, _ = _packages()
    a, b = solved.astype(float), predicted
    if name == "STRESS":
        a, b = von_mises(a), von_mises(b)
    a, b = a.reshape(len(a), -1), b.reshape(len(b), -1)
    return numpy.linalg.norm(b - a, axis=1) / numpy.linalg.norm(a, axis=1)


def _off(solved, predicted, largest):
    """A number's error, a fraction of itself a case; of one all but nothing
    beside the others (a lift near none), of a hundredth of the largest."""
    numpy, _ = _packages()
    return (predicted - solved) / numpy.maximum(abs(solved), 0.01 * largest)


def train(sweep, model, called=None, line=print):
    """Trains on the sweep in one folder and writes the model to another;
    returns what model.json says of its measured error."""
    numpy, _ = _packages()
    if os.path.exists(model) and (not os.path.isdir(model) or os.listdir(model)):
        raise Refused(f"{model} is there already and holds something: name a new folder")
    cases = Cases(sweep, line)
    q, held = cases.unit(cases.x), cases.held
    words = {"DISP": "displacement", "STRESS": "von Mises stress"}
    for name, f in cases.fields.items():
        if not (von_mises(f) if name == "STRESS" else abs(f.reshape(len(f), -1))).max(1).min() > 0:
            raise Refused(f"a case has no {words.get(name, name)} at all: nothing to learn")
    tq = q[~held]
    # How many shapes: each fifth of the training cases predicted from the
    # rest of them; the fewest within 2 % of the best.
    fold, most = numpy.arange(len(tq)) % 5, len(tq) * 4 // 5 - 1
    learnt, scatter, said = {}, 0.0, {"cases": int(held.sum())}
    for name, f in cases.fields.items():
        t, score, spread = f[~held], {}, {}
        for n in (n for n in (1, 2, 3, 4, 6, 8) if n <= most):
            tried = [(fold == k, Field(tq[fold != k], t[fold != k], n)(tq[fold == k])[0]) for k in range(5)]
            score[n] = numpy.concatenate([_error(name, t[b], y) for b, y in tried]).mean()
            if name == "STRESS":
                tops = numpy.concatenate([von_mises(y).max(1) / cases.peaks[~held][b] - 1 for b, y in tried])
                spread[n] = float(numpy.sqrt((tops ** 2).mean()))
        n = min(n for n in score if score[n] <= 1.02 * min(score.values()))
        line(f"  {words.get(name, name)}: {n} shapes, {100 * score[n]:.3g} % off among the training cases")
        learnt[name] = Field(tq, t, n)
        got = learnt[name](q[held])[0]
        if name == "STRESS":
            scatter, top = spread[n], von_mises(got).max(1) / cases.peaks[held] - 1
            said |= {"peak von Mises, mean %": 100 * abs(top).mean(), "peak von Mises, worst %": 100 * abs(top).max()}
        key = {"DISP": "displacement", "STRESS": "von Mises"}.get(name, name)
        said[f"{key}, mean %"] = 100 * _error(name, f[held], got).mean()
    numbers = {}
    if cases.flow:
        for name, (unit, y) in sorted(cases.numbers.items(), key=lambda n: n[0] != "pressure drop"):
            if not numpy.ptp(y[~held]) > 0:
                continue  # the same in every case: nothing of it is learnt
            numbers[name] = unit, Field(tq, y[~held, None], 1)
            off = _off(y[held], numbers[name][1](q[held])[0][:, 0], abs(y).max())
            said |= {f"{name}, mean %": 100 * abs(off).mean(), f"{name}, worst %": 100 * abs(off).max()}
    # What the model is judged by, wherever its error is said.
    judged = "peak von Mises" if not cases.flow else next((n for n in ("pressure drop", *numbers) if n in numbers), "velocity")
    line(f"trained on {(~held).sum()} cases; on the {held.sum()} held out: "
         + ", ".join(f"{k.removesuffix(', mean %')} {v:.3g} %"
                     + (f" (worst {said[w]:.3g})" if (w := k.replace("mean", "worst")) in said else "")
                     for k, v in said.items() if k.endswith("mean %")) + " off")
    _write(cases, model, name=called or os.path.basename(cases.record["study"]), q=tq, fields=learnt, numbers=numbers,
           scatter=scatter, held_out=said, judged=judged)
    return said


def _process(g, scale):
    numpy, _ = _packages()
    amount, noise = g.kernel_.k1, g.kernel_.k2
    return {"variance": float(amount.k1.constant_value),
            "lengths": [float(v) for v in numpy.atleast_1d(amount.k2.length_scale)],
            "noise": float(noise.noise_level), "scale": float(scale), "targets": g.y_train_.tolist()}


def _where(p, given):
    """What an input is in the study; a dimension's script is kept beside
    the model, so that Solve This One can draw the part."""
    if "constant" in p:
        return {"geometry": p["geometry"], "script": os.path.basename(p["script"]), "constant": p["constant"]}
    # The study typed none, its material card has it: told, so that the model
    # is known to be of that study.
    return {"item": p["item"], "field": p["field"], **({"from card": True} if given.get("from card") else {})}


def _write(cases, folder, name, q, fields, numbers, scatter, held_out, judged):
    """As GridForge reads it (src/core/ReducedModel.h)."""
    numpy, _ = _packages()
    arrays = [cases.points] + (cases.moves or [numpy.zeros_like(cases.points)] * len(cases.names))
    units = {"DISP": "largest displacement", "STRESS": "largest von Mises stress", "pressure": "pressure drop"}
    listed = []
    for called, f in fields.items():
        arrays += [f.mean, *f.shapes]
        one = {"name": called, "components": f.shape[1], "constant": 1, "powers": {},
               "processes": [_process(g, scale) for g, scale in zip(f.processes, f.scale)]}
        if units.get(called) in cases.numbers:
            one["unit"] = cases.numbers[units[called]][0]
        listed.append(one)
    learnt = [{"name": called, "unit": unit, "mean": float(f.mean[0]),
               "process": _process(f.processes[0], f.scale[0] * f.shapes[0, 0])} for called, (unit, f) in numbers.items()]
    parameters = [{"name": i["name"], "unit": i["unit"], "range": [float(a), float(b)], 
                   "usual": i["value"] if i["value"] is not None else float((a + b) / 2),
                   "study": _where(cases.where[i["name"]], i)}
                  for i, a, b in zip(cases.inputs, cases.low, cases.high)]
    os.makedirs(folder, exist_ok=True)
    shutil.copyfile(cases.mesh, os.path.join(folder, "mesh.vtu"))
    for script, kept in cases.scripts.items():
        shutil.copyfile(kept, os.path.join(folder, script))
    with open(os.path.join(folder, "arrays.bin"), "wb") as f:
        for a in arrays:
            f.write(numpy.asarray(a, dtype="<f4").tobytes())
    # Last, so that a folder with a model.json is a whole model.
    with open(os.path.join(folder, "model.json"), "w", encoding="utf-8") as f:
        json.dump({"format": "gridforge-reduced-model", "version": "1.0", "name": name,
                   "parameters": parameters, "factors": [], "units": cases.units,
                   "fixed": "everything of the study but these values",
                   "trained on": f"{len(q)} solves by {', '.join(sorted(cases.solvers))}, of a parameter study made by "
                                 f"{cases.record['made by']}",
                   "study fingerprint": cases.record["fingerprint"],
                   "measured error": {"held out": held_out}, "peak scatter": scatter,
                   "cases": q.tolist(), "fields": listed,
                   "numbers": learnt, "judged by": judged}, f, indent=1)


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
