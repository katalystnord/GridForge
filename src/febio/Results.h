#pragma once

// What FEBio's plot file says, on the study's mesh: a time point for each of its states.
//   DISP     how far each point moved
//   STRESS   Cauchy's, taken by FEBio from the points it is worked out at to each element's nodes, and here the
//            mean of the elements round a node, as CalculiX's is; von Mises and the rest derived from it
//   FORC     what holds each point that is held

#include "core/ResultsSeries.h"
#include "febio/Model.h"
#include "febio/PlotFile.h"

namespace gf::febio {

gf::core::ResultsSeries febioResults(const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh, const Model &model,
                                     const std::vector<PlotState> &states, QString *error);

} // namespace gf::febio
