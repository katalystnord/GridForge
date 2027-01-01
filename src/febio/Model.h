#pragma once

// A static study as FEBio's input (.feb, format 4.0): the mesh, each group of
// solids a domain of its own material, supports and movements as conditions on
// nodes, a force, a moment and gravity as forces at nodes (the very ones the
// CalculiX deck has, calculix/DeckWriter), a pressure on sides that follows them.
//
// All of it is one analysis over time. First, where a material swells (study spec
// 4.3), its charge grows from none to all of it over a time of 1 with no load; then each
// step's loads come in, straight, over the step's own time, and stay.
//
// FEBio always follows large movement. An elastic material is its "isotropic
// elastic", a straight line from Green-Lagrange's strain to the second Piola-Kirchhoff
// stress, as CalculiX's *ELASTIC is with NLGEOM; or "neo-Hookean" where the study says so.
//
// What it does not take is refused by name. FEBio is MIT and is run, never linked.

#include "core/ResultsSeries.h"
#include "core/Setup.h"

#include <QString>
#include <QStringList>

#include <vector>

#include <vtkType.h>

namespace gf::febio {

struct Model {
    QString text;                             // job.feb
    std::vector<std::vector<vtkIdType>> domains;  // the cells of each, in the order written: the plot file goes by it
    double swollen = 0;                       // the time the swelling is over; 0 without any
    std::vector<double> ends;                 // each step's end
    QStringList notes;
    bool ok() const { return !text.isEmpty(); }
};

Model febioModel(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, QString *error);

} // namespace gf::febio
