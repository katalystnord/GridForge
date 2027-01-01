#pragma once

// gf_mesh: GridForge's mesher. Geometry in, a mesh out, the same mesh for
// the same geometry and recipe every time (tenet 10).
//
// The volume is filled by Netgen (LGPL-2.1), built from GridForge's fork
// (github.com/katalystnord/netgen, third_party/netgen) at the commit the
// submodule pins. What GridForge adds around it is written here.
//
// The mesh is handed on as the core's series: one time point holding the
// tetrahedra, each node and element numbered from 1 ("node id", "element
// id"), with sets for the geometry's parts:
//   Solid1, Solid2, ...   each solid's tetrahedra (element set) and their
//                         nodes (node set), in the file's order;
//   Face1, Face2, ...     the nodes on each face of the geometry, in
//                         OpenCASCADE's order of the faces once joined.
//
// Solids that touch are joined first: the face they share is one face,
// meshed once, its nodes in both solids (unless the recipe keeps them
// apart, for contact). Solids that overlap are refused, naming the two.

#include "core/ResultsSeries.h"
#include "core/Toolkit.h"
#include "core/Study.h"
#include "mesh/Layers.h"
#include "mesh/ThinFilm.h"

#include <QJsonObject>
#include <QString>

#include <array>
#include <map>
#include <optional>
#include <vector>

