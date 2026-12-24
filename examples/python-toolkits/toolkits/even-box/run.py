# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A box meshed evenly: cut in equal bricks, each brick in six tetrahedra.

It shows how a mesher takes a geometry and names its faces in the mesh, so
that a study's groups, loads and supports find them. Anything but one box
along x, y and z is refused.
"""
import math

import numpy as np

from gridforge import toolkit

# A brick's corners, 0 to 7, as x + 2 y + 4 z; the six tetrahedra around its
# diagonal from 0 to 7, which meet the next brick's side to side.
SIX = [(0, 1, 3, 7), (0, 3, 2, 7), (0, 2, 6, 7), (0, 6, 4, 7), (0, 4, 5, 7), (0, 5, 1, 7)]


def box(geometry):
    """The box's lowest and highest corner; refused if it is no such box."""
    corners = np.array([e["ends"] for e in geometry.edges], dtype=float).reshape(-1, 3)
    low, high = corners.min(0), corners.max(0)
    on = np.isclose(corners, low, atol=1e-9 * max(high - low)) | np.isclose(corners, high, atol=1e-9 * max(high - low))
    if (len(geometry.solids) != 1 or [f["kind"] for f in geometry.faces] != ["plane"] * 6 or not on.all()
            or not math.isclose(geometry.solids[0]["volume"], np.prod(high - low), rel_tol=1e-6)):
        raise toolkit.Refused("this meshes one box along x, y and z, and the part is another shape")
    return low, high


def work(job):
    asked = dict(job.parameters)
    size, through = job.value("maxSize"), int(job.value("throughWall", 1))
    if asked.get("order", 1) != 1 or set(asked) - {"maxSize", "order", "throughWall"}:
        raise toolkit.Refused("this makes linear tetrahedra of one size: order 1, and nothing finer anywhere")
    low, high = box(job.geometry)
    n = np.maximum(through, np.ceil((high - low) / size - 1e-9).astype(int))
    job.progress(0.1, f"{n[0]} x {n[1]} x {n[2]} bricks")
    along = [np.linspace(low[k], high[k], n[k] + 1) for k in range(3)]
    z, y, x = np.meshgrid(along[2], along[1], along[0], indexing="ij")
    points = np.column_stack([x.ravel(), y.ravel(), z.ravel()])
    step = np.array([1, n[0] + 1, (n[0] + 1) * (n[1] + 1)])
    k, j, i = np.meshgrid(*(np.arange(m) for m in n[::-1]), indexing="ij")
    first = (i.ravel() * step[0] + j.ravel() * step[1] + k.ravel() * step[2])[:, None]
    brick = first + np.array([(c & 1) * step[0] + (c >> 1 & 1) * step[1] + (c >> 2) * step[2] for c in range(8)])
    tetrahedra = np.concatenate([brick[:, list(t)] for t in SIX])

    # Each face of the geometry: the sides whose nodes all lie in its plane.
    sides = np.concatenate([tetrahedra[:, s] for s in ([0, 1, 2], [0, 1, 3], [1, 2, 3], [0, 2, 3])])
    faces = {}
    for number, face in enumerate(job.geometry.faces, 1):
        centre = np.array(face["centre"])
        axis = int(np.argmin(np.minimum(abs(centre - low), abs(centre - high)) / (high - low)))
        plane = low[axis] if abs(centre[axis] - low[axis]) < abs(centre[axis] - high[axis]) else high[axis]
        faces[number] = sides[(points[sides][:, :, axis] == plane).all(1)]
    job.write_mesh(points, {10: tetrahedra}, faces, mesher="Even box 1.0.0",
                   provenance=[f"recipe: {n[0]} x {n[1]} x {n[2]} bricks, six tetrahedra each"])


toolkit.main(work)
