#include "core/ProcessTree.h"

#include <QProcess>

#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <csignal>
#include <sys/types.h>
#include <unistd.h>
#ifdef Q_OS_LINUX
#include <sys/prctl.h>
#endif
#endif

namespace gf::core {

void endChildrenWithThisProcess()
{
#ifdef Q_OS_WIN
    // Never closed: the handle goes when the process does, and the job's
    // processes with it. Breakaway allowed, for a program meant to outlive
    // this one (outlivesThisProcess).
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job)
        return;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits)
        || !AssignProcessToJobObject(job, GetCurrentProcess()))
        CloseHandle(job);
#endif
}

void endsWithThisProcess(QProcess &p)
{
#ifdef Q_OS_LINUX
    // In the child, between fork and exec. The signal comes when the
    // thread that started it ends: QProcess starts it from this one.
    p.setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGKILL); });
#else
    (void)p;
#endif
}

void inItsOwnGroup(QProcess &p)
{
#ifdef Q_OS_WIN
    (void)p;
#else
    p.setChildProcessModifier([] {
        ::setpgid(0, 0);
#ifdef Q_OS_LINUX
        ::prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
    });
#endif
}

void endWithItsOwn(QProcess &p)
{
#ifndef Q_OS_WIN
    if (const qint64 id = p.processId(); id > 0)
        ::kill(pid_t(-id), SIGKILL);
#endif
    p.kill();  // and by itself, had it no group yet
}

void askToStop(QProcess &p)
{
#ifdef Q_OS_WIN
    p.kill();
#else
    p.terminate();
#endif
}

bool stopAndWait(QProcess &p, int graceMs)
{
    if (p.state() == QProcess::NotRunning)
        return true;
    askToStop(p);
    if (p.waitForFinished(graceMs))
        return true;
    p.kill();
    return p.waitForFinished(5000) || p.state() == QProcess::NotRunning;
}

void outlivesThisProcess(QProcess &p)
{
#ifdef Q_OS_WIN
    p.setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments *args) { args->flags |= CREATE_BREAKAWAY_FROM_JOB; });
#else
    (void)p;
#endif
}

} // namespace gf::core
