// A part's values place by place from a file (study spec 4.3): read onto the
// mesh's elements, written into the deck, and solved by ccx against answers worked
// out by hand (fixtures/mapped/README.md).

#include "calculix/DeckWriter.h"
#include "calculix/MaterialAxes.h"
#include "core/Job.h"
#include "core/ResultsSeries.h"
#include "core/Mapped.h"
#include "core/Setup.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
#include "core/StudyOutline.h"
#include "core/StudyRun.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkHDFReader.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPartitionedDataSet.h>
#include <vtkPointData.h>
#include <vtkXMLUnstructuredGridWriter.h>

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
const Mapped kGradient{"gradient.vti", "mm", {}, {}, "density", "g/cm^3", {}}, kSlant{"slant.vti", "m", {"first"}, {"other"}, {}, {}, {}};

QJsonObject object(const char *json) { return QJsonDocument::fromJson(json).object(); }

// box.step, 10 x 20 x 30 mm, pulled along z, its stiffness by a table against the file's density: 8000 MPa at
// the bottom's and 20000 at the top's, straight between.
QJsonObject pulled()
{
    return object(R"({"units": "mm-N-s", "groups": {"Bottom": {"faces": [5]}, "Top": {"faces": [6]}, "Block": {"solids": [1]}},
        "materials": {"Foam": {"values": {"YoungsModulus": 10000, "PoissonRatio": 0, "Density": 4e-10}, "by density": {"YoungsModulus": [[3e-10, 8000], [6e-10, 20000]]}}},
        "assign": {"Block": "Foam"},
        "mapped": {"Block": {"file": "gradient.vti", "length": "mm", "density": "density", "density unit": "g/cm^3"}},
        "supports": [{"group": "Bottom", "fixed": true}],
        "steps": [{"name": "Pull", "kind": "static", "loads": [{"group": "Top", "pressure": -10}], "output": ["displacement", "stress"]}]})");
}
// box-by-direction-turned, its directions from the file.
QJsonObject slanted()
{
    QFile f(QString(GF_FIXTURES) + "/calculix/box-by-direction-turned/pull.json");
    QJsonObject s = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject() : QJsonObject();
    s.remove("orientations");
    s["mapped"] = object(R"({"Block": {"file": "slant.vti", "length": "m", "X": "first", "Y": "other"}})");
    QJsonArray steps = s["steps"].toArray();
    QJsonObject step = steps[0].toObject();
    step["output"] = QJsonArray{"displacement", "stress", "stress in material axes"};
    steps[0] = step;
    s["steps"] = steps;
    return s;
}
QJsonObject with(QJsonObject o, const QStringList &path, const QJsonValue &value)
{
    if (path.size() > 1)
        o[path.front()] = with(o[path.front()].toObject(), path.mid(1), value);
    else if (value.isNull())
        o.remove(path.front());
    else
        o[path.front()] = value;
    return o;
}
QString readingSays(const QJsonObject &setup)
{
    QString error;
    readSetup(setup, &error);
    return error;
}

const ResultsSeries &box(double size = 5)
{
    static std::map<double, ResultsSeries> kept;
    ResultsSeries &mesh = kept[size];
    QString error;
    if (mesh.points.empty())
        mesh = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/box.step", {size, 2}, &error);
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    return mesh;
}
std::vector<vtkIdType> all(vtkUnstructuredGrid *g)
{
    std::vector<vtkIdType> out;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        out.push_back(c);
    return out;
}
std::array<double, 3> middle(vtkUnstructuredGrid *g, vtkIdType c)  // of a straight tetrahedron
{
    std::array<double, 3> m{};
    vtkNew<vtkIdList> ids;
    g->GetCellPoints(c, ids);
    for (int k = 0; k < 4; ++k)
        for (int d = 0; d < 3; ++d)
            m[size_t(d)] += g->GetPoint(ids->GetId(k))[d] / 4;
    return m;
}
QString refused(const QString &file, const Mapped &from, double lengthInFile)
{
    QString error;
    vtkUnstructuredGrid *g = box().points.front().grid;
    const MappedValues v = readMapped(files + "/" + file, from, g, all(g), lengthInFile, &error);
    return v.x.empty() && v.density.empty() ? error : "taken";
}

// The job written, and the deck of it, as the adapter does.
QString deckSays(const QJsonObject &json, const QString &folder, QString *deck = nullptr, double size = 5)
{
    QString error;
    const Setup setup = readSetup(json, &error);
    ResultsSeries mesh = box(size);
    if (error.isEmpty())
        gf::mesh::addGroupSets(mesh, setup, &error);
    if (error.isEmpty())
        writeSolveJob(folder, "structural.static", setup, json, files, mesh, &error);
    if (!error.isEmpty())
        return error;
    const SolveJob job = readSolveJob(folder, &error);
    const Setup again = error.isEmpty() ? readSetup(job.setup, &error) : Setup{};
    if (!error.isEmpty())
        return error;
    const QString text = gf::calculix::analysisInp(again, job.mesh, "mesh.inp", &error);
    if (deck)
        *deck = text;
    return error;
}

} // namespace

