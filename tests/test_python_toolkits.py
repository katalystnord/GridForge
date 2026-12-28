#!/usr/bin/env python3
# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""examples/python-toolkits run by gf-study, held to the hand answer.

    python3 test_python_toolkits.py GF_STUDY SOURCE_FOLDER OUTPUT_FOLDER

Ends with 77 (skipped) where this Python has no VTK 9.5 or no numpy.
"""
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time

try:
    import numpy as np
    import vtk
except ImportError as e:
    print(f"skipped: {e}")
    sys.exit(77)
if (vtk.vtkVersion.GetVTKMajorVersion(), vtk.vtkVersion.GetVTKMinorVersion()) < (9, 5):
    print("skipped: VTK is older than 9.5")
    sys.exit(77)

STUDY, SOURCE, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
sys.path.insert(0, os.path.join(SOURCE, "python"))
sys.dont_write_bytecode = True
from gridforge import toolkit  # noqa: E402
from gridforge.study import Study, StudyError  # noqa: E402

os.makedirs(OUT, exist_ok=True)
HERE = tempfile.mkdtemp(prefix="run-", dir=OUT)
os.environ["GF_STUDY"] = STUDY
os.environ["GF_PYTHON3"] = sys.executable
os.environ["GF_TRUSTED_TOOLKITS"] = os.path.join(HERE, "trusted.json")
ENVIRONMENT = {**os.environ, "GF_PYTHON3": sys.executable, "GF_TRUSTED_TOOLKITS": os.path.join(HERE, "trusted.json")}
failed = 0


def check(what, good, said=""):
    global failed
    if not good:
        failed += 1
        print(f"FAIL: {what}  {said}")


def gf_study(*arguments):
    r = subprocess.run([STUDY, *arguments], env=ENVIRONMENT, capture_output=True, text=True, encoding="utf-8")
    return r.returncode, r.stdout + r.stderr


def study(name, change=lambda s: None):
    folder = os.path.join(HERE, name)
    shutil.copytree(os.path.join(SOURCE, "examples", "python-toolkits"), folder,
                    ignore=shutil.ignore_patterns("steps", "__pycache__"))
    path = os.path.join(folder, "study.json")
    with open(path, encoding="utf-8") as f:
        s = json.load(f)
    change(s)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(s, f)
    gf_study("trust", folder)
    return folder


def results(folder, step):
    return toolkit.Results(os.path.join(folder, "steps", step, "runs", "1", "results", "results.vtkhdf"))


def the_box_by_hand():
    folder = study("box")
    code, said = gf_study("run", folder)
    check("the box study runs", code == 0, said)
    if code:
        return
    r = results(folder, "solve")
    x, p = r.mesh.points - r.mesh.points.min(axis=0), r[0]
    by_hand = np.array([1, -0.3, -0.3]) * 210 / 210000 * x
    check("displacement", abs(p.fields["DISP"] - by_hand).max() < 1e-8)
    check("stress", abs(p.fields["STRESS"] - [210, 0, 0, 0, 0, 0]).max() < 1e-3)
    check("reaction", abs(p.fields["reaction"].sum(axis=0) - [-126000, 0, 0]).max() < 0.1)
    check("the study's groups are among the sets", {"Back", "Pulled", "Steel part"} <= set(r.mesh.node_sets))
    safety = results(folder, "safety")
    check("safety factor", abs(safety[0].fields["safety factor"] - 355 / 210).max() < 1e-4)
    check("what the solve gave is kept", np.array_equal(safety[0].fields["STRESS"], p.fields["STRESS"])
          and safety.components == r.components and set(safety.mesh.node_sets) == set(r.mesh.node_sets))
    check("nothing left in the toolkits' folders", not any("__pycache__" in d for d, _, _ in os.walk(folder)))
    code, said = gf_study("status", folder)
    check("all up to date after", "out of date" not in said and "not run" not in said, said)


def what_it_cannot_do_is_refused():
    def two_steps(s):
        s["setup"]["steps"].append({**s["setup"]["steps"][0], "name": "Again"})
    folder = study("two-steps", two_steps)
    code, said = gf_study("run", folder)
    check("two steps refused with the reason", code != 0 and "this solver does one linear static step" in said, said)

    def quadratic(s):
        s["steps"][1]["parameters"].update(order=2, maxSize=8)
    folder = study("quadratic", quadratic)
    code, said = gf_study("run", folder)
    check("quadratic elements refused with the reason", code != 0 and "tetrahedra of four nodes" in said, said)

    def loose(s):
        s["setup"]["supports"] = s["setup"]["supports"][:1]
        s["setup"]["steps"][0]["loads"] = [{"group": "Pulled", "force": {"x": 1000, "y": 500}}]
    folder = study("loose", loose)
    code, said = gf_study("run", folder)
    check("a part not held is refused, not solved", code != 0 and "can still move" in said, said)


def job(name, script, document=None):
    """A job folder and a toolkit's script, run without GridForge."""
    folder = os.path.join(HERE, name)
    os.makedirs(folder)
    with open(os.path.join(folder, "job.json"), "w") as f:
        json.dump(document or {"format": "gridforge-job", "version": "1.0", "stage": "derive", "kind": "x"}, f)
    path = os.path.join(folder, "script.py")
    with open(path, "w") as f:
        f.write("from gridforge import toolkit\n" + script + "\ntoolkit.main(work)\n")
    return subprocess.Popen([sys.executable, path, folder], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                            env={**os.environ, "PYTHONPATH": os.path.join(SOURCE, "python")})


