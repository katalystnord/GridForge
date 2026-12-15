// gui/StudyProcess: gf-study from the window, apart from it. Its lines
// read (a step's own, its tool's detail, a problem, refine's verdict), its
// status read into each step's words and the badge they earn, and the two
// processes: the study's other steps run (stopped when asked), and the
// status asked (asked again once if asked while it runs).

#include "gui/StudyProcess.h"
#include "box_study.h"

#include <QCoreApplication>
#include <QElapsedTimer>

#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::gui;

#ifndef GF_SLEEPER
#error "GF_SLEEPER must name the stand-in sleeper"
#endif
#ifndef GF_STUDY_PROGRAM
#error "GF_STUDY_PROGRAM must name gf-study"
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

// The event loop turned until `done`, or `ms` have passed.
bool waitFor(const std::function<bool()> &done, int ms)
{
    QElapsedTimer clock;
    clock.start();
    while (!done() && clock.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    return done();
}

CASE(a_steps_own_line_leads_and_its_tools_lines_are_detail)
{
    const StudyLine own = readStudyLine("mesh: meshing box.step");
    CHECK(!own.problem && !own.detail);
    const StudyLine tool = readStudyLine("solve:   12%  step 1, increment 1");
    CHECK(!tool.problem && tool.detail);
    const StudyLine bad = readStudyLine("gf-study: no study.json in /x");
    CHECK(bad.problem);
    const StudyLine verdict = readStudyLine("refine: stopped: the peak settled within 2 %");
    CHECK(verdict.verdict == "the peak settled within 2 %");
    CHECK(readStudyLine("refine: pass 2").verdict.isEmpty());
}

CASE(the_status_gives_each_step_its_words)
{
    const std::map<QString, QString> said = readStatus("part: up to date (run 1)\nmesh: out of date: box.step changed\n\n");
    CHECK(said.size() == 2);
    CHECK(said.at("part") == "up to date (run 1)");
    CHECK(said.at("mesh") == "out of date: box.step changed");
}

// The checklist's badges: up to date green, to run amber, anything else
// (its state not taken) red.
CASE(a_run_rows_words_earn_its_badge)
{
    CHECK(runMark("up to date (run 3)") == RunMark::Done);
    CHECK(runMark("not run yet") == RunMark::Pending);
    CHECK(runMark("out of date: box.step changed") == RunMark::Pending);
    CHECK(runMark("runs after mesh") == RunMark::Pending);
    CHECK(runMark("run 2 failed") == RunMark::Pending);
    CHECK(runMark("not known: gf-study cannot be started") == RunMark::Problem);
}

CASE(the_studys_other_steps_run_and_their_lines_and_end_are_said)
{
    StudyRun run;
    std::vector<StudyLine> lines;
    int ended = -2;
    QObject::connect(&run, &StudyRun::line, [&](const StudyLine &l) { lines.push_back(l); });
    QObject::connect(&run, &StudyRun::finished, [&](int code) { ended = code; });
    run.start(GF_SLEEPER, {"1"}, "/a/study");
    CHECK(run.running() && run.folder() == "/a/study");
    CHECK(waitFor([&] { return ended != -2; }, 10000));
    CHECK(ended == 0 && !run.running() && !run.stopped());
    CHECK(lines.size() == 1 && lines[0].text == "ready");
}

CASE(the_studys_other_steps_stop_when_asked)
{
    StudyRun run;
    int ended = -2;
    QObject::connect(&run, &StudyRun::finished, [&](int code) { ended = code; });
    run.start(GF_SLEEPER, {"60"}, "/a/study");
    CHECK(waitFor([&] { return run.running(); }, 5000));
    run.stop();
    CHECK(run.stopped());
    CHECK(waitFor([&] { return ended != -2; }, 10000));
    CHECK(!run.running());
}

CASE(the_status_is_asked_and_answered_for_each_step)
{
    BoxStudy box;
    StatusQuery query;
    std::map<QString, QString> said;
    QString answeredFor;
    int answers = 0;
    QObject::connect(&query, &StatusQuery::answered,
                     [&](const QString &folder, const std::map<QString, QString> &s, int, const QString &) {
                         answeredFor = folder;
                         said = s;
                         ++answers;
                     });
    query.ask(GF_STUDY_PROGRAM, box.folder);
    query.ask(GF_STUDY_PROGRAM, box.folder);  // while it runs: once more, after
    CHECK(waitFor([&] { return answers == 2; }, 60000));
    CHECK(answeredFor == box.folder);
    // The steps that run; an input step has no state of its own.
    CHECK(said.size() == 2 && said["mesh"] == "not run yet" && said["solve"] == "runs after mesh");
    QCoreApplication::processEvents();
    CHECK(answers == 2);  // asked twice while busy is still once more
}

CASE(a_status_from_a_program_not_there_is_answered_not_known)
{
    StatusQuery query;
    int code = 0;
    QString err;
    bool answered = false;
    QObject::connect(&query, &StatusQuery::answered,
                     [&](const QString &, const std::map<QString, QString> &, int c, const QString &e) {
                         code = c;
                         err = e;
                         answered = true;
                     });
    query.ask("/no/such/gf-study", "/a/study");
    CHECK(waitFor([&] { return answered; }, 10000));
    CHECK(code != 0 && err.contains("cannot be started"));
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