CASE(each_element_takes_the_density_of_the_file_where_it_is)
{
    vtkUnstructuredGrid *g = box().points.front().grid;
    QString error;
    const MappedValues v = readMapped(files + "/gradient.vti", kGradient, g, all(g), 1, &error);
    CHECK(error.isEmpty() && v.x.empty() && v.notes.isEmpty() && v.density.size() == size_t(g->GetNumberOfCells()));
    double worst = 0;
    for (size_t c = 0; c < v.density.size(); ++c)  // a mean over it: of a density even in z, that at its middle
        worst = std::max(worst, std::abs(v.density[c] - (0.3 + 0.01 * middle(g, vtkIdType(c))[2])));
    CHECK(worst < 1e-12);
    // In the study's units on the job's mesh.
    const Setup setup = readSetup(pulled(), &error);
    ResultsSeries mesh = box();
    gf::mesh::addGroupSets(mesh, setup, &error);
    const auto grid = withMapped(mesh, setup, files, nullptr, &error);
    CHECK(grid && error.isEmpty());
    if (grid)
        CHECK(std::abs(grid->GetCellData()->GetArray(kMappedDensity)->GetTuple1(0) / (v.density[0] * 1e-9) - 1) < 1e-12);
    CHECK(!mesh.points.front().grid->GetCellData()->GetArray(kMappedDensity));  // the mesh itself is as it was
}

CASE(a_direction_has_no_front_and_back)
{
    // Pointing one way in one cell and the other in the next, a mean of the arrows is nothing; of the lines it is the direction.
    vtkUnstructuredGrid *g = box().points.front().grid;
    QString error;
    const MappedValues v = readMapped(files + "/slant.vti", kSlant, g, all(g), 1e-3, &error);
    CHECK(error.isEmpty() && v.density.empty() && v.notes.isEmpty() && v.x.size() == size_t(g->GetNumberOfCells()));
    const double c = std::sqrt(0.75), s = 0.5;
    double worst = 0;
    for (size_t k = 0; k < v.x.size(); ++k) {
        const auto &x = v.x[k], &y = v.y[k];
        worst = std::max({worst, std::abs(std::abs(x[0] * c + x[1] * s) - 1), std::abs(std::abs(-y[0] * s + y[1] * c) - 1), std::abs(x[0] * y[0] + x[1] * y[1] + x[2] * y[2])});
    }
    CHECK(worst < 1e-12);
}

CASE(a_file_of_cells_gives_an_element_its_own)
{
    // The mesh itself as the file, with a number of its own in each cell.
    vtkUnstructuredGrid *g = box().points.front().grid;
    vtkNew<vtkUnstructuredGrid> cells;
    cells->CopyStructure(g);
    vtkNew<vtkDoubleArray> rho;
    rho->SetName("rho");
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        rho->InsertNextValue(300 + (c * 37) % 101);
    cells->GetCellData()->AddArray(rho);
    QTemporaryDir dir;
    vtkNew<vtkXMLUnstructuredGridWriter> writer;
    writer->SetFileName(dir.filePath("own.vtu").toUtf8().constData());
    writer->SetInputData(cells);
    writer->Write();
    QString error;
    const MappedValues v = readMapped(dir.filePath("own.vtu"), {"own.vtu", "mm", {}, {}, "rho", "kg/m^3", {}}, g, all(g), 1, &error);
    double worst = 0;
    for (size_t c = 0; c < v.density.size(); ++c)
        worst = std::max(worst, std::abs(v.density[c] - rho->GetValue(vtkIdType(c))));
    CHECK(error.isEmpty() && !v.density.empty() && worst < 1e-9);
}

CASE(a_file_that_does_not_fit_is_refused_and_says_why)
{
    CHECK(refused("gradient.vti", kGradient, 1) == "taken");
    CHECK(refused("none.vti", {"none.vti", "mm", {}, {}, "density", "g/cm^3", {}}, 1) == "no file none.vti");
    CHECK(refused("README.md", {"README.md", "mm", {}, {}, "density", "g/cm^3", {}}, 1).startsWith("README.md: values place by place are read from .vti"));
    CHECK(refused("gradient.vti", {"gradient.vti", "mm", {}, {}, "rho", "g/cm^3", {}}, 1) == "gradient.vti has no \"rho\"; it has density");
    CHECK(refused("slant.vti", {"slant.vti", "m", {}, {}, "first", "g/cm^3", {}}, 1e-3) == "slant.vti: \"first\" has 3 numbers to a place, not 1");
    // Its lengths taken as the mesh's own, mm for m: most of the part lies outside.
    const QString outside = refused("slant.vti", {"slant.vti", "mm", {"first"}, {"other"}, {}, {}, {}}, 1);
    CHECK(outside.contains(" elements lie outside slant.vti") && outside.contains("Are its lengths in mm"));
}

