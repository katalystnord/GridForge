#pragma once

// A magnetic field step (study spec 4.19) as openCFS solves it, in one run of
// two steps: the current through what conducts and is joined to where it
// enters (its elecConduction, as ElectricCase has it), then the field that
// current makes in every solid, curl (1/permeability curl A) = current density
// (its magneticEdge). No field passes through the outside of the mesh.
//
// Edge elements of order 2: order 1 gave the same field as order 0 (a wire in
// a tube, 2026-12-27: 4.8 % low, order 2 0.02 %). Conjugate gradients with an
// incomplete factorization: 3 s where openCFS's direct solver took 50.
//
// The current is solved on its electrodes' trial volts and the whole scaled to
// the amperes given: the field goes as the current, the energy as its square.

#include "opencfs/ElectricCase.h"

#include <array>

namespace gf::opencfs {

// Of empty space, H/m (CODATA 2022).
inline constexpr double kVacuumPermeability = 1.25663706127e-6;

struct MagneticCase {
    QString mesh, input, materials;  // job.msh, job.xml, mat.xml
    int regions = 0;                 // "r1" ...: a material, carrying the current or not
    std::vector<double> permeability;  // each cell's, H/m
    std::vector<QString> material;     // each cell's, by its name
    std::vector<int> regionOf;         // each cell's, from 1
    // The conductor alone: its mesh, its cells and points by their numbers in the whole one.
    gf::core::ResultsSeries conductor;
    std::vector<vtkIdType> cellOf, pointOf;
    ElectricCase current;
    bool ok() const { return !input.isEmpty(); }
};

MagneticCase magneticCase(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, QString *error);

// Why the fields of a run are not to be taken, from openCFS's own job.info.xml;
// empty where they are. openCFS ends as if all were well where its iterations did
// not settle, and gives what it had: once an energy 1e15 times too high (2026-12-27).
QString unsettled(const QString &info);

struct MagneticAnswers {
    ElectricAnswers current;
    double energy = 0;                 // J, from each element's one field: for holding against openCFS's own
    double amps = 0;                   // the current through, entering
    std::vector<ElectricAnswers::Largest> largest;  // T, at a node, for each material on its own side
};

// The results on the mesh: "magnetic flux density" (T), "flux density", its
// size, and "current density", 0 outside the conductor. `potential` is the
// conductor's, at its own points; `flux` one of openCFS's to each cell, T.
gf::core::ResultsSeries magneticResults(const gf::core::ResultsSeries &mesh, const MagneticCase &made,
                                        const std::vector<double> &potential, const std::vector<std::array<double, 3>> &flux,
                                        double toMeters, MagneticAnswers *answers, QString *error);

} // namespace gf::opencfs
