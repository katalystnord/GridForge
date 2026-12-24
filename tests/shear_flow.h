#pragma once

// A flow known by hand, for the tests of a flow's slice and arrows
// (docs/flow-quick-look.md): the 10 x 20 x 30 box as 2 x 4 x 6
// hexahedra, its velocity (0, 0, y) at every node, so its speed is y (and
// exact anywhere between the nodes, trilinear as the cells interpolate).
// Written as a toolkit writes results (core::writeVtkHdf).

#include "core/ResultsSeries.h"

#include <QDir>
#include <QString>

#include <vtkDoubleArray.h>
#include <vtkIntArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkUnstructuredGrid.h>

#include <cstdio>

namespace gf::test {

// Writes <folder>/results.vtkhdf and returns its path.
inline QString shearFlowResults(const QString &folder, int times = 1)
{
    auto grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    vtkNew<vtkPoints> points;
    vtkNew<vtkDoubleArray> velocity, speed;
    vtkNew<vtkIntArray> ids;
    velocity->SetName("velocity");
    velocity->SetNumberOfComponents(3);
    speed->SetName("speed");
    ids->SetName("node id");
    auto at = [](int i, int j, int k) { return vtkIdType(i + 3 * (j + 5 * k)); };
    for (int k = 0; k < 7; ++k)
        for (int j = 0; j < 5; ++j)
            for (int i = 0; i < 3; ++i) {
                points->InsertNextPoint(5.0 * i, 5.0 * j, 5.0 * k);
                velocity->InsertNextTuple3(0, 0, 5.0 * j);
                speed->InsertNextValue(5.0 * j);
                ids->InsertNextValue(int(at(i, j, k)) + 1);
            }
    grid->SetPoints(points);
    for (int k = 0; k < 6; ++k)
        for (int j = 0; j < 4; ++j)
            for (int i = 0; i < 2; ++i) {
                const vtkIdType c[8] = {at(i, j, k),         at(i + 1, j, k),         at(i + 1, j + 1, k),
                                        at(i, j + 1, k),     at(i, j, k + 1),         at(i + 1, j, k + 1),
                                        at(i + 1, j + 1, k + 1), at(i, j + 1, k + 1)};
                grid->InsertNextCell(VTK_HEXAHEDRON, 8, c);
            }
    grid->GetPointData()->AddArray(ids);
    grid->GetPointData()->AddArray(velocity);
    grid->GetPointData()->AddArray(speed);
    gf::core::ResultsSeries s;
    for (int k = 1; k <= times; ++k)  // the same at 1, 2, ... s
        s.points.push_back({double(k), grid, {}});
    s.provenance << "solver: by hand, (0, 0, y)";
    const QString path = QDir(folder).filePath("results.vtkhdf");
    QString error;
    if (!gf::core::writeVtkHdf(s, path, &error))
        std::printf("  (%s)\n", qPrintable(error));
    return path;
}

} // namespace gf::test
