#pragma once

// An electric current step (study spec 4.17) goes the same way: openCFS's
// elecConduction, div (conductivity grad potential) = 0, no current through the
// other faces. What is written here of permittivity, charge and energy is then
// conductivity, current and power; a group given its current is solved 1 V
// above the others, and all of it scaled to the current: it is linear.
//
// An electric field step (study spec 4.16) as openCFS solves it: its
// electrostatic field, div (permittivity grad potential) = 0 in what fills
// the solids, the potential given on some faces and no charge on the others.
// openCFS (MIT) is run as its own program, never linked; its input is
// written from its schemas (CFS-Simulation, CFS_PDEelectrostatic.xsd) and its
// results read from the HDF5 file it writes.
//
// Units: the case is in SI, as openCFS's constants are: a study in mm-N-s
// has its lengths times 1e-3. Volts are volts in both.
//
// openCFS gives the potential at every node. The field, the energy and the
// charges are worked out from it here ("derived"), on the same elements:
//   field     less the potential's gradient, from each element at its own
//             nodes, there averaged by the elements' volumes
//   energy    half the permittivity times the field squared, over the volume
//   charges   on each group held at a potential, what its nodes' equations
//             are out of balance by. openCFS's own charge, summed over the
//             faces, was 1.6 % out where this was 0.05 % (a spherical
//             capacitor on a coarse mesh, 2026-12-26).

#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <QString>
#include <QStringList>

#include <array>
#include <optional>
#include <vector>

#include <vtkType.h>

namespace gf::opencfs {

// Of empty space, F/m (CODATA 2022).
inline constexpr double kVacuumPermittivity = 8.8541878188e-12;

// Faces held at one potential.
struct Electrode {
    QString group;
    double volts = 0;            // a current's: a trial, 1 V above the others
    std::optional<double> amps;  // given in place of the volts
    std::vector<vtkIdType> nodes;  // the mesh's points on them, in order
};

struct ElectricCase {
    QString mesh;       // job.msh: Gmsh's format 2.2, which openCFS reads, in meters
    QString input;      // job.xml
    QString materials;  // mat.xml
    std::vector<Electrode> electrodes;
    bool conducts = false;             // a current, not a field
    std::vector<double> coefficient;   // each cell's: permittivity, F/m, or conductivity, S/m
    std::vector<QString> material;     // each cell's, by its name
    int regions = 0;                   // "r1" ...: the materials, in order
    bool ok() const { return !input.isEmpty(); }
};

// The case for `setup` on `mesh` (tetrahedra, linear or quadratic, in the
// study's lengths). An empty one, with *error, for what it cannot solve.
ElectricCase electricCase(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, QString *error);

// The potential at each of the mesh's points, from openCFS's HDF5 file;
// `mesh` as given to electricCase: a file whose nodes lie elsewhere is
// refused. Empty, with *error, on a fault.
std::vector<double> readPotential(const QString &path, const gf::core::ResultsSeries &mesh, double toMeters, QString *error);

struct ElectricAnswers {
    double energy = 0;            // J; a current's: the heat it makes, W
    std::vector<double> charges;  // C, one for each electrode; A into the part
    std::vector<double> volts;    // each electrode's, a current's settled
    double scale = 1;             // what openCFS's potential differences were multiplied by
    // Between two potentials: the charge moved per volt, twice the energy
    // over the volts squared, F. None where three or more are held.
    std::optional<double> capacitance;
    // A current's: the volts squared over the power, ohm.
    std::optional<double> resistance;
    struct Largest {
        QString material;
        double field = 0;             // V/m, or a current's A/m2; in one element, not averaged
        std::array<double, 3> at{};   // the study's lengths
    };
    std::vector<Largest> largest;  // one for each material, by name
};

// The results on the mesh: "potential" (V), "electric field" (V per the
// study's length) and "field strength", its size; and the numbers. A current's:
// "potential", "current density" (A per the study's length squared) and "heat
// made" (mW/mm3 or W/m3, as a heat source is given).
gf::core::ResultsSeries electricResults(const gf::core::ResultsSeries &mesh, const ElectricCase &made,
                                        const std::vector<double> &potential, double toMeters,
                                        ElectricAnswers *answers, QString *error);

} // namespace gf::opencfs
