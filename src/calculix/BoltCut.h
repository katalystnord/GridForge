#pragma once

// A bolt tightened to a force (study spec 4.14). Its shank is cut across, the
// nodes there doubled, and the two sides tied to one length they are drawn
// together by: the force acts on that length, and later steps hold it.
//
// The mesh is cut here, and not by ccx's *PRE-TENSION SECTION, as that moves
// to the doubled nodes only those elements with a whole side in the section
// (pretensionsections.f, 2.23). In a mesh of tetrahedra others meet it by an edge or
// a corner, and hold the shank together across it: a bar tightened to 127 MPa
// had 5 to 7, without a word (2026-12-25, docs/bolts.md).

#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <QJsonArray>
#include <QString>
#include <QStringList>

#include <array>
#include <utility>
#include <vector>

namespace gf::calculix {

struct Bolt {
    QString group;
    QString name;                // the group's, and "2 of 4" where it has more than one shank
    double force = 0;            // it is tightened to
    std::array<double, 3> at{};  // the middle of its cut
    std::array<double, 3> along{};
    double radius = 0;
    double whole = 1;  // how much of a round shank is there: a quarter, cut at two planes of symmetry
    // Each node of the cut, and its double on the side `along` points to:
    // indices into the cut mesh's points.
    std::vector<std::pair<vtkIdType, vtkIdType>> nodes;
    long long length = 0;  // the id of the node whose first direction is the length drawn in
};

// The mesh with every bolt's shank cut, the doubled nodes in every set their
// originals are in; the mesh as it is without bolts. Each cylinder of the
// load's group is a bolt of its own, tightened to the whole force. Empty with *error
// set where a face is no shank, or something else holds on to it at the cut.
gf::core::ResultsSeries cutBolts(const gf::core::ResultsSeries &mesh, const gf::core::Setup &setup, std::vector<Bolt> *bolts,
                                 QString *error);

// What each bolt pulls with and how far it is drawn in, at the end of each step:
// ccx's own, from the job's .dat (*NODE PRINT of GFBOLTS).
struct BoltState {
    double time = 0, force = 0, drawn = 0;
};
std::vector<std::vector<BoltState>> boltStates(const QString &dat, const std::vector<Bolt> &bolts, QString *error);


// A bolt's force at the end of each of the set-up's steps, and how far it was
// drawn in, as results.json's "bolts" and in words for the job's log.
QJsonArray boltReport(const gf::core::Setup &setup, const std::vector<Bolt> &bolts,
                      const std::vector<std::vector<BoltState>> &states);
QStringList boltWords(const QJsonArray &report, gf::core::Units units);
// What its reader should know: a bolt that ends up pushing; loads in the one step
// that tightens, against which its force stays what it is given.
// And a shank cut at a plane of symmetry, whose force is that part's alone.
QStringList boltNotes(const gf::core::Setup &setup, const std::vector<Bolt> &bolts, const QJsonArray &report);

} // namespace gf::calculix
