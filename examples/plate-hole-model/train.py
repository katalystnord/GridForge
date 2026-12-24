#!/usr/bin/env python3
"""A small model of the plate with a hole, trained on CalculiX's solves.

    train.py REFERENCE TRAIN OUTSIDE -o DIR

REFERENCE: the study's own mesh.vtu (r = 2.5, t = 5), the mesh every plate is
brought onto (fields.py). TRAIN and OUTSIDE: the folders gf-study
sweep made of train.json and outside.json. Every fifth training case is held
out: never shown to the model, and what its error is measured on.

The model: the stress over the plate's mean stress away from the hole,
sigma = force / (width x thickness), and the displacement over sigma / E.
Linear elasticity makes these the same for every force and modulus, exactly,
and a plate's thickness then changes them only a little. Their main shapes over the training cases (POD);
and for each shape a Gaussian process from r and t to how much of it there
is, which also says how sure it is. After MMGP (Casenave et al., NeurIPS
2023), with the shapes of the part known here instead of learnt.
"""
import argparse
import json
import multiprocessing
import os
import shutil
import warnings

import numpy as np
from sklearn.exceptions import ConvergenceWarning
from sklearn.gaussian_process import GaussianProcessRegressor
from sklearn.gaussian_process.kernels import RBF, ConstantKernel, WhiteKernel

import fields as F

BOX = np.array([1.5, 3.0]), np.array([3.5, 8.0])  # train.json's ranges of r and t


def one_case(work):
    path, y, kept = work
    if not os.path.exists(kept):
        with open(path, "rb") as f:  # in one go: the reader hops about, which a hard disk is slow at
            while f.read(1 << 24):
                pass
        (u, s), hair = F.at(F.model_block(path), y, ["DISP", "STRESS"])
        np.savez(kept + ".part.npz", u=u, s=s, hair=hair)
        os.replace(kept + ".part.npz", kept)
    z = np.load(kept)
    return z["u"], z["s"], float(z["hair"])


def gather(folder, x, cache):
    """r, t, the fields at the reference's points, and the solver's own peak."""
    a, b, c = F.moves(x)
    os.makedirs(cache, exist_ok=True)
    cases = F.solved(folder)
    work = [(path, a + r * b + t * c, os.path.join(cache, f"{k:04d}.npz")) for k, (r, t, path, _) in enumerate(cases)]
    with multiprocessing.Pool(3) as pool:
        fields = pool.map(one_case, work, chunksize=1)
    print(f"{folder}: {len(cases)} cases; points at most {max(f[2] for f in fields):.2g} mm outside a case's own elements",
          flush=True)
    p = np.array([(r, t) for r, t, _, _ in cases])
    sigma = F.FORCE / (F.W * p[:, 1] / 2)  # on the quarter model's own end
    return (p, np.array([f[0] for f in fields]) * F.E / sigma[:, None, None],
            np.array([f[1] for f in fields]) / sigma[:, None, None], np.array([top for *_, top in cases]) / sigma)


class Field:
    """One field: its mean, its shapes, and a Gaussian process for each."""

    def __init__(self, q, y, keep):
        flat = y.reshape(len(y), -1)
        self.shape = y.shape[1:]
        self.mean = flat.mean(0)
        # The shapes, from the cases' products with each other: far fewer
        # cases than points, so far quicker than from the fields themselves.
        n, d = keep, flat - self.mean
        w, v = np.linalg.eigh(d @ d.T)
        top = np.argsort(w)[::-1][:n]
        self.modes = (v[:, top] / np.sqrt(w[top])).T @ d
        c = (flat - self.mean) @ self.modes.T
        self.scale = c.std(0)
        self.gp = []
        for k in range(n):
            kernel = ConstantKernel(1, (1e-3, 1e4)) * RBF([1, 1], (0.05, 50)) + WhiteKernel(1e-4, (1e-10, 1))
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", ConvergenceWarning)
                self.gp.append(GaussianProcessRegressor(kernel, n_restarts_optimizer=1, random_state=0)
                               .fit(q, c[:, k] / self.scale[k]))

    def coefficients(self, q):
        m, d = zip(*(g.predict(q, return_std=True) for g in self.gp))
        return np.array(m).T * self.scale, np.array(d).T * self.scale

    def __call__(self, q):
        c, d = self.coefficients(q)
        return (self.mean + c @ self.modes).reshape(len(q), *self.shape), d


