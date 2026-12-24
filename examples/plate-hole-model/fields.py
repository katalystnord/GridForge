"""Every solved plate brought onto one reference mesh, for train.py.

A plate with a hole of radius r and thickness t is the reference plate
(R0, T0) with its points moved: z in proportion to the thickness; in the
10 x 10 mm square around the hole, along the ray from the hole's center, so
that the hole's edge goes to radius r and the square's far sides stay. For
a given point of the reference both moves are linear in r and in t, so the
model needs to learn no shape, only the fields.
"""
import json
import os

import numpy as np
import vtk
from vtk.util.numpy_support import numpy_to_vtk, vtk_to_numpy

W = 10.0  # half the plate's width, and the square around the hole
R0, T0 = 2.5, 5.0
FORCE, E, NU = 2500.0, 210000.0, 0.3  # of every solve


def solved(folder):
    """(parameters, results file) of each solved case of a sweep."""
    table = json.load(open(os.path.join(folder, "sweep.json")))
    out = []
    for c in table["cases"]:
        if c["state"] != "solved":
            continue
        runs = os.path.join(folder, c["folder"], "steps/solve/runs")
        last = max((d for d in os.listdir(runs) if os.path.exists(os.path.join(runs, d, "run.json"))), key=int)
        p = c["parameters"]
        out.append((p["radius"], p["thickness"], os.path.join(runs, last, "results/results.vtkhdf"),
                    c["results"]["largest von Mises stress"]["value"]))
    return out


def model_block(path):
    r = vtk.vtkHDFReader()
    r.SetFileName(path)
    r.Update()
    c = r.GetOutputDataObject(0)
    a = c.GetDataAssembly()
    node = a.GetFirstNodeByPath("/" + a.GetRootNodeName() + "/Model")
    return c.GetPartition(a.GetDataSetIndices(node, False)[0], 0)


def mesh_points(path):
    r = vtk.vtkXMLUnstructuredGridReader()
    r.SetFileName(path)
    r.Update()
    return points(r.GetOutput())


def points(grid):
    return vtk_to_numpy(grid.GetPoints().GetData()).astype(float)


def moves(x):
    """A, B, C with position(r, t) = A + r B + t C for reference points x."""
    a, b, c = x.copy(), np.zeros_like(x), np.zeros_like(x)
    c[:, 2] = x[:, 2] / T0
    a[:, 2] = 0
    rho = np.hypot(x[:, 0], x[:, 1])
    near = x[:, 1] < W
    d = x[near, :2] / rho[near, None]  # along the ray
    far = W / d.max(axis=1)            # the square's side on it
    s = np.clip((rho[near] - R0) / (far - R0), 0, 1)
    a[near, :2] = d * (s * far)[:, None]
    b[near, :2] = d * (1 - s)[:, None]
    return a, b, c


def at(grid, x, names):
    """Fields of a solved grid at points x, by its own elements' shape
    functions; a point a hair outside its curved faces takes the nearest
    element's value there. Returns the fields and the farthest such hair."""
    locator = vtk.vtkStaticCellLocator()
    locator.SetDataSet(grid)
    locator.BuildLocator()
    data = [vtk_to_numpy(grid.GetPointData().GetArray(n)).astype(float) for n in names]
    data = [d.reshape(len(d), -1) for d in data]
    out = [np.empty((len(x), d.shape[1])) for d in data]
    cell, near, pc, w = vtk.vtkGenericCell(), [0.0] * 3, [0.0] * 3, [0.0] * 32
    sub, dist, ident = vtk.reference(0), vtk.reference(0.0), vtk.reference(0)
    worst = 0.0
    for i, p in enumerate(x):
        locator.FindClosestPoint(p, near, cell, ident, sub, dist)
        worst = max(worst, float(dist))
        inside = [0.0] * 3
        cell.EvaluatePosition(near, inside, sub, pc, dist, w)
        ids = [cell.GetPointId(k) for k in range(cell.GetNumberOfPoints())]
        weight = np.array(w[: len(ids)])
        for o, d in zip(out, data):
            o[i] = weight @ d[ids]
    return out, worst ** 0.5


def von_mises(s):  # xx yy zz xy yz zx
    return np.sqrt(0.5 * ((s[:, 0] - s[:, 1]) ** 2 + (s[:, 1] - s[:, 2]) ** 2 + (s[:, 2] - s[:, 0]) ** 2)
                   + 3 * (s[:, 3] ** 2 + s[:, 4] ** 2 + s[:, 5] ** 2))
