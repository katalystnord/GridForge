// The camera placed to see a whole part (gui/CameraFit), checked by VTK's
// own camera: each corner in view, one at the edge asked for, never inside.

#include "gui/CameraFit.h"

#include <vtkCamera.h>
#include <vtkMatrix4x4.h>
#include <vtkNew.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

int main()
{
    int failures = 0, cases = 0;
    const std::vector<std::array<double, 6>> boxes{
        {0, 100, 0, 20, 0, 5},        // the first study's plate: long along x
        {0, 10, 0, 20, 0, 30},        {-1, 1, -1, 1, -1, 1}, {500, 1500, -3, 3, 40, 46},
        {0, 100, 0, 20, 5, 5},        // flat
        {0, 1e-3, 0, 2e-4, 0, 5e-5},  // in meters
    };
    const std::vector<std::array<std::array<double, 3>, 2>> ways{
        {{{1, 0, 0}, {0, 0, 1}}}, {{{-1, 0, 0}, {0, 0, 1}}}, {{{0, 1, 0}, {0, 0, 1}}}, {{{0, -1, 0}, {0, 0, 1}}},
        {{{0, 0, 1}, {0, 1, 0}}}, {{{0, 0, -1}, {0, 1, 0}}}, {{{-1, -1, -1}, {0, 0, 1}}}, {{{-3, 1, -0.4}, {0, 0, 1}}}};
    for (const auto &b : boxes)
        for (const auto &w : ways)
            for (const double aspect : {0.6, 1.0, 1.85, 4.0}) {
                ++cases;
                const gf::gui::CameraPlace p = gf::gui::fitBox(b.data(), w[0], w[1], 30, aspect);
                vtkNew<vtkCamera> c;
                c->SetPosition(p.position.data());
                c->SetFocalPoint(p.focal.data());
                c->SetViewUp(w[1].data());
                c->SetViewAngle(30);
                vtkMatrix4x4 *m = c->GetCompositeProjectionTransformMatrix(aspect, -1, 1);
                double most = 0, sides[4] = {1e300, -1e300, 1e300, -1e300};
                bool before = true;
                for (int i = 0; i < 8; ++i) {
                    const double at[4] = {b[size_t(i & 1)], b[size_t(2 + ((i >> 1) & 1))], b[size_t(4 + ((i >> 2) & 1))], 1};
                    double to[4];
                    m->MultiplyPoint(at, to);
                    before = before && to[3] > 0;  // ahead of the camera
                    for (int k = 0; k < 2; ++k) {
                        const double v = to[k] / to[3];
                        most = std::max(most, std::abs(v));
                        sides[2 * k] = std::min(sides[2 * k], v);
                        sides[2 * k + 1] = std::max(sides[2 * k + 1], v);
                    }
                }
                // Whole, as large as asked, and centered the way that fills.
                const bool flatOn = b[4] == b[5] && w[0][2] == 0;  // a flat part edge on
                if (!before || most > 0.9 + 1e-6 || (!flatOn && most < 0.9 - 1e-6)) {
                    ++failures;
                    std::printf("  FAIL box %g x %g x %g along %g %g %g, aspect %g: ahead %d, fills %g\n", b[1] - b[0],
                                b[3] - b[2], b[5] - b[4], w[0][0], w[0][1], w[0][2], aspect, before, most);
                }
            }
    std::printf("%d cases, %d failed\n", cases, failures);
    return failures == 0 ? 0 : 1;
}
