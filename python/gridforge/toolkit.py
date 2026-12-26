# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A GridForge toolkit in Python: a solver or a post-processing of your own.

    from gridforge import toolkit

    def work(job):
        results = job.results()
        for point in results:
            ...
        job.write_results(results.mesh, points, solver="My own 1.0")

    toolkit.main(work)

GridForge starts the script with a job folder (docs/specs/toolkits-v1.md,
sections 4 and 5). main() reads it, runs work(job), and answers as the
format asks: exit code 0 done, 1 failed, 2 not started, 3 stopped by the
user. Standard Python only; reading a mesh or results, and writing results,
needs vtk (9.5 or later) and numpy.
"""
import contextlib
import json
import os
import signal
import subprocess
import shutil
import sys
import sysconfig
import threading
import time
import traceback

DONE, FAILED, NOT_STARTED, STOPPED = 0, 1, 2, 3
_SET = "set "


class Refused(Exception):
    """The job cannot be done; the reason is shown to the user as it is."""


class Stopped(BaseException):
    """The user stopped the run. Not an Exception, so "except Exception" in a
    toolkit does not swallow it."""


def lacking(missing, *wanted, managed=None, apt=None):
    """What to say when a package is missing: how to get it where this is.
    pip refuses a Python the system looks after (PEP 668), as Ubuntu's."""
    if managed is None:
        managed = os.path.exists(os.path.join(sysconfig.get_path("stdlib"), "EXTERNALLY-MANAGED"))
    if apt is None:
        apt = shutil.which("apt") is not None
    archive = {"vtk": "python3-vtk9", "numpy": "python3-numpy", "scikit-learn": "python3-sklearn"}
    if managed and apt:
        how = f"sudo apt install {' '.join(archive[w] for w in wanted)}"
    elif managed:
        how = (f"make one of your own with python3 -m venv FOLDER, install {', '.join(wanted)} in it with its pip, "
               "and name its python in GF_PYTHON3")
    else:
        how = f'"{sys.executable}" -m pip install {" ".join(wanted)}'
    return f"the Python at {sys.executable} has no {missing}: {how}"


def _packages():
    try:
        import numpy
        import vtk
        from vtk.util import numpy_support
    except ImportError as e:
        raise Refused(lacking(e.name, "vtk", "numpy")) from e
    return numpy, vtk, numpy_support


class Mesh:
    """Points, elements and named sets.

    points         every node's x, y, z, an array of N by 3
    cells          the elements by VTK's cell type: {10: (element numbers,
                   their nodes, one row an element), ...}; 10 is the linear
                   tetrahedron, 24 the quadratic
    node_sets      {name: node numbers}; element_sets, the same of elements
    grid           the vtkUnstructuredGrid behind them

    Numbers count from 0, in the order of points and of the grid's cells.
    """

    def __init__(self, grid, node_sets, element_sets):
        numpy, _, support = _packages()
        self.grid, self.node_sets, self.element_sets = grid, node_sets, element_sets
        self.points = support.vtk_to_numpy(grid.GetPoints().GetData()).astype(float)
        types = support.vtk_to_numpy(grid.GetCellTypesArray())
        nodes = support.vtk_to_numpy(grid.GetCells().GetConnectivityArray())
        starts = support.vtk_to_numpy(grid.GetCells().GetOffsetsArray())
        self.cells = {}
        for kind in sorted(set(types.tolist())):
            which = numpy.flatnonzero(types == kind)
            sizes = starts[which + 1] - starts[which]
            if len(set(sizes.tolist())) == 1:  # polyhedra vary: read them from the grid
                self.cells[kind] = (which, nodes[starts[which][:, None] + numpy.arange(sizes[0])])


class TimePoint:
    """One time point: its time, its fields ({name: an array, a value or a
    row a node}) and its name, if a time alone does not say what it is."""

    def __init__(self, time, fields, name=""):
        self.time, self.fields, self.name = float(time), fields, name


# As GridForge's own toolkits say them (core/Setup's unitsLine).
_UNITS = {"mm-N-s": "lengths in mm, forces in N, times in s, stresses and pressures in MPa, temperatures in K, "
                    "heat flows in mW",
          "m-N-s": "lengths in m, forces in N, times in s, stresses and pressures in Pa, temperatures in K, "
                   "heat flows in W"}


