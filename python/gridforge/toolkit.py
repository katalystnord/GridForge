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
import sys
import traceback

DONE, FAILED, NOT_STARTED, STOPPED = 0, 1, 2, 3
_SET = "set "


class Refused(Exception):
    """The job cannot be done; the reason is shown to the user as it is."""


class Stopped(BaseException):
    """The user stopped the run. Not an Exception, so "except Exception" in a
    toolkit does not swallow it."""


def _packages():
    try:
        import numpy
        import vtk
        from vtk.util import numpy_support
    except ImportError as e:
        raise Refused(f"the Python at {sys.executable} has no {e.name}: install it with "
                      f'"{sys.executable}" -m pip install vtk numpy, or name another Python in GF_PYTHON') from e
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


class Results:
    """A solve's results, read a time point at a time: results[0],
    results[-1], or "for point in results".

    mesh           their mesh, with its sets
    times          every time point's time
    components     the names of a field's components, {"STRESS": ["SXX", ...]}
    report         what results.json beside them said, if it is there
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


class Job:
    """What GridForge asks for, and how to answer it.

    folder         the job folder
    work           a folder for files of your own; kept with the run
    stage, kind    "solve" or "derive" (or "mesh"), and its kind
    parameters     a derive's settings, from the study
    setup          a solve's materials, steps, loads and supports, as
                   docs/specs/study-v1.md has them, card values filled in
    inputs         a derive's files, {input: [paths]}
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
        self.work = os.path.join(self.folder, "work")
        for sub in ("work", "results"):
            os.makedirs(os.path.join(self.folder, sub), exist_ok=True)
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
        """A derive's number, by its name in the step's parameters."""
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
        return Results(files[which])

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

    def write_results(self, mesh, points, solver, trust=None, notes=(), provenance=(), components=None, show=None):
        """Writes results/results.vtkhdf and results/results.json, and tells
        GridForge.

        points      TimePoints, their times increasing
        solver      what made them, and its version, shown with the results
        trust       "solved", "derived" or "surrogate"; else by the stage
        notes       what the user should know, a line each
        provenance  lines to keep in the file, an input's own among them
        components  {"STRESS": ["SXX", ...]}: names for a field's columns
        show        the field the window shows first
        """
        points = list(points)
        trust = trust or ("derived" if self.stage == "derive" else "solved")
        if trust not in ("solved", "derived", "surrogate"):
            raise ValueError(f'trust "{trust}" is not solved, derived or surrogate')
        lines = [f"solver: {solver}", *provenance, *(f"note: {n}" for n in notes)]
        target = os.path.join(self.folder, "results", "results.vtkhdf")
        _write(target, mesh, points, lines, components or {})
        report = {"format": "gridforge-results", "version": "1.0", "solver": solver, "trust": trust,
                  "files": ["results/results.vtkhdf"], "provenance": lines, "notes": list(notes),
                  "time points": [p.time for p in points]}
        if show:
            report["show"] = show
        if any(p.name for p in points):
            report["time point names"] = [p.name for p in points]
        path = os.path.join(self.folder, "results", "results.json")
        with open(path + ".part", "w", encoding="utf-8") as f:
            json.dump(report, f, indent=1)
        os.replace(path + ".part", path)
        self._say(type="file", path="results/results.vtkhdf")

    def _no_results(self):
        for name in ("results.json", "results.vtkhdf", "results.vtkhdf.part", "results.json.part"):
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


def main(work, arguments=None):
    """Runs work(job) for the job folder GridForge named, and ends the
    program with the exit code that says how it went."""
    arguments = sys.argv[1:] if arguments is None else arguments
    if len(arguments) != 1:
        print("this is a GridForge toolkit: GridForge starts it with a job folder", file=sys.stderr)
        sys.exit(NOT_STARTED)

    def stop(_signal, _frame):
        signal.signal(signal.SIGTERM, signal.SIG_IGN)  # once: the rest is ours to end
        raise Stopped

    signal.signal(signal.SIGTERM, stop)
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
