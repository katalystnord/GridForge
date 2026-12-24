# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A GridForge study from Python: its values read and changed, run, and its
results read.

    from gridforge.study import Study

    study = Study("plate")
    study["load:0:0", "y"] = 3000
    study.run()
    print(study.results()[-1].fields["von Mises stress (derived)"].max())

Everything is done by gf-study, so a study run from here is the study the
window shows: the same steps, runs and records. gf-study is found beside
this module's GridForge, else on PATH, or where GF_STUDY names it.
"""
import json
import os
import shutil
import subprocess
from typing import NamedTuple

from gridforge.toolkit import Results


class StudyError(Exception):
    """What gf-study said was wrong."""


class Value(NamedTuple):
    """A number of a study: its item and field, as the window's Properties
    know them; what it is, in words; its unit; its value; and whether that is
    its material card's, none being typed in the study."""

    item: str
    field: str
    title: str
    label: str
    unit: str
    value: float
    from_card: bool = False


def program():
    """The gf-study used."""
    name = "gf-study.exe" if os.name == "nt" else "gf-study"
    named = os.environ.get("GF_STUDY")
    # Installed: lib/gridforge/python/gridforge/study.py, and bin/gf-study.
    beside = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), *[".."] * 4, "bin", name))
    if named:
        found = shutil.which(named)
    else:
        found = beside if os.path.isfile(beside) else shutil.which("gf-study")
    if not found:
        raise StudyError(f"gf-study is not found{f' at {named}' if named else ''}: name it in GF_STUDY")
    return found


def _gf_study(*arguments, line=None):
    """Runs gf-study; what it says, a line at a time to `line` if given."""
    said = []
    with subprocess.Popen([program(), *arguments], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                          encoding="utf-8", errors="replace") as p:
        try:
            for text in p.stdout:
                said.append(text.rstrip("\n"))
                if line:
                    line(said[-1])
        except BaseException:
            p.terminate()  # it stops its solver, as from the window
            raise
    if p.returncode != 0:
        wrong = [text for text in said if text.startswith("gf-study: ")]
        raise StudyError("\n".join(wrong or said[-5:]) or f"gf-study ended with exit code {p.returncode}")
    return said


class Study:
    """A study's folder. Its numbers are read and set by item and field:
    study["mesh:mesh", "maxSize"] = 2. Setting one writes study.json, as Apply
    in the window does; numbers() lists what there is.
    """

    def __init__(self, folder):
        self.folder = os.path.abspath(folder)
        if not os.path.isfile(os.path.join(self.folder, "study.json")):
            raise StudyError(f"{self.folder}: no study.json there")

    def _numbers(self):
        listed = json.loads("\n".join(_gf_study("parameters", self.folder, "--json")))
        return {(v["item"], v["field"]): Value(**{k.replace(" ", "_"): x for k, x in v.items()}) for v in listed}

    def __getitem__(self, key):
        numbers = self._numbers()
        if key not in numbers:
            raise StudyError(f"the study has no {key}; numbers() lists what it has")
        return numbers[key].value

    def __setitem__(self, key, value):
        item, field = key
        _gf_study("set", self.folder, item, field, repr(float(value)))

    def numbers(self):
        """Every number, a Value each."""
        return list(self._numbers().values())

    def copy(self, folder):
        """The study copied to a new folder, without its runs."""
        folder = os.path.abspath(folder)
        if os.path.exists(folder):
            raise StudyError(f"{folder} is there already")
        shutil.copytree(self.folder, folder,
                        ignore=lambda at, names: ["steps"] if os.path.samefile(at, self.folder) else [])
        return Study(folder)

    def run(self, line=None, again=(), jobs=None):
        """Runs what is not up to date. `line` is given each line said
        (print shows them); `again` names steps to run though up to date."""
        extra = [a for step in again for a in ("--again", step)] + (["--jobs", str(jobs)] if jobs else [])
        _gf_study("run", self.folder, *extra, line=line)

    def status(self):
        """Each step's state, in words: {"mesh": "up to date (run 1)", ...}."""
        return dict(said.split(": ", 1) for said in _gf_study("status", self.folder) if ": " in said)

    def results(self, step=None):
        """The latest results of a step; else of the last that has any."""
        with open(os.path.join(self.folder, "study.json"), encoding="utf-8") as f:
            steps = [s["id"] for s in json.load(f)["steps"] if s["kind"] in ("solve", "derive")]
        if step is not None and step not in steps:
            raise StudyError(f'"{step}" is no solve or derive step of the study; those are: {", ".join(steps)}')
        for name in [step] if step else reversed(steps):
            runs = os.path.join(self.folder, "steps", name, "runs")
            for n in sorted((int(n) for n in os.listdir(runs) if n.isdigit()) if os.path.isdir(runs) else [], reverse=True):
                file = os.path.join(runs, str(n), "results", "results.vtkhdf")
                if os.path.isfile(file) and _kept(os.path.join(runs, str(n), "run.json")):
                    report = {}
                    beside = os.path.join(runs, str(n), "results", "results.json")
                    if os.path.isfile(beside):
                        with open(beside, encoding="utf-8") as f:
                            report = json.load(f)
                    return Results(file, report)
        raise StudyError(f"{step or 'the study'} has no results yet: run it first")


def _kept(record):
    """Whether the run was finished, and its record not one that did not
    repeat its last (study spec 2.3)."""
    try:
        with open(record, encoding="utf-8") as f:
            return json.load(f).get("repeated", {}).get("same", True)
    except (OSError, ValueError):
        return False
