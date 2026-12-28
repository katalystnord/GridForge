// A parameter study's plan (core/Sweep): read, its cases, and a case's
// study.json. Pure; the running of it is tested through gf-study.

#include "core/Sweep.h"

#include <QJsonArray>
#include <QJsonDocument>

#include <cmath>
#include <cstdio>
#include <functional>
#include <set>

using namespace gf::core;

namespace {
int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

QJsonObject json(const QByteArray &text) { return QJsonDocument::fromJson(text).object(); }

Sweep plan(const char *parameters, const char *cases, QString *error)
{
    return readSweep(json(QByteArray(R"({"format": "gridforge-parameter-study", "version": "1.0", "study": "s",
        "parameters": )") + parameters + R"(, "cases": )" + cases + "}"), error);
}

const char *two = R"([{"name": "force", "item": "load:0:0", "field": "y", "values": [1, 2]},
                      {"name": "size", "item": "mesh:mesh", "field": "maxSize", "from": 1, "to": 3, "steps": 3}])";
const char *ranges = R"([{"name": "force", "item": "load:0:0", "field": "y", "from": 10, "to": 20},
                         {"name": "r", "geometry": "part", "script": "p.geo", "constant": "r", "from": 0, "to": 1}])";

void every_combination_the_last_changing_fastest()
{
    QString error;
    const auto cases = sweepCases(plan(two, R"("all")", &error));
    CHECK(error.isEmpty() && cases.size() == 6);
    CHECK(cases == (std::vector<std::vector<double>>{{1, 1}, {1, 2}, {1, 3}, {2, 1}, {2, 2}, {2, 3}}));
}

void listed_cases_take_one_value_of_each()
{
    QString error;
    plan(two, R"("listed")", &error);
    CHECK(error == "listed cases take one value of each parameter: \"force\" has 2, \"size\" has 3");
    const auto cases = sweepCases(plan(R"([{"name": "a", "item": "i", "field": "x", "values": [1, 2]},
        {"name": "b", "item": "i", "field": "y", "values": [5, 7]}])", R"("listed")", &error));
    CHECK(error.isEmpty() && cases == (std::vector<std::vector<double>>{{1, 5}, {2, 7}}));
}

// A Latin hypercube: one case in each tenth of each range; the same seed
// the same cases, on every computer (the first is written here), another
// seed others.
void sampled_cases_fill_each_range_evenly_and_repeat()
{
    QString error;
    const Sweep s = plan(ranges, R"({"sample": 10, "seed": 7})", &error);
    const auto cases = sweepCases(s);
    CHECK(error.isEmpty() && cases.size() == 10);
    std::set<int> force, radius;
    for (const auto &c : cases) {
        CHECK(c[0] >= 10 && c[0] < 20 && c[1] >= 0 && c[1] < 1);
        force.insert(int(std::floor(c[0] - 10)));
        radius.insert(int(std::floor(c[1] * 10)));
    }
    CHECK(force.size() == 10 && radius.size() == 10);
    CHECK(sweepCases(s) == cases);
    CHECK(sweepCases(plan(ranges, R"({"sample": 10, "seed": 8})", &error)) != cases);
    std::printf("  (seed 7's first case: %.17g, %.17g)\n", cases[0][0], cases[0][1]);
    CHECK(cases[0][0] == 10.717905684649004 && cases[0][1] == 0.6666964732171528);
}

void a_plan_that_cannot_be_run_is_refused_by_name()
{
    auto why = [](const char *parameters, const char *cases = R"("all")") {
        QString e;
        plan(parameters, cases, &e);
        return e;
    };
    CHECK(why("[]") == "no \"parameters\"");
    CHECK(why(R"([{"item": "a", "field": "b", "values": [1]}])") == "parameters[0]: no \"name\"");
    CHECK(why(R"([{"name": "a", "values": [1]}])").startsWith("parameter \"a\": says an \"item\" and its \"field\", or"));
    CHECK(why(R"([{"name": "a", "item": "i", "field": "x", "value": [1]}])") == "parameter \"a\": \"value\" is not known");
    CHECK(why(R"([{"name": "a", "item": "i", "field": "x", "from": 2, "to": 1, "steps": 3}])")
          == "parameter \"a\": \"from\" is not below \"to\"");
    CHECK(why(R"([{"name": "a", "item": "i", "field": "x", "values": [1]}, {"name": "a", "item": "j", "field": "x", "values": [1]}])")
          == "two parameters are named \"a\"");
    CHECK(why(R"([{"name": "a", "item": "i", "field": "x", "values": [1]}, {"name": "b", "item": "i", "field": "x", "values": [1]}])")
          == "parameter \"b\" sets what one before it does");
    CHECK(why(two, R"({"sample": 5})") == "parameter \"force\": sampled cases take a range, \"from\" and \"to\", not \"values\"");
    CHECK(why(two, R"("some")") == "\"cases\" is \"all\", \"listed\" or {\"sample\": how many}");
    CHECK(why(R"([{"name": "a", "item": "i", "field": "x", "from": 0, "to": 1, "steps": 200},
                  {"name": "b", "item": "i", "field": "y", "from": 0, "to": 1, "steps": 200}])")
          == "40000 combinations; at most 10000");
    QString e;
    readSweep(json(R"({"format": "gridforge-study"})"), &e);
    CHECK(e.startsWith("not a parameter study"));
}