def errors(name, field_u, field_s, q, u, s, peak, scatter=0.0):
    pu, _ = field_u(q)
    ps, ds = field_s(q)
    rows = []
    for i in range(len(q)):
        vm, wm = F.von_mises(s[i]), F.von_mises(ps[i])
        k = int(np.argmax(wm))
        # How the peak moves with each shape, so how sure the peak is.
        h = 1e-6
        modes = field_s.modes.reshape(len(field_s.modes), *field_s.shape)[:, k]
        slope = np.array([(F.von_mises((ps[i][k] + h * m)[None])[0] - wm[k]) / h for m in modes])
        rows.append((np.linalg.norm(pu[i] - u[i]) / np.linalg.norm(u[i]), np.linalg.norm(wm - vm) / np.linalg.norm(vm),
                     wm[k] / peak[i] - 1, np.hypot(np.sqrt(np.sum((slope * ds[i]) ** 2)) / peak[i], scatter)))
    rows = np.array(rows)
    if name:
        print(f"{name} ({len(rows)}): displacement {100*rows[:,0].mean():.3f} % (worst {100*rows[:,0].max():.3f}); "
              f"von Mises {100*rows[:,1].mean():.3f} % (worst {100*rows[:,1].max():.3f}); "
              f"PEAK von Mises {100*np.abs(rows[:,2]).mean():.3f} % (worst {100*rows[np.abs(rows[:,2]).argmax(),2]:+.3f})")
    return rows