class Results:
    """A solve's results, read a time point at a time: results[0],
    results[-1], or "for point in results".

    mesh           their mesh, with its sets
    times          every time point's time
    components     the names of a field's components, {"STRESS": ["SXX", ...]}
    report         what results.json beside them said, if it is there
    units          "mm-N-s" or "m-N-s"; "" where the file does not say
    """

    def __init__(self, path, report=None):
        _, vtk, support = _packages()
        self.path, self.report = path, report or {}
        self._reader = vtk.vtkHDFReader()
        self._reader.SetFileName(path)
        self._reader.UpdateInformation()
        info, key = self._reader.GetOutputInformation(0), vtk.vtkStreamingDemandDrivenPipeline.TIME_STEPS()
        self._keys = list(info.Get(key)) if info.Has(key) else []
        first = self._block(0)
        fields = first.GetFieldData()
        said = fields.GetAbstractArray("provenance")
        self.provenance = [said.GetValue(i) for i in range(said.GetNumberOfValues())] if said else []
        self.units = next((line.split()[1] for line in self.provenance if line.startswith("units: ")), "")
        self.components = {}
        for i in range(first.GetPointData().GetNumberOfArrays()):
            a = first.GetPointData().GetArray(i)
            names = [a.GetComponentName(c) for c in range(a.GetNumberOfComponents())]
            if all(names):
                self.components[a.GetName()] = names
        count = max(1, len(self._keys))
        listed = self.report.get("time points", [])
        self.times = [float(t) for t in listed] if len(listed) == count else self._keys or [0.0]
        names = self.report.get("time point names", [])
        self.names = names if len(names) == count else [""] * count
        nodes, elements = self._sets(first, support)
        self.mesh = Mesh(first, nodes, elements)

    def _collection(self, k):
        if self._keys:
            self._reader.UpdateTimeStep(self._keys[k])
        else:
            self._reader.Update()
        return self._reader.GetOutputDataObject(0)

    def _block(self, k):
        c = self._collection(k)
        if not c or not c.IsA("vtkPartitionedDataSetCollection") or c.GetNumberOfPartitionedDataSets() == 0:
            raise Refused(f"{self.path}: not a GridForge results file")
        _, vtk, _ = _packages()
        model = vtk.vtkUnstructuredGrid()
        model.ShallowCopy(c.GetPartition(0, 0))
        return model

    def _sets(self, model, support):
        """The sets, each a block of its own there, found again in the model
        by the ids its nodes and elements carry."""
        numpy, _, _ = _packages()
        c, out = self._reader.GetOutputDataObject(0), ({}, {})
        tree = c.GetDataAssembly()
        for which, (parent, ids) in enumerate((("NodeSets", "node id"), ("ElementSets", "element id"))):
            at = tree.GetFirstNodeByPath(f"/{tree.GetRootNodeName()}/{parent}") if tree else -1
            data = model.GetCellData() if which else model.GetPointData()
            if at < 0 or not data.GetArray(ids):
                continue
            place = {int(v): i for i, v in enumerate(support.vtk_to_numpy(data.GetArray(ids)))}
            for child in tree.GetChildNodes(at, False):
                for index in tree.GetDataSetIndices(child, False):
                    block = c.GetPartition(index, 0)
                    named = block.GetFieldData().GetAbstractArray("set name")
                    name = named.GetValue(0) if named else tree.GetNodeName(child)
                    own = (block.GetCellData() if which else block.GetPointData()).GetArray(ids)
                    out[which][name] = numpy.array([place[int(v)] for v in support.vtk_to_numpy(own)], dtype=int)
        return out

    def __len__(self):
        return len(self.times)

    def __getitem__(self, k):
        k = range(len(self))[k]
        _, _, support = _packages()
        data = self._block(k).GetPointData()
        fields = {data.GetArray(i).GetName(): support.vtk_to_numpy(data.GetArray(i)).copy()
                  for i in range(data.GetNumberOfArrays())}
        return TimePoint(self.times[k], fields, self.names[k])


class Geometry:
    """What a mesh is to be made of, numbered from 1 as GridForge numbers it
    (docs/specs/toolkits-v1.md, section 4); lengths in mm.

    brep           the shape, a file OpenCASCADE and Gmsh read
    faces          dicts: "kind" ("plane", "cylinder", ...), "area", "centre",
                   "thickness", "size" (the largest element asked there, 0
                   for none), "solids"; face 1 is faces[0]
    edges          dicts: "ends", "straight", "length", "centre", "faces"
    solids         dicts: "volume", "centre"
    """

    def __init__(self, folder):
        self.brep = os.path.join(folder, "part.brep")
        path = os.path.join(folder, "geometry.json")
        try:
            with open(path, encoding="utf-8") as f:
                said = json.load(f)
        except (OSError, ValueError) as e:
            raise Refused(f"{path} cannot be read: {e}") from e
        self.faces, self.edges, self.solids = said["faces"], said["edges"], said["solids"]