CASE(the_set_up_says_what_the_file_holds)
{
    CHECK(readingSays(pulled()).isEmpty() && readingSays(slanted()).isEmpty());
    const QStringList at{"mapped", "Block"};
    CHECK(readingSays(with(pulled(), at + QStringList{"length"}, QJsonValue())).startsWith("mapped.Block.length: what the file's lengths are in"));
    CHECK(readingSays(with(pulled(), at + QStringList{"length"}, "inch")).startsWith("mapped.Block.length"));
    CHECK(readingSays(with(pulled(), at + QStringList{"density unit"}, QJsonValue())).startsWith("mapped.Block.density: the file's name for it"));
    CHECK(readingSays(with(pulled(), at + QStringList{"file"}, QJsonValue())).startsWith("mapped.Block.file: not given"));
    CHECK(readingSays(with(pulled(), at + QStringList{"direction"}, "x")).startsWith("mapped.Block.direction: not a word here"));
    CHECK(readingSays(with(slanted(), at + QStringList{"X"}, QJsonArray{"a", "b"})).startsWith("mapped.Block.X: the file's name"));
    CHECK(readingSays(with(pulled(), {"mapped"}, object(R"({"Block": {"file": "a.vti", "length": "mm"}})"))).startsWith("mapped.Block: nothing is taken"));
    CHECK(readingSays(with(pulled(), {"mapped"}, object(R"({"Top": {}})"))) == "mapped: group \"Top\" holds no solids");
    CHECK(readingSays(with(pulled(), {"mapped"}, object(R"({"Bar": {}})"))) == "mapped: no group \"Bar\"");
    // One direction alone will do, and beside one said for the whole part.
    CHECK(readingSays(with(slanted(), at + QStringList{"Y"}, QJsonValue())).isEmpty() && readingSays(with(slanted(), at + QStringList{"X"}, QJsonValue())).isEmpty());
    CHECK(readingSays(with(slanted(), {"orientations"}, object(R"({"Block": {"X": {"x": 1}}})"))).isEmpty());
    const QStringList table{"materials", "Foam", "by density", "YoungsModulus"};
    CHECK(readingSays(with(pulled(), table, QJsonArray() << QJsonArray{3e-10, 5000})) == "materials.Foam.by density.YoungsModulus: a table has two rows or more");
    CHECK(readingSays(with(pulled(), table, QJsonArray{QJsonArray{3e-10, 5000}, QJsonArray{3e-10, 6000}})).contains("each above the one before"));
    CHECK(readingSays(with(pulled(), table, QJsonArray{QJsonArray{3e-10, 5000}, QJsonArray{4e-10, 0}})).contains("it is above 0"));
    CHECK(readingSays(with(pulled(), table, QJsonArray{QJsonArray{3e-10}, 7})).contains("rows of a density and the value there"));
    CHECK(readingSays(with(pulled(), {"materials", "Foam", "by density", "power"}, 2)).startsWith("materials.Foam.by density.power: not a word here"));
    CHECK(readingSays(with(pulled(), {"materials", "Foam", "plastic"}, "inputs/a.inp")).startsWith("materials.Foam.by density: beside \"plastic\""));
}

CASE(the_deck_has_directions_for_each_element_and_a_material_for_each_density)
{
    QTemporaryDir dir;
    QString deck;
    CHECK(deckSays(slanted(), dir.path(), &deck).isEmpty());
    CHECK(deck.count("*DISTRIBUTION, NAME=WAYS1, LOCATION=ELEMENT\n") == 1 && deck.contains("*ORIENTATION, NAME=LIES1, SYSTEM=RECTANGULAR\nWAYS1\n"));
    const QString ways = deck.section("LOCATION=ELEMENT\n", 1).section("*ORIENTATION", 0, 0);
    CHECK(ways.count('\n') == box().points.front().grid->GetNumberOfCells() + 1);  // and what an element without one has

    CHECK(deckSays(pulled(), dir.path(), &deck).isEmpty());
    // From 0.3 to 0.6 is 69 hundredths of a power of e; every element in one group, and only one.
    const int groups = int(deck.count("*MATERIAL, NAME=MAPPED1_"));
    CHECK(groups > 40 && groups < 72 && deck.count("*SOLID SECTION") == groups);
    // The first: its stiffness as the table has it at its own density.
    auto first = [&](double *e, double *rho) {
        const QString m = deck.section("*MATERIAL, NAME=MAPPED1_1\n", 1);
        *e = m.section('\n', 1, 1).section(',', 0, 0).toDouble(), *rho = m.section("*DENSITY\n", 1).section('\n', 0, 0).toDouble();
    };
    double e = 0, rho = 0, e2 = 0, rho2 = 0;
    first(&e, &rho);
    CHECK(rho > 2.9e-10 && rho < 3.4e-10 && std::abs(e / (8000 + (rho - 3e-10) / 3e-10 * 12000) - 1) < 1e-9);
    // Held beyond the ends of a table, its weight its own all the same.
    CHECK(deckSays(with(pulled(), {"materials", "Foam", "by density", "YoungsModulus"}, QJsonArray{QJsonArray{4e-10, 10000}, QJsonArray{5e-10, 15625}}), dir.path(), &deck).isEmpty());
    first(&e2, &rho2);
    CHECK(e2 == 10000 && rho2 == rho);
    CHECK(deck.section("*MATERIAL, NAME=", -1).section('\n', 2, 2).section(',', 0, 0).toDouble() == 15625);
}

