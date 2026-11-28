// A mesh made in the geometry's millimetres, brought to the study's
// lengths (core/StudyLengths): an SI study's mesh in metres, every length
// it carries with it scaled as its dimension asks, and the provenance
// saying so. Known by hand: a length times 0.001, an area 1e-6, a volume
// 1e-9.

#include "core/StudyLengths.h"

#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkIntArray.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkSmartPointer.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::core;

namespace {

int failures = 0;
std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};
#define CASE(name)                                  \
    void name();                                    \
    static Register reg_##name(#name, name);        \
    void name()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

bool near(double a, double b) { return std::abs(a - b) <= 1e-12 * std::max(std::abs(b), 1e-300); }

// A mesh as gf_mesh leaves it: a point at (10, 20, 30) mm, one edge from
// the origin to it, one face of 600 mm2 centred at (10, 10, 15) behind a
// wall 1.5 thick, one solid of 6000 mm3 centred at (5, 10, 15).
ResultsSeries made()
{
    auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();  // as both meshers make them
    points->InsertNextPoint(0, 0, 0);
    points->InsertNextPoint(10, 20, 30);
    g->SetPoints(points);
    auto array = [&](const char *name, std::vector<double> values, int components) {
        vtkNew<vtkDoubleArray> a;
        a->SetName(name);
        a->SetNumberOfComponents(components);
        for (double v : values)
            a->InsertNextValue(v);
        g->GetFieldData()->AddArray(a);
    };
    array("edge ends", {0, 0, 0, 10, 20, 30}, 6);
    array("face area", {600}, 1);
    array("face centre", {10, 10, 15}, 3);
    array("face thickness", {1.5}, 1);
    array("solid volume", {6000}, 1);
    array("solid centre", {5, 10, 15}, 3);
    vtkNew<vtkIntArray> segments;  // numbers, not lengths
    segments->SetName("edge segments");
    segments->SetNumberOfComponents(3);
    const int s[3] = {1, 0, 1};
    segments->InsertNextTypedTuple(s);
    g->GetFieldData()->AddArray(segments);
    ResultsSeries series;
    series.points.push_back({0.0, g});
    series.provenance << "mesher: GridForge";
    return series;
}

double field(const ResultsSeries &s, const char *name, int k)
{
    vtkDataArray *a = s.points.front().grid->GetFieldData()->GetArray(name);
    return a ? a->GetComponent(k / a->GetNumberOfComponents(), k % a->GetNumberOfComponents()) : NAN;
}

} // namespace

CASE(an_si_studys_mesh_is_in_metres_and_every_length_with_it)
{
    ResultsSeries s = made();
    toStudyLengths(s, Units::MetreNewtonSecond);
    double p[3];
    s.points.front().grid->GetPoint(1, p);
    CHECK(near(p[0], 0.01) && near(p[1], 0.02) && near(p[2], 0.03));
    CHECK(near(field(s, "edge ends", 5), 0.03));
    CHECK(near(field(s, "face area", 0), 6e-4));
    CHECK(near(field(s, "face centre", 2), 0.015));
    CHECK(near(field(s, "face thickness", 0), 0.0015));
    CHECK(near(field(s, "solid volume", 0), 6e-6));
    CHECK(near(field(s, "solid centre", 0), 0.005));
    CHECK(field(s, "edge segments", 2) == 1);
    CHECK(s.provenance.size() == 2
          && s.provenance.back() == "lengths: the geometry's millimetres made the study's metres (times 0.001)");
}

CASE(a_millimetre_studys_mesh_is_left_as_it_is)
{
    ResultsSeries s = made();
    toStudyLengths(s, Units::MillimetreNewtonSecond);
    double p[3];
    s.points.front().grid->GetPoint(1, p);
    CHECK(p[0] == 10 && p[1] == 20 && p[2] == 30);
    CHECK(field(s, "face area", 0) == 600 && field(s, "solid volume", 0) == 6000);
    CHECK(s.provenance.size() == 1);
}

// The mesh's points may be shared with another grid (a mesh kept for the
// window): they are replaced, not changed in place.
CASE(the_points_scaled_are_the_meshs_own)
{
    ResultsSeries s = made();
    vtkSmartPointer<vtkPoints> before = s.points.front().grid->GetPoints();
    toStudyLengths(s, Units::MetreNewtonSecond);
    double p[3];
    before->GetPoint(1, p);
    CHECK(p[0] == 10);
}

int main()
{
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
