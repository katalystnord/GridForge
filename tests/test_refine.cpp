// Meshing by a solve's error until its result settles (core/Refine): the
// steps each pass adds to a study, and when the passes stop.

#include "core/Refine.h"

#include <QJsonArray>

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::core;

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
#define CASE(name)                                  \
    void name();                                    \
    static Register reg_##name(#name, name);        \
    void name()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

QJsonObject study()
{
    return QJsonObject{
        {"format", "gridforge-study"},
        {"version", "1.0"},
        {"steps",
         QJsonArray{QJsonObject{{"id", "part"}, {"kind", "input"}, {"file", "box.step"}},
                    QJsonObject{{"id", "mesh"},
                                {"kind", "mesh"},
                                {"by", "gridforge"},
                                {"inputs", QJsonObject{{"geometry", "part.file"}}},
                                {"parameters", QJsonObject{{"maxSize", 5}, {"order", 2}}}},
                    QJsonObject{{"id", "solve"},
                                {"kind", "solve"},
                                {"by", QJsonObject{{"toolkit", "calculix"}}},
                                {"inputs", QJsonObject{{"mesh", "mesh.mesh"}}},
                                {"parameters", QJsonObject{{"kind", "structural.static"}}}}}},
        {"setup", QJsonObject{{"units", "mm-N-s"}}}};
}

} // namespace

CASE(a_pass_adds_a_mesh_sized_by_the_solve_and_a_solve_on_it)
{
    QString mesh, solve, error;
    const QJsonObject once = withRefinePass(study(), "solve", 5, &mesh, &solve, &error);
    CHECK(error.isEmpty() && mesh == "refine-1" && solve == "refine-1-solve");
    const QJsonArray steps = once["steps"].toArray();
    CHECK(steps.size() == 5);
    CHECK(steps.size() == 5
          && steps[3].toObject()
                 == (QJsonObject{{"id", "refine-1"},
                                 {"kind", "mesh"},
                                 {"by", "gridforge"},
                                 {"inputs", QJsonObject{{"geometry", "part.file"}, {"sizeFrom", "solve.results"}}},
                                 {"parameters", QJsonObject{{"maxSize", 5}, {"order", 2}, {"targetError", 5}}}}));
    CHECK(steps.size() == 5
          && steps[4].toObject()
                 == (QJsonObject{{"id", "refine-1-solve"},
                                 {"kind", "solve"},
                                 {"by", QJsonObject{{"toolkit", "calculix"}}},
                                 {"inputs", QJsonObject{{"mesh", "refine-1.mesh"}}},
                                 {"parameters", QJsonObject{{"kind", "structural.static"}}}}));
    CHECK(once["setup"] == study()["setup"]);
    // The next pass from that solve: refine-2, from refine-1's mesh step
    // (its parameters, its own sizeFrom replaced), the target as given.
    const QJsonObject twice = withRefinePass(once, "refine-1-solve", 3, &mesh, &solve, &error);
    CHECK(error.isEmpty() && mesh == "refine-2" && solve == "refine-2-solve");
    const QJsonObject second = twice["steps"].toArray().at(5).toObject();
    CHECK(second["inputs"].toObject() == (QJsonObject{{"geometry", "part.file"}, {"sizeFrom", "refine-1-solve.results"}}));
    CHECK(second["parameters"].toObject()["targetError"] == 3);
    // Faults by name.
    CHECK(withRefinePass(study(), "mesh", 5, &mesh, &solve, &error).isEmpty()
          && error == "mesh is a mesh step; a pass starts from a solve");
    CHECK(withRefinePass(study(), "nothing", 5, &mesh, &solve, &error).isEmpty()
          && error == "the study has no step nothing");
    CHECK(withRefinePass(study(), "solve", 0, &mesh, &solve, &error).isEmpty()
          && error == "the target error is a percentage above 0; not 0");
}

CASE(a_study_that_asks_for_no_stress_error_is_made_to)
{
    // As every study made before 2026-12-23 was: a mesh sized by the error
    // was then refused, after the first solve.
    QJsonObject s = study();
    const QJsonObject pull{{"name", "Pull"}, {"kind", "static"}, {"output", QJsonArray{"displacement", "stress"}}};
    const QJsonObject modes{{"name", "Modes"}, {"kind", "frequency"}, {"output", QJsonArray{"displacement"}}};
    s["setup"] = QJsonObject{{"units", "mm-N-s"}, {"steps", QJsonArray{pull, modes}}};
    const QJsonObject asked = withStressError(s);
    const QJsonArray steps = asked.value("setup").toObject().value("steps").toArray();
    CHECK(steps.at(0).toObject().value("output").toArray() == (QJsonArray{"displacement", "stress", "stress error"}));
    CHECK(steps.at(1).toObject() == modes);  // no stress there, so no error of it
    CHECK(asked.value("steps") == s.value("steps"));
    CHECK(withStressError(asked) == asked);  // asked once
}

