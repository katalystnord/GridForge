// A part's values place by place, looked at before a solve (gui/MappedLook): each
// element in the color of what the deck will give it. No display needed.

#include "gui/MappedLook.h"
#include "gui/ResultsView.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <vtkActorCollection.h>
#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>
#include <vtkRenderer.h>
#include <vtkUnstructuredGrid.h>
#include <vtkXMLUnstructuredGridWriter.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>

using namespace gf::gui;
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
#define CASE(name)                           \
    void name();                             \
    static Register reg_##name(#name, name); \
    void name()
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

const QString files = QString(GF_FIXTURES) + "/mapped";

// box.step, 10 x 20 x 30 mm: a density rising from 0.3 g/cm3 at z = 0 to 0.6 at z = 30, and a stiffness by a table
// against it, 8000 to 20000 MPa; or a direction 30 degrees from x (mapped/README.md).
Setup foam()
{
    QString error;
    const Setup s = readSetup(QJsonDocument::fromJson(R"({"units": "mm-N-s", "groups": {"Block": {"solids": [1]}},
        "materials": {"Foam": {"values": {"YoungsModulus": 10000, "PoissonRatio": 0, "Density": 4e-10}, "by density": {"YoungsModulus": [[3e-10, 8000], [6e-10, 20000]]}}},
        "assign": {"Block": "Foam"},
        "mapped": {"Block": {"file": "gradient.vti", "length": "mm", "density": "density", "density unit": "g/cm^3"}},
        "steps": [{"name": "Warm", "kind": "heat"}]})").object(), &error);
    CHECK(error.isEmpty());
    return s;
}
Setup slanted()
{
    Setup s = foam();
    Mapped &from = s.mapped["Block"];
    from = {};
    from.file = "slant.vti", from.length = "m", from.x = QStringList{"first"};
    return s;
}
ResultsSeries meshed(const Setup &setup, const char *part = "box.step")
{
    QString error;
    ResultsSeries mesh = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/" + part, {5, 2}, &error);
    CHECK(error.isEmpty() && gf::mesh::addGroupSets(mesh, setup, &error));
    return mesh;
}
vtkDataArray *shownOn(vtkPolyData *p) { return p->GetPointData()->GetArray("shown"); }

} // namespace

CASE(each_side_has_its_elements_own_value)
{
    const Setup s = foam();
    const ResultsSeries mesh = meshed(s);
    const MappedLook look = lookAtPart(mesh, s, "Block", files);  // its only step, a heat one, does not hinder it
    CHECK(look.error.isEmpty() && look.shown.size() == 2 && !look.find("X"));
    const ResultsFrame f = mappedFrame(look, "Density", {});
    CHECK(f.surface && f.held && !f.slice && !f.arrows && f.edges->GetNumberOfCells() > 0);
    if (!f.surface)
        return;
    CHECK(f.surface->GetNumberOfPoints() == 3 * f.surface->GetNumberOfCells());  // not mixed from its neighbors'
    CHECK(f.range.first > 3e-10 && f.range.first < 3.3e-10 && f.range.second > 5.7e-10 && f.range.second < 6e-10);
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; c < f.surface->GetNumberOfCells(); ++c) {
        f.surface->GetCellPoints(c, ids);
        double z = 0;
        for (vtkIdType k = 0; k < 3; ++k) {
            z += f.surface->GetPoint(ids->GetId(k))[2] / 3;
            CHECK(shownOn(f.surface)->GetTuple1(ids->GetId(k)) == shownOn(f.surface)->GetTuple1(ids->GetId(0)));
        }
        // Its element's mean is that at its middle, within half an element (5 mm: 0.5e-10) of the side's.
        CHECK(std::abs(shownOn(f.surface)->GetTuple1(ids->GetId(0)) - (3e-10 + 1e-11 * z)) < 0.4e-10);
    }
}

