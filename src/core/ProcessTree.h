#pragma once

// A program's children end with it, however it ends (ports, 2026-12-14).
// Stopping a toolkit ends its adapter; the solver the adapter started must
// end too, not go on solving and holding the job's files open.
//
// Windows: endChildrenWithThisProcess() puts the program in a job object
// that ends every process in it when the program's last handle to it
// closes, which is when the program ends; its children join it as they
// start. Linux: endsWithThisProcess() asks the kernel to end each child
// when this process ends (PR_SET_PDEATHSIG). macOS has neither: there a
// toolkit is asked to stop by SIGTERM, which the adapters pass on.

class QProcess;

namespace gf::core {

// Once, first thing in main: Windows only; nothing elsewhere.
void endChildrenWithThisProcess();

// Before each p.start(): Linux only; nothing elsewhere.
void endsWithThisProcess(QProcess &p);

// Instead of endsWithThisProcess, for a child that will be ended at once and
// not asked: it is given a process group of its own (Linux, macOS), so that
// endWithItsOwn(p) ends what it started too. Ended alone while it started a
// solver to ask its version, gf-study left that child waiting for good: Qt
// holds a new child until its parent has noted it (2026-12-24). On Windows
// its job object does the same.
void inItsOwnGroup(QProcess &p);
void endWithItsOwn(QProcess &p);

// Asks p to stop: SIGTERM on Linux and macOS, which a toolkit answers by
// stopping its solver, keeping its files and saying where it had got to
// (toolkits spec 5). Windows cannot ask a console program anything:
// there p is ended, and with it all it started (endChildrenWithThisProcess
// in p). Its files stay as they were, as after any cancel.
void askToStop(QProcess &p);

// Asks p to stop, gives it graceMs to end of itself, then ends it; waits
// until it has. The one way a running child is stopped and waited for (a
// toolkit's solver, gf-study's steps, a toolkit by the window): each had
// its own waits before. True once p is not running.
bool stopAndWait(QProcess &p, int graceMs);

// For a program meant to outlive this one (ParaView, opened on results):
// started outside the job on Windows, without the signal on Linux.
void outlivesThisProcess(QProcess &p);

} // namespace gf::core