CASE(a_density_alone_changes_the_weight_and_nothing_else)
{
    QTemporaryDir dir;
    QString deck;
    CHECK(deckSays(with(pulled(), {"materials", "Foam", "by density"}, QJsonValue()), dir.path(), &deck).isEmpty());
    const int groups = int(deck.count("*MATERIAL, NAME=MAPPED1_"));
    CHECK(groups > 40 && deck.count("*ELASTIC\n10000, 0\n") >= groups && deck.contains("the stiffness is the same throughout"));
    QString error;
    CHECK(readSolveJob(dir.path(), &error).setup["mapped"].toObject()["Block"].toObject()["notes"].toArray().at(0).toString().contains("has no table against density"));
}

CASE(directions_for_a_uniform_material_are_said_to_change_nothing)
{
    QTemporaryDir dir;
    QString deck, error;
    CHECK(deckSays(with(slanted(), {"materials", "Wood", "values"}, object(R"({"YoungsModulus": 11000, "PoissonRatio": 0.3})")), dir.path(), &deck).isEmpty());
    CHECK(!deck.contains("*ORIENTATION") && deck.contains("*ELASTIC\n11000, 0.3\n"));
    CHECK(readSolveJob(dir.path(), &error).setup["mapped"].toObject()["Block"].toObject()["notes"].toArray().at(0).toString().contains("change nothing"));
}

CASE(what_cannot_be_solved_so_is_refused)
{
    QTemporaryDir dir;
    const QStringList tables{"materials", "Foam", "by density"};
    CHECK(deckSays(with(pulled(), tables, object(R"({"YoungsModulusX": [[3e-10, 1], [4e-10, 2]]})")), dir.path())
          == "material Foam has a table of YoungsModulusX against density, and its stiffness is the same in all directions (YoungsModulus and PoissonRatio)");
    QJsonObject steps = with(pulled(), {"materials", "Foam", "values", "ThermalConductivity"}, 0.1);
    steps["steps"] = QJsonArray{object(R"({"name": "Warm", "kind": "heat", "loads": [{"group": "Top", "temperature": 300}]})")};
    CHECK(deckSays(steps, dir.path()) == "step Warm: a heat step with values place by place in Block is not checked yet");
    // Whichever solver it is for: no toolkit is handed values it would pass over.
    steps["steps"] = QJsonArray{object(R"({"name": "Air", "kind": "flow", "inlets": [{"group": "Bottom", "speed": 1}], "outlets": [{"group": "Top", "pressure": 0}]})")};
    CHECK(deckSays(with(steps, {"supports"}, QJsonValue()), dir.path()) == "step Air: a flow step with values place by place in Block is not checked yet");
}

CASE(a_files_density_is_enough_where_the_material_has_none)
{
    // Weight, and what rings: the mass is the file's.
    QTemporaryDir dir;
    QJsonObject json = with(pulled(), {"materials", "Foam", "values"}, object(R"({"YoungsModulus": 10000, "PoissonRatio": 0.3})"));
    json["steps"] = QJsonDocument::fromJson(R"([{"name": "Ring", "kind": "frequency", "modes": 3, "output": ["displacement"]}])").array();
    QString deck, says = deckSays(json, dir.filePath("ring"), &deck);
    CHECK(says.isEmpty() && deck.count("*DENSITY") > 10);
    if (!says.isEmpty())
        std::printf("  (%s)\n", qPrintable(says));
    json["steps"] = QJsonDocument::fromJson(R"([{"name": "Hang", "kind": "static", "loads": [{"gravity": {"z": -9810}}], "output": ["displacement"]}])").array();
    says = deckSays(json, dir.filePath("hang"), &deck);
    CHECK(says.isEmpty() && deck.contains(", GRAV, "));
    if (!says.isEmpty())
        std::printf("  (%s)\n", qPrintable(says));
    CHECK(deckSays(with(json, {"mapped"}, QJsonValue()), dir.filePath("bare")).contains("material Foam has no Density"));
}

CASE(values_for_a_group_that_has_its_material_by_another_are_refused)
{
    QTemporaryDir dir;
    QJsonObject json = with(pulled(), {"groups", "Same"}, object(R"({"solids": [1]})"));
    json = with(with(json, {"assign"}, object(R"({"Same": "Foam"})")), {"orientations"}, QJsonValue());
    CHECK(deckSays(json, dir.filePath("a")).contains("mapped.Block: no material is given to Block itself; its solids take theirs by Same, so say it of that"));
    json = with(with(json, {"mapped"}, QJsonValue()), {"orientations"}, object(R"({"Block": {"X": {"y": 1}}})"));
    CHECK(deckSays(json, dir.filePath("b")).contains("orientations.Block: no material is given to Block itself"));
    CHECK(deckSays(with(json, {"orientations"}, QJsonValue()), dir.filePath("c")).isEmpty());
}