def how_a_script_ends_is_said():
    p = job("fails", "def work(job):\n    raise ValueError('no such thing')")
    said = p.communicate()[0]
    check("an error is said and exits with 1", p.returncode == 1 and '"level": "error"' in said and "no such thing" in said, said)
    p = job("newer", "def work(job): pass", {"format": "gridforge-job", "version": "2.0"})
    said = p.communicate()[0]
    check("a job of version 2 is not started", p.returncode == 2 and "version 1" in said, said)
    if os.name == "nt":
        return  # Windows ends a toolkit; it cannot ask it to stop
    p = job("stopped", "import time\ndef work(job):\n    job.progress(0.4, 'half way')\n    try:\n        time.sleep(60)\n"
                       "    except Exception:\n        pass")
    p.stdout.readline()
    p.send_signal(signal.SIGTERM)
    before = time.monotonic()
    said = p.communicate()[0]
    check("stopped: exits with 3 and says where", p.returncode == 3 and "half way" in said and time.monotonic() - before < 10, said)
    # A stop that comes just before a wait begins does not wake it. Sent to another thread it never
    # does: the same, every time.
    p = job("stopped-late", "import signal, threading, time\ndef work(job):\n    job.progress(0.4, 'half way')\n"
                            "    threading.Timer(0.5, lambda: signal.pthread_kill(threading.get_ident(), signal.SIGTERM)).start()\n"
                            "    time.sleep(60)")
    p.stdout.readline()
    before = time.monotonic()
    said = p.communicate()[0]
    took = time.monotonic() - before
    check("a stop the wait slept through is taken all the same", p.returncode == 3 and "half way" in said and took < 30, f"{said} after {took:.1f} s")
    p = job("child", "import sys\ndef work(job):\n    job.progress(0.1)\n"
                     "    job.run([sys.executable, '-c', 'import time; print(1, flush=True); time.sleep(60)'])")
    p.stdout.readline(), p.stdout.readline()
    p.send_signal(signal.SIGTERM)
    before = time.monotonic()
    said = p.communicate()[0]
    check("the program it ran is stopped with it", p.returncode == 3 and time.monotonic() - before < 10, said)


def a_field_of_the_wrong_length_is_not_written():
    folder = os.path.join(HERE, "box")
    r = results(folder, "solve")
    target = os.path.join(HERE, "short.vtkhdf")
    try:
        toolkit._write(target, r.mesh, [toolkit.TimePoint(1, {"short": np.zeros(3)})], [], {})
        said = ""
    except ValueError as e:
        said = str(e)
    check("a field of 3 values refused", "the mesh has" in said and not os.path.exists(target), said)