def export(folder, reference, x, q, fields, scatter, held, outside, train):
    """The model as GridForge runs it without Python (core/ReducedModel)."""
    os.makedirs(folder, exist_ok=True)
    shutil.copy(reference, os.path.join(folder, "mesh.vtu"))
    arrays = list(F.moves(x))  # the constant, then r's and t's
    out = []
    for f, name, powers in fields:
        processes = []
        for k, g in enumerate(f.gp):
            amount, noise = g.kernel_.k1, g.kernel_.k2
            processes.append({"variance": amount.k1.constant_value, "lengths": list(map(float, amount.k2.length_scale)),
                              "noise": noise.noise_level, "scale": float(f.scale[k]), "targets": g.y_train_.tolist()})
        # Over sigma = force / (10 mm x t / 2), the quarter model's end.
        out.append({"name": name, "components": f.shape[1], "constant": 2 / F.W, "powers": powers, "processes": processes})
        arrays += [f.mean, *f.modes]
    with open(os.path.join(folder, "arrays.bin"), "wb") as b:
        for y in arrays:
            b.write(np.asarray(y, dtype="<f4").tobytes())

    def said(rows):
        return {"cases": len(rows), "peak von Mises, mean %": 100 * np.abs(rows[:, 2]).mean(),
                "peak von Mises, worst %": 100 * np.abs(rows[:, 2]).max(),
                "von Mises, mean %": 100 * rows[:, 1].mean(), "displacement, mean %": 100 * rows[:, 0].mean()}

    # What each input is in the study, as the plan names it, and which study.
    sweep = json.load(open(os.path.join(train, "sweep.json")))
    here = os.path.dirname(os.path.abspath(__file__))
    where = {p["name"]: {k: p[k] for k in ("geometry", "script", "constant")} for p in sweep["plan"]["parameters"]}
    for w in where.values():
        shutil.copy(os.path.join(here, w["script"]), folder)
    where["force"] = {"item": "load:0:0", "field": "y"}
    where["Young's modulus"] = {"item": "material:Steel", "field": "YoungsModulus"}

    (r0, t0), (r1, t1) = BOX
    json.dump({"format": "gridforge-reduced-model", "version": "1.0", "name": "plate with a hole",
               "parameters": [{"name": "radius", "unit": "mm", "range": [r0, r1], "usual": F.R0, "study": where["radius"]},
                              {"name": "thickness", "unit": "mm", "range": [t0, t1], "usual": F.T0, "study": where["thickness"]}],
               "factors": [{"name": "force", "unit": "N", "usual": F.FORCE, "study": where["force"]},
                           {"name": "Young's modulus", "unit": "MPa", "usual": F.E, "study": where["Young's modulus"]}],
               "fixed": "a quarter of a plate 20 mm wide and 100 mm long, half its thickness; the force on the quarter; "
                        "linear elastic, Poisson's ratio 0.3",
               "trained on": f"{len(q)} CalculiX 2.23 solves made by GridForge (examples/plate-hole-model/train.json)",
               "study fingerprint": sweep["fingerprint"],
               "measured error": {"held out": said(held), "outside the range": said(outside)},
               "peak scatter": scatter, "cases": q.tolist(), "fields": out},
              open(os.path.join(folder, "model.json"), "w"), indent=1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("reference"), ap.add_argument("train"), ap.add_argument("outside"), ap.add_argument("-o", required=True)
    ap.add_argument("--check", help="a file for a few of its predictions, for the test of GridForge's own")
    a = ap.parse_args()
    os.makedirs(a.o, exist_ok=True)
    x = F.mesh_points(a.reference)
    p, u, s, peak = gather(a.train, x, os.path.join(a.o, "train"))
    po, uo, so, peako = gather(a.outside, x, os.path.join(a.o, "outside"))
    lo, hi = BOX
    def unit(v):  # the box as 0 to 1
        return (v - lo) / (hi - lo)

    held = np.arange(len(p)) % 5 == 4
    q, tu, ts, tp = unit(p[~held]), u[~held], s[~held], peak[~held]
    # How many shapes: tried on the training cases alone, each fifth of them
    # predicted from the rest. The fewest within 2 % of the best.
    fold, score, spread = np.arange(len(q)) % 5, {}, {}
    for n in (1, 2, 3, 4, 6, 8):
        e = [errors("", Field(q[fold != f], tu[fold != f], n), Field(q[fold != f], ts[fold != f], n),
                    q[fold == f], tu[fold == f], ts[fold == f], tp[fold == f]) for f in range(5)]
        score[n] = np.concatenate(e)[:, :2].mean(0)
        spread[n] = np.sqrt((np.concatenate(e)[:, 2] ** 2).mean())
        print(f"  {n:2d} shapes, among the training cases: displacement {100*score[n][0]:.4f} %, von Mises {100*score[n][1]:.4f} %")
    nu, ns = (min(n for n in score if score[n][k] <= 1.02 * min(v[k] for v in score.values())) for k in (0, 1))
    fu, fs = Field(q, tu, nu), Field(q, ts, ns)
    # The processes know how sure the shapes are, not how much a peak moves
    # with where a mesh's nodes fall, which the few shapes leave out. That is
    # measured, on the training cases predicted from the others, and added.
    scatter = spread[ns]
    print(f"a peak scatters by {100*scatter:.2f} % about the model, among the training cases")
    print(f"{(~held).sum()} cases trained on, r {lo[0]:.3f} to {hi[0]:.3f} mm, t {lo[1]:.3f} to {hi[1]:.3f} mm; "
          f"{len(fu.modes)} shapes of displacement, {len(fs.modes)} of stress")
    errors("trained on", fu, fs, unit(p[~held]), u[~held], s[~held], peak[~held], scatter)
    h = errors("HELD OUT", fu, fs, unit(p[held]), u[held], s[held], peak[held], scatter)
    print(f"  the peak's error within two of its own standard deviations in {(np.abs(h[:,2]) < 2*h[:,3]).sum()} of {len(h)}")
    o = errors("outside the box", fu, fs, unit(po), uo, so, peako, scatter)
    for (r, t), row in zip(po, o):
        print(f"  r {r:g}, t {t:g}: von Mises {100*row[1]:.2f} %, peak {100*row[2]:+.2f} %, "
              f"its own standard deviation {100*row[3]:.2f} %")
    export(os.path.join(a.o, "model"), a.reference, x, q,
           [(fu, "DISP", {"force": 1, "thickness": -1, "Young's modulus": -1}), (fs, "STRESS", {"force": 1, "thickness": -1})],
           scatter, h, o, a.train)
    if a.check:
        check = []
        for r, t, force in ((2.2, 5.0, 2500.0), (3.4, 3.1, 100.0), (5.0, 5.0, 2500.0)):
            v, sigma = unit(np.array([[r, t]])), force / (F.W * t / 2)
            (d, _), (st, ds) = fu(v), fs(v)
            row = errors("", fu, fs, v, d, st, np.array([1.0]), 0.0)[0]
            vm = F.von_mises(st[0])
            check.append({"radius": r, "thickness": t, "force": force, "peak": float(vm.max() * sigma),
                          "peak deviation": float(np.hypot(row[3], scatter * vm.max()) * sigma),
                          "displacement": float(np.linalg.norm(d[0], axis=1).max() * sigma / F.E),
                          "point 100": (st[0][100] * sigma).tolist()})
        json.dump(check, open(a.check, "w"), indent=1)
    # What is measured first: how closely the reference's points alone hold a peak.
    held_peak = np.array([F.von_mises(f).max() for f in s[held]]) / peak[held] - 1
    print(f"the solver's own fields on the reference's points: peak {100*np.abs(held_peak).mean():.3f} % "
          f"(worst {100*held_peak[np.abs(held_peak).argmax()]:+.3f}): the least the model could do")


if __name__ == "__main__":
    main()
