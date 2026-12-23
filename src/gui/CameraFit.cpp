#include "gui/CameraFit.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gf::gui {

namespace {
using Vec = std::array<double, 3>;
double dot(const Vec &a, const Vec &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec cross(const Vec &a, const Vec &b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Vec unit(const Vec &a)
{
    const double l = std::sqrt(dot(a, a));
    return {a[0] / l, a[1] / l, a[2] / l};
}
} // namespace

CameraPlace fitBox(const double bounds[6], const Vec &direction, const Vec &up, double viewAngle, double aspect,
                   double share)
{
    const Vec ahead = unit(direction), right = unit(cross(ahead, up)), above = cross(right, ahead);
    const double tall = share * std::tan(viewAngle * std::numbers::pi / 360), wide = tall * aspect;
    // From c, a corner p is in view when |x - cx| <= wide (z - cz), z the
    // depth ahead; so of all corners, the largest x - wide z and the
    // largest -x - wide z say cx and the farthest forward cz may be.
    double r = -1e300, l = -1e300, t = -1e300, b = -1e300, nearest = 1e300, farthest = -1e300;
    for (int i = 0; i < 8; ++i) {
        const Vec p{bounds[i & 1], bounds[2 + ((i >> 1) & 1)], bounds[4 + ((i >> 2) & 1)]};
        const double x = dot(p, right), y = dot(p, above), z = dot(p, ahead);
        r = std::max(r, x - wide * z);
        l = std::max(l, -x - wide * z);
        t = std::max(t, y - tall * z);
        b = std::max(b, -y - tall * z);
        nearest = std::min(nearest, z);
        farthest = std::max(farthest, z);
    }
    const double x = (r - l) / 2, y = (t - b) / 2;
    double z = std::min(-(r + l) / (2 * wide), -(t + b) / (2 * tall));
    // A line seen end on, or a point: a little before it.
    const double dx = bounds[1] - bounds[0], dy = bounds[3] - bounds[2], dz = bounds[5] - bounds[4];
    const double size = std::sqrt(dx * dx + dy * dy + dz * dz);
    z = std::min(z, nearest - 0.01 * (size > 0 ? size : 1));
    CameraPlace out;
    const double middle = (nearest + farthest) / 2;
    for (size_t k = 0; k < 3; ++k) {
        out.position[k] = x * right[k] + y * above[k] + z * ahead[k];
        out.focal[k] = x * right[k] + y * above[k] + middle * ahead[k];
    }
    return out;
}

} // namespace gf::gui