def refused(what, words, f):
    try:
        f()
        said = "not refused"
    except StudyError as e:
        said = str(e)
    check(what, said != "not refused" and words in said, said)


def a_study_is_changed_and_run_from_python():
    first = Study(study("from-python"))
    s = first.copy(os.path.join(HERE, "from-python-copy"))
    gf_study("trust", s.folder)
    named = {(n.item, n.field): n for n in s.numbers()}
    pull = named.get(("load:0:0", "x"))
    check("the pull is among the numbers", pull and pull.value == 126000 and pull.unit == "N", str(pull))
    refused("no results before a run", "run it first", s.results)
    s["load:0:0", "x"] = 63000
    check("a value set is read back", s["load:0:0", "x"] == 63000)
    lines = []
    s.run(line=lines.append)
    check("what is said comes a line at a time", any("solve: run 1 made" in text for text in lines), str(lines))
    check("half the pull, half the stress", abs(s.results("solve")[-1].fields["STRESS"][:, 0] - 105).max() < 1e-3)
    check("both say their units", all(s.results(*w).units == "mm-N-s"
          and sum(p.startswith("units: ") for p in s.results(*w).provenance) == 1 for w in (("solve",), ())),
          str(s.results().provenance))
    check("the last step's results", abs(s.results()[-1].fields["safety factor"] - 355 / 105).max() < 1e-4)
    check("the states", s.status().get("solve") == "up to date (run 1)", str(s.status()))
    check("the study copied from is as it was", first["load:0:0", "x"] == 126000
          and not os.path.exists(os.path.join(first.folder, "steps")))
    before = open(os.path.join(s.folder, "study.json"), "rb").read()
    refused("a value the study has not", "no (", lambda: s["load:9:0", "x"])
    refused("nor sets", "has no \"load:9:0\"", lambda: s.__setitem__(("load:9:0", "x"), 1))
    refused("a value it cannot take", "", lambda: s.__setitem__(("mesh:mesh", "maxSize"), -1))
    check("study.json left as it was", open(os.path.join(s.folder, "study.json"), "rb").read() == before)
    refused("a folder that is there", "there already", lambda: first.copy(s.folder))
    refused("a folder with no study", "no study.json", lambda: Study(HERE))