class Job:
    """What GridForge asks for, and how to answer it.

    folder         the job folder
    work           a folder for files of your own; kept with the run
    stage, kind    "solve" or "derive" (or "mesh"), and its kind
    parameters     a derive's settings, from the study
    setup          a solve's materials, steps, loads and supports, as
                   docs/specs/study-v1.md has them, card values filled in
    inputs         a derive's files, {input: [paths]}
    geometry       a mesh's: what to mesh (Geometry)
    """

    def __init__(self, folder):
        self.folder = os.path.abspath(folder)
        path = os.path.join(self.folder, "job.json")
        try:
            with open(path, encoding="utf-8") as f:
                self.document = json.load(f)
        except (OSError, ValueError) as e:
            raise Refused(f"{path} cannot be read: {e}") from e
        version = str(self.document.get("version", ""))
        if self.document.get("format") != "gridforge-job" or not version.startswith("1."):
            raise Refused(f"{path}: not a GridForge job of version 1")
        self.stage, self.kind = self.document.get("stage", ""), self.document.get("kind", "")
        self.parameters, self.setup = self.document.get("parameters", {}), self.document.get("setup", {})
        self.inputs = {name: [os.path.join(self.folder, *i["file"].split("/")) for i in files]
                       for name, files in self.document.get("inputs", {}).items()}
        self.geometry = Geometry(os.path.join(self.folder, "geometry")) if self.stage == "mesh" else None
        self.work = os.path.join(self.folder, "work")
        for sub in ("work", "results"):
            os.makedirs(os.path.join(self.folder, sub), exist_ok=True)
        self._read_in = ""  # the units of the results it was given
        self.reached = ""  # how far it had got, said if it is stopped

    # Said while it runs.

    def _say(self, **line):
        # ASCII, so it reads the same whatever the console's encoding.
        sys.stdout.write(json.dumps(line) + "\n")
        sys.stdout.flush()

    def progress(self, fraction, text=""):
        """How far, 0 to 1, and what it is doing, in a few words."""
        self.reached = text or f"{100 * fraction:.0f} %"
        self._say(type="progress", fraction=min(1.0, max(0.0, float(fraction))), text=text)

    def metric(self, name, value, at, target=None):
        """A number worth following, drawn as it comes (a residual)."""
        extra = {} if target is None else {"target": float(target)}
        self._say(type="metric", name=name, value=float(value), at=float(at), **extra)

    def log(self, text, level="info"):
        self._say(type="log", level=level, text=str(text))

    def warning(self, text):
        self.log(text, "warning")

    def deck(self, path):
        """The input file written for a solver, shown in the window."""
        self._say(type="file", path=self._inside(path), role="deck")

    def _inside(self, path):
        relative = os.path.relpath(os.path.join(self.folder, path), self.folder).replace(os.sep, "/")
        if relative.startswith("../"):
            raise ValueError(f"{path} is outside the job's folder")
        return relative

    # What it is given.

    def value(self, name, default=None):
        """A derive's or a mesh's number, by its name in the step's parameters."""
        given = self.parameters.get(name, default)
        if isinstance(given, bool) or not isinstance(given, (int, float)):
            raise Refused(f'the step\'s parameter "{name}" is '
                          + ("missing" if given is None else f"{given!r}, not a number"))
        return float(given)

    def mesh(self):
        """A solve's mesh, with the study's groups among its sets."""
        path = os.path.join(self.folder, "mesh", "mesh.vtu")
        if not os.path.isfile(path):
            raise Refused(f"no mesh in the job: {path}")
        numpy, vtk, support = _packages()
        reader = vtk.vtkXMLUnstructuredGridReader()
        reader.SetFileName(path)
        reader.Update()
        grid = vtk.vtkUnstructuredGrid()
        grid.ShallowCopy(reader.GetOutput())
        sets = ({}, {})
        for out, data in zip(sets, (grid.GetPointData(), grid.GetCellData())):
            for name in [data.GetArrayName(i) for i in range(data.GetNumberOfArrays())]:
                if name and name.startswith(_SET):
                    out[name[len(_SET):]] = numpy.flatnonzero(support.vtk_to_numpy(data.GetArray(name)))
                    data.RemoveArray(name)
        return Mesh(grid, *sets)

    def results(self, name="results", which=0):
        """A derive's input results: the step's input of that name, the
        first of them unless `which` says another."""
        files = self.inputs.get(name, [])
        if which >= len(files):
            raise Refused(f'the step has no input "{name}"' if not files else
                          f'the step\'s input "{name}" has {len(files)}, not {which + 1}')
        results = Results(files[which])
        self._read_in = self._read_in or results.units
        return results

    def run(self, command, line=None, **options):
        """Runs a program in the work folder until it ends; each line it
        prints goes to `line`, or to the log. Stopped with the toolkit."""
        options.setdefault("cwd", self.work)

        def say(text):  # at once: a pipe would keep it until there is more
            print(text, flush=True)

        with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                              errors="replace", **options) as p:
            try:
                for said in p.stdout:
                    (line or say)(said.rstrip("\n"))
            except BaseException:
                p.terminate()
                try:
                    p.wait(5)
                except subprocess.TimeoutExpired:
                    p.kill()
                raise
        if p.returncode != 0:
            raise Refused(f"{command[0]} ended with exit code {p.returncode}")

    # What it gives.

    def write_results(self, mesh, points, solver, trust=None, notes=(), provenance=(), components=None, show=None,
                      units=None):
        """Writes results/results.vtkhdf and results/results.json, and tells
        GridForge.

        points      TimePoints, their times increasing
        solver      what made them, and its version, shown with the results
        trust       "solved", "derived" or "surrogate"; else by the stage
        notes       what the user should know, a line each
        provenance  lines to keep in the file, an input's own among them
        components  {"STRESS": ["SXX", ...]}: names for a field's columns
        show        the field the window shows first
        units       "mm-N-s" or "m-N-s"; else the study's, or those of the
                    results it was given
        """
        points = list(points)
        trust = trust or ("derived" if self.stage == "derive" else "solved")
        if trust not in ("solved", "derived", "surrogate"):
            raise ValueError(f'trust "{trust}" is not solved, derived or surrogate')
        units = units or self.setup.get("units") or self._read_in
        if units and units not in _UNITS:
            raise ValueError(f'units "{units}" is not one of {", ".join(_UNITS)}')
        lines = [f"solver: {solver}", *(p for p in provenance if not p.startswith("units: ") or not units),
                 *(f"note: {n}" for n in notes)]
        if units:
            lines.append(f"units: {units} ({_UNITS[units]})")
        target = os.path.join(self.folder, "results", "results.vtkhdf")
        _write(target, mesh, points, lines, components or {})
        report = {"format": "gridforge-results", "version": "1.0", "solver": solver, "trust": trust,
                  "files": ["results/results.vtkhdf"], "provenance": lines, "notes": list(notes),
                  "time points": [p.time for p in points]}
        if units:
            report["units"] = units
        if show:
            report["show"] = show
        if any(p.name for p in points):
            report["time point names"] = [p.name for p in points]
        path = os.path.join(self.folder, "results", "results.json")
        with open(path + ".part", "w", encoding="utf-8") as f:
            json.dump(report, f, indent=1)
        os.replace(path + ".part", path)
        self._say(type="file", path="results/results.vtkhdf")

    def write_mesh(self, points, cells, faces, mesher, solids=None, provenance=()):
        """Writes results/mesh.vtu, the geometry's parts named in it, and
        tells GridForge.

        points      the nodes, N by 3, in mm
        cells       {VTK's cell type: nodes, one row an element}, in VTK's
                    order: 10 and 24 are the linear and the quadratic
                    tetrahedron, 12 and 25 the hexahedron; one type a mesh
        faces       {face number: the outside's sides on it, one row a side:
                    its corners, then its middle nodes if quadratic}, for
                    every face of the geometry, from 1; both solids' of a
                    face they share is not needed twice
        mesher      what made it, and its version
        solids      {solid number: element numbers, from 0}; not needed
                    when there is one solid
        provenance  lines to keep with it
        """
        _write_mesh(self, points, cells, faces, mesher, solids, list(provenance))
        report = {"format": "gridforge-results", "version": "1.0", "mesher": mesher, "files": ["results/mesh.vtu"],
                  "provenance": [f"mesher: {mesher}", *provenance]}
        with open(os.path.join(self.folder, "results", "results.json"), "w", encoding="utf-8") as f:
            json.dump(report, f, indent=1)
        self._say(type="file", path="results/mesh.vtu")

    def _no_results(self):
        for name in ("mesh.vtu", "mesh.vtu.part", "results.json", "results.vtkhdf", "results.vtkhdf.part", "results.json.part"):
            with contextlib.suppress(OSError):
                os.remove(os.path.join(self.folder, "results", name))


