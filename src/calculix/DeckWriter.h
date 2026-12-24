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
// degree of freedom 11, films as *FILM, radiation as *RADIATE, fluxes and sources as *DFLUX.
// Refused by name: no face held at a temperature and no film; a material
// without conductivity (or expansion, for the stress); contact.
//
// Materials' values from their cards are filled first
// (gf::core::fillFromCards); the comments say where each value came from.
// A step that replaces what came before writes *BOUNDARY, *CLOAD and
// *DLOAD with OP=NEW, and the supports from the start again (OP=NEW drops
// them too). A hyperfoam is written as *HYPERFOAM (one term as N=2).
//
// Refused by name: a solid with no material; an elastic material without
// Young's modulus or Poisson's ratio; symmetry on a face not normal to x,
// y or z; an output not known; gravity on a material without density; a
// force or pressure on a group with no face on the outside; a hyperfoam in
// a step with large displacements turned off; a contact group with no
// face on the outside of the mesh (solids joined where they touch).

#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <QString>

#include <optional>
#include <vector>

namespace gf::calculix {

QString analysisInp(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh,
                    const QString &meshFile, QString *error);

// The one temperature, K, at which a part would take in as much heat as it
// gives off under the step's loads: where the search for a steady state with
// radiation starts. None with a face held at a temperature, or when nothing
// balances.
std::optional<double> balancedTemperature(const gf::core::Setup &setup, const gf::core::AnalysisStep &step,
                                          const gf::core::ResultsSeries &mesh);

// The heat a step's sources, fluxes, films and radiation put in at each point of the
// mesh, summed as ccx sums it (mW or W); a film's by the temperature found
// there, in kelvin, one for each point.
std::vector<double> heatAtNodes(const gf::core::Setup &setup, const gf::core::AnalysisStep &step,
                                const gf::core::ResultsSeries &mesh, const std::vector<double> &temperature);

} // namespace gf::calculix
