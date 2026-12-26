#include "core/Stress.h"

#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>

namespace gf::core {

double vonMises(const SymmetricTensor &s)
{
    const double a = s.xx - s.yy, b = s.yy - s.zz, c = s.zz - s.xx;
    return std::sqrt((a * a + b * b + c * c) / 2
                     + 3 * (s.xy * s.xy + s.yz * s.yz + s.zx * s.zx));
}

std::array<double, 3> principalValues(const SymmetricTensor &s)
{
    double m[3][3] = {{s.xx, s.xy, s.zx}, {s.xy, s.yy, s.yz}, {s.zx, s.yz, s.zz}};
    double v[3][3];
    double *mr[3] = {m[0], m[1], m[2]}, *vr[3] = {v[0], v[1], v[2]};
    double w[3];
    vtkMath::Jacobi(mr, w, vr);  // eigenvalues sorted largest first
    return {w[0], w[1], w[2]};
}

const char *const kVonMisesName = "von Mises stress (derived)";
const char *const kPrincipalName = "principal stresses (derived)";
const char *const kCycleVonMisesName = "largest von Mises stress in the cycle (derived)";
const char *const kCycleDisplacementName = "largest displacement in the cycle (derived)";
const char *const kRandomVonMisesName = "von Mises stress, 1 sigma (derived)";
const char *const kRandomDisplacementName = "displacement, 1 sigma (derived)";
const char *const kRandomAccelerationName = "acceleration, 1 sigma, g (derived)";
const char *const kCycleShapeName = "displacement furthest out (derived)";

void addDerivedStresses(vtkUnstructuredGrid *g, vtkDataArray *stress)
{
    const vtkIdType n = stress->GetNumberOfTuples();
    vtkNew<vtkDoubleArray> mises, principal;
    mises->SetName(kVonMisesName);
    mises->SetNumberOfTuples(n);
    principal->SetName(kPrincipalName);
    principal->SetNumberOfComponents(3);
    principal->SetComponentName(0, "S1");
    principal->SetComponentName(1, "S2");
    principal->SetComponentName(2, "S3");
    principal->SetNumberOfTuples(n);
    for (vtkIdType p = 0; p < n; ++p) {
        double s[6];
        stress->GetTuple(p, s);
        const SymmetricTensor t{s[0], s[1], s[2], s[3], s[4], s[5]};
        mises->SetValue(p, vonMises(t));
        const auto v = principalValues(t);
        principal->SetTuple(p, v.data());
    }
    g->GetPointData()->AddArray(mises);
    g->GetPointData()->AddArray(principal);
}

} // namespace gf::core
