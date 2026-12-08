#pragma once

// Which geometry face each outside side of a mesh lies on, as its mesher
// knew it: Netgen meshes each face's surface and says whose each triangle
// is, and Gmsh's physical surfaces say the same. A face group taken by
// its nodes alone also takes a side whose corners all lie on the face's
// edges, such as an end cap's at the rim of a curved face (review
// 2026-11-28: a pressure leaking onto the caps).
//
// Carried in the grid's field data as "side faces", one tuple per side:
// its corners sorted (-1 for a triangle's fourth), then its face, from 1.
// It travels with the mesh through a job's mesh.vtu.

#include <array>
#include <map>
#include <vector>

#include <vtkType.h>

class vtkUnstructuredGrid;

namespace gf::core {

// A side's corners, sorted; -1 last for a triangle.
using SideKey = std::array<vtkIdType, 4>;
SideKey sideKey(std::vector<vtkIdType> corners);

void setSideFaces(vtkUnstructuredGrid *grid, const std::map<SideKey, int> &faces);
// Empty when the mesh does not say.
std::map<SideKey, int> sideFaces(vtkUnstructuredGrid *grid);

} // namespace gf::core