namespace gf::mesh {

// A region of space meshed at a size of its own (study.json's "regions"):
// "box", at = {x0, y0, z0, x1, y1, z1}, its corners, x0 < x1 and so on;
// "ball", at = {x, y, z, r}, its centre and radius. In the geometry's
// units; size above 0.
struct SizeRegion {
    QString shape;
    std::vector<double> at;
    double size = 0;
    bool operator==(const SizeRegion &) const = default;
};

// The size the regions ask at p: inside a region its size over finer,
// outside it that plus grading times the distance to it, the smallest
// over the regions; infinity with none. Grading outside is what leads a
// sampler of the field to a region narrower than its samples are apart,
// and is the rate Netgen grades sizes at anyway.
double sizeAt(const std::vector<SizeRegion> &regions, double finer, double grading, const std::array<double, 3> &p);

// "a ball at (5, 10, 15) of radius 3 at 0.75", as the provenance says it.
QString describe(const SizeRegion &region, double finer);

struct Recipe {
    double maxSize = 0;  // the largest element edge, in the geometry's units; must be > 0
    int order = 1;       // 1: straight edges; 2: a middle node on every edge, on the geometry
    // Elements through a thin wall: a face whose wall, measured to the
    // face opposite it, would get fewer is made finer, to its thickness
    // over this + 1 (at t / 2 a tetrahedron still spans a wall t thick).
    // 0: as Netgen alone.
    int throughWall = 2;
    // Every size the recipe makes (the largest element, the thin walls')
    // divided by this: the same recipe, finer by one ratio throughout, for
    // a mesh convergence check (core/Convergence). 1: as given.
    double finer = 1;
    // A largest element of their own for some faces (numbered as the
    // mesh's Face<n> sets, from 1): the face and the solid under it meshed
    // at that size, grading out to the rest. From study.json's "refine",
    // its groups resolved to their faces (core::meshParameters).
    std::map<int, double> faceSizes;
    // A largest element of their own for some solids (numbered as the
    // mesh's Solid<n> sets, from 1): the whole solid at that size, inside
    // as on its faces, grading out to the rest. From "refine" too, for a
    // group of solids.
    std::map<int, double> solidSizes;
    // Sizes from a solve's stress error (mesh/ResultsSizes): its results
    // file (GridForge's .vtkhdf, holding ccx's ERROR), the error to bring
    // each node under (percent, above 0), and the factor from the file's
    // lengths to the geometry's millimetres (1000 from metres). Each
    // node's size times (target / error)^(1 / order), no larger than it
    // was, no smaller than a quarter; divided by finer as every size.
    QString sizeFrom;
    double targetError = 0;
    double sizeFromScale = 1;
    // Regions of space meshed at a size of their own, whatever faces are
    // in them; grading out to the rest. Sizes divided by finer too.
    std::vector<SizeRegion> regions;
    // The fluid around the part, for a flow ("around": x0, y0, z0, x1,
    // y1, z1, a box's corners in the geometry's units): what is meshed is
    // the space inside the box with the part's solids taken out, as one
    // solid. The part's faces keep the numbers they have in the part
    // alone (Face1 ... FaceN), and the box's sides follow, FaceN+1 to
    // FaceN+6, in the order x0, x1, y0, y1, z0, z1. A part
    // that reaches the box's sides, or through them, is cut there (a car
    // on the road, half a model on its symmetry plane); a face left with
    // no fluid on it keeps its number and has no nodes. Refused: a part
    // that touches a side on a point or a line only, lies outside the box,
    // fills it or splits the fluid. Empty: the part itself.
    std::vector<double> around;
    // The fluid inside the part, for a flow through it ("inside"): the
    // space reached from face `insideWet` (one the fluid touches; 0: the
    // part itself), closed at the openings, each given by the flat face
    // around it (the ring at a pipe's end). What is meshed is that space,
    // one solid with face numbers of its own: the wetted faces in the
    // part's order, then a flat cap per opening, in the order given.
    int insideWet = 0;
    std::vector<int> insideOpenings;
    // Touching solids kept apart, for contact: each meshed as it is, the
    // face where two touch a face of each, with nodes of its own. Solids
    // that overlap are refused all the same.
    bool apart = false;
    // The elements asked for: "tetrahedra", all gf_mesh makes; a mesh
    // toolkit may make others ("hexahedra": Gmsh's).
    QString elements = "tetrahedra";
    // Wall layers put on after meshing (mesh/Layers), by whoever meshed;
    // none when it names no walls. Not the mesher's own: gf-study's mesh
    // worker adds them, as a study's mesh step asks ("layers").
    LayerRecipe layers;
    // A core of cubes this size (0: none), for a finite-volume solver: the
    // cubes of a grid inside the solid, a cube clear of its surface,
    // and the shell between them and the surface filled with linear
    // tetrahedra whose faces meet the cubes' faces, each square face in
    // two triangles. Such a mesh is for a finite-volume solver (a cube
    // with a split face is a polyhedron there), not for CalculiX: one
    // solid, order 1.
    double hexCore = 0;
    // Room the core leaves besides its cube of clearance: wall layers'
    // thickness, when they are to go on after (mesh/Layers), so that they
    // take their room from a shell as thick as without them.
    double hexCoreRoom = 0;
    // The part is a thin film (mesh/ThinFilm): meshed with 15-node prisms,
    // maxSize along it, its layers through it, each a Solid<n> of its own
    // from the side they start at. Order 2; one solid; throughWall has no
    // say. Refused, with why, where the part is no film.
    std::optional<FilmRecipe> film;
};

// A mesh step's parameters as study.json keeps them ("maxSize", "order",
// "throughWall", "finer", "apart", and "faceSizes": [[face, size], ...] as
// core::meshParameters resolves "refine"), what is not given left at its
// default.
Recipe recipeFrom(const QJsonObject &parameters);

// The recipe as a mesh step's parameters, for a toolkit's job.json: what
// recipeFrom reads back, every field, the defaults left out.
QJsonObject recipeJson(const Recipe &recipe);

// A largest element to start from for the geometry at `path` (STEP or
// .brep): a twenty-fifth of its bounding box's diagonal, rounded down to
// 1, 2 or 5 times a power of ten. 0, with *error, if it cannot be read.
double suggestedSize(const QString &path, QString *error);

// The engine as it will be named in the provenance: "Netgen v6.2.2608-...
// (github.com/katalystnord/netgen at <the commit>)".
QString engine();

// Who meshes, as a mesh step's fingerprint keeps it (study spec 2.2):
// GridForge (core::gridforgeWho) and the engine, Netgen's version and
// commit, so a Netgen built anew puts the mesh out of date.
QJsonObject mesherWho();

// Who makes a study's step now, as its run record's fingerprint names it
// (study spec 2.2): GridForge's mesher with its engine, GridForge itself
// (a comparison), or the toolkit the step names, found among `toolkits`
// with a stage for the step's kind (and its "kind" parameter, if given),
// that stage in *stage. An empty object and *error if there is none.
QJsonObject stepWho(const gf::core::StudyStep &step, const gf::core::ToolkitSet &toolkits, QString *error,
                    const gf::core::ToolkitStage **stage = nullptr);

// Meshes a STEP file's solids with tetrahedra. Safe from any thread; one
// meshing runs at a time (Netgen keeps global state). An empty series with
// *error set if it cannot: the file unreadable, no solid in it, a recipe
// without a size, or the engine failing.
gf::core::ResultsSeries meshStep(const QString &stepPath, const Recipe &recipe, QString *error);

// The geometry as a mesher outside GridForge is handed it (a mesh
// toolkit's job folder, toolkits spec section 4), so that its mesh can be
// named as gf_mesh's is: in `folder`, part.brep, the shape gf_mesh would
// mesh (touching solids joined unless the recipe keeps them apart), and
// geometry.json, every face, edge and solid in gf_mesh's numbering:
//   faces   kind, area, centre (study spec 4.2), wall thickness, the
//           file's solids it bounds, and "size", the largest element the
//           recipe asks there (a thin wall, or refine; 0: none), as
//           meshStep would ask it of Netgen
//   edges   its ends (its curve's first and last points), whether
//           straight, its length, the centre of its length, its faces
//   solids  volume, centre, in the file's order
// so that faces alike in every measure (two solids kept apart, where they
// touch) are told apart by their owners. False, with *error, if it
// cannot: the file unread, no solid, overlapping solids, an open surface.
bool writeMesherGeometry(const QString &geometryPath, const Recipe &recipe, const QString &folder, QString *error);

} // namespace gf::mesh
