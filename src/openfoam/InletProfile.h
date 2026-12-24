#pragma once

// The speed across an inlet whose fluid has come down a long straight pipe
// or duct of the inlet's own shape: fully developed laminar flow, as COMSOL
// calls its inlet of that name. Along such a duct the speed w is the solution
// of -(w_xx + w_yy) = a constant over the cross section, 0 at its walls; the
// constant is what gives the mean speed. A round pipe's is Hagen and
// Poiseuille's 2 (1 - r^2/R^2), a wide slot's the parabola 3/2 (1 - y^2/h^2).

#include "core/PolyMesh.h"

#include <QString>
#include <QStringList>

#include <map>
#include <vector>

namespace gf::openfoam {

// The speed on each face of `inlets` (patches of `mesh`), over the mean speed:
// by patch, a value per face in the patch's order. 0 where the inlet meets a
// patch of `walls`, free where it meets any other (a plane of symmetry). Each
// piece of the inlet that stands apart has a mean of 1 of its own. Solved by
// linear finite elements on the faces, each split from its middle. Empty, and
// *error, for a piece no wall touches, which has no such flow.
std::map<QString, std::vector<double>> developedProfile(const gf::core::PolyMesh &mesh, const QStringList &inlets,
                                                        const QStringList &walls, QString *error);

} // namespace gf::openfoam