CASE(the_stiffness_shown_is_the_tables)
{
    const Setup s = foam();
    const MappedLook look = lookAtPart(meshed(s), s, "Block", files);
    const MappedLook::Shown *rho = look.find("Density"), *e = look.find("YoungsModulus");
    CHECK(rho && e && rho->values.size() == e->values.size());
    for (size_t k = 0; rho && e && k < e->values.size(); ++k)
        CHECK(std::abs(e->values[k] - (8000 + 12000 * (rho->values[k] - 3e-10) / 3e-10)) < 1e-6 * 20000);
    const MappedWords w = mappedWords(look, s, mappedFrame(look, "YoungsModulus", {}));
    CHECK(w.title == "Young's modulus\nMPa");
    CHECK(w.caption.startsWith("Block, not solved: what each of its ") && w.caption.contains("gradient.vti\nby the material's table against density"));
}

CASE(a_cut_shows_the_inside)
{
    const Setup s = foam();
    const MappedLook look = lookAtPart(meshed(s), s, "Block", files);
    const ResultsFrame f = mappedFrame(look, "Density", {true, 2, 0.5, true});
    CHECK(f.slice && f.slicedAt > 14.99 && f.slicedAt < 15.01);
    if (!f.slice)
        return;
    double b[6];
    f.slice->GetBounds(b);
    CHECK(std::abs(b[4] - 15) < 0.01 && std::abs(b[5] - 15) < 0.01 && std::abs(b[1] - b[0] - 10) < 0.01 && std::abs(b[3] - b[2] - 20) < 0.01);
    // Every color on it is that of an element it goes through, and there are many.
    std::set<double> through, seen;
    for (vtkIdType c = 0; c < look.part->GetNumberOfCells(); ++c) {
        double of[6];
        look.part->GetCellBounds(c, of);
        if (of[4] < 15.001 && of[5] > 14.999)
            through.insert(look.find("Density")->values[size_t(c)]);
    }
    for (vtkIdType k = 0; k < f.slice->GetNumberOfPoints(); ++k)
        seen.insert(shownOn(f.slice)->GetTuple1(k));
    CHECK(seen.size() > 10 && std::includes(through.begin(), through.end(), seen.begin(), seen.end()));
    CHECK(f.range == mappedFrame(look, "Density", {}).range);  // one color, one value, however it is cut
    CHECK(mappedWords(look, s, f).caption.endsWith("\nslice across z at z = 15 mm"));
    // At its very ends too.
    for (double at : {0.0, 1.0})
        CHECK(mappedFrame(look, "Density", {true, 2, at, true}).slice->GetNumberOfCells() > 0);
}

CASE(directions_are_sticks_along_them_and_colored_by_how_far_they_turn)
{
    const Setup s = slanted();
    const MappedLook look = lookAtPart(meshed(s), s, "Block", files);
    CHECK(look.error.isEmpty() && look.shown.size() == 1 && !look.find("Y"));  // Y is not the file's
    const MappedLook::Shown *x = look.find("X");
    if (!x)
        return;
    CHECK(std::abs(x->middle[0] - std::sqrt(0.75)) < 1e-6 && std::abs(x->middle[1] - 0.5) < 1e-6 && std::abs(x->middle[2]) < 1e-6);
    for (double off : x->values)
        CHECK(off < 1e-3);
    const ResultsFrame f = mappedFrame(look, "X", {});
    CHECK((f.range == std::pair<double, double>{0, 1}) && f.arrows && f.arrows->GetNumberOfCells() > 100);
    CHECK(mappedWords(look, s, f).caption.contains("the middle one lies along (0.866, 0.5, 0); sticks: the material's X"));
    CHECK(mappedWords(look, s, f).title == "X, off its middle\ndegrees");
    // Drawn without a cut as well.
    ResultsView view;
    view.draw(f, "X", {0, 1}, "");
    vtkNew<vtkRenderer> r;
    view.addTo(r);
    const int uncut = r->GetActors()->GetNumberOfItems();
    ResultsFrame bare = f;
    bare.arrows = nullptr;
    view.draw(bare, "X", {0, 1}, "");
    r->RemoveAllViewProps();
    view.addTo(r);
    CHECK(uncut == r->GetActors()->GetNumberOfItems() + 1);
    CHECK(!mappedWords(look, s, mappedFrame(look, "X", {true, 0, 0.5, true})).caption.contains("velocity"));
}

