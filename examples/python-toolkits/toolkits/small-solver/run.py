# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A small finite-element solver, as an example of a toolkit that solves:
one linear static step, one elastic material, straight-sided tetrahedra of
four nodes. What it cannot do it refuses, by name. Written to be read, not to
be fast; for real work there is CalculiX.
"""
import numpy as np

from gridforge import toolkit

TETRAHEDRON = 10
TARGET = 1e-10  # the residual force, over the load, to solve down to


def only(entry, known, what):
    """Refuses what this solver would otherwise leave out without a word."""
    for key in entry:
        if key not in known:
            raise toolkit.Refused(f'{what}: this solver has no "{key}"')


def the_step(setup):
    steps = setup.get("steps", [])
    if len(steps) != 1 or steps[0].get("kind") != "static" or steps[0].get("nonlinear geometry"):
        raise toolkit.Refused("this solver does one linear static step")
    only(steps[0], ("name", "kind", "loads", "supports", "output", "nonlinear geometry"), "the step")
    only(setup, ("units", "groups", "materials", "assign", "supports", "steps"), "the study")
    return steps[0]


def the_material(setup):
    used = set(setup.get("assign", {}).values())
    if len(used) != 1:
        raise toolkit.Refused(f"this solver takes one material; the study uses {len(used)}")
    name = used.pop()
    m = setup["materials"][name]
    if m.get("plastic") or m.get("hyperfoam"):
        raise toolkit.Refused(f"material {name}: this solver is elastic only")
    try:
        return float(m["values"]["YoungsModulus"]), float(m["values"]["PoissonRatio"])
    except KeyError as e:
        raise toolkit.Refused(f"material {name}: no {e.args[0]}") from e


def outer_faces(tets):
    """The triangles that belong to one tetrahedron only."""
    sides = np.concatenate([tets[:, s] for s in ((1, 2, 3), (0, 3, 2), (0, 1, 3), (0, 2, 1))])
    _, first, times = np.unique(np.sort(sides, axis=1), axis=0, return_index=True, return_counts=True)
    return sides[first[times == 1]]


def group_faces(mesh, faces, name):
    if name not in mesh.node_sets:
        raise toolkit.Refused(f"group {name}: not among the mesh's sets")
    inside = np.zeros(len(mesh.points), bool)
    inside[mesh.node_sets[name]] = True
    found = faces[inside[faces].all(axis=1)]
    if len(found) == 0:
        raise toolkit.Refused(f"group {name}: no faces on the part's surface")
    return found


def area_vectors(points, faces):
    a, b, c = (points[faces[:, i]] for i in range(3))
    return 0.5 * np.cross(b - a, c - a)


def held(mesh, faces, supports):
    """The displacements given, NaN where free."""
    u = np.full(mesh.points.shape, np.nan)
    for s in supports:
        name = s.get("group", "")
        what = f"support on {name}"
        only(s, ("group", "fixed", "symmetry", "displacement", "direction"), what)
        nodes = np.unique(group_faces(mesh, faces, name))
        if s.get("fixed"):
            u[nodes] = 0
        elif s.get("symmetry"):
            normals = area_vectors(mesh.points, group_faces(mesh, faces, name))
            direction = np.abs(normals.sum(axis=0)) / np.linalg.norm(normals, axis=1).sum()
            axis = int(np.argmax(direction))
            if direction[axis] < 1 - 1e-6:
                raise toolkit.Refused(f"{what}: this solver holds symmetry on a flat face along x, y or z only")
            u[nodes, axis] = 0
        else:
            for axis, letter in enumerate("xyz"):
                if letter in s.get("displacement", {}):
                    u[nodes, axis] = s["displacement"][letter]
    return u


def loaded(mesh, faces, loads):
    """The force on each node: a third of each triangle's to its corners."""
    f = np.zeros(mesh.points.shape)
    for load in loads:
        name = load.get("group", "")
        only(load, ("group", "force", "pressure", "direction"), f"load on {name}")
        triangles = group_faces(mesh, faces, name)
        areas = area_vectors(mesh.points, triangles)
        if "force" in load:
            size = np.linalg.norm(areas, axis=1)
            force = np.array([load["force"].get(c, 0.0) for c in "xyz"])
            on_each = np.outer(size / size.sum(), force)
        else:
            on_each = -load["pressure"] * areas
        for corner in range(3):
            np.add.at(f, triangles[:, corner], on_each / 3)
    return f