def a_model_is_trained_on_a_parameter_study():
    try:
        import sklearn  # noqa: F401
    except ImportError:
        print("not tried: a model trained on a parameter study (no scikit-learn here)")
        return
    from gridforge import surrogate

    # A lift of 0 in every case held out: of the largest there is, not 0 / 0,
    # which model.json cannot say.
    import numpy
    nothing = surrogate._off(numpy.zeros(2), numpy.array([0.0, 0.01]), 2.0)
    check("a number of 0 has an error", numpy.allclose(nothing, [0, 0.5]))

    box = study("box-model")
    gf_study("trust", box)
    gf_study("set", box, "mesh:mesh", "maxSize", "6")  # the stress is even: any mesh has it exactly
    where = os.path.join(HERE, "sweep")
    plan = {"format": "gridforge-parameter-study", "version": "1.0", "study": box,
            "parameters": [{"name": "pull", "item": "load:0:0", "field": "x", "from": 63000, "to": 189000},
                           {"name": "modulus", "item": "material:Steel", "field": "YoungsModulus",
                            "from": 100000, "to": 220000}],
            "cases": {"sample": 15, "seed": 1}}
    plan_file = os.path.join(HERE, "plan.json")
    with open(plan_file, "w") as f:
        json.dump(plan, f)
    gf_study("sweep", plan_file, "-o", where, "--jobs", "4")
    model = os.path.join(HERE, "model")
    gf_study("train", where, "-o", model)
    with open(os.path.join(model, "model.json")) as f:
        said = json.load(f)["measured error"]["held out"]
    check("held-out peak within 0.1 %", said["peak von Mises, worst %"] < 0.1, str(said))
    check("three held out", said["cases"] == 3)
    kept = json.load(open(os.path.join(model, "model.json")))["parameters"]
    check("its ranges are numbers to be read, about the cases", all(
        len(f"{v!r}") < 10 for p in kept for v in p["range"]) and 63000 - 126 <= kept[0]["range"][0] < 63000 + 126000 / 15
        and [p["usual"] for p in kept] == [126000, 210000], str([p["range"] for p in kept]))

    def predicted(pull, modulus, name):
        out = os.path.join(HERE, name)
        gf_study("predict", model, "--set", f"pull={pull}", "--set", f"modulus={modulus}", "-o", out)
        with open(os.path.join(out, "results", "results.json")) as f:
            return toolkit.Results(os.path.join(out, "results", "results.vtkhdf"), json.load(f))

    # By hand: 126 kN over 600 mm2 is 210 MPa, whatever the modulus.
    r = predicted(126000, 150000, "asked")
    check("GridForge asks it: 210 MPa by hand", abs(r[-1].fields["STRESS"][:, 0] - 210).max() < 0.2,
          str(r[-1].fields["STRESS"][:, 0].max()))
    length = r.mesh.points[:, 0].max() - r.mesh.points[:, 0].min()
    reach = r[-1].fields["DISP"][:, 0].max()
    check("and the stretch by hand, 210 / E of its length", abs(reach / (210 / 150000 * length) - 1) < 0.01, str(reach))
    check("in the study's units", r.units == "mm-N-s" == r.report.get("units"), str(r.provenance))
    check("as a prediction", r.report["trust"] == "surrogate" and r.report["prediction"]["inside"] is True)

    def not_trained(what, words, change, to):
        record = json.load(open(os.path.join(where, "sweep.json")))
        change(record)
        other = os.path.join(HERE, to)
        os.makedirs(other)
        os.symlink(os.path.join(where, "cases"), os.path.join(other, "cases"))
        with open(os.path.join(other, "sweep.json"), "w") as f:
            json.dump(record, f)
        try:
            surrogate.train(other, os.path.join(HERE, to + "-model"), line=lambda text: None)
            why = "trained"
        except toolkit.Refused as e:
            why = str(e)
        check(what, words in why and not os.path.exists(os.path.join(HERE, to + "-model")), why)

    not_trained("too few cases are refused", "9 solved cases", lambda r: r.update(cases=r["cases"][:9]), "few")
    not_trained("an older sweep is refused", "run the parameter study again", lambda r: r.pop("inputs"), "older")
    try:
        surrogate.train(where, model, line=lambda text: None)
        check("a model is not written over", False)
    except toolkit.Refused as e:
        check("a model is not written over", "there already" in str(e), str(e))


def drawn(name, script, *constants, recipe=None):
    """A Gmsh script's part, meshed by GridForge: its mesh file."""
    geo, step, mesh = (os.path.join(HERE, name + end) for end in (".geo", ".step", ".vtu"))
    with open(geo, "w") as f:
        f.write('SetFactory("OpenCASCADE");\n' + script)
    subprocess.run(["gmsh", geo, "-0", "-o", step, *constants], check=True, capture_output=True)
    gf_study("mesh-worker", step, "--recipe", json.dumps(recipe or {"maxSize": 3, "order": 2, "throughWall": 2}),
             "-o", mesh)
    return mesh


