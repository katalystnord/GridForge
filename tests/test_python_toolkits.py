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

os.makedirs(OUT, exist_ok=True)
HERE = tempfile.mkdtemp(prefix="run-", dir=OUT)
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


the_box_by_hand()
what_it_cannot_do_is_refused()
how_a_script_ends_is_said()
a_field_of_the_wrong_length_is_not_written()
print("all good" if not failed else f"{failed} failed")
sys.exit(1 if failed else 0)