def _write(path, mesh, points, provenance, components):
    numpy, vtk, support = _packages()
    from vtk.util.vtkAlgorithm import VTKPythonAlgorithmBase
    if not points:
        raise ValueError("no time points to write")
    if any(b.time <= a.time for a, b in zip(points, points[1:])):
        raise ValueError("the time points' times must increase")
    count = len(mesh.points)

    def named(kind, name, values):
        a = kind()
        a.SetName(name)
        for v in values:
            a.InsertNextValue(v)
        return a

    def ids(name, n):
        a = support.numpy_to_vtk(numpy.arange(1, n + 1, dtype=numpy.int64), deep=True)
        a.SetName(name)
        return a

    def model(point):
        g = vtk.vtkUnstructuredGrid()
        g.CopyStructure(mesh.grid)
        for name, values in point.fields.items():
            v = numpy.asarray(values)
            if v.shape[:1] != (count,) or v.ndim > 2:
                raise ValueError(f'field "{name}" has the shape {v.shape}; the mesh has {count} nodes')
            whole = numpy.issubdtype(v.dtype, numpy.integer)
            a = support.numpy_to_vtk(numpy.ascontiguousarray(v if whole else v.astype(numpy.float32)), deep=True)
            a.SetName(name)
            for c, label in enumerate(components.get(name, ())):
                a.SetComponentName(c, label)
            g.GetPointData().AddArray(a)
        if not g.GetPointData().GetArray("node id"):
            g.GetPointData().AddArray(ids("node id", count))
        own = mesh.grid.GetCellData()
        for i in range(own.GetNumberOfArrays()):
            g.GetCellData().AddArray(own.GetArray(i))
        if not g.GetCellData().GetArray("element id"):
            g.GetCellData().AddArray(ids("element id", g.GetNumberOfCells()))
        fields = vtk.vtkFieldData()
        fields.AddArray(named(vtk.vtkStringArray, "provenance", [*provenance, "stored: fields in single precision"]))
        fields.AddArray(named(vtk.vtkDoubleArray, "time", [point.time]))
        fields.AddArray(named(vtk.vtkStringArray, "time point", [point.name]))
        g.SetFieldData(fields)
        return g

    # Each set a block of its own: a vertex a node, or the elements. Its mesh
    # is made once and shared by every time point, so it is stored once.
    parts = []
    numbered = vtk.vtkUnstructuredGrid()  # its nodes and cells carrying their own numbers
    numbered.CopyStructure(mesh.grid)
    for data, n in ((numbered.GetPointData(), count), (numbered.GetCellData(), mesh.grid.GetNumberOfCells())):
        own = support.numpy_to_vtk(numpy.arange(n, dtype=numpy.int64), deep=True)
        own.SetName("number")
        data.AddArray(own)
    for nodes, sets in ((True, mesh.node_sets), (False, mesh.element_sets)):
        for name, members in sets.items():
            members = numpy.asarray(members, dtype=numpy.int64)
            if len(members) == 0:
                continue
            if nodes:
                at = members
                cells = vtk.vtkCellArray()
                cells.SetData(1, support.numpy_to_vtkIdTypeArray(numpy.arange(len(at), dtype=numpy.int64), deep=True))
                kinds = numpy.full(len(at), vtk.VTK_VERTEX, dtype=numpy.uint8)
            else:
                wanted = vtk.vtkIdList()
                wanted.SetNumberOfIds(len(members))
                for i, m in enumerate(members.tolist()):
                    wanted.SetId(i, m)
                pick = vtk.vtkExtractCells()
                pick.SetInputData(numbered)
                pick.SetCellList(wanted)
                pick.Update()
                got = pick.GetOutput()
                at = support.vtk_to_numpy(got.GetPointData().GetArray("number")).copy()
                members = support.vtk_to_numpy(got.GetCellData().GetArray("number")).copy()
                cells, kinds = got.GetCells(), support.vtk_to_numpy(got.GetCellTypesArray()).copy()
            spots = vtk.vtkPoints()
            spots.SetData(support.numpy_to_vtk(mesh.points[at], deep=True))
            shape = vtk.vtkUnstructuredGrid()
            shape.SetPoints(spots)
            shape.SetCells(support.numpy_to_vtk(kinds, deep=True, array_type=vtk.VTK_UNSIGNED_CHAR), cells)
            parts.append((nodes, name, shape, at, None if nodes else members))

    def some(source, target, which):
        for i in range(source.GetNumberOfArrays()):
            a = source.GetArray(i)
            if a:
                own = support.numpy_to_vtk(support.vtk_to_numpy(a)[which], deep=True, array_type=a.GetDataType())
                own.SetName(a.GetName())
                for c in range(a.GetNumberOfComponents()):
                    if a.GetComponentName(c):
                        own.SetComponentName(c, a.GetComponentName(c))
                target.AddArray(own)

    def block(whole, _nodes, name, shape, at, members):
        out = vtk.vtkUnstructuredGrid()
        out.CopyStructure(shape)
        some(whole.GetPointData(), out.GetPointData(), at)
        if members is not None:
            some(whole.GetCellData(), out.GetCellData(), members)
        fields = vtk.vtkFieldData()
        fields.ShallowCopy(whole.GetFieldData())
        fields.AddArray(named(vtk.vtkStringArray, "set name", [name]))
        out.SetFieldData(fields)
        return out

    tree = vtk.vtkDataAssembly()
    tree.SetRootNodeName("Results")
    tree.AddDataSetIndex(tree.AddNode("Model"), 0)
    parents, used = {}, set()
    for i, (nodes, name, *_) in enumerate(parts):
        if nodes not in parents:
            parents[nodes] = tree.AddNode("NodeSets" if nodes else "ElementSets")
        base = label = vtk.vtkDataAssembly.MakeValidNodeName(name)
        n = 2
        while (nodes, label) in used:
            label, n = f"{base}_{n}", n + 1
        used.add((nodes, label))
        tree.AddDataSetIndex(tree.AddNode(label, parents[nodes]), i + 1)

    class Source(VTKPythonAlgorithmBase):
        def __init__(self):
            super().__init__(nInputPorts=0, nOutputPorts=1, outputType="vtkPartitionedDataSetCollection")

        def RequestInformation(self, _request, _inputs, out):
            key, times = vtk.vtkStreamingDemandDrivenPipeline, [p.time for p in points]
            info = out.GetInformationObject(0)
            info.Set(key.TIME_STEPS(), times, len(times))
            info.Set(key.TIME_RANGE(), [times[0], times[-1]], 2)
            return 1

        def RequestData(self, _request, _inputs, out):
            info, key = out.GetInformationObject(0), vtk.vtkStreamingDemandDrivenPipeline.UPDATE_TIME_STEP()
            at = info.Get(key) if info.Has(key) else points[0].time
            k = max([i for i, p in enumerate(points) if p.time <= at], default=0)
            whole = model(points[k])
            c = vtk.vtkPartitionedDataSetCollection.GetData(out)
            c.SetNumberOfPartitionedDataSets(len(parts) + 1)
            c.SetPartition(0, 0, whole)
            for i, part in enumerate(parts):
                c.SetPartition(i + 1, 0, block(whole, *part))
            c.SetDataAssembly(tree)
            c.GetInformation().Set(vtk.vtkDataObject.DATA_TIME_STEP(), points[k].time)
            return 1

    model(points[0])  # a field of the wrong shape is said here, not lost in VTK
    failed = []
    source, writer = Source(), vtk.vtkHDFWriter()

    def on_error(_object, _event, text=""):
        failed.append(str(text).strip())
    on_error.CallDataType = vtk.VTK_STRING
    writer.AddObserver("ErrorEvent", on_error)
    writer.SetInputConnection(source.GetOutputPort())
    writer.SetFileName(path + ".part")
    writer.SetWriteAllTimeSteps(True)
    writer.SetCompressionLevel(0)
    writer.SetChunkSize(1000)
    if writer.Write() != 1 or failed:
        raise Refused(f"cannot write {path}: {failed[0] if failed else 'the writer gave no reason'}")
    del writer
    os.replace(path + ".part", path)


