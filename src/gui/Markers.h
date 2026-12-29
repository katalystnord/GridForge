#pragma once

// What the window draws for a step's supports and loads
// (docs/survey/loads-and-supports.md): an arrow in the true direction for
// a movement, a force or a pressure; a cone per held direction for a
// support, as PrePoMax's and Abaqus's (a stemless arrow); each at the
// centre of its group's faces, at one size, not scaled by the load (as
// every precedent surveyed), coloured by kind. Pure: a study, a step and
// the mesh's outer surface in, markers out, so it is tested without a
// window.

#include "core/Study.h"

#include <QString>

#include <vtkPolyData.h>

#include <array>
#include <functional>
#include <optional>
#include <vector>

namespace gf::gui {

struct Marker {
    enum class Shape { Arrow, Cone, Turn, Line };
    Shape shape = Shape::Arrow;
    QString role;                    // "support", "move", "force", "moment", "pressure", "poling", "material X", "material Y"
    QString key;                     // the item it shows ("load:0:1")
    std::array<double, 3> at{};      // on the faces: their centre
    std::array<double, 3> direction{};  // unit; a cone points along it, its tip at `at`;
                                        // a turn goes about it, by the right hand
    std::array<double, 3> to{};      // a line's other end
    bool outward = true;             // an arrow drawn out of the faces from `at`; else its tip at `at`
};

// The markers for what holds in step `step` (set there or kept from
// before, as the Steps dock shows it). None without a surface.
// So have the solids whose material the study says is turned (4.3): "material X" along its X, "material Y" a
// shorter one along its Y; about a line, an arrow on it and a turn about it.
// A poled solid's arrow goes through its centre, where `solidCentre` says; one it gives none for
// is not drawn.
std::vector<Marker> markersFor(const gf::core::Study &study, int step, vtkPolyData *surface,
                               const std::function<std::optional<std::array<double, 3>>(int solid)> &solidCentre = {});

// The edge nearest a click in the view, from the edges' segments as drawn
// (x1, y1, x2, y2 in the view's pixels, with each segment's edge): the
// nearest within `within` pixels of the click; 0 if none is.
int nearestEdge(const std::vector<std::array<double, 4>> &segments, const std::vector<int> &edgeOf, double x,
                double y, double within);

} // namespace gf::gui
