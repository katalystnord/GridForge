#pragma once

// The analysis deck of a CalculiX job (study spec, sections 4.3 to 4.7):
// materials, sections, supports and steps from a study's set-up, around
// the mesh part (InpWriter) it *INCLUDEs. The mesh must carry the set-up's
// groups as sets (gf::mesh::addGroupSets).
//
//   ** who wrote it, the units, and what was entered by hand
//   *INCLUDE, INPUT=<mesh file>
//   *MATERIAL, NAME=<name>   *ELASTIC (E, nu), *DENSITY, the plastic block
//                            by *INCLUDE
//   *SOLID SECTION           each group of solids with its material
//   *SURFACE, *SURFACE INTERACTION, *SURFACE BEHAVIOR, *FRICTION,
//   *CONTACT PAIR            each contact pair, face to face (penalty)
//   *BOUNDARY                the supports from the start
//   *STEP[, NLGEOM]          each analysis step: *STATIC, its supports and
//     ...                    displacement loads as *BOUNDARY, forces as
//   *END STEP                *CLOAD (spread by the outer faces' areas),
//                            (or *BUCKLE or *FREQUENCY and its modes, for
//                             a buckling or a frequency step)
//                            pressure as *DLOAD per element face (P1 to
//                            P4), gravity as *DLOAD GRAV, the output asked
//                            for, the raw lines given by hand
//
// A heat or a thermal stress step (study spec 4.11): *CONDUCTIVITY and
// *EXPANSION, *INITIAL CONDITIONS; *HEAT TRANSFER or *UNCOUPLED
// TEMPERATURE-DISPLACEMENT, STEADY STATE, or over time with a longest step,
// *SPECIFIC HEAT, *DENSITY and *TIME POINTS; temperatures as *BOUNDARY on
// degree of freedom 11, films as *FILM, radiation as *RADIATE (in a cavity with
// *VIEWFACTOR, READ: ViewFactors.h), fluxes and sources as *DFLUX.
// Refused by name: no face held at a temperature and no film; a material
// without conductivity (or expansion, for the stress); a contact pair without a
// conductance (*GAP CONDUCTANCE), and in a thermal stress step one not tied. In
// a heat step every pair is written tied (docs/heat.md).
//
// Materials' values from their cards are filled first
// (gf::core::fillFromCards); the comments say where each value came from.
// A step that replaces what came before writes *BOUNDARY, *CLOAD and
// *DLOAD with OP=NEW, and the supports from the start again (OP=NEW drops
// them too). A hyperfoam is written as *HYPERFOAM (one term as N=2).
//
// A bolt tightened to a force (study spec 4.14): the mesh cut across its shank and
// `bolts` come from cutBolts. Each pair of nodes there is tied by *EQUATION to
// one length, a node's of its own in the set GFBOLTS: *CLOAD on it tightens,
// *BOUNDARY, FIXED holds it from the second step on, *NODE PRINT tells its force.
//
// Refused by name: a solid with no material; an elastic material without
// Young's modulus or Poisson's ratio; symmetry on a face not normal to x,
// y or z; an output not known; gravity on a material without density; a
// force or pressure on a group with no face on the outside; a hyperfoam in
// a step with large displacements turned off; a contact group with no
// face on the outside of the mesh (solids joined where they touch).

#include "calculix/BoltCut.h"
#include "calculix/ViewFactors.h"
#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/TimeTable.h"

#include <QJsonArray>
#include <QString>
#include <QStringList>

#include <array>
#include <map>
#include <optional>
#include <set>
#include <vector>

class vtkUnstructuredGrid;