def one_mesh_is_laid_over_a_part_of_other_dimensions():
    import numpy
    try:
        import scipy  # noqa: F401
    except ImportError:
        print("not tried: one mesh laid over other dimensions (no scipy here)")
        return
    if not shutil.which("gmsh"):
        print("not tried: one mesh laid over other dimensions (no Gmsh here)")
        return
    from gridforge.morph import Morph, PartMesh, carried

    # A block with a hole right through: its rims are closed edges.
    block = """DefineConstant[ r = 3, l = 20 ];
Box(1) = {0, 0, 0, l, 16, 8}; Cylinder(2) = {l/2, 8, -1, 0, 0, 10, r};
BooleanDifference{ Volume{1}; Delete; }{ Volume{2}; Delete; }"""
    small = PartMesh(drawn("block-a", block))
    large = PartMesh(drawn("block-b", block, "-setnumber", "r", "4.5", "-setnumber", "l", "26"))
    morph = Morph(small)
    laid = morph.onto(large)
    hole = numpy.unique(small.faces[small.kinds.index("cylinder") + 1])
    off = abs(numpy.hypot(laid[hole, 0] - 13, laid[hole, 1] - 8) - 4.5).max()
    check("the hole's nodes on the larger hole", off < 0.05, f"{off} mm")
    check("the block's ends on the longer block's", abs(numpy.ptp(laid, axis=0) - [26, 16, 8]).max() < 1e-9)
    check("no element inside out", morph.upside_down(laid) == 0)
    # Not turned round the hole: each rim node stays at its angle, and those
    # between the rims within a tenth of a side.
    turn = numpy.angle((laid[hole, 0] - 13 + 1j * (laid[hole, 1] - 8)) /
                       (small.points[hole, 0] - 10 + 1j * (small.points[hole, 1] - 8)))
    rim = numpy.isin(hole, morph.on_edges)
    check("nor turned", abs(turn[rim]).max() < 1e-3 and abs(turn).max() < 0.1,
          f"rims {abs(turn[rim]).max()} rad, between {abs(turn).max()}")
    # A field that is a straight line in x, y and z is read off exactly.
    line = numpy.array([[1.0], [2], [-3]])
    got, = carried(large, [large.points @ line], laid)
    check("fields read off where the nodes are", abs(got - laid @ line).max() < 0.1, str(abs(got - laid @ line).max()))
    # A long pipe, wider: its wall's nodes go straight out, not round it too.
    pipe = "DefineConstant[ R = 4 ];\nCylinder(1) = {0, 0, 0, 0, 0, 80, R};\n"
    coarse = {"maxSize": 2, "order": 1, "throughWall": 0}
    narrow, wide = (PartMesh(drawn(name, pipe, *how, recipe=coarse)) for name, how in (
        ("pipe-a", ()), ("pipe-b", ("-setnumber", "R", "7"))))
    off = numpy.linalg.norm(Morph(narrow).onto(wide) - narrow.points * [7 / 4, 7 / 4, 1], axis=1)[narrow.outside()]
    check("a pipe's wall goes straight out", off.max() < 0.12, f"{off.max():.3g} mm")
    # With wall layers: prisms beside the tetrahedra.
    layers = {"maxSize": 3, "order": 1, "layers": {"walls": [small.kinds.index("cylinder") + 1], "firstThickness": 0.2, "count": 3}}
    thin, wide = (PartMesh(drawn(name, block, *how, recipe=layers)) for name, how in (
        ("layers-a", ()), ("layers-b", ("-setnumber", "r", "4", "-setnumber", "l", "24"))))
    laying = Morph(thin)
    laid = laying.onto(wide)
    kinds = [thin.grid.GetCellType(i) for i in range(thin.grid.GetNumberOfCells())]
    check("prisms too", 13 in kinds and 10 in kinds and laying.upside_down(laid) == 0, str(laying.upside_down(laid)))
    got, = carried(wide, [wide.points @ line], laid)
    check("read off through the layers", abs(got - laid @ line).max() < 0.2, str(abs(got - laid @ line).max()))
    other = PartMesh(drawn("block-c", block.replace("Cylinder(2)", "Box(2) = {8, 6, -1, 4, 4, 10}; //")))
    try:
        morph.onto(other)
        check("another shape is refused", False)
    except toolkit.Refused as e:
        check("another shape is refused", "not the same ones" in str(e), str(e))


