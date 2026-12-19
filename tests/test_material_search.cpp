// Searching the material library (docs/material-window.md, step 2): by
// name, standard number and value range, over GridForge's shipped cards.
// The expected answers were found from the card files with a YAML parser
// in Python (2026-12-19), apart from this code: names containing "s235";
// StandardCode "EN 10025"; MaterialNumber "1.0037"; Young's modulus
// between bounds.

#include "core/MaterialSearch.h"

#include <cstdio>
#include <functional>
#include <limits>
#include <vector>

using namespace gf::core;

#ifndef GF_SHIPPED_MATERIALS
#error "GF_SHIPPED_MATERIALS must point at resources/materials"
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

// In mm-N-s: moduli in MPa.
const std::vector<LibraryCard> &shipped()
{
    static const std::vector<LibraryCard> cards = readLibrary(
        {{"GridForge", QString(GF_SHIPPED_MATERIALS) + "/freecad"}}, Units::MillimetreNewtonSecond);
    return cards;
}

QStringList names(const MaterialQuery &q)
{
    QStringList out;
    for (size_t i : searchLibrary(shipped(), q))
        out << shipped()[i].card.name;
    out.sort();
    return out;
}

const QStringList en10025 = {"E295", "E295 GC", "E335",     "E335 GC",  "E360",     "E360 GC",
                             "S185", "S235JO",  "S235JR",   "S235JRG1", "S275JO",   "S275JR",
                             "S335JO", "S335JR", "S355J2G3", "St 37-2K"};

} // namespace

CASE(an_empty_search_finds_every_card_in_library_order)
{
    const auto found = searchLibrary(shipped(), {});
    CHECK(found.size() == shipped().size());
    bool inOrder = true;
    for (size_t i = 0; i < found.size(); ++i)
        inOrder = inOrder && found[i] == i;
    CHECK(inOrder);
}

CASE(a_name_is_found_in_any_case)
{
    CHECK(names({"s235", {}}) == QStringList({"S235JO", "S235JR", "S235JRG1"}));
    CHECK(names({"S235", {}}) == names({"s235", {}}));
}

CASE(a_standard_is_found_with_or_without_its_space)
{
    CHECK(names({"EN 10025", {}}) == en10025);
    CHECK(names({"en10025", {}}) == en10025);
}

CASE(a_material_number_is_found)
{
    CHECK(names({"1.0037", {}}) == QStringList({"S235JR"}));
}

CASE(a_group_is_found_by_its_folders_name)
{
    CHECK(names({"steel", {}}).size() == 93);
    CHECK(names({"aluminum", {}})
          == QStringList({"AlMg3F24", "AlMgSi1F31", "AlZn4,5Mg1F35", "Aluminum 6061-T6", "Aluminum 7075-T6",
                          "Aluminum Generic"}));
}

CASE(every_word_must_be_found)
{
    CHECK(names({"s235 jo", {}}) == QStringList({"S235JO"}));
    CHECK(names({"s235 copper", {}}).isEmpty());
}

CASE(a_value_range_finds_the_cards_within_it_bounds_included)
{
    CHECK(names({"", {{"YoungsModulus", 190000, 210000}}}).size() == 73);
    CHECK(names({"", {{"YoungsModulus", 68000, 72000}}})
          == QStringList({"AlMg3F24", "AlMgSi1F31", "AlZn4,5Mg1F35", "Aluminum 6061-T6", "Aluminum 7075-T6",
                          "Aluminum Generic", "Glass"}));
}

CASE(a_range_open_at_one_end)
{
    const double inf = std::numeric_limits<double>::infinity();
    // Glass is 72000 MPa (Glass-Generic.FCMat line 19), Aluminum 6061-T6 68900.
    const auto upTo = names({"", {{"YoungsModulus", -inf, 71000}}});
    const auto from = names({"", {{"YoungsModulus", 71000, inf}}});
    CHECK(upTo.contains("Aluminum 6061-T6") && !upTo.contains("Glass") && !upTo.contains("S235JR"));
    CHECK(from.contains("S235JR") && from.contains("Glass") && !from.contains("Aluminum 6061-T6"));
    CHECK(names({"", {{"YoungsModulus", 72000, 72000}}}).contains("Glass"));  // on a bound: in
}

CASE(words_and_ranges_together)
{
    CHECK(names({"aluminum", {{"YoungsModulus", 68000, 72000}}})
          == QStringList({"AlMg3F24", "AlMgSi1F31", "AlZn4,5Mg1F35", "Aluminum 6061-T6", "Aluminum 7075-T6",
                          "Aluminum Generic"}));
}

CASE(a_refused_card_is_found_by_name_but_never_by_a_range)
{
    CHECK(names({"argon", {}}) == QStringList({"Argon"}));  // shown, with its reason
    CHECK(!names({"", {{"KinematicViscosity", 0, 1e9}}}).contains("Argon"));
}

CASE(a_card_without_the_value_is_not_in_its_range)
{
    // Water gives no Young's modulus: no range on it can hold Water.
    const double inf = std::numeric_limits<double>::infinity();
    CHECK(!names({"", {{"YoungsModulus", -inf, inf}}}).contains("Water"));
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