void a_cases_study_has_its_values_set()
{
    const QJsonObject study = json(R"({"format": "gridforge-study", "version": "1.0",
        "setup": {"units": "mm-N-s", "steps": [{"name": "Pull", "kind": "static", "loads": [
            {"group": "End", "force": {"y": 2500}}]}]},
        "steps": [{"id": "part", "kind": "input", "file": "p.step"},
                  {"id": "mesh", "kind": "mesh", "by": "gridforge", "parameters": {"maxSize": 3}}]})");
    QString error;
    const Sweep s = plan(two, R"("all")", &error);
    const QJsonObject made = caseStudy(study, s, {1000, 1.5}, &error);
    CHECK(error.isEmpty());
    const QJsonObject load = made["setup"].toObject()["steps"].toArray()[0].toObject()["loads"].toArray()[0].toObject();
    CHECK(load["force"].toObject()["y"].toDouble() == 1000);
    CHECK(made["steps"].toArray()[1].toObject()["parameters"].toObject()["maxSize"].toDouble() == 1.5);
    CHECK(made["steps"].toArray()[0] == study["steps"].toArray()[0]);
    const Sweep wrong = plan(R"([{"name": "force", "item": "load:0:5", "field": "y", "values": [1]}])", R"("all")", &error);
    CHECK(caseStudy(study, wrong, {1}, &error).isEmpty() && error.startsWith("parameter \"force\": "));
}

void a_plan_written_is_read_the_same()
{
    QString error;
    for (const char *cases : {R"("all")", R"({"sample": 4, "seed": 3})"}) {
        const Sweep s = plan(cases[0] == '{' ? ranges : two, cases, &error);
        const Sweep again = readSweep(sweepJson(s), &error);
        CHECK(error.isEmpty() && sweepCases(again) == sweepCases(s) && again.study == "s");
        CHECK(again.parameters.size() == 2 && again.parameters[1].script == s.parameters[1].script);
        // Each from still fluid, if it was to be (review 2026-12-28).
        Sweep still = s;
        still.nearest = false;
        CHECK(s.nearest && again.nearest && !readSweep(sweepJson(still), &error).nearest && error.isEmpty());
    }
}

void a_scripts_constants_are_those_it_lets_be_set()
{
    const auto c = scriptConstants("// DefineConstant[ no = 1 ];\nr = 3;\n/* DefineConstant[ nor = 1 ]; */\n"
                                   "DefineConstant[ a = 2.5, b = {4, Name \"size, of // it\", Choices{1, 2}},\n"
                                   "  c = 2*r ];\nDefineConstant[ d ];\nBox(1) = {0, 0, 0, a, b, c};\n");
    CHECK(c.size() == 4);
    if (c.size() != 4)
        return;
    CHECK(c[0].name == "a" && c[0].number && c[0].value == 2.5);
    CHECK(c[1].name == "b" && c[1].number && c[1].value == 4);
    CHECK(c[2].name == "c" && !c[2].number && c[3].name == "d" && !c[3].number);
    CHECK(scriptConstants("r = 3;").empty());
}

void values_are_read_as_typed()
{
    SweepParameter p;
    QString e;
    CHECK(readValues("1000, 2000 3e3;-4", false, &p, &e) && p.values == (std::vector<double>{1000, 2000, 3000, -4}));
    CHECK(readValues(" 1 to 2 in 5 ", false, &p, &e) && p.values == (std::vector<double>{1, 1.25, 1.5, 1.75, 2}));
    CHECK(readValues("1.5 to 3.5", true, &p, &e) && p.from == 1.5 && p.to == 3.5 && p.values.empty());
    CHECK(!readValues("1 to 2", false, &p, &e) && e == "in how many values? 1 to 2 in 5");
    CHECK(!readValues("1, 2", true, &p, &e) && e == "sampled cases take a range: 1000 to 3000");
    CHECK(!readValues("3 to 1 in 4", false, &p, &e) && e == "3 is not below 1");
    CHECK(!readValues("1, two", false, &p, &e) && e == "\"two\" is not a number" && p.values.empty());
    CHECK(!readValues("", false, &p, &e) && e.startsWith("no values yet"));
    CHECK(!readValues("0,5", false, &p, &e) && e.startsWith("\"0,5\" can be one number or two") && p.values.empty());
}