CASE(an_element_without_a_density_takes_the_materials_own_and_it_is_said)
{
    vtkUnstructuredGrid *g = box().points.front().grid;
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
    QString error;
    const MappedValues v = readMapped(dir.filePath("some.vtu"), {"some.vtu", "mm", {}, {}, "rho", "kg/m^3", {}}, g, all(g), 1, &error);
    CHECK(error.isEmpty() && v.notes == QStringList{QString("some.vtu has no density in 3 of %1 elements, which take the material's own").arg(g->GetNumberOfCells())});
}

CASE(one_direction_or_three_arrays_of_it_will_do)
{
    // The slanted file again with X as three arrays of one number, as tomviz writes a direction; and X alone: Y is then
    // the part's own made square to it, which for a slant about z is the file's.
    vtkUnstructuredGrid *g = box().points.front().grid;
    vtkNew<vtkUnstructuredGrid> cells;
    cells->CopyStructure(g);
    const double c = std::sqrt(0.75), s = 0.5;
    for (const auto &[name, v] : {std::pair{"Direction X", c}, std::pair{"Direction Y", s}, std::pair{"Direction Z", 0.0}}) {
        vtkNew<vtkDoubleArray> a;
        a->SetName(name);
        for (vtkIdType k = 0; k < g->GetNumberOfCells(); ++k)
            a->InsertNextValue(k % 2 ? -v : v);
        cells->GetCellData()->AddArray(a);
    }
    QTemporaryDir dir;
    vtkNew<vtkXMLUnstructuredGridWriter> writer;
    writer->SetFileName(dir.filePath("three.vtu").toUtf8().constData());
    writer->SetInputData(cells);
    writer->Write();
    auto axes = [&](const char *key, const QJsonValue &names) {
        QJsonObject json = slanted();
        json["mapped"] = QJsonObject{{"Block", QJsonObject{{"file", dir.filePath("three.vtu")}, {"length", "mm"}, {key, names}}}};
        QString error;
        const Setup setup = readSetup(json, &error);
        ResultsSeries mesh = box();
        gf::mesh::addGroupSets(mesh, setup, &error);
        const auto grid = withMapped(mesh, setup, files, nullptr, &error);
        double worst = grid && error.isEmpty() ? 0 : 1;
        for (vtkIdType k = 0; grid && k < grid->GetNumberOfCells(); ++k) {
            const double *x = grid->GetCellData()->GetArray(kMappedX)->GetTuple3(k);
            worst = std::max(worst, std::abs(std::abs(x[0] * (key[0] == 'X' ? c : s) + x[1] * (key[0] == 'X' ? s : -c)) - 1));
            const double *y = grid->GetCellData()->GetArray(kMappedY)->GetTuple3(k);
            worst = std::max(worst, std::abs(std::abs(y[0] * (key[0] == 'X' ? -s : c) + y[1] * (key[0] == 'X' ? c : s)) - 1));
        }
        return worst;
    };
    const QJsonArray three{"Direction X", "Direction Y", "Direction Z"};
    CHECK(axes("X", three) < 1e-12);
    CHECK(axes("Y", three) < 1e-12);  // the same taken for its Y: X is the model's x made square to it
}

CASE(each_element_has_its_own_directions_in_the_deck)
{
    // The mesh itself as the file, turned by another angle in each cell.
    vtkUnstructuredGrid *g = box().points.front().grid;
    vtkNew<vtkUnstructuredGrid> cells;
    cells->CopyStructure(g);
    vtkNew<vtkDoubleArray> first, other;
    for (vtkDoubleArray *a : {first.Get(), other.Get()})
        a->SetNumberOfComponents(3);
    first->SetName("first");
    other->SetName("other");
    auto turned = [](vtkIdType c) { return double(c * 7 % 90) * 3.14159265358979 / 180; };
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        first->InsertNextTuple3(std::cos(turned(c)), 0, std::sin(turned(c)));
        other->InsertNextTuple3(0, 1, 0);
    }
    cells->GetCellData()->AddArray(first);
    cells->GetCellData()->AddArray(other);
    QTemporaryDir dir;
    vtkNew<vtkXMLUnstructuredGridWriter> writer;
    writer->SetFileName(dir.filePath("own.vtu").toUtf8().constData());
    writer->SetInputData(cells);
    writer->Write();
    QJsonObject setup = with(slanted(), {"mapped", "Block", "file"}, dir.filePath("own.vtu"));
    setup = with(setup, {"mapped", "Block", "length"}, "mm");
    QString deck;
    CHECK(deckSays(setup, dir.path(), &deck).isEmpty());
    const QStringList lines = deck.section("LOCATION=ELEMENT\n", 1).section("\n*ORIENTATION", 0, 0).split('\n').mid(1);
    CHECK(lines.size() == g->GetNumberOfCells());
    double worst = lines.isEmpty() ? 1 : 0;
    for (const QString &line : lines) {
        const QStringList n = line.split(',');
        const double t = turned(n[0].toLongLong() - 1);  // the box's elements are numbered from 1
        worst = std::max({worst, std::abs(std::abs(n[1].toDouble() * std::cos(t) + n[3].toDouble() * std::sin(t)) - 1), std::abs(std::abs(n[5].toDouble()) - 1)});
    }
    CHECK(worst < 1e-9);
}

