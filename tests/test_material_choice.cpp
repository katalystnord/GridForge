// The material window's logic, apart from its widgets (docs/material-
// window.md, step 3): what a study needs of a material, a card's values in
// the study's units with each one's source and whether it is needed, why
// a card cannot be used, cards side by side, and the Recent list.
// Fixtures: fixtures/material-library (README.md there).

#include "core/MaterialChoice.h"

#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::core;

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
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

const QString root = QString(GF_FIXTURES) + "/material-library";

const std::vector<LibraryCard> &cards(Units units)
{
    static const std::vector<LibraryCard> mm = readLibrary(
        {{"Built-in", root + "/builtin"}, {"Mine", root + "/user"}}, Units::MillimetreNewtonSecond);
    static const std::vector<LibraryCard> m = readLibrary(
        {{"Built-in", root + "/builtin"}, {"Mine", root + "/user"}}, Units::MetreNewtonSecond);
    return units == Units::MillimetreNewtonSecond ? mm : m;
}

const LibraryCard &card(const QString &name, Units units = Units::MillimetreNewtonSecond)
{
    for (const LibraryCard &c : cards(units))
        if (c.card.name == name)
            return c;
    static LibraryCard none;
    return none;
}

Setup withSteps(std::initializer_list<const char *> kinds, bool gravity = false)
{
    Setup s;
    for (const char *kind : kinds) {
        AnalysisStep step;
        step.name = kind;
        step.kind = kind;
        if (gravity) {
            Load g;
            g.kind = Load::Kind::Gravity;
            g.vector.z = -9810;
            step.loads.push_back(g);
        }
        s.steps.push_back(step);
    }
    return s;
}

const ValueRow *row(const std::vector<ValueRow> &rows, const QString &key)
{
    for (const ValueRow &r : rows)
        if (r.key == key)
            return &r;
    return nullptr;
}

} // namespace

CASE(a_static_study_needs_the_elastic_values)
{
    CHECK(neededValues(withSteps({"static"})) == QStringList({"YoungsModulus", "PoissonRatio"}));
    CHECK(neededValues(withSteps({"static", "buckle"})) == QStringList({"YoungsModulus", "PoissonRatio"}));
}

CASE(gravity_needs_a_density_too)
{
    CHECK(neededValues(withSteps({"static"}, true)) == QStringList({"YoungsModulus", "PoissonRatio", "Density"}));
}

CASE(a_flow_needs_a_density_and_a_viscosity)
{
    CHECK(neededValues(withSteps({"flow"})) == QStringList({"Density", "KinematicViscosity"}));
}

CASE(a_cards_values_are_shown_in_the_studys_units_with_their_source)
{
    const std::vector<ValueRow> rows = valueRows(card("S235JR"), {"YoungsModulus", "PoissonRatio"},
                                                 Units::MillimetreNewtonSecond);
    const ValueRow *e = row(rows, "YoungsModulus");
    CHECK(e && e->label == "Young's modulus" && e->value == "210000" && e->unit == "MPa" && e->needed);
    CHECK(e && e->source == "210000 MPa, Steel-S235JR.FCMat line 28");
    const ValueRow *rho = row(rows, "Density");
    CHECK(rho && rho->value == "7.8e-09" && rho->unit == "t/mm^3" && !rho->needed);
    CHECK(!row(rows, "KinematicViscosity"));  // neither given nor needed
}

CASE(in_metres_the_same_card_shows_pascals)
{
    const std::vector<ValueRow> rows = valueRows(card("S235JR", Units::MetreNewtonSecond), {},
                                                 Units::MetreNewtonSecond);
    const ValueRow *e = row(rows, "YoungsModulus");
    CHECK(e && e->value == "2.1e+11" && e->unit == "Pa");
    const ValueRow *rho = row(rows, "Density");
    CHECK(rho && rho->value == "7800" && rho->unit == "kg/m^3");
}

CASE(a_needed_value_the_card_lacks_is_shown_as_missing)
{
    const std::vector<ValueRow> rows = valueRows(card("Water"), {"YoungsModulus", "PoissonRatio"},
                                                 Units::MillimetreNewtonSecond);
    const ValueRow *e = row(rows, "YoungsModulus");
    CHECK(e && e->needed && e->value.isEmpty() && e->source == "not in this card");
}

CASE(a_card_is_usable_or_says_why_not)
{
    const QStringList elastic = {"YoungsModulus", "PoissonRatio"};
    CHECK(unusableReason(card("S235JR"), elastic).isEmpty());
    CHECK(unusableReason(card("Water"), elastic) == "no Young's modulus, no Poisson's ratio");
    CHECK(unusableReason(card("Steel"), elastic) == "no Young's modulus, no Poisson's ratio");  // appearance only
    CHECK(unusableReason(card("Loop-A"), elastic).contains("inherits from itself"));
}

CASE(cards_are_compared_side_by_side)
{
    const CompareTable t = compareCards({&card("S235JR"), &card("My-S235")}, Units::MillimetreNewtonSecond);
    CHECK(t.columns == QStringList({"S235JR", "My-S235"}));
    CHECK(t.rows.size() == 3);  // Young's modulus, Poisson's ratio, density: what either gives
    CHECK(t.rows.size() == 3 && t.rows[0].label == "Young's modulus (MPa)"
          && t.rows[0].cells == QStringList({"210000", "205000"}));
    CHECK(t.rows.size() == 3 && t.rows[2].label == "Density (t/mm^3)"
          && t.rows[2].cells == QStringList({"7.8e-09", "7.8e-09"}));
}

CASE(a_value_one_card_lacks_is_a_dash_in_the_comparison)
{
    const CompareTable t = compareCards({&card("S235JR", Units::MetreNewtonSecond), &card("Water", Units::MetreNewtonSecond)},
                                         Units::MetreNewtonSecond);
    // Water gives density and kinematic viscosity; S235JR neither viscosity.
    CHECK(t.rows.size() == 4);
    CHECK(t.rows.size() == 4 && t.rows[0].cells == QStringList({"2.1e+11", "-"}));
    CHECK(t.rows.size() == 4 && t.rows[3].label == "Kinematic viscosity (m^2/s)"
          && t.rows[3].cells == QStringList({"-", "1.005e-06"}));
}

CASE(recent_keeps_the_last_five_newest_first)
{
    QStringList recent;
    for (const char *k : {"a", "b", "c", "d", "e", "f"})
        recent = remembered(recent, k);
    CHECK(recent == QStringList({"f", "e", "d", "c", "b"}));
    recent = remembered(recent, "d");  // chosen again: to the front, once
    CHECK(recent == QStringList({"d", "f", "e", "c", "b"}));
}

CASE(a_cards_key_is_its_library_and_place_not_its_path_on_disk)
{
    CHECK(cardKey(card("S235JR")) == "Built-in:Standard/Metal/Steel/Steel-S235JR.FCMat");
    CHECK(cardKey(card("Orphan")) == "Mine:Orphan.FCMat");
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