def a_model_takes_a_parts_dimension():
    try:
        import sklearn  # noqa: F401
    except ImportError:
        print("not tried: a model of a part's dimension (no scikit-learn here)")
        return
    if not shutil.which("gmsh"):
        print("not tried: a model of a part's dimension (no Gmsh here)")
        return
    box = study("box-dimension")
    gf_study("trust", box)
    gf_study("set", box, "mesh:mesh", "maxSize", "6")  # the stress is even: any mesh has it exactly
    script = os.path.join(HERE, "box.geo")
    with open(script, "w") as f:
        f.write('SetFactory("OpenCASCADE");\nDefineConstant[ long = 10, high = 30 ];\nBox(1) = {0, 0, 0, long, 20, high};\n')
    plan = {"format": "gridforge-parameter-study", "version": "1.0", "study": box,
            "parameters": [{"name": "height", "geometry": "part", "script": "box.geo", "constant": "high", "from": 20, "to": 40},
                           {"name": "length", "geometry": "part", "script": "box.geo", "constant": "long", "from": 8, "to": 14},
                           {"name": "pull", "item": "load:0:0", "field": "x", "from": 63000, "to": 189000}],
            "cases": {"sample": 20, "seed": 1}}
    plan_file = os.path.join(HERE, "dimension.json")
    with open(plan_file, "w") as f:
        json.dump(plan, f)
    where, model, out = (os.path.join(HERE, n) for n in ("dimension-sweep", "dimension-model", "dimension-asked"))
    gf_study("trust", plan_file)
    gf_study("sweep", plan_file, "-o", where, "--jobs", "4")
    gf_study("train", where, "-o", model)
    said = json.load(open(os.path.join(model, "model.json")))
    check("the dimensions' own values are the script's", {p["name"]: p["usual"] for p in said["parameters"]}
          == {"height": 30, "length": 10, "pull": 126000}, str(said["parameters"]))
    check("held-out peak within 1 %", said["measured error"]["held out"]["peak von Mises, worst %"] < 1,
          str(said["measured error"]))
    gf_study("predict", model, "--set", "height=24", "--set", "length=13", "--set", "pull=100000", "-o", out)
    r = toolkit.Results(os.path.join(out, "results", "results.vtkhdf"),
                        json.load(open(os.path.join(out, "results", "results.json"))))
    size = r.mesh.points.max(0) - r.mesh.points.min(0)
    check("the box asked for is the box shown", abs(size - [13, 20, 24]).max() < 1e-4, str(size))
    # By hand: 100 kN over 20 x 24 mm2.
    s = r[-1].fields["STRESS"][:, 0]
    check("208.3 MPa on it by hand", abs(s / (100000 / 480) - 1).max() < 0.01, f"{s.min()} to {s.max()}")