CASE(where_the_axes_turn_fast_the_stress_in_them_is_left_out)
{
    // Half the block's elements are turned `degrees` off the others, all pulled alike along x.
    auto kept = [](double degrees, QString *note) {
        QString error;
        const Setup setup = readSetup(slanted(), &error);
        ResultsSeries s = box();
        gf::mesh::addGroupSets(s, setup, &error);
        auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
        g->ShallowCopy(s.points.front().grid);
        s.points.front().grid = g;
        vtkNew<vtkDoubleArray> way, square, stress;
        way->SetName(kMappedX);
        square->SetName(kMappedY);
        for (vtkDoubleArray *a : {way.Get(), square.Get()})
            a->SetNumberOfComponents(3);
        for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
            const double a = (middle(g, c)[2] > 15 ? degrees : 0) * 3.14159265358979 / 180, sign = c % 2 ? -1 : 1;
            way->InsertNextTuple3(sign * std::cos(a), sign * std::sin(a), 0);
            square->InsertNextTuple3(-std::sin(a), std::cos(a), 0);
        }
        g->GetCellData()->AddArray(way);
        g->GetCellData()->AddArray(square);
        stress->SetName("STRESS");
        stress->SetNumberOfComponents(6);
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            const double t[6] = {10, 0, 0, 0, 0, 0};
            stress->InsertNextTuple(t);
        }
        g->GetPointData()->AddArray(stress);
        *note = gf::calculix::addMaterialStress(s, setup);
        vtkDataArray *along = g->GetPointData()->GetArray(gf::calculix::kMaterialStressName);
        int out = 0;
        for (vtkIdType p = 0; along && p < along->GetNumberOfTuples(); ++p)
            out += !std::isfinite(along->GetComponent(p, 0));
        return along ? out : -1;
    };
    QString note;
    CHECK(kept(9, &note) == 0 && note.isEmpty());
    const int out = kept(30, &note);
    CHECK(out > 0 && out < box().points.front().grid->GetNumberOfPoints() / 2 && note.startsWith(QString("at %1 of ").arg(out)));
}

CASE(each_part_of_the_stress_goes_where_the_axes_put_it)
{
    // X along y, Y along z, so Z along x; six parts that all differ.
    QString error;
    QJsonObject json = with(slanted(), {"mapped"}, QJsonValue());
    json["orientations"] = object(R"({"Block": {"X": {"y": 1}, "Y": {"z": 1}}})");
    const Setup setup = readSetup(json, &error);
    ResultsSeries s = box();
    gf::mesh::addGroupSets(s, setup, &error);
    auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
    g->ShallowCopy(s.points.front().grid);
    s.points.front().grid = g;
    vtkNew<vtkDoubleArray> stress;
    stress->SetName("STRESS");
    stress->SetNumberOfComponents(6);  // XX, YY, ZZ, XY, YZ, XZ
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const double t[6] = {1, 2, 3, 4, 5, 6};
        stress->InsertNextTuple(t);
    }
    g->GetPointData()->AddArray(stress);
    CHECK(error.isEmpty() && gf::calculix::addMaterialStress(s, setup).isEmpty());
    vtkDataArray *own = g->GetPointData()->GetArray(gf::calculix::kMaterialStressName);
    CHECK(own);
    const double by[6] = {2, 3, 1, 5, 6, 4};
    for (int k = 0; own && k < 6; ++k)
        CHECK(std::abs(own->GetComponent(0, k) - by[k]) < 1e-12);
}

