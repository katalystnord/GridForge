#pragma once

// A set-up's named groups (study spec, section 4.2) as sets of a mesh
// from gf_mesh: a group of faces becomes a node set, the nodes of its
// faces (gf_mesh's Face<n> sets); a group of solids an element set and a
// node set (Solid<n>). Each named as the group.

#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <map>
#include <vector>

namespace gf::mesh {

// Why a group's faces are not those it was made on (study spec 4.2): the
// first signed face that no longer matches, with what it was and what it
// is now; empty if all match, or if the mesh does not measure its faces.
QString faceChange(const gf::core::Group &group, const gf::core::ResultsSeries &mesh, gf::core::Units units);

// Where a group's faces are on this mesh, for those no longer the face
// their signature says at their number (study spec 4.2): a face that
// exactly one face of the mesh matches is that face, numbered anew
// (moved: old number -> new); one that none or several match is lost,
// said and never guessed. Faces that still match, or have no signature,
// are in neither.
struct FaceFollowing {
    std::map<int, int> moved;
    std::vector<int> lost;
};
FaceFollowing followFaces(const gf::core::Group &group, const gf::core::ResultsSeries &mesh);

// The solids a face bounds, in order: one for a face on the outside, two
// where solids are joined; none for a face the mesh does not have. And the
// faces that bound a solid.
std::vector<int> solidsOfFace(const gf::core::ResultsSeries &mesh, int face);
std::vector<int> facesOfSolid(const gf::core::ResultsSeries &mesh, int solid);

// Adds the groups' sets to the mesh. False with *error set if a group
// names a face or solid the mesh does not have, or a face that is not the
// one it was made on (faceChange).
bool addGroupSets(gf::core::ResultsSeries &mesh, const gf::core::Setup &setup, QString *error);

} // namespace gf::mesh
