# Homework before the installers (started 2026-12-15)

David, 2026-12-15, after the Windows port: "lets do our homework first,
and the new features", before the Windows installer with CalculiX
inside. The port showed where GridForge was built on Linux habits; this
is the review that came out of it, then the new features (the material
window first), then the installers.

Each step is one commit, as the window's redesign was: a failing test
first, then the change, the full suite, the sanitized suite (on the
branch, before any merge into main), then push and CI on all three
platforms. Status is kept here so the work can be picked up where it
stopped.

## 1. Rules for code that runs on every platform

Written down where every session reads them (CLAUDE.md, How this project
is run), each from a fault the port found:

- a file is closed before it is replaced, or opened by another process
  (Windows refuses to replace a file that is open);
- another program's output is read in text mode ("\r\n");
- no program is asked to stop by a signal: core/ProcessTree's askToStop;
- every child process ends with its parent (endsWithThisProcess);
- tests start compiled stand-ins, never shell scripts;
- paths and lists are joined with Qt's separators, never ":" or "/".

## 2. One way to start and stop a process

core/ProcessTree already holds the platform parts (the job object, the
parent-death signal, askToStop). What is still repeated: the stop
sequence (ask, wait, kill, wait) in each adapter, gf-study and the
window, each with its own waits; and Toolkit's version probe starts a
program that does not end with its parent. One stop function with one
grace period, used everywhere; the probe made to end with its parent.

## 3. The window in parts

src/gui/MainWindow.cpp is 4,086 lines with 83 functions; the rest of
gui/ is 1,600. Its parts that are their own subject leave it, each with
its own test, as LoadForm and FlowForm did:

| Part | Now in MainWindow | Lines |
|------|-------------------|------:|
| The results view: frames, legend, caption, camera, deformation | drawFrame, showResults, placeLegend, fitCamera, autoDeform, ... | about 500 |
| The group form | showGroupEditing | 176 |
| The contact form | showContactForm | 134 |
| The comparison form | showCompareForm | 125 |
| The step forms | showStepForm, showStepEditing | 170 |
| gf-study from the window: its runs, its status, the rows under Runs | startStudyProcess, refreshRuns, ... | about 250 |

The material form is not moved: the material window (new features,
below) replaces it.

## Then: new features

1. The material window (David, 2026-12-14): a window for choosing a
   material (FreeCAD's library and the user's own cards, searched, each
   value with where it came from); Properties keeps the name, where it
   is assigned and any value typed over the card. The plan:
   docs/material-window.md.

## Then: the installers

The Windows installer with CalculiX inside, unsigned (David,
2026-12-14). The plan, and two questions for David:
docs/windows-installer.md.

## Waiting on David

- A Stop on Windows that the toolkit can answer (where ccx had got to):
  the toolkits spec's cancel is SIGTERM, which Windows does not have; a
  stop file in the job folder, or a line on the toolkit's input, would
  be a change to the spec.

## Status

| # | Step | Status |
|---|------|--------|
| 1 | Rules for code that runs on every platform | Done: CLAUDE.md, How this project is run |
| 2 | One way to start and stop a process | Done: core::stopAndWait (asked, its grace, then ended) in the three adapters, JobRunner and the window; the version probes end with their asker |
| 3a | The results view | Done: gui/ResultsView draws the model, edges, outline, legend and caption; the legend placement, deformation factor, outline rule, shape words and narrow caption are pure functions, tested in test_results_view without a window. MainWindow.cpp 4,086 to 3,870 lines |
| 3b | The group form | Done: gui/GroupForm edits the study itself and says what it did; test_group_form drives its buttons on a copy of the box study, offscreen. The window's reopen-and-select, written out 12 times, is reopenAt and selectKey. MainWindow.cpp 3,870 to 3,700 lines |
| 3c | The contact form | Done: gui/ContactForm checks and adds a contact; test_contact_form, offscreen. A study whose contact is mortar now opens the form with mortar's rules applied (before, mortar was chosen but the friction row and a stiffness still showed). MainWindow.cpp 3,700 to 3,600 lines |
| 3d | The comparison form | Done: gui/CompareForm keeps, changes or takes out a comparison; the window runs a kept or changed one. test_compare_form, offscreen. MainWindow.cpp 3,600 to 3,530 lines |
| 3e | The step forms | Done: gui/StepForms (a new step, a kept one renamed, moved, deleted); test_step_forms, offscreen. The forms' edits connect to the window one way (connectEdits). MainWindow.cpp 3,530 to 3,400 lines |
| 3f | gf-study from the window | Done: gui/StudyProcess, the study's other steps run (StudyRun) and the status asked (StatusQuery); a gf-study line, the status's words and a run row's badge read by pure functions. test_study_process runs the stand-in sleeper and gf-study status itself. MainWindow.cpp 3,400 to 3,340 lines, 4,086 at the start |
