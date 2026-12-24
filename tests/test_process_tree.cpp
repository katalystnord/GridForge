// core/ProcessTree: a running child stopped, given its time, then ended.

#include "core/ProcessTree.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QThread>

#ifndef Q_OS_WIN
#include <csignal>
#include <sys/types.h>
#endif

#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::core;

#ifndef GF_SLEEPER
#error "GF_SLEEPER must name the stand-in sleeper"
#endif

namespace {

int failures = 0;
std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};
#define CASE(name)                           \
    void name();                             \
    static Register reg_##name(#name, name); \
    void name()
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

bool startSleeper(QProcess &p, bool ignoreStop)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (ignoreStop)
        env.insert("IGNORE_STOP", "1");
    else
        env.remove("IGNORE_STOP");
    p.setProcessEnvironment(env);
    endsWithThisProcess(p);
    p.start(GF_SLEEPER, {"60"});
    if (!p.waitForStarted(10000))
        return false;
    while (!p.canReadLine())  // set up as asked (ignoring a stop) only then
        if (!p.waitForReadyRead(10000))
            return false;
    return p.readLine().trimmed() == "ready";
}

CASE(a_program_asked_to_stop_ends_well_within_its_grace)
{
    QProcess p;
    CHECK(startSleeper(p, false));
    QElapsedTimer clock;
    clock.start();
    CHECK(stopAndWait(p, 5000));
    CHECK(clock.elapsed() < 3000);
    CHECK(p.state() == QProcess::NotRunning);
}

// A toolkit that hangs: asked, it goes on; ended once its grace is over
// (on Windows, where nothing can be asked, at once).
CASE(a_program_that_does_not_stop_when_asked_is_ended_after_its_grace)
{
    QProcess p;
    CHECK(startSleeper(p, true));
    QElapsedTimer clock;
    clock.start();
    CHECK(stopAndWait(p, 1000));
    CHECK(p.state() == QProcess::NotRunning);
#ifndef Q_OS_WIN
    CHECK(clock.elapsed() >= 900);  // given its grace
#endif
    CHECK(clock.elapsed() < 5000);
}

CASE(a_program_that_is_not_running_is_left_alone)
{
    QProcess p;
    QElapsedTimer clock;
    clock.start();
    CHECK(stopAndWait(p, 5000));
    CHECK(clock.elapsed() < 500);
}

#ifndef Q_OS_WIN
// The window closed while gf-study asks a solver its version: that one too.
CASE(what_a_program_started_is_ended_with_it)
{
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("STARTS_ANOTHER", "1");
    p.setProcessEnvironment(env);
    inItsOwnGroup(p);
    p.start(GF_SLEEPER, {"60"});
    CHECK(p.waitForStarted(10000));
    while (!p.canReadLine() && p.waitForReadyRead(10000)) {
    }
    const pid_t other = pid_t(p.readLine().trimmed().toInt());
    CHECK(other > 0 && ::kill(other, 0) == 0);
    endWithItsOwn(p);
    CHECK(p.waitForFinished(5000));
    // Gone, or ended and only waiting to be noted by whoever inherits it.
    auto running = [other] {
        if (::kill(other, 0) != 0)
            return false;
        QProcess state;
        state.start("ps", {"-o", "stat=", "-p", QString::number(other)});
        state.waitForFinished(5000);
        const QByteArray said = state.readAllStandardOutput().trimmed();
        return !said.isEmpty() && !said.startsWith('Z');
    };
    QElapsedTimer clock;
    clock.start();
    while (running() && clock.elapsed() < 3000)
        QThread::msleep(20);
    CHECK(!running());
    if (other > 0 && running())
        ::kill(other, SIGKILL);
}
#endif

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
