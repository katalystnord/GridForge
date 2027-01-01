// A film's stress layer by layer (calculix/LayerStress): what ccx prints read, a prism's two sides from its nine
// points, and which steps of a deck count large displacements. Held against theory where ccx solves it:
// test_thin_film --solved.

#include "calculix/LayerStress.h"

#include <cmath>
#include <cstdio>

using namespace gf::calculix;

namespace {
int failures = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

void what_ccx_prints_is_read_block_by_block()
{
    // ccx 2.24's own lines, of two times and with another table between them.
    const QByteArray dat = "\n stresses (elem, integ.pnt.,sxx,syy,szz,sxy,sxz,syz) for set EALL and time  0.5000000E+00\n\n"
                           "         3   1  1.000000E+00 -2.000000E+00  3.000000E+00  4.000000E+00  5.000000E+00  6.000000E+00\n"
                           "         3   2  1.500000E+00  0.000000E+00  0.000000E+00  0.000000E+00  0.000000E+00  0.000000E+00\n"
                           "        12   1  7.000000E+00  0.000000E+00  0.000000E+00  0.000000E+00  0.000000E+00 -1.000000E-03\n"
                           "\n total force (fx,fy,fz) for set GFBOLTS and time  0.5000000E+00\n\n        1.0  2.0  3.0\n"
                           "\n stresses (elem, integ.pnt.,sxx,syy,szz,sxy,sxz,syz) for set EALL and time  0.1000000E+01\n\n"
                           "         3   1  9.000000E+00  0.000000E+00  0.000000E+00  0.000000E+00  0.000000E+00  0.000000E+00";
    const auto read = pointStresses(dat);
    CHECK(read.size() == 2 && read[0].time == 0.5 && read[1].time == 1);
    CHECK(read[0].elements.size() == 2 && read[0].elements[0].first == 3 && read[0].elements[0].second.size() == 2);
    CHECK((read[0].elements[0].second[0] == std::array<double, 6>{1, -2, 3, 4, 5, 6}));
    CHECK(read[0].elements[1].first == 12 && read[0].elements[1].second[0][5] == -1e-3);
    CHECK(read[1].elements.size() == 1 && read[1].elements[0].second[0][0] == 9);
    CHECK(pointStresses("").empty() && pointStresses("nothing of the kind\n").empty());
}

void a_prisms_sides_are_its_points_carried_out_to_them()
{
    // 2 + 3 z + 4 z^2, and in the plane a slope that evens out over the three.
    std::vector<std::array<double, 6>> nine;
    for (double z : {-std::sqrt(0.6), 0.0, std::sqrt(0.6)})
        for (double aside : {-1.0, 0.0, 1.0})
            nine.push_back({2 + 3 * z + 4 * z * z + aside, z, 0, 0, 0, 7});
    const auto [first, far] = prismSides(nine);
    CHECK(std::abs(first[0] - 3) < 1e-12 && std::abs(far[0] - 9) < 1e-12);
    CHECK(std::abs(first[1] + 1) < 1e-12 && std::abs(far[1] - 1) < 1e-12 && std::abs(first[5] - 7) < 1e-12);
}

void a_step_says_whether_it_counts_large_displacements()
{
    const auto steps = largeSteps("*NODE\n1, 0, 0, 0\n*STEP, NLGEOM, INC=100\n*STATIC\n0.1, 2.5\n*END STEP\n"
                                  "** *STEP, NLGEOM\n*STEP, NLGEOM=NO\n*STATIC\n*CLOAD\n1, 3, 4.0\n*END STEP\n*STEP\n*STATIC\n*END STEP\n");
    CHECK((steps == std::vector<std::pair<double, bool>>{{2.5, true}, {3.5, false}, {4.5, false}}));
}
} // namespace

int main()
{
    what_ccx_prints_is_read_block_by_block();
    a_prisms_sides_are_its_points_carried_out_to_them();
    a_step_says_whether_it_counts_large_displacements();
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