CASE(a_study_without_a_stress_is_not_refined)
{
    // Before, it was solved whole first, and then refused (review 2026-12-23).
    Setup s;
    CHECK(whyNotRefined(s).isEmpty());
    AnalysisStep step;
    step.name = "Pull";
    step.kind = "static";
    s.steps = {step};
    CHECK(whyNotRefined(s).isEmpty());
    step.name = "Water";
    for (const char *kind : {"flow", "heat", "frequency", "buckle"}) {
        step.kind = kind;
        s.steps = {step};
        CHECK(whyNotRefined(s)
              == QString("refining goes by the stress, and the study's last step, Water (%1), gives none to go by")
                     .arg(kind));
    }
}

CASE(a_stress_that_comes_and_goes_is_not_refined_by_its_last_moment)
{
    AnalysisStep step;
    step.name = "Quench";
    step.kind = "thermal stress";
    Setup s;
    s.steps = {step};
    CHECK(whyNotRefined(s).isEmpty());
    s.steps[0].overTime = gf::core::OverTime{10, 1, false, {}, 1};
    CHECK(whyNotRefined(s)
          == "refining goes by the stress at the end, and in Quench, over time, it is largest somewhere on the way there");
}

CASE(the_passes_stop_when_no_node_is_over_the_target)
{
    const std::vector<RefinePass> passes{{"solve", 508, 210, 0, 3.2}};
    const RefineVerdict v = refineVerdict(passes, 5, 0.01, 3, "MPa");
    CHECK(!v.again && v.why == "every node's error is under 5 % (3.2 % at most)");
}

CASE(the_passes_stop_when_the_peak_settles)
{
    std::vector<RefinePass> passes{{"solve", 508, 200, 40, 12}, {"refine-1-solve", 1900, 240, 10, 7}};
    RefineVerdict v = refineVerdict(passes, 5, 0.01, 3, "MPa");
    CHECK(v.again && v.why == "the peak moved 20 % (200 to 240 MPa)");
    passes.push_back({"refine-2-solve", 5200, 241.2, 4, 6});
    v = refineVerdict(passes, 5, 0.01, 3, "MPa");
    CHECK(!v.again && v.why == "the peak settled: 241.2 MPa, 0.5 % from the pass before");
}

CASE(the_passes_stop_at_the_most_asked)
{
    const std::vector<RefinePass> passes{
        {"solve", 508, 100, 40, 12}, {"refine-1-solve", 1900, 150, 30, 11}, {"refine-2-solve", 5200, 200, 20, 10}};
    const RefineVerdict v = refineVerdict(passes, 5, 0.01, 2, "MPa");
    CHECK(!v.again && v.why == "2 passes made, the most asked; the peak still moved 33 % (150 to 200 MPa)");
}

CASE(the_passes_are_said_and_three_say_how_the_peak_converges)
{
    // 100, 150, 175 over nodes 1000, 8000, 64000 (a ratio of 2 in size each
    // time): R = 25 / 50 = 0.5, converging at order 1, 200 at zero size.
    const std::vector<RefinePass> passes{{"solve", 1000, 100, 40, 12.5},
                                         {"refine-1-solve", 8000, 150, 30, 11},
                                         {"refine-2-solve", 64000, 175, 2, 6.25}};
    const QStringList lines = refineSummary(passes, 5, "MPa");
    CHECK(lines.size() == 4);
    CHECK(lines.value(0) == "solve: 1000 nodes, peak 100 MPa, 40 nodes over 5 % (12.5 % at most)");
    CHECK(lines.value(2) == "refine-2-solve: 64000 nodes, peak 175 MPa, 2 nodes over 5 % (6.25 % at most)");
    CHECK(lines.value(3).startsWith("peak von Mises stress: 175 MPa on the finest mesh; converging (order 1"));
    CHECK(lines.value(3).contains("200 MPa at zero element size"));
    std::printf("  (%s)\n", qPrintable(lines.value(3)));
}

int main()
{
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
