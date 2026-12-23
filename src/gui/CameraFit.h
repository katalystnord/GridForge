#pragma once

// Where the camera stands so that a box fills the view, seen along a given
// direction in perspective.

#include <array>

namespace gf::gui {

struct CameraPlace {
    std::array<double, 3> position{}, focal{};
};

// The nearest place from which every corner of `bounds` (xmin, xmax, ymin,
// ...) lies within `share` of the view, centered. `direction` is the way
// it looks, `up` not along it, `viewAngle` the lens's, top to bottom, in
// degrees, `aspect` the view's width over its height. The focal point is
// at the box's middle depth. Always outside the box, however long it is
// along the view.
CameraPlace fitBox(const double bounds[6], const std::array<double, 3> &direction, const std::array<double, 3> &up,
                   double viewAngle, double aspect, double share = 0.9);

} // namespace gf::gui