def _write_mesh(job, points, cells, faces, mesher, solids, provenance):
    numpy, vtk, support = _packages()
    corners = {10: 4, 24: 4, 12: 8, 25: 8}
    if len(cells) != 1 or next(iter(cells)) not in corners:
        raise ValueError(f"a mesh is of one kind of element, VTK's 10, 24, 12 or 25; not {sorted(cells)}")
    (kind, nodes), = cells.items()
    points, nodes = numpy.asarray(points, dtype=float), numpy.asarray(nodes, dtype=numpy.int64)
    wide = {10: 4, 24: 10, 12: 8, 25: 20}[kind]
    if points.ndim != 2 or points.shape[1] != 3 or not numpy.isfinite(points).all():
        raise ValueError(f"points of the shape {points.shape}; N by 3 numbers are needed")
    if nodes.ndim != 2 or nodes.shape[1] != wide or not len(nodes) or nodes.min() < 0 or nodes.max() >= len(points):
        raise ValueError(f"elements of VTK's type {kind} are rows of {wide} node numbers from 0")
    if len(numpy.unique(nodes)) != len(points):
        raise Refused("the mesh has nodes no element uses")
    # The right way out: at its first corner, along its three edges there.
    a, b, c, d = (points[nodes[:, i]] for i in ((0, 1, 2, 3) if corners[kind] == 4 else (0, 1, 3, 4)))
    wrong = int((numpy.einsum("ij,ij->i", numpy.cross(b - a, c - a), d - a) <= 0).sum())
    if wrong:
        raise Refused(f"{wrong} of the mesh's {len(nodes)} elements are inside out or flat")
    geometry = job.geometry
    if solids is None and len(geometry.solids) == 1:
        solids = {1: numpy.arange(len(nodes))}
    solids = {int(k): numpy.unique(numpy.asarray(v, dtype=numpy.int64)) for k, v in (solids or {}).items()}
    faces = {int(k): numpy.asarray(v, dtype=numpy.int64) for k, v in faces.items()}
    for what, given, count in (("solid", solids, len(geometry.solids)), ("face", faces, len(geometry.faces))):
        lacks = [k for k in range(1, count + 1) if k not in given or not len(given[k])]
        if lacks or len(given) != count:
            raise Refused(f"the mesh does not say which are its parts of {what} {lacks[0]}" if lacks
                          else f"the geometry has {count} {what}s, the mesh {len(given)}")
    if sorted(numpy.concatenate(list(solids.values())).tolist()) != list(range(len(nodes))):
        raise Refused("each element belongs to one solid: some are in none, or in two")
    around = 3 if corners[kind] == 4 else 4
    width = around if kind in (10, 12) else 2 * around
    for k, sides in faces.items():
        if sides.ndim != 2 or sides.shape[1] != width:
            raise ValueError(f"face {k}: rows of {width} nodes are needed, not of the shape {sides.shape}")

    grid = vtk.vtkUnstructuredGrid()
    spots = vtk.vtkPoints()
    spots.SetData(support.numpy_to_vtk(points, deep=True))
    grid.SetPoints(spots)
    held = vtk.vtkCellArray()
    held.SetData(wide, support.numpy_to_vtkIdTypeArray(numpy.ascontiguousarray(nodes.ravel()), deep=True))
    grid.SetCells(kind, held)
    fields = vtk.vtkFieldData()

    def add(name, values, columns=1, whole=None):
        v = numpy.asarray(values, dtype=whole or float).reshape(-1, columns)
        a = (support.numpy_to_vtkIdTypeArray(numpy.ascontiguousarray(v), deep=True) if whole is numpy.int64
             else support.numpy_to_vtk(numpy.ascontiguousarray(v), deep=True))
        a.SetName(name)
        fields.AddArray(a)

    def words(name, lines):
        a = vtk.vtkStringArray()
        a.SetName(name)
        for text in lines:
            a.InsertNextValue(text)
        fields.AddArray(a)

    sides = []
    for k in sorted(faces):
        first = numpy.sort(faces[k][:, :around], axis=1)
        fourth = first[:, 3:] if around == 4 else numpy.full((len(first), 1), -1)
        sides.append(numpy.column_stack([first[:, :3], fourth, numpy.full(len(first), k)]))
    add("side faces", numpy.concatenate(sides), 5, numpy.int64)
    add("edge segments", _edges(geometry, points, faces, around), 3, numpy.int32)
    add("edge ends", [e["ends"] for e in geometry.edges], 6)
    add("edge straight", [int(e["straight"]) for e in geometry.edges], 1, numpy.int32)
    add("face thickness", [f["thickness"] for f in geometry.faces])
    add("solid volume", [s["volume"] for s in geometry.solids])
    add("solid centre", [s["centre"] for s in geometry.solids], 3)
    words("face kind", [f["kind"] for f in geometry.faces])
    add("face area", [f["area"] for f in geometry.faces])
    add("face centre", [f["centre"] for f in geometry.faces], 3)
    for k in sorted(solids):
        add(f"set nodes Solid{k}", numpy.unique(nodes[solids[k]]), 1, numpy.int64)
    for k in sorted(faces):
        add(f"set nodes Face{k}", numpy.unique(faces[k]), 1, numpy.int64)
    for k in sorted(solids):
        add(f"set elements Solid{k}", solids[k], 1, numpy.int64)
    words("provenance", [f"mesher: {mesher}", *provenance, f"model: {len(nodes)} elements, {len(points)} nodes"])
    grid.SetFieldData(fields)
    for data, name, count in ((grid.GetPointData(), "node id", len(points)), (grid.GetCellData(), "element id", len(nodes))):
        a = support.numpy_to_vtk(numpy.arange(1, count + 1, dtype=numpy.int32), deep=True)
        a.SetName(name)
        data.AddArray(a)
    path = os.path.join(job.folder, "results", "mesh.vtu")
    writer = vtk.vtkXMLUnstructuredGridWriter()
    writer.SetFileName(path + ".part")
    writer.SetInputData(grid)
    writer.SetDataModeToAppended()
    writer.EncodeAppendedDataOff()
    writer.SetCompressorTypeToNone()
    writer.SetHeaderTypeToUInt64()
    if writer.Write() != 1:
        raise Refused(f"cannot write {path}")
    os.replace(path + ".part", path)