CASE(a_file_is_given_to_a_part_and_taken_out)
{
    QString error;
    MappedFile seen = lookAtMapped(files + "/slant.vti", &error);
    CHECK(error.isEmpty() && seen.arrays.size() == 2 && seen.arrays[0].name == "first" && seen.arrays[0].parts == 3 && seen.places == 48);
    CHECK(std::abs(seen.size[2] - 0.03) < 1e-12);
    seen = lookAtMapped(files + "/gradient.vti", &error);
    CHECK(seen.arrays.size() == 1 && seen.arrays[0].parts == 1 && std::abs(seen.arrays[0].least - 0.3) < 1e-12 && std::abs(seen.arrays[0].most - 0.6) < 1e-12);
    CHECK(lookAtMapped(files + "/README.md", &error).arrays.empty() && error.startsWith("README.md: values place by place are read from"));

    QTemporaryDir dir;
    QFile study(dir.filePath("study.json"));
    CHECK(study.open(QIODevice::WriteOnly));
    QJsonObject setup = with(with(pulled(), {"mapped"}, QJsonValue()), {"materials", "Foam", "by density"}, QJsonValue());
    setup["orientations"] = object(R"({"Block": {"X": {"z": 1}}})");
    study.write(QJsonDocument(QJsonObject{{"format", "gridforge-study"}, {"version", "1.0"}, {"steps", QJsonArray{}}, {"setup", setup}}).toJson());
    study.close();
    // Its file kept, once however often it is given; another of its name beside it.
    QString kept;
    CHECK(keepMapped(dir.path(), files + "/slant.vti", &kept, &error) && kept == "inputs/slant.vti");
    CHECK(keepMapped(dir.path(), files + "/slant.vti", &kept, &error) && kept == "inputs/slant.vti");
    CHECK(keepMapped(dir.path(), dir.filePath("inputs/slant.vti"), &kept, &error) && kept == "inputs/slant.vti");
    QDir().mkpath(dir.filePath("other"));
    CHECK(QFile::copy(files + "/gradient.vti", dir.filePath("other/slant.vti")));
    CHECK(keepMapped(dir.path(), dir.filePath("other/slant.vti"), &kept, &error) && kept == "inputs/slant-2.vti");

    // Whatever the material is, and beside how the part is turned.
    const Mapped both{"inputs/slant.vti", "m", {"first"}, {"a", "b", "c"}, {}, {}, {}}, density{"inputs/slant-2.vti", "mm", {}, {}, "density", "g/cm^3", {}};
    CHECK(giveMapped(dir.path(), "Block", both, &error));
    Study now = readStudy(dir.path(), &error);
    CHECK(error.isEmpty() && now.setup.orientations.size() == 1 && now.setup.mapped.at("Block").x == QStringList{"first"} && now.setup.mapped.at("Block").y == (QStringList{"a", "b", "c"}));
    CHECK(!giveMapped(dir.path(), "Top", density, &error) && error.contains("group \"Top\" holds no solids"));
    CHECK(giveMapped(dir.path(), "Block", density, &error));
    now = readStudy(dir.path(), &error);
    CHECK(now.setup.mapped.at("Block").x.isEmpty() && now.setup.mapped.at("Block").densityUnit == "g/cm^3");

    // The material's table, and its own value again.
    CHECK(setValueByDensity(dir.path(), "Foam", "YoungsModulus", {{3e-10, 5000}, {6e-10, 20000}}, &error));
    now = readStudy(dir.path(), &error);
    CHECK(now.setup.material("Foam")->byDensity.at("YoungsModulus") == (std::vector<std::array<double, 2>>{{3e-10, 5000}, {6e-10, 20000}}));
    CHECK(!makeByDirection(dir.path(), "Foam", &error) && error.contains("a table against density"));
    CHECK(!setValueByDensity(dir.path(), "Foam", "YoungsModulus", {{3e-10, 5000}}, &error) && error.contains("two rows or more"));
    CHECK(setValueByDensity(dir.path(), "Foam", "YoungsModulus", {}, &error));
    CHECK(removeMapped(dir.path(), "Block", &error));
    now = readStudy(dir.path(), &error);
    CHECK(now.setup.mapped.empty() && now.setup.material("Foam")->byDensity.empty() && !now.setupJson.contains("mapped") && QFile::exists(dir.filePath("inputs/slant.vti")));
}

CASE(a_group_renamed_keeps_its_file_and_a_changed_file_is_seen)
{
    QTemporaryDir dir;
    CHECK(QFile::copy(files + "/gradient.vti", dir.filePath("gradient.vti")));
    QFile::setPermissions(dir.filePath("gradient.vti"), QFile::ReadOwner | QFile::WriteOwner);
    QFile study(dir.filePath("study.json"));
    CHECK(study.open(QIODevice::WriteOnly));
    study.write(QJsonDocument(object(R"({"format": "gridforge-study", "version": "1.0", "steps": [
        {"id": "solve", "kind": "solve", "toolkit": "gridforge-calculix", "parameters": {"kind": "structural.static"}}]})")).toJson());
    study.close();
    CHECK(study.open(QIODevice::ReadOnly));
    QJsonObject root = QJsonDocument::fromJson(study.readAll()).object();
    study.close();
    root["setup"] = pulled();
    CHECK(study.open(QIODevice::WriteOnly));
    study.write(QJsonDocument(root).toJson());
    study.close();
    QString error;
    CHECK(renameGroup(dir.path(), "Block", "Core", &error));
    const Study now = readStudy(dir.path(), &error);
    CHECK(error.isEmpty() && now.setup.mapped.size() == 1 && now.setup.mapped.count("Core"));
    if (now.steps.empty()) {
        CHECK(!"the study has a step");
        return;
    }
    const QJsonObject before = fingerprint(now, now.steps.front(), {}, &error);
    CHECK(before["files"].toObject().contains("gradient.vti"));
    QFile given(dir.filePath("gradient.vti"));
    CHECK(given.open(QIODevice::Append));
    given.write("\n");
    given.close();
    CHECK(fingerprint(now, now.steps.front(), {}, &error) != before);
}