def the_box_is_meshed_from_python():
    def of(name, change=None):
        folder = study(name)
        path = os.path.join(folder, "study.json")
        d = json.load(open(path))
        for s in d["steps"]:
            if s["kind"] == "mesh":
                s["by"] = "even-box"
                s["parameters"].update(change or {})
        json.dump(d, open(path, "w"))
        return folder

    held = of("own-mesher")
    # Another program than the one the first box was allowed to run.
    with open(os.path.join(held, "toolkits", "even-box", "run.py"), "a") as f:
        f.write("# changed\n")
    said = subprocess.run([STUDY, "run", held], capture_output=True, text=True)
    check("not run before it is allowed", said.returncode != 0 and "not been allowed" in said.stdout + said.stderr
          and not os.path.exists(os.path.join(held, "steps", "mesh", "runs", "1", "mesh.vtu")), said.stderr)
    said = subprocess.run([STUDY, "mesh-worker", os.path.join(held, "box.step"), "--recipe",
                           '{"toolkit": "even-box", "maxSize": 5, "order": 1}', "-o", os.path.join(HERE, "held.vtu"),
                           "--study", held], capture_output=True, text=True)
    check("nor by the worker itself", said.returncode != 0 and "not been allowed" in said.stderr
          and not os.path.exists(os.path.join(HERE, "held.vtu")), said.stderr)
    gf_study("trust", held)
    gf_study("run", held)
    r = Study(held).results("solve")
    # 2.5 mm bricks of a 10 x 20 x 30 mm box: 4 x 8 x 12, six tetrahedra each.
    check("4 x 8 x 12 bricks", len(r.mesh.cells[10][0]) == 6 * 4 * 8 * 12 and len(r.mesh.points) == 5 * 9 * 13,
          f"{len(r.mesh.cells[10][0])} elements, {len(r.mesh.points)} nodes")
    check("210 MPa on it, by hand", abs(r[-1].fields["STRESS"][:, 0] - 210).max() < 1e-3)
    check("the pull's group has its face's nodes", len(r.mesh.node_sets["Pulled"]) == 9 * 13,
          str({k: len(v) for k, v in r.mesh.node_sets.items()}))
    # Its edges: each one's segments add up to its own length.
    import numpy
    import vtk
    from vtk.util.numpy_support import vtk_to_numpy
    reader = vtk.vtkXMLUnstructuredGridReader()
    reader.SetFileName(os.path.join(held, "steps", "mesh", "runs", "1", "mesh.vtu"))
    reader.Update()
    grid = reader.GetOutput()
    segments = vtk_to_numpy(grid.GetFieldData().GetArray("edge segments"))
    at = vtk_to_numpy(grid.GetPoints().GetData())
    lengths = numpy.linalg.norm(at[segments[:, 1]] - at[segments[:, 2]], axis=1)
    edges = json.load(open(os.path.join(held, "steps", "mesh", "runs", "1", "mesh-job", "geometry", "geometry.json")))["edges"]
    check("the twelve edges, each as long as it is", len(edges) == 12 and all(
        abs(lengths[segments[:, 0] == n].sum() - e["length"]) < 1e-9 for n, e in enumerate(edges, 1)))
    refusing = of("own-mesher-refuses", {"order": 2})
    gf_study("trust", refusing)
    said = subprocess.run([STUDY, "run", refusing], capture_output=True, text=True)
    check("what it cannot do is said", said.returncode != 0 and "order 1" in said.stdout + said.stderr, said.stderr)

    # A mesh that does not name every face is refused by the module.
    job = toolkit.Job(os.path.join(held, "steps", "mesh", "runs", "1", "mesh-job"))
    points = [[0, 0, 0], [1, 0, 0], [0, 1, 0], [0, 0, 1]]
    sides = {k: [[0, 1, 2]] for k in range(1, 7)}
    for what, words, cells, faces in (("a face left out", "face 6", [[0, 1, 2, 3]], {k: sides[k] for k in range(1, 6)}),
                                      ("an element inside out", "inside out", [[0, 2, 1, 3]], sides)):
        try:
            job.write_mesh(points, {10: cells}, faces, mesher="none")
            why = "written"
        except toolkit.Refused as e:
            why = str(e)
        check(what + " is refused", words in why, why)


def a_missing_package_is_said_with_what_gets_it():
    ubuntu = toolkit.lacking("sklearn", "numpy", "scikit-learn", managed=True, apt=True)
    check("on Ubuntu, from its archive", "sudo apt install python3-numpy python3-sklearn" in ubuntu, ubuntu)
    other = toolkit.lacking("vtk", "vtk", "numpy", managed=True, apt=False)
    check("a Python the system looks after: never pip in it", "venv" in other and "GF_PYTHON3" in other, other)
    own = toolkit.lacking("vtk", "vtk", "numpy", managed=False, apt=True)
    check("one's own: pip", "-m pip install vtk numpy" in own, own)


the_box_by_hand()
a_missing_package_is_said_with_what_gets_it()
the_box_is_meshed_from_python()
a_model_is_trained_on_a_parameter_study()
one_mesh_is_laid_over_a_part_of_other_dimensions()
a_model_takes_a_parts_dimension()
a_study_is_changed_and_run_from_python()
what_it_cannot_do_is_refused()
how_a_script_ends_is_said()
a_field_of_the_wrong_length_is_not_written()
if not failed:  # a failed run is kept, to be looked at
    shutil.rmtree(HERE, ignore_errors=True)
print("all good" if not failed else f"{failed} failed, kept in {HERE}")
sys.exit(1 if failed else 0)