def _edges(geometry, points, faces, around):
    """The geometry's edges as segments of the mesh, (edge, node, node): where
    two faces' rims meet. Two faces that meet along several edges have each
    run of segments given to the edge nearest it."""
    numpy, _, _ = _packages()
    rims = {}
    for k, sides in faces.items():
        count = {}
        for row in sides.tolist():
            for i in range(around):
                a, b = row[i], row[(i + 1) % around]
                key = (min(a, b), max(a, b))
                count.setdefault(key, [0, row[around + i] if len(row) > around else None])[0] += 1
        rims[k] = {key: middle for key, (times, middle) in count.items() if times == 1}
    between = {}
    for number, e in enumerate(geometry.edges, 1):
        if len(set(e["faces"])) == 2:
            between.setdefault(tuple(sorted(set(e["faces"]))), []).append(number)
    out = []
    for (a, b), numbers in between.items():
        shared = {key: middle for key, middle in rims[a].items() if key in rims[b]}
        runs, left = [], set(shared)
        while left:  # each connected run of them
            first = left.pop()
            run, touched, grew = [first], set(first), True
            while grew:
                more = [s for s in left if s[0] in touched or s[1] in touched] if len(numbers) > 1 else list(left)
                grew = bool(more)
                for s in more:
                    left.discard(s)
                    touched.update(s)
                    run.append(s)
            runs.append(run)
        for run in runs:
            middle = numpy.mean([points[list(s)].mean(0) for s in run], axis=0)
            number = min(numbers, key=lambda n: numpy.linalg.norm(numpy.array(geometry.edges[n - 1]["centre"]) - middle))
            for s in run:
                m = shared[s]
                for x, y in ([s] if m is None else [(s[0], m), (m, s[1])]):
                    out.append((number, min(x, y), max(x, y)))
    return sorted(out)


