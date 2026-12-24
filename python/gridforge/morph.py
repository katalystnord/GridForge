# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""One mesh laid over the same part with other dimensions, so that fields
solved on different meshes can be compared point by point.

The two parts have the same faces and edges, numbered alike; only their
sizes differ. Each edge's nodes go to the same edge, at the same fraction of
its length. Each face's nodes follow its edges: the one stretch and turn that
fits them best, and what is left of it smoothly (a harmonic displacement); they
are then laid on the same face. The inside follows the
outside likewise. After Kabalan et al. (arXiv 2407.02433), who move the
inside as an elastic body, and MMGP (arXiv 2305.12871).
"""
import numpy as np
import vtk
from scipy import sparse
from scipy.interpolate import CubicSpline
from scipy.sparse.linalg import splu
from vtk.util.numpy_support import numpy_to_vtk, numpy_to_vtkIdTypeArray, vtk_to_numpy

from gridforge.toolkit import Refused

# Each kind of element: how many corners, its edges' ends with the node
# between them (VTK's order), and the tetrahedra its corners make.
_TETRAHEDRON = [(0, 1), (1, 2), (2, 0), (0, 3), (1, 3), (2, 3)]
_HEXAHEDRON = [(0, 1), (1, 2), (2, 3), (3, 0), (4, 5), (5, 6), (6, 7), (7, 4), (0, 4), (1, 5), (2, 6), (3, 7)]
_SIX = [(0, 1, 2, 6), (0, 2, 3, 6), (0, 3, 7, 6), (0, 7, 4, 6), (0, 4, 5, 6), (0, 5, 1, 6)]
_KINDS = {10: (4, [], [(0, 1, 2, 3)]), 24: (4, _TETRAHEDRON, [(0, 1, 2, 3)]),
          12: (8, [], _SIX), 25: (8, _HEXAHEDRON, _SIX),
          13: (6, [], [(0, 1, 2, 3), (1, 2, 3, 4), (2, 3, 4, 5)]),  # a wall layer's prism
          14: (5, [], [(0, 1, 2, 4), (0, 2, 3, 4)])}  # between a core of cubes and tetrahedra


class PartMesh:
    """A mesh file of GridForge's (mesh.vtu), with its faces and edges."""

    def __init__(self, path):
        reader = vtk.vtkXMLUnstructuredGridReader()
        reader.SetFileName(path)
        reader.Update()
        self.grid = reader.GetOutput()
        if not self.grid.GetNumberOfCells():
            raise Refused(f"{path} cannot be read, or is empty")
        fields = self.grid.GetFieldData()

        def field(name):
            a = fields.GetArray(name)
            if a is None:
                raise Refused(f"{path} does not say its {name}")
            return vtk_to_numpy(a)

        self.points = vtk_to_numpy(self.grid.GetPoints().GetData()).astype(float)
        types = vtk_to_numpy(self.grid.GetCellTypesArray())
        nodes = vtk_to_numpy(self.grid.GetCells().GetConnectivityArray())
        starts = vtk_to_numpy(self.grid.GetCells().GetOffsetsArray())
        simple, between = [], []
        for kind in np.unique(types).tolist():
            if kind not in _KINDS:
                raise Refused(f"{path}: elements of VTK's type {kind}, which one mesh is not laid over another with")
            corners, middles, tetrahedra = _KINDS[kind]
            of = starts[:-1][types == kind]
            cells = nodes[of[:, None] + np.arange(starts[1:][types == kind][0] - of[0])]
            simple += [cells[:, list(t)] for t in tetrahedra]
            between += [np.column_stack([np.sort(cells[:, list(e)], axis=1), cells[:, corners + k]])
                        for k, e in enumerate(middles)]
        self.tetrahedra = np.concatenate(simple)
        # The nodes between two corners: (corner, corner, node), each once.
        self.middles = np.unique(np.concatenate(between), axis=0) if between else np.zeros((0, 3), dtype=np.int64)
        between = {(a, b): m for a, b, m in self.middles.tolist()}
        self.faces = {}  # its sides as flat triangles, by number
        sides = field("side faces").reshape(-1, 5)
        for number in np.unique(sides[:, 4]).tolist():
            triangles = []
            for *side, _ in sides[sides[:, 4] == number].tolist():
                triangles += self._flat([n for n in side if n >= 0], between)
            self.faces[number] = np.array(triangles)
        self.ends = field("edge ends").reshape(-1, 6)
        self.straight = field("edge straight").astype(bool)
        segments = field("edge segments").reshape(-1, 3)
        self.edges = {n: self._path(n, segments[segments[:, 0] == n][:, 1:]) for n in np.unique(segments[:, 0]).tolist()}
        self.kinds = [fields.GetAbstractArray("face kind").GetValue(i) for i in range(len(field("face area")))]

    def _flat(self, side, between):
        """A side as flat triangles over all its nodes. A quadrangle's corners
        are kept sorted, so which are its opposite ones is found again."""
        if len(side) == 4:
            p = self.points[side]
            a, others = side[0], [1, 2, 3]
            # The one across from the first: the quadrangle's diagonals are
            # the pair of its corners' joins that cross.
            across = max(others, key=lambda k: -np.dot(*(np.cross(p[k] - p[0], p[j] - p[0]) for j in others if j != k)))
            b, d = (side[j] for j in others if j != across)
            ring = [a, b, side[across], d]
        else:
            ring = side
        n = len(ring)
        mids = [between.get(tuple(sorted((ring[i], ring[(i + 1) % n])))) for i in range(n)]
        if mids[0] is None:
            return [ring] if n == 3 else [[ring[0], ring[1], ring[2]], [ring[0], ring[2], ring[3]]]
        around = [[ring[i], mids[i], mids[i - 1]] for i in range(n)]
        return around + ([mids] if n == 3 else [mids[:3], [mids[0], mids[2], mids[3]]])

    def _path(self, number, segments):
        """The edge's nodes from its start to its end; a closed one's come
        back to the start."""
        beside = {}
        for a, b in segments.tolist():
            beside.setdefault(a, []).append(b)
            beside.setdefault(b, []).append(a)
        nodes = np.array(list(beside))
        start = int(nodes[np.linalg.norm(self.points[nodes] - self.ends[number - 1][:3], axis=1).argmin()])
        path, last = [start], None
        while True:
            onward = [n for n in beside[path[-1]] if n != last]
            if not onward or (len(path) > 1 and path[-1] == start):
                break
            if len(onward) > 1 and len(path) > 1:
                raise Refused(f"edge {number} of the mesh branches")
            last = path[-1]
            path.append(onward[0])
        if len(path) != len(segments) + 1:
            raise Refused(f"edge {number} of the mesh is not one line")
        return np.array(path)

    def outside(self):
        return np.unique(np.concatenate([t.ravel() for t in self.faces.values()]))