namespace gf::calculix {

// Why only a ccx with GridForge's repairs will do (tools/ccx-patches), as a sentence to be
// followed by what the ccx found says of itself; empty where any does. Shaken by their modes,
// parts in contact or bolted come out wrong of the released ccx, 2.24 too; with parts that
// tear it writes past its memory. A ccx says that it carries them when asked its version (kRepaired).
QString needsRepairs(const gf::core::Setup &setup);
// Whether the deck starts with an empty step of its own, 1e-9 of the first one's
// length: where parts rub and the first step is static. In a deck's first step ccx
// (2.23 and 2.24) measures anew, each increment, how far the sides of a contact are
// into each other, and fades that out: with it goes the friction, 3.8 N of 12 left
// over 50 increments, and no word. ccx's own steps are then one ahead of the study's.
bool startsEmpty(const gf::core::Setup &setup);
inline constexpr const char *kRepaired = "with GridForge's repairs";

QString analysisInp(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh,
                    const QString &meshFile, QString *error, const std::vector<Bolt> &bolts = {});

// What another solver's writer needs of the same loads, so that both push the part alike: a group's sides on the
// outside of the mesh, turned out of it, corners and then middles; the axis (0, 1, 2) a group's nodes all lie
// across, -1 if none; and each point's part of a force, a moment or gravity. Empty, with *error, on a fault.
struct Side {
    std::vector<vtkIdType> corners, middles;
};
std::vector<Side> sidesOf(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const QString &group, QString *error);
int planeAxisOf(const gf::core::ResultsSeries &mesh, const QString &group);
std::map<vtkIdType, std::array<double, 3>> forcesOf(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh,
                                                    const gf::core::Load &load, QString *error);

// What each elastic support gives the part at the end of each step solved by
// loads (not a buckling's or a frequency's), from how far its faces have moved:
// ccx's reactions do not have it. results.json's "elastic supports" (study spec
// 4.6). *why says what is missing where nothing can be told.
QJsonArray elasticReport(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const gf::core::ResultsSeries &results,
                         QString *why);
// In words for the job's log, and what to be told of: a support that pulls.
QStringList elasticWords(const QJsonArray &report);
QStringList elasticNotes(const QJsonArray &report, gf::core::Units units);

// A foam fitted to a test and pressed or pulled further than that test went: how far, when
// and in how many elements, from the movement (so whatever the step was asked to give).
QStringList foamNotes(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const gf::core::ResultsSeries &results);

// What each group held still pushes the part with, in a frequency response or a response
// over time that gives reactions: the most in the cycle, a row a frequency as responseTable's, or how
// much at each time as swingTable's. *note says where
// the modes leave out a part of the load: ccx's reactions are the modes' alone, and what
// the higher ones would have carried straight through is missing at every frequency alike.
// It is told from the balance of what is pushed, moved and held, where the loads are
// forces, moments and gravity and nothing else holds the part. An elastic support's is its springs',
// from how far its faces move; with one, and a cycle, what is passed on in all, damping included.
gf::core::TimeTable supportForces(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const gf::core::ResultsSeries &results,
                                  QString *note);

// What an impact has torn away by a time point: the mesh's elements marked torn in its
// results (Impact's markTorn), and a group's share of its own volume, with how many.
inline constexpr const char *kTornName = "torn (derived)";
std::set<vtkIdType> tornCells(const gf::core::ResultsSeries &mesh, vtkUnstructuredGrid *at);
double shareTorn(const gf::core::ResultsSeries &mesh, vtkUnstructuredGrid *at, const QString &group, int *elements);

// An impact's (study spec 4.15), over the mesh its deck was written from: how fast
// a group's solids go on the whole, by their volume; the energy in what is strained,
// from the stress (ccx's own is wrong in explicit steps: 243 mJ in two bars that
// 126 mJ went into, 2.23), nan without one; and the energy it starts with.
std::array<double, 3> meanVelocity(const gf::core::ResultsSeries &mesh, vtkUnstructuredGrid *at, const QString &group);
double strainEnergy(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, vtkUnstructuredGrid *at);
double energyOfMotion(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh);

// The heat a contact pair passes, by the temperatures of its two sides, a node
// each in the mesh's order: its conductance times what lies between each point
// of the dependent faces and the nearest of the others, where that is straight
// across. ccx's own results do not say it.
struct ContactHeat {
    QString dependent, independent;
    double flow = 0;        // from the dependent to the independent
    double difference = 0;  // K, dependent less independent, on average
    double opposite = 0;    // how much of the dependent faces has the others across
    double widest = 0;      // the widest gap between them there
};
std::vector<ContactHeat> heatAcrossContacts(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh,
                                            const std::vector<double> &temperatures);

// The one temperature, K, at which a part would take in as much heat as it
// gives off under the step's loads: where the search for a steady state with
// radiation starts. None with a face held at a temperature, or when nothing
// balances.
std::optional<double> balancedTemperature(const gf::core::Setup &setup, const gf::core::AnalysisStep &step,
                                          const gf::core::ResultsSeries &mesh);

// The faces of the first step's cavities, as ccx orders them: by element, then
// by side. Empty without radiation in a cavity.
std::vector<CavityFace> cavityFaces(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh);
// The cavities themselves, cavity 1 first: named, closed, and for a closed one
// the edges only one of its faces is on. None: its faces do shut it in.
struct Cavity {
    QString name;
    bool closed = false;
    int openEdges = 0;
};
std::vector<Cavity> cavities(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh);

// Where the search for a steady state starts when solids radiate to each other
// in cavities: for each point of the mesh, the temperature, K, its solid would
// have were every solid all at one, as far as a cavity's faces see each other
// alike. Empty without cavities, or when some solid has nothing to settle it.
std::vector<double> balancedSolids(const gf::core::Setup &setup, const gf::core::AnalysisStep &step,
                                   const gf::core::ResultsSeries &mesh);

// The heat a step's sources, fluxes, films and radiation put in at each point of the
// mesh, summed as ccx sums it (mW or W); a film's by the temperature found
// there, in kelvin, one for each point. What cavities bring is not in it.
std::vector<double> heatAtNodes(const gf::core::Setup &setup, const gf::core::AnalysisStep &step,
                                const gf::core::ResultsSeries &mesh, const std::vector<double> &temperature);

} // namespace gf::calculix
