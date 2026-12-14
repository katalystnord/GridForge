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

// For a program meant to outlive this one (ParaView, opened on results):
// started outside the job on Windows, without the signal on Linux.
void outlivesThisProcess(QProcess &p);

} // namespace gf::core
