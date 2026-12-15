// core/ProcessTree: a running child stopped, given its time, then ended.

#include "core/ProcessTree.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>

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
