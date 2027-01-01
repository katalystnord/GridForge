#pragma once

// Thin films: a solid of one thickness all over, far wider than it is
// thick, is meshed as what it is. One of its two sides is covered with
// triangles, and every triangle is carried straight through the thickness
// as a stack of 15-node prisms. The size along the film and the number of
// elements through it are then two separate choices; tetrahedra need the
// first as small as the second (a film 20 x 20 x 0.05 mm: millions).
//
// Why 15 nodes: the 6-node prism cannot bend (up to 76 % off). How well 15
// do, with CalculiX 2.24, one layer of them, 2027-01-01: bent one way, 0.2 %
// at forty times as wide as thick. A square film under pressure, by the size
// over its width: 1/20 is 1 to 3 % too stiff, 1/40 0.4 %, 1/10 16 % and more,
// so maxSize is at most a fortieth of the width between what holds it. (20-node
// bricks of reduced integration did no better for their nodes.) A rim held
// solid keeps the film from thinning there, which one element spreads over its
// whole width: another 1 % at 1/40, less with the rim's faces finer.
//
// Where a film is curved, or bends to a radius R, what counts is size^2 over
// R times the thickness t: a tube's ringing against Rayleigh's formula is 0.4 %
// high at 1, 3 % at 4 and 45 % at 16; a flat film rolled up by its skin 0.4 %
// off at 0.8 and 3.4 % at 3. So curved faces are made no coarser than
// sqrt(R t), whatever maxSize says; how far a film will bend is the user's to know.

#include <QJsonObject>
#include <QString>

#include <utility>
#include <vector>

class TopoDS_Shape;

namespace gf::mesh {

// One layer of a film, from the side it starts at.
struct FilmLayer {
    double thickness = 0;  // in the geometry's units; 0: what the others leave, for one layer at most
    int elements = 1;      // through it
    bool operator==(const FilmLayer &) const = default;
};

struct FilmRecipe {
    std::vector<FilmLayer> layers;  // none: the whole thickness, one element
    int from = 0;                   // a face of the side the first layer is on; 0: the side with the lowest face number
    // For a geometry that is a surface alone: how thick a film it is, and
    // where the surface lies in it: "middle", or the film all to its "front",
    // the way its first face looks, or to its "back". 0: the geometry is a solid.
    double thickness = 0;
    QString surface = "middle";
    // How far from even it is, as a share of its thickness: no film is perfectly flat, and a solve of one that is
    // stays flat where a film wrinkles or buckles.
    double uneven = 0;
    bool operator==(const FilmRecipe &) const = default;
};

// A solid looked at as a film. Faces by their numbers in the shape (from
// 1, as TopExp::MapShapes walks them).
struct FilmShape {
    QString why;       // why it is no film; empty: it is one
    double thickness = 0;
    std::vector<int> side, other;  // the faces of one side, and of each the one across from it
    std::vector<int> rim;          // the faces around
    // Each edge of the side and the one across from it (edges by their
    // numbers, as TopExp::MapShapes walks them; 0: none, a closed face's
    // own seam).
    std::vector<std::pair<int, int>> edges;
};

// Looks at one solid. A film: two sides, each smooth, one thickness apart
// within a hundredth of it, at least four times as wide as that, and a rim
// that goes straight from the one to the other. `from` as FilmRecipe's.
FilmShape filmOf(const TopoDS_Shape &solid, int from = 0);

// A surface alone made a film: a solid whose faces 1 to N are the surface's
// own in their order (half the thickness towards the back, for "middle"),
// N + 1 to 2N the ones across from them, and the rim's after. Null, with
// *error, where it has a solid already, is not one smooth surface, or is bent
// too tight for the thickness.
TopoDS_Shape filmOfSurface(const TopoDS_Shape &surface, double thickness, const QString &where, QString *error);

// How high an uneven film stands at each place, `uneven` at the most: waves of every length from `shortest` to
// `longest`, every way, and the same each time.
std::vector<double> unevenness(const std::vector<std::array<double, 3>> &at, double uneven, double shortest, double longest);

// The coarsest a film may be on one of its faces as it is curved: the root of
// its smallest radius times the thickness. Infinity for a flat face.
double curvedSize(const TopoDS_Shape &solid, int face, double thickness);

// The heights of a film's element layers, as shares of its thickness from
// 0 to 1, and for each the film's layer it is in (from 0). Every count
// times `finer`, rounded up. Empty with *error if the layers do not make up
// the thickness, to a thousandth.
struct FilmLevels {
    std::vector<double> at;     // one more than the element layers
    std::vector<int> layerOf;   // one for each element layer
};
FilmLevels filmLevels(const std::vector<FilmLayer> &layers, double thickness, double finer, QString *error);

} // namespace gf::mesh
