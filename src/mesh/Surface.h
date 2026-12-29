#pragma once

// The mesh's outer surface, for showing it and for picking its faces:
// a triangle for every tetrahedron face no other tetrahedron shares,
// through its three corner nodes, on the grid's own points (point i of
// the surface is point i of the grid). Each triangle carries, as the cell
// array "face", the face of the geometry it lies on, from gf_mesh's
// Face<n> sets (from 1); 0 if it lies on none.

#include "core/FaceSignature.h"
#include "core/ResultsSeries.h"

#include <QString>

#include <vtkPolyData.h>
#include <vtkSmartPointer.h>

#include <array>
#include <functional>
#include <optional>
#include <set>
#include <vector>

namespace gf::mesh {

//
// A quadratic tetrahedron's face is drawn as four triangles through its
// three middle nodes (which lie on the geometry), so curved faces are drawn
// curved; each of the four carries the face's number.
vtkSmartPointer<vtkPolyData> outerSurface(const gf::core::ResultsSeries &mesh);

// The element edges on the outer surface, each once, as lines on the
// grid's own points: corner to corner, or through the middle node (two
// segments) for a quadratic mesh. Drawn over outerSurface, they show the
// elements as they are, not the four triangles a quadratic face is drawn
// with.
vtkSmartPointer<vtkPolyData> outerEdges(const gf::core::ResultsSeries &mesh);

// Every side of every solid, for a mesh of several: as outerSurface's and
// outerEdges', and where two solids are joined, their face twice, once out of
// each. Each cell carries "solid", the one it is a side of, and "other", the one it is joined to
// there; 0 on the outside. Solids as the mesh's Solid<n> element sets number them.
vtkSmartPointer<vtkPolyData> solidSurfaces(const gf::core::ResultsSeries &mesh);
vtkSmartPointer<vtkPolyData> solidEdges(const gf::core::ResultsSeries &mesh);

// What is seen of them with some solids hidden: the others' outside, and the
// faces they were joined to a hidden one by.
vtkSmartPointer<vtkPolyData> withoutSolids(vtkPolyData *every, const std::set<int> &hidden);

// The outward normal of geometry faces, measured on outerSurface's
// triangles (area weighted): for a load along a face's normal. None, with
// *problem saying why, if a face is not on the surface, is curved, or the
// faces do not all face the same way.
std::optional<std::array<double, 3>> outwardNormal(vtkPolyData *surface, const std::vector<int> &faces,
                                                   QString *problem);

// The axis of a round face, a cylinder's, found from its triangles: a point on it, the nearest to the
// origin, and its way, a unit vector. None, with *problem, if the faces are not one cylinder's (a
// thousandth of its radius allowed), or too little of one to tell.
struct RoundAxis {
    std::array<double, 3> at{}, along{};
    double radius = 0;
};
std::optional<RoundAxis> roundAxis(vtkPolyData *surface, const std::vector<int> &faces, QString *problem);

// The faces' normals averaged by area, curved or not: which way they face
// as a whole, for drawing. Zero if they cancel or are not on the surface.
std::array<double, 3> meanNormal(vtkPolyData *surface, const std::vector<int> &faces);

// The centre of geometry faces (area weighted), where their loads are drawn.
std::array<double, 3> centreOf(vtkPolyData *surface, const std::vector<int> &faces);

// The geometry's edges, as gf_mesh hands them on with the mesh (the grid's
// field data: "edge segments", "edge ends", "edge straight"), numbered as
// Netgen numbers OpenCASCADE's edges (from 1). For drawing and picking an
// edge, and for a load along one.
int edgeCount(const gf::core::ResultsSeries &mesh);

// Each edge's mesh segments as lines on the grid's own points, each with
// the cell array "edge": corner to corner, or through the middle node.
vtkSmartPointer<vtkPolyData> geometryEdges(const gf::core::ResultsSeries &mesh);

// Where on those lines the pixel `at` points, for a place to be named: a
// corner (an end of an edge) first, else a round edge, whose center it is,
// each within `reach` of it as drawn and the nearest to the camera of those
// that are. `drawn` puts a place in the view: x, y in pixels, and its depth.
// None: neither is there.
struct NamedPlace {
    std::array<double, 3> at{};
    bool center = false;  // of a round edge, else a corner
    int edge = 0;
};
std::optional<NamedPlace> cornerOrCenter(vtkPolyData *edges, const std::array<double, 2> &at, double reach,
                                         const std::function<std::array<double, 3>(const double *)> &drawn);
// A round edge's center, a whole circle's or an arc's; none if it is not one.
std::optional<std::array<double, 3>> edgeCenter(vtkPolyData *edges, int edge);

// A straight edge's direction, from its first vertex to its last (its
// curve's own way), as a unit vector. None, with *problem, if the edge is
// curved or there is no such edge.
std::optional<std::array<double, 3>> edgeDirection(const gf::core::ResultsSeries &mesh, int edge, QString *problem);

// A face's signature (study spec 4.2), as gf_mesh hands it on with the
// mesh (field data "face kind", "face area", "face centre"), measured on
// the geometry, not the mesh. None if there is no such face.
std::optional<gf::core::FaceSignature> faceSignature(const gf::core::ResultsSeries &mesh, int face);

// A solid's signature, as gf_mesh hands it on (field data "solid volume",
// "solid centre"), numbered as the mesh's Solid<n> sets; none if no such.
std::optional<gf::core::SolidSignature> solidSignature(const gf::core::ResultsSeries &mesh, int solid);

} // namespace gf::mesh