def _wake_until(taken):
    """Sees to it that a stop is taken. Python runs `stop` between two steps of the script; a
    signal that comes just before a wait begins (a sleep, a program's output) does not wake it,
    and the stop would be taken only when the wait is over. So a thread told of every signal
    sends it again, to the thread that waits, until it is taken."""
    told, tell = os.pipe()
    os.set_blocking(tell, False)
    signal.set_wakeup_fd(tell, warn_on_full_buffer=False)
    waits = threading.main_thread().ident

    def watch():
        while os.read(told, 1) != bytes([signal.SIGTERM]):
            pass
        time.sleep(0.1)
        while not taken:
            signal.pthread_kill(waits, signal.SIGTERM)
            time.sleep(0.1)

    threading.Thread(target=watch, daemon=True).start()


def main(work, arguments=None):
    """Runs work(job) for the job folder GridForge named, and ends the
    program with the exit code that says how it went."""
    arguments = sys.argv[1:] if arguments is None else arguments
    if len(arguments) != 1:
        print("this is a GridForge toolkit: GridForge starts it with a job folder", file=sys.stderr)
        sys.exit(NOT_STARTED)

    taken = []

    def stop(_signal, _frame):
        taken.append(True)
        signal.signal(signal.SIGTERM, signal.SIG_IGN)  # once: the rest is ours to end
        raise Stopped

    signal.signal(signal.SIGTERM, stop)
    if os.name != "nt":
        _wake_until(taken)
    job = None
    try:
        job = Job(arguments[0])
        job._no_results()
        work(job)
        code = DONE
    except Stopped:
        job and job._no_results()
        reached = f" at: {job.reached}" if job and job.reached else ""
        print(f"stopped{reached}; its files are kept in work/", flush=True)
        code = STOPPED
    except Refused as e:
        job and job._no_results()
        print(json.dumps({"type": "log", "level": "error", "text": str(e)}), flush=True)
        code = FAILED if job else NOT_STARTED
    except Exception as e:
        job and job._no_results()
        traceback.print_exc()
        sys.stderr.flush()
        print(json.dumps({"type": "log", "level": "error", "text": f"{type(e).__name__}: {e}"}), flush=True)
        code = FAILED
    sys.exit(code)