def _along(points):
    return np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(points, axis=0), axis=1))])


def _edge(ours, theirs, straight, closed):
    """Where the nodes at `ours` lie on the edge through `theirs`."""
    s, t = _along(ours), _along(theirs)
    s, there = s / s[-1], theirs
    if closed:
        # Which way round: the one whose shape is the nearer.
        middle, size = ours[:-1].mean(0), np.ptp(ours, axis=0).max()

        def apart(p):
            u = _along(p) / t[-1]
            q = np.column_stack([np.interp(s, u, p[:, k]) for k in range(3)])
            return np.linalg.norm((q - p[:-1].mean(0)) / np.ptp(p, axis=0).max() - (ours - middle) / size)

        there = theirs if apart(theirs) <= apart(theirs[::-1]) else theirs[::-1]
        t = _along(there)
    t = t / t[-1]
    if straight or len(there) < 4:
        return np.column_stack([np.interp(s, t, there[:, k]) for k in range(3)])
    return CubicSpline(t, there, bc_type="periodic" if closed else "not-a-knot")(s)


def _stiffness(points, simplices):
    """The Laplace operator of linear triangles or tetrahedra."""
    p = points[simplices]
    n = simplices.shape[1]
    e = p[:, 1:] - p[:, :1]
    gram = np.einsum("aik,ajk->aij", e, e)
    size = np.sqrt(np.abs(np.linalg.det(gram))) / (2 if n == 3 else 6)
    inverse = np.linalg.inv(gram)
    g = np.empty((len(p), n, n))  # the gradients' products
    g[:, 1:, 1:] = inverse
    g[:, 0, 1:] = g[:, 1:, 0] = -inverse.sum(1)
    g[:, 0, 0] = inverse.sum((1, 2))
    g *= size[:, None, None]
    i, j = np.repeat(simplices, n, axis=1), np.tile(simplices, (1, n))
    return sparse.csr_matrix((g.ravel(), (i.ravel(), j.ravel())), shape=(len(points),) * 2)


class _Smooth:
    """Values known at some nodes of a mesh, carried smoothly to the rest."""

    def __init__(self, points, simplices, known):
        nodes = np.unique(simplices)
        self.known = np.intersect1d(nodes, known)
        self.free = np.setdiff1d(nodes, self.known)
        k = _stiffness(points, simplices)
        self.right = k[self.free][:, self.known]
        self.solve = splu(k[self.free][:, self.free].tocsc()).solve if len(self.free) else None

        # Along a curved face a smooth displacement dies away from the edges
        # (a long pipe's wall, wider: its middle stayed, but beside the seam).
        # A stretch does not; in a flat face, or a volume, it is smooth itself.
        at = points[self.known]
        self.middle = at.mean(0) if len(at) else np.zeros(3)
        self.known_at, self.free_at = (np.column_stack([points[n] - self.middle, np.ones(len(n))])
                                       for n in (self.known, self.free))

    def __call__(self, values):
        if self.solve is not None:
            stretch = np.linalg.lstsq(self.known_at, values[self.known], rcond=1e-6)[0]
            left = values[self.known] - self.known_at @ stretch
            values[self.free] = self.free_at @ stretch + self.solve(-(self.right @ left))