void a_quantity_is_drawn_in_lines_along_one_parameter()
{
    SweepTable t;
    t.parameters = {"r (mm)", "F (N)"};
    t.plan = json(R"({"cases": "all", "parameters": [{"name": "r"}, {"name": "F"}]})");
    int n = 0;
    for (double r : {3.0, 2.0})
        for (double f : {100.0, 200.0})
            t.cases.push_back({++n, "", {r, f}, "solved", "", {{"stress", f / r}}});
    t.cases[1].gave.clear();  // a failed one has no point
    auto s = sweepSeries(t, 0, "stress");
    CHECK(s.size() == 2 && s[0].name == "100 N" && s[1].name == "200 N" && s[0].joined);
    CHECK(s[0].points.size() == 2 && s[0].points[0].x == 2 && s[0].points[0].number == 3 && s[0].points[0].y == 50);
    CHECK(s[1].points.size() == 1 && s[1].points[0].number == 4);
    t.plan["cases"] = json(R"({"sample": 4})");
    s = sweepSeries(t, 0, "stress");
    CHECK(s.size() == 1 && s[0].points.size() == 3 && !s[0].joined && s[0].name.isEmpty());
    CHECK(sweepSeries(t, -1, "stress").empty() && sweepSeries(t, 0, "none").empty());
}

void a_table_line_quotes_what_needs_it()
{
    CHECK(tableNumber(200000) == "200000" && tableNumber(-3) == "-3" && tableNumber(0.1) == "0.1");
    CHECK(csvLine({"1", "a, b", "say \"no\"", "x"}) == "1,\"a, b\",\"say \"\"no\"\"\",x\n");
}
} // namespace

// Which case a flow is begun from: the middle one first, each other from
// one before it, the nearest, whatever the inputs' units.
void a_flow_is_begun_from_its_nearest_solved_case()
{
    using gf::core::sweepStarts;
    // Five speeds: the middle, then the ends from it, then those between from
    // the nearer of the first two (equally near: the earlier).
    const gf::core::SweepStarts five = sweepStarts({{1}, {2}, {3}, {4}, {5}});
    CHECK((five.order == std::vector<int>{2, 0, 4, 1, 3}));
    CHECK((five.from == std::vector<int>{2, 2, -1, 2, 2}));
    // Two inputs count by their ranges, whatever their units: in millimetres or
    // kilometres, the same.
    const gf::core::SweepStarts two = sweepStarts({{0, 0}, {0, 1000}, {1, 0}, {1, 1000}, {0.4, 500}, {0.2, 900}, {0.1, 100}});
    CHECK(two.order.front() == 4 && two.from[4] == -1 && two.from[0] == 4 && two.from[6] == 0 && two.from[5] == 4);
    CHECK(sweepStarts({{0, 0}, {0, 1e-3}, {1, 0}, {1, 1e-3}, {0.4, 5e-4}, {0.2, 9e-4}, {0.1, 1e-4}}).from == two.from);
    // Every case once, from one begun before it, and in few rounds.
    std::vector<std::vector<double>> many;
    for (int a = 0; a < 8; ++a)
        for (int b = 0; b < 8; ++b)
            many.push_back({double(a), b * 1e-6});
    const gf::core::SweepStarts m = sweepStarts(many);
    std::vector<int> round(many.size(), -1);
    CHECK(m.order.size() == 64);
    int most = 0;
    for (int k : m.order) {
        CHECK(round[size_t(k)] == -1);
        const int from = m.from[size_t(k)];
        CHECK(from < 0 ? k == m.order.front() : round[size_t(from)] >= 0);
        round[size_t(k)] = from < 0 ? 0 : round[size_t(from)] + 1;
        most = std::max(most, round[size_t(k)]);
    }
    CHECK(most <= 6);
    CHECK(sweepStarts({}).order.empty() && sweepStarts({{7}, {7}}).from == (std::vector<int>{-1, 0}));
}

void the_speeds_go_by_one_ratio_or_none()
{
    gf::core::Setup a, b;
    a.steps.resize(1), b.steps.resize(1);
    a.steps[0].inlets = {{"In", 30}, {"Side", 3}}, b.steps[0].inlets = {{"In", 20}, {"Side", 2}};
    CHECK(std::abs(gf::core::speedRatio(a, b) - 1.5) < 1e-12);
    a.steps[0].inlets[1].speed = 2;  // one of them alone
    CHECK(gf::core::speedRatio(a, b) == 1);
    a.steps[0].inlets[1].speed = 3;
    a.steps[0].inlets[0].totalPressure = 5;
    CHECK(gf::core::speedRatio(a, b) == 1);
}

int main()
{
    a_flow_is_begun_from_its_nearest_solved_case();
    the_speeds_go_by_one_ratio_or_none();
    every_combination_the_last_changing_fastest();
    listed_cases_take_one_value_of_each();
    sampled_cases_fill_each_range_evenly_and_repeat();
    a_plan_that_cannot_be_run_is_refused_by_name();
    a_cases_study_has_its_values_set();
    a_plan_written_is_read_the_same();
    a_scripts_constants_are_those_it_lets_be_set();
    values_are_read_as_typed();
    a_quantity_is_drawn_in_lines_along_one_parameter();
    a_table_line_quotes_what_needs_it();
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