namespace {

// Solved by gf-calculix; its results' grid.
vtkSmartPointer<vtkUnstructuredGrid> solved(const char *adapter, const QString &folder, const QJsonObject &setup, QString *said, double size = 5)
{
    QDir(folder).removeRecursively();
    QDir().mkpath(folder);
    const QString why = deckSays(setup, folder, nullptr, size);
    if (!why.isEmpty()) {
        std::printf("  (%s)\n", qPrintable(why));
        return nullptr;
    }
    QProcess p;
    p.start(QString::fromLocal8Bit(adapter), {folder});
    p.waitForFinished(300000);
    *said = QString::fromUtf8(p.readAllStandardOutput());
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName((folder + "/results/results.vtkhdf").toUtf8().constData());
    reader->Update();
    vtkDataObject *out = reader->GetOutputDataObject(0);
    if (auto *grid = vtkUnstructuredGrid::SafeDownCast(out))
        return grid;
    if (auto *many = vtkPartitionedDataSetCollection::SafeDownCast(out); many && many->GetNumberOfPartitionedDataSets() > 0)
        return vtkUnstructuredGrid::SafeDownCast(many->GetPartitionedDataSet(0)->GetPartition(0));
    std::printf("  (no results: %s)\n", qPrintable(said->right(400)));
    return nullptr;
}

void solveBoth(const char *adapter, const QString &folder)
{
    QString said;
    // Each element is even inside, so a coarse mesh is a little stiff, and a finer one less.
    double off[2] = {1, 1};
    for (int finer : {0, 1}) {
        const auto g = solved(adapter, folder + "/pulled", pulled(), &said, finer ? 2.5 : 5);
        CHECK(g);
        if (!g)
            continue;
        vtkDataArray *u = g->GetPointData()->GetArray("DISP");
        double sum = 0;
        int n = 0;
        for (vtkIdType p = 0; u && p < g->GetNumberOfPoints(); ++p)
            if (g->GetPoint(p)[2] > 30 - 1e-6)
                sum += u->GetComponent(p, 2), ++n;
        const double grew = n ? sum / n : 0;
        std::printf("  the block grew by %.6f mm; by hand 0.022907\n", grew);
        off[finer] = std::abs(grew / (0.025 * std::log(2.5)) - 1);
        vtkDataArray *rho = g->GetCellData()->GetArray(kMappedDensity);
        CHECK(rho && rho->GetRange()[0] > 2.9e-10 && rho->GetRange()[1] < 6.1e-10);  // beside the results, to be seen
    }
    CHECK(off[0] < 0.005 && off[1] < 0.0015 && off[1] < off[0] / 2.5);
    if (const auto g = solved(adapter, folder + "/slanted", slanted(), &said)) {
        // Lekhnitskii's: the strain along x, and the pull in the material's own axes.
        const double ex = 11000, ey = 900, c2 = 0.75, s2 = 0.25;
        const double strain = 10 * (c2 * c2 / ex + s2 * s2 / ey + s2 * c2 * (1 / 700.0 - 2 * 0.37 / ex));
        vtkDataArray *u = g->GetPointData()->GetArray("DISP"), *own = g->GetPointData()->GetArray(gf::calculix::kMaterialStressName);
        CHECK(u && own);
        if (!u || !own)
            return;
        double at[2] = {}, worst = 0;
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            const double *x = g->GetPoint(p);
            for (int end : {0, 1})
                if (std::abs(x[0] - 10 * end) < 1e-6 && std::abs(x[1]) < 1e-6 && std::abs(x[2]) < 1e-6)
                    at[end] = u->GetComponent(p, 0);
            const double off = std::max({std::abs(own->GetComponent(p, 0) - 7.5), std::abs(own->GetComponent(p, 1) - 2.5), std::abs(own->GetComponent(p, 2)), std::abs(std::abs(own->GetComponent(p, 3)) - 10 * std::sqrt(c2 * s2))});
            worst = std::isfinite(off) ? std::max(worst, off) : INFINITY;
        }
        CHECK(std::abs((at[1] - at[0]) / 10 / strain - 1) < 1e-4);
        CHECK(worst < 2e-3);
        if (std::abs((at[1] - at[0]) / 10 / strain - 1) >= 1e-4 || worst >= 2e-3)
            std::printf("  (strain %.8f, by hand %.8f; stresses off by %.3g)\n", (at[1] - at[0]) / 10, strain, worst);
    } else {
        CHECK(!"slanted solved");
    }
    // What nobody said is taken, and the run says what it took.
    QJsonObject unsaid = with(slanted(), {"mapped"}, QJsonValue());
    CHECK(solved(adapter, folder + "/unsaid", unsaid, &said) && said.contains("does not say how it is turned in Block: its X, Y and Z were taken as the model's"));
    CHECK(solved(adapter, folder + "/table", with(pulled(), {"mapped"}, QJsonValue()), &said) && said.contains("no file gives Block a density place by place")
          && !said.contains("turned"));
}

} // namespace

int main(int argc, char *argv[])
{
    if (argc == 4 && QString(argv[1]) == "--solve") {
        solveBoth(argv[2], QString::fromLocal8Bit(argv[3]));
    } else {
        for (const auto &[name, run] : cases()) {
            std::printf("%s\n", name);
            run();
        }
    }
    return failures ? 1 : 0;
}