def work(job):
    step, (e, nu) = the_step(job.setup), the_material(job.setup)
    job.progress(0, "reading the mesh")
    mesh = job.mesh()
    if set(mesh.cells) != {TETRAHEDRON}:
        raise toolkit.Refused("this solver takes tetrahedra of four nodes: set the mesh's order to 1")
    x, tets = mesh.points, mesh.cells[TETRAHEDRON][1]
    faces = outer_faces(tets)

    # Each element's shape functions' slopes, and its strain from its nodes'
    # displacements: xx, yy, zz, xy, yz, zx.
    edges = np.stack([x[tets[:, i]] - x[tets[:, 0]] for i in (1, 2, 3)], axis=1)
    volume = np.abs(np.linalg.det(edges)) / 6
    slopes = np.empty((len(tets), 4, 3))
    slopes[:, 1:] = np.linalg.inv(edges).transpose(0, 2, 1)
    slopes[:, 0] = -slopes[:, 1:].sum(axis=1)
    b = np.zeros((len(tets), 6, 12))
    for n in range(4):
        dx, dy, dz = slopes[:, n].T
        for row, axis, slope in ((0, 0, dx), (1, 1, dy), (2, 2, dz), (3, 0, dy), (3, 1, dx),
                                 (4, 1, dz), (4, 2, dy), (5, 0, dz), (5, 2, dx)):
            b[:, row, 3 * n + axis] = slope
    shear = e / (2 * (1 + nu))
    d = np.diag([2 * shear] * 3 + [shear] * 3)
    d[:3, :3] += e * nu / ((1 + nu) * (1 - 2 * nu))
    stiffness = np.einsum("eki,kl,elj,e->eij", b, d, b, volume, optimize=True)
    dofs = (3 * tets[:, :, None] + np.arange(3)).reshape(len(tets), 12)

    def forces(u):
        on_each = np.einsum("eij,ej->ei", stiffness, u[dofs])
        return np.bincount(dofs.ravel(), on_each.ravel(), minlength=x.size)

    # A displacement given in a step is a load in the study's words.
    moved = [entry for entry in step.get("loads", []) if "displacement" in entry]
    pushed = [entry for entry in step.get("loads", []) if "displacement" not in entry]
    given = held(mesh, faces, job.setup.get("supports", []) + step.get("supports", []) + moved).ravel()
    load = loaded(mesh, faces, pushed).ravel()
    free = np.isnan(given)
    u = np.where(free, 0, given)

    # Conjugate gradients, each unknown scaled by its own stiffness.
    scale = np.bincount(dofs.ravel(), np.einsum("eii->ei", stiffness).ravel(), minlength=x.size)
    residual = np.where(free, load - forces(u), 0)
    start = max(np.linalg.norm(load), np.linalg.norm(residual))
    if start == 0:
        raise toolkit.Refused("nothing loads the part")
    z = residual / scale
    p, rz = z.copy(), residual @ z
    for k in range(20 * int(free.sum() ** 0.5) + 1000):
        left = np.linalg.norm(residual) / start
        if k % 20 == 0:
            done = np.log10(max(left, TARGET)) / np.log10(TARGET)
            job.progress(0.95 * done, f"iteration {k}")
            job.metric("residual force", max(left, 1e-30), at=k, target=TARGET)
        if left <= TARGET:
            break
        ap = np.where(free, forces(p), 0)
        curve = p @ ap
        if not curve > 0:
            raise toolkit.Refused("the part is not held: it can still move as a whole")
        u += rz / curve * p
        residual -= rz / curve * ap
        z = residual / scale
        rz, before = residual @ z, rz
        p = z + rz / before * p
    else:
        raise toolkit.Refused("not converged: the part may not be held, so that it can still move as a whole")
    job.log(f"converged in {k} iterations")

    # Stresses are the same all through an element; a node's is the mean of
    # its elements', by their volumes.
    stress = np.einsum("kl,eli,ei->ek", d, b, u[dofs], optimize=True)
    weight = np.bincount(tets.ravel(), np.repeat(volume, 4), minlength=len(x))
    at_nodes = np.stack([np.bincount(tets.ravel(), np.repeat(volume * stress[:, c], 4), minlength=len(x)) / weight
                         for c in range(6)], axis=1)
    xx, yy, zz, xy, yz, zx = at_nodes.T
    mises = np.sqrt(0.5 * ((xx - yy)**2 + (yy - zz)**2 + (zz - xx)**2) + 3 * (xy**2 + yz**2 + zx**2))
    reaction = np.where(free, 0, forces(u) - load)
    job.write_results(
        mesh,
        [toolkit.TimePoint(1, {"DISP": u.reshape(-1, 3), "STRESS": at_nodes, "von Mises stress (derived)": mises,
                               "reaction": reaction.reshape(-1, 3)})],
        solver="Small solver 1.0.0",
        components={"STRESS": ["SXX", "SYY", "SZZ", "SXY", "SYZ", "SZX"]},
        notes=["stresses are the mean of each node's elements', which are constant: refine to trust a peak"])


toolkit.main(work)
