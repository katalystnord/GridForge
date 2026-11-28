#include "core/StudyLengths.h"

#include <vtkDataArray.h>
#include <vtkFieldData.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>

namespace gf::core {

double lengthScale(Units units) { return units == Units::MetreNewtonSecond ? 0.001 : 1; }

void toStudyLengths(ResultsSeries &mesh, Units units)
{
    const double s = lengthScale(units);
    if (s == 1)
        return;
    // Each field array that holds a length, and the power of the length it
    // holds; the rest (numbers, kinds, flags) as they are.
    const std::pair<const char *, int> dimensions[] = {
        {"edge ends", 1},   {"face area", 2},    {"face centre", 1},
        {"face thickness", 1}, {"solid volume", 3}, {"solid centre", 1},
    };
    for (TimePoint &t : mesh.points) {
        vtkUnstructuredGrid *g = t.grid;
        if (!g)
            continue;
        if (vtkPoints *was = g->GetPoints()) {
            vtkNew<vtkPoints> scaled;
            scaled->SetDataType(was->GetDataType());
            scaled->SetNumberOfPoints(was->GetNumberOfPoints());
            for (vtkIdType p = 0; p < was->GetNumberOfPoints(); ++p) {
                double x[3];
                was->GetPoint(p, x);
                scaled->SetPoint(p, x[0] * s, x[1] * s, x[2] * s);
            }
            g->SetPoints(scaled);
        }
        vtkNew<vtkFieldData> fields;
        fields->DeepCopy(g->GetFieldData());
        for (const auto &[name, power] : dimensions)
            if (vtkDataArray *a = fields->GetArray(name)) {
                const double by = std::pow(s, power);
                for (vtkIdType i = 0; i < a->GetNumberOfTuples(); ++i)
                    for (int c = 0; c < a->GetNumberOfComponents(); ++c)
                        a->SetComponent(i, c, a->GetComponent(i, c) * by);
            }
        g->SetFieldData(fields);
    }
    mesh.provenance << QString("lengths: the geometry's millimetres made the study's metres (times %1)").arg(s);
}

} // namespace gf::core