CASE(one_part_of_several_alone)
{
    Setup s = foam();
    s.groups.front().solids = {2};
    s.mapped["Block"].file = "gradient.vti";
    const ResultsSeries mesh = meshed(s, "twoboxes.step");
    const MappedLook look = lookAtPart(mesh, s, "Block", files);
    // Its file does not reach the second block, which is said here and not first by the solver.
    CHECK(look.error.contains("elements lie outside gradient.vti") && look.shown.empty());
    CHECK(!mappedFrame(look, "Density", {}).surface);
    s.groups.front().solids = {1};
    const ResultsSeries first = meshed(s, "twoboxes.step");
    const MappedLook one = lookAtPart(first, s, "Block", files);
    const MappedLook::Shown *rho = one.find("Density");
    CHECK(one.error.isEmpty() && rho && vtkIdType(rho->values.size()) == one.part->GetNumberOfCells() && one.part->GetNumberOfCells() < first.points.front().grid->GetNumberOfCells());
    double b[6] = {}, all[6];
    if (one.part)
        one.part->GetBounds(b);
    first.points.front().grid->GetBounds(all);
    CHECK(b[1] - b[0] < all[1] - all[0] - 1);  // on points of its own: cut across its own middle
    CHECK(lookAtPart(first, s, "Nothing", files).error == "the mesh has no elements of Nothing");
}

CASE(where_the_file_has_none_the_cards_density_is_what_the_stiffness_goes_by)
{
    Setup s = foam();
    const ResultsSeries mesh = meshed(s);
    vtkUnstructuredGrid *g = mesh.points.front().grid;
    vtkNew<vtkUnstructuredGrid> cells;
    cells->CopyStructure(g);
    vtkNew<vtkDoubleArray> rho;
    rho->SetName("rho");
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        rho->InsertNextValue(c < 3 ? NAN : 500);
    cells->GetCellData()->AddArray(rho);
    QTemporaryDir dir;
    vtkNew<vtkXMLUnstructuredGridWriter> writer;
    writer->SetFileName(dir.filePath("some.vtu").toUtf8().constData());
    writer->SetInputData(cells);
    writer->Write();
    CHECK(QFile::copy(QString(GF_FIXTURES) + "/materials/Steel-Generic.FCMat", dir.filePath("steel.FCMat")));
    Material &m = s.materials.front();
    m.values.clear();
    m.card = "steel.FCMat";  // 7900 kg/m3
    m.byDensity["YoungsModulus"] = {{1e-10, 1000}, {1e-8, 100000}};
    Mapped &from = s.mapped["Block"];
    from.file = "some.vtu", from.density = "rho", from.densityUnit = "kg/m^3";
    const MappedLook look = lookAtPart(mesh, s, "Block", dir.path());
    const MappedLook::Shown *own = look.find("Density"), *e = look.find("YoungsModulus");
    CHECK(look.error.isEmpty() && own && e && look.notes.size() == 1);
    if (!own || !e)
        return;
    CHECK(std::isnan(own->values[0]) && std::abs(e->values[0] - 79000) < 1e-3 && std::abs(e->values[3] - 5000) < 1e-3);
    CHECK(mappedWords(look, s, mappedFrame(look, "Density", {})).caption.contains("gray: the file has none there"));
    CHECK(!mappedWords(look, s, mappedFrame(look, "YoungsModulus", {})).caption.contains("gray"));
}

int main()
{
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    return failures == 0 ? 0 : 1;
}
