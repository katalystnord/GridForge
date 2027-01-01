#pragma once

// FEBio's plot file (.xplt, its version 3): chunks of a number, a length and
// what is in them, in the computer's own byte order, singles throughout.
// Written from the layout its maker publishes with it (MIT).

#include <QByteArray>
#include <QString>

#include <map>
#include <vector>

namespace gf::febio {

struct PlotState {
    double time = 0;
    // Each variable by its name, and in it each region's values: region 0 of one at the nodes, the domains from
    // 1 of one in the elements.
    std::map<QString, std::map<int, std::vector<float>>> values;
};

// The states in it, in order; one broken off by a stopped run is left out. Empty with *error if it is no such file.
std::vector<PlotState> readPlotFile(const QByteArray &file, QString *error);

} // namespace gf::febio