def _surface(points, triangles):
    """What finds the nearest point of a face."""
    data = vtk.vtkPolyData()
    p = vtk.vtkPoints()
    p.SetData(numpy_to_vtk(points, deep=True))
    data.SetPoints(p)
    cells = vtk.vtkCellArray()
    cells.SetData(3, numpy_to_vtkIdTypeArray(np.ascontiguousarray(triangles.ravel(), dtype=np.int64), deep=True))
    data.SetPolys(cells)
    locator = vtk.vtkStaticCellLocator()
    locator.SetDataSet(data)
    locator.BuildLocator()
    cell, near, sub, far, ident = vtk.vtkGenericCell(), [0.0] * 3, vtk.reference(0), vtk.reference(0.0), vtk.reference(0)

    def onto(x):
        out = np.empty_like(x)
        for i, at in enumerate(x):
            locator.FindClosestPoint(at, near, cell, ident, sub, far)
            out[i] = near
        return out

    onto.keep = data
    return onto


class Morph:
    """`reference`, a PartMesh, laid over others of the same part."""

    def __init__(self, reference):
        self.of = r = reference
        self.on_edges = np.unique(np.concatenate(list(r.edges.values()))) if r.edges else np.zeros(0, dtype=int)
        self.faces = {n: _Smooth(r.points, t, self.on_edges) for n, t in r.faces.items()}
        self.outside = r.outside()
        # At each node of the outside, the shortest join between nodes there.
        joins = np.concatenate([t[:, e] for t in r.faces.values() for e in ([0, 1], [1, 2], [2, 0])])
        size = np.full(len(r.points), np.inf)
        long = np.linalg.norm(r.points[joins[:, 0]] - r.points[joins[:, 1]], axis=1)
        for end in joins.T:
            np.minimum.at(size, end, long)
        self.sizes = size[self.outside]
        self.inside = _Smooth(r.points, r.tetrahedra, self.outside)
        self.middles = r.middles[~np.isin(r.middles[:, 2], self.outside)]

    def onto(self, other):
        """The reference's nodes, where they lie in the other part."""
        r = self.of
        if other.kinds != r.kinds or other.faces.keys() != r.faces.keys() or other.edges.keys() != r.edges.keys():
            raise Refused("the part's faces or edges are not the same ones: more than its size has changed")
        moved = np.zeros_like(r.points)
        for n, path in r.edges.items():
            there = other.edges[n]
            closed = path[0] == path[-1]
            if closed != (there[0] == there[-1]):
                raise Refused(f"edge {n} is closed in one of the parts and open in the other")
            moved[path] = _edge(r.points[path], other.points[there], r.straight[n - 1] and other.straight[n - 1],
                                closed) - r.points[path]
        for n, smooth in self.faces.items():
            if len(smooth.known):
                smooth(moved)
            else:  # a face with no edge, a whole sphere: by its middle and size
                a, b = r.points[smooth.free], other.points[np.unique(other.faces[n])]
                low, high = b.min(0), b.max(0)
                moved[smooth.free] = (a - a.min(0)) / np.ptp(a, axis=0) * (high - low) + low - a
            if len(smooth.free):
                free = smooth.free
                moved[free] = _surface(other.points, other.faces[n])(r.points[free] + moved[free]) - r.points[free]
        self.inside(moved)
        a, b, m = self.middles.T
        moved[m] = (moved[a] + moved[b]) / 2
        return r.points + moved

    def upside_down(self, points):
        """How many of the reference's elements are inside out there."""
        p = points[self.of.tetrahedra]
        q = self.of.points[self.of.tetrahedra]
        volume = [np.einsum("ij,ij->i", np.cross(x[:, 1] - x[:, 0], x[:, 2] - x[:, 0]), x[:, 3] - x[:, 0]) for x in (p, q)]
        return int((volume[0] * np.sign(volume[1]) <= 0).sum())


def carried(mesh, fields, points):
    """A PartMesh's nodal fields at these points, by its elements' own shape
    functions; a point a hair outside its faces takes what is nearest."""
    locator = vtk.vtkStaticCellLocator()
    locator.SetDataSet(mesh.grid)
    locator.BuildLocator()
    fields = [np.asarray(f, dtype=float) for f in fields]
    out = [np.empty((len(points), f.shape[1])) for f in fields]
    cell, near, at, w = vtk.vtkGenericCell(), [0.0] * 3, [0.0] * 3, [0.0] * 32
    sub, far, ident, inside = vtk.reference(0), vtk.reference(0.0), vtk.reference(0), [0.0] * 3
    for i, p in enumerate(points):
        locator.FindClosestPoint(p, near, cell, ident, sub, far)
        cell.EvaluatePosition(near, inside, sub, at, far, w)
        ids = [cell.GetPointId(k) for k in range(cell.GetNumberOfPoints())]
        weights = np.array(w[:len(ids)])
        for o, f in zip(out, fields):
            o[i] = weights @ f[ids]
    return out
