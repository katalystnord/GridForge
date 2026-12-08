#include "core/SideFaces.h"

#include <vtkDataArray.h>
#include <vtkFieldData.h>
#include <vtkIdTypeArray.h>
#include <vtkNew.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>

namespace gf::core {

SideKey sideKey(std::vector<vtkIdType> corners)
{
    std::sort(corners.begin(), corners.end());
    SideKey key{-1, -1, -1, -1};
    for (size_t k = 0; k < corners.size() && k < 4; ++k)
        key[k] = corners[k];
    return key;
}

void setSideFaces(vtkUnstructuredGrid *grid, const std::map<SideKey, int> &faces)
{
    vtkNew<vtkIdTypeArray> a;
    a->SetName("side faces");
    a->SetNumberOfComponents(5);
    for (const auto &[key, face] : faces) {
        const vtkIdType t[5] = {key[0], key[1], key[2], key[3], face};
        a->InsertNextTypedTuple(t);
    }
    grid->GetFieldData()->AddArray(a);
}

std::map<SideKey, int> sideFaces(vtkUnstructuredGrid *grid)
{
    std::map<SideKey, int> out;
    vtkDataArray *a = grid ? grid->GetFieldData()->GetArray("side faces") : nullptr;
    if (!a || a->GetNumberOfComponents() != 5)
        return out;
    for (vtkIdType i = 0; i < a->GetNumberOfTuples(); ++i) {
        const SideKey key{vtkIdType(a->GetComponent(i, 0)), vtkIdType(a->GetComponent(i, 1)),
                          vtkIdType(a->GetComponent(i, 2)), vtkIdType(a->GetComponent(i, 3))};
        out[key] = int(a->GetComponent(i, 4));
    }
    return out;
}

} // namespace gf::core
