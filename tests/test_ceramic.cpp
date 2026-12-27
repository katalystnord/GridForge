// The piezoelectric ceramics and their turning to a poling direction (study spec
// 4.20). Known answers: the source's own second table, stiffness and stress for a
// field, which the numbers kept here are not taken from; and PZT-5A poled along
// (1, -2, 3), turned by a rotation matrix in Python rather than as the code does it.

#include "core/Ceramic.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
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
    Register(const char *name, std::function<void()> run) { cases().emplace_back(name, std::move(run)); }
};
#define CASE(name)                                                                                                     \
    void name();                                                                                                       \
    const Register register_##name(#name, name);                                                                       \
    void name()
#define CHECK(what)                                                                                                    \
    do {                                                                                                               \
        if (!(what)) {                                                                                                 \
            ++failures;                                                                                                \
            std::printf("  FAIL line %d: %s\n", __LINE__, #what);                                                      \
        }                                                                                                              \
    } while (false)

bool near(double a, double b, double share) { return std::abs(a - b) <= share * std::abs(b); }

CASE(each_ceramic_agrees_with_its_sources_second_table)
{
    // c11 c12 c13 c33 c44 c66 (1e10 Pa), e31 e33 e15 (C/m2), clamped K11 K33, as TP-226 prints them.
    const std::map<QString, std::array<double, 11>> printed = {
        {"PZT-4", {13.9, 7.78, 7.43, 11.5, 2.56, 3.06, -5.2, 15.1, 12.7, 730, 635}},
        {"PZT-5A", {12.1, 7.54, 7.52, 11.1, 2.11, 2.26, -5.4, 15.8, 12.3, 916, 830}},
        {"PZT-5H", {12.6, 7.95, 8.41, 11.7, 2.30, 2.35, -6.55, 23.3, 17.0, 1700, 1470}},
        {"PZT-8", {14.9, 8.11, 8.11, 13.2, 3.13, 3.40, -4.1, 14.0, 10.3, 900, 600}}};
    CHECK(ceramics().size() == printed.size());
    for (const auto &[name, p] : printed) {
        const Ceramic *c = ceramic(name);
        CHECK(c);
        if (!c)
            continue;
        const auto t = poled(*c, {0, 0, 1});
        CHECK(t);
        const auto &s = t->stiffness;
        const double got[] = {s[0][0], s[0][1], s[0][2], s[2][2], s[3][3], s[5][5]};
        for (size_t k = 0; k < 6; ++k)
            CHECK(near(got[k], p[k] * 1e10, 0.035));
        CHECK(near(t->coupling[2][0], p[6], 0.06) && near(t->coupling[2][2], p[7], 0.01) && near(t->coupling[0][4], p[8], 0.01));
        CHECK(near(t->permittivity[0][0], p[9] * 8.8541878e-12, 0.05) && near(t->permittivity[2][2], p[10] * 8.8541878e-12, 0.07));
        CHECK(c->density > 7000 && c->curie > 100);
    }
    CHECK(!ceramic("PZT-9"));
    CHECK(!ceramic("PZT-8")->note.isEmpty() && ceramic("PZT-4")->note.isEmpty());
}

CASE(a_ceramic_poled_askew_is_turned_as_a_rotation_turns_it)
{
    const auto t = poled(*ceramic("PZT-5A"), {2, -4, 6});  // its length does not matter
    CHECK(t);
    const double c[] = {1.19879907e+11, 7.50824784e+10, 7.49696144e+10, 135436701, -723830175, 482553450, 1.18286348e+11,
                        7.45128318e+10, 1.73945859e+09, -213617470, 579819530, 1.14981975e+11, 2.22578899e+09, -1.11289449e+09,
                        304521780, 2.05783871e+10, 510502181, -522588072, 2.13441403e+10, 753377904, 2.19719553e+10};
    const double e[] = {5.07570359, -1.69396952, -2.02373592, 0.395719677, 9.65986007, -6.43990672, 2.99221936, -9.75568751, 4.04747184,
                        9.06628056, 0.395719677, 3.02209352, -4.48832904, -5.08190856, 13.6442321, -5.38465424, 2.69232712, 0.395719677};
    const double k[] = {8.07914619e-09, 1.16944833e-10, -1.75417249e-10, 7.90372894e-09, 3.50834499e-10, 7.61136686e-09};
    size_t n = 0;
    for (size_t i = 0; i < 6; ++i)
        for (size_t j = i; j < 6; ++j, ++n)
        {
            CHECK(std::abs(t->stiffness[i][j] - c[n]) < 1e3);
            CHECK(std::abs(t->stiffness[i][j] - t->stiffness[j][i]) < 1e-3);  // Pa: the same but for rounding
        }
    for (size_t i = 0; i < 18; ++i)
        CHECK(std::abs(t->coupling[i / 6][i % 6] - e[i]) < 1e-7);
    n = 0;
    for (size_t i = 0; i < 3; ++i)
        for (size_t j = i; j < 3; ++j, ++n)
            CHECK(std::abs(t->permittivity[i][j] - k[n]) < 1e-16);
}

CASE(poled_the_other_way_it_moves_the_other_way_and_is_as_stiff)
{
    const auto up = poled(*ceramic("PZT-4"), {0, 0, 1}), down = poled(*ceramic("PZT-4"), {0, 0, -1});
    for (size_t i = 0; i < 6; ++i) {
        CHECK(near(down->stiffness[i][i], up->stiffness[i][i], 1e-12));
        for (size_t n = 0; n < 3; ++n)
            CHECK(std::abs(down->coupling[n][i] + up->coupling[n][i]) < 1e-12);
    }
    CHECK(!poled(*ceramic("PZT-4"), {0, 0, 0}));
}

} // namespace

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
