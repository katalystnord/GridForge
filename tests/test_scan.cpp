// What a scan says of a part's inside (study spec 4.3, "From a scan"): read onto the
// mesh's elements, written into the deck, and solved by ccx against answers worked
// out by hand (fixtures/scan/README.md).

#include "calculix/DeckWriter.h"
#include "calculix/GrainStress.h"
#include "core/Job.h"
#include "core/ResultsSeries.h"
#include "core/Scan.h"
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

const QString scans = QString(GF_FIXTURES) + "/scan";
const Scan kGradient{"gradient.vti", "mm", {}, {}, "density", "g/cm^3", {}}, kSlant{"slant.vti", "m", "grain", "rings", {}, {}, {}};

QJsonObject object(const char *json) { return QJsonDocument::fromJson(json).object(); }

// box.step, 10 x 20 x 30 mm, pulled along z, its stiffness by the square of the scan's density.
QJsonObject pulled()
{
    return object(R"({"units": "mm-N-s", "groups": {"Bottom": {"faces": [5]}, "Top": {"faces": [6]}, "Block": {"solids": [1]}},
        "materials": {"Foam": {"values": {"YoungsModulus": 10000, "PoissonRatio": 0, "Density": 4e-10}, "by density": {"power": 2}}},
        "assign": {"Block": "Foam"},
        "scans": {"Block": {"file": "gradient.vti", "length": "mm", "density": "density", "density unit": "g/cm^3"}},
        "supports": [{"group": "Bottom", "fixed": true}],
        "steps": [{"name": "Pull", "kind": "static", "loads": [{"group": "Top", "pressure": -10}], "output": ["displacement", "stress"]}]})");
}
// box-slant-grain, its grain from the scan.
QJsonObject slanted()
{
    QFile f(QString(GF_FIXTURES) + "/calculix/box-slant-grain/pull.json");
    QJsonObject s = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject() : QJsonObject();
    s.remove("directions");
    s["scans"] = object(R"({"Block": {"file": "slant.vti", "length": "m", "along": "grain", "across": "rings"}})");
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
QString refused(const QString &file, const Scan &scan, double lengthInFile)
{
    QString error;
    vtkUnstructuredGrid *g = box().points.front().grid;
    const ScanValues v = readScan(scans + "/" + file, scan, g, all(g), lengthInFile, &error);
    return v.along.empty() && v.density.empty() ? error : "taken";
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
        writeSolveJob(folder, "structural.static", setup, json, scans, mesh, &error);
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

CASE(each_element_takes_the_density_of_the_scan_where_it_is)
{
    vtkUnstructuredGrid *g = box().points.front().grid;
    QString error;
    const ScanValues v = readScan(scans + "/gradient.vti", kGradient, g, all(g), 1, &error);
    CHECK(error.isEmpty() && v.along.empty() && v.notes.isEmpty() && v.density.size() == size_t(g->GetNumberOfCells()));
    double worst = 0;
    for (size_t c = 0; c < v.density.size(); ++c)  // a mean over it: of a density even in z, that at its middle
        worst = std::max(worst, std::abs(v.density[c] - (0.3 + 0.01 * middle(g, vtkIdType(c))[2])));
    CHECK(worst < 1e-12);
    // In the study's units on the job's mesh.
    const Setup setup = readSetup(pulled(), &error);
    ResultsSeries mesh = box();
    gf::mesh::addGroupSets(mesh, setup, &error);
    const auto grid = withScans(mesh, setup, scans, nullptr, &error);
    CHECK(grid && error.isEmpty());
    if (grid)
        CHECK(std::abs(grid->GetCellData()->GetArray(kScanDensity)->GetTuple1(0) / (v.density[0] * 1e-9) - 1) < 1e-12);
    CHECK(!mesh.points.front().grid->GetCellData()->GetArray(kScanDensity));  // the mesh itself is as it was
}

CASE(grain_has_no_front_and_back)
{
    // Pointing one way in one cell and the other in the next, a mean of the arrows is nothing; of the lines it is the grain.
    vtkUnstructuredGrid *g = box().points.front().grid;
    QString error;
    const ScanValues v = readScan(scans + "/slant.vti", kSlant, g, all(g), 1e-3, &error);
    CHECK(error.isEmpty() && v.density.empty() && v.notes.isEmpty() && v.along.size() == size_t(g->GetNumberOfCells()));
    const double c = std::sqrt(0.75), s = 0.5;
    double worst = 0;
    for (size_t k = 0; k < v.along.size(); ++k) {
        const auto &x = v.along[k], &y = v.across[k];
        worst = std::max({worst, std::abs(std::abs(x[0] * c + x[1] * s) - 1), std::abs(std::abs(-y[0] * s + y[1] * c) - 1), std::abs(x[0] * y[0] + x[1] * y[1] + x[2] * y[2])});
    }
    CHECK(worst < 1e-12);
}

CASE(a_scan_of_cells_gives_an_element_its_own)
{
    // The mesh itself as the scan, with a number of its own in each cell.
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
    const ScanValues v = readScan(dir.filePath("own.vtu"), {"own.vtu", "mm", {}, {}, "rho", "kg/m^3", {}}, g, all(g), 1, &error);
    double worst = 0;
    for (size_t c = 0; c < v.density.size(); ++c)
        worst = std::max(worst, std::abs(v.density[c] - rho->GetValue(vtkIdType(c))));
    CHECK(error.isEmpty() && !v.density.empty() && worst < 1e-9);
}

CASE(a_scan_that_does_not_fit_is_refused_and_says_why)
{
    CHECK(refused("gradient.vti", kGradient, 1) == "taken");
    CHECK(refused("none.vti", {"none.vti", "mm", {}, {}, "density", "g/cm^3", {}}, 1) == "no scan none.vti");
    CHECK(refused("README.md", {"README.md", "mm", {}, {}, "density", "g/cm^3", {}}, 1).startsWith("README.md: a scan is read from .vti"));
    CHECK(refused("gradient.vti", {"gradient.vti", "mm", {}, {}, "rho", "g/cm^3", {}}, 1) == "gradient.vti has no \"rho\"; it has density");
    CHECK(refused("slant.vti", {"slant.vti", "m", {}, {}, "grain", "g/cm^3", {}}, 1e-3) == "slant.vti: \"grain\" has 3 numbers to a place, not 1");
    // Its lengths taken as the mesh's own, mm for m: most of the part lies outside.
    const QString outside = refused("slant.vti", {"slant.vti", "mm", "grain", "rings", {}, {}, {}}, 1);
    CHECK(outside.startsWith("slant.vti says nothing of ") && outside.contains("Are its lengths in mm"));
}

CASE(the_set_up_says_what_the_scan_holds)
{
    CHECK(readingSays(pulled()).isEmpty() && readingSays(slanted()).isEmpty());
    const QStringList at{"scans", "Block"};
    CHECK(readingSays(with(pulled(), at + QStringList{"length"}, QJsonValue())).startsWith("scans.Block.length: what the file's lengths are in"));
    CHECK(readingSays(with(pulled(), at + QStringList{"length"}, "inch")).startsWith("scans.Block.length"));
    CHECK(readingSays(with(pulled(), at + QStringList{"density unit"}, QJsonValue())).startsWith("scans.Block.density: the file's name for it"));
    CHECK(readingSays(with(pulled(), at + QStringList{"file"}, QJsonValue())).startsWith("scans.Block.file: not given"));
    CHECK(readingSays(with(pulled(), at + QStringList{"grain"}, "x")).startsWith("scans.Block.grain: not a word here"));
    CHECK(readingSays(with(slanted(), at + QStringList{"across"}, QJsonValue())).contains("both or neither"));
    CHECK(readingSays(with(slanted(), {"directions"}, object(R"({"Block": {"along": {"x": 1}, "across": {"y": 1}}})"))).startsWith("scans.Block.along: and \"directions\""));
    CHECK(readingSays(with(pulled(), {"scans"}, object(R"({"Top": {}})"))) == "scans: group \"Top\" holds no solids");
    CHECK(readingSays(with(pulled(), {"scans"}, object(R"({"Bar": {}})"))) == "scans: no group \"Bar\"");
    const QStringList by{"materials", "Foam", "by density"};
    CHECK(readingSays(with(pulled(), by, object("{}"))).startsWith("materials.Foam.by density.power"));
    CHECK(readingSays(with(pulled(), by, object(R"({"power": 2, "least": 5e-10, "most": 4e-10})"))) == "materials.Foam.by density.least: not below most");
    CHECK(readingSays(with(pulled(), {"materials", "Foam", "plastic"}, "inputs/a.inp")).startsWith("materials.Foam.by density: beside \"plastic\""));
}

CASE(the_deck_has_a_way_to_each_element_and_a_material_to_each_density)
{
    QTemporaryDir dir;
    QString deck;
    CHECK(deckSays(slanted(), dir.path(), &deck).isEmpty());
    CHECK(deck.count("*DISTRIBUTION, NAME=WAYS1, LOCATION=ELEMENT\n") == 1 && deck.contains("*ORIENTATION, NAME=LIES1, SYSTEM=RECTANGULAR\nWAYS1\n"));
    const QString ways = deck.section("LOCATION=ELEMENT\n", 1).section("*ORIENTATION", 0, 0);
    CHECK(ways.count('\n') == box().points.front().grid->GetNumberOfCells() + 1);  // and what an element without one has

    CHECK(deckSays(pulled(), dir.path(), &deck).isEmpty());
    // From 0.3 to 0.6 is 69 hundredths of a power of e; every element in one group, and only one.
    const int groups = int(deck.count("*MATERIAL, NAME=SCAN1_"));
    CHECK(groups > 40 && groups < 72 && deck.count("*SOLID SECTION") == groups);
    // The first: its stiffness goes with the square of its own density.
    const QString first = deck.section("*MATERIAL, NAME=SCAN1_1\n", 1);
    const double e = first.section('\n', 1, 1).section(',', 0, 0).toDouble(), rho = first.section("*DENSITY\n", 1).section('\n', 0, 0).toDouble();
    CHECK(rho > 2.9e-10 && rho < 3.4e-10 && std::abs(e / (10000 * rho * rho / 16e-20) - 1) < 1e-9);
    // Held as at the most and the least beyond them, its weight its own all the same.
    CHECK(deckSays(with(pulled(), {"materials", "Foam", "by density"}, object(R"({"power": 2, "least": 4e-10, "most": 5e-10})")), dir.path(), &deck).isEmpty());
    CHECK(deck.section("*MATERIAL, NAME=SCAN1_1\n", 1).section('\n', 1, 1) == "10000, 0");
    CHECK(deck.section("*MATERIAL, NAME=SCAN1_1\n", 1).section("*DENSITY\n", 1).section('\n', 0, 0).toDouble() == rho);
    const QString last = deck.section("*MATERIAL, NAME=", -1);
    CHECK(std::abs(last.section('\n', 2, 2).section(',', 0, 0).toDouble() - 15625) < 1e-6);

    // Not said, or not taken.
    CHECK(deckSays(with(pulled(), {"materials", "Foam", "by density"}, QJsonValue()), dir.path()).contains("does not say how its stiffness goes with it"));
    CHECK(deckSays(with(pulled(), {"materials", "Foam", "values", "Density"}, QJsonValue()), dir.path()).contains("has no Density"));
    CHECK(deckSays(with(slanted(), {"materials", "Wood", "values"}, object(R"({"YoungsModulus": 11000, "PoissonRatio": 0.3})")), dir.path()).contains("as stiff all ways round"));
    QJsonObject steps = with(pulled(), {"materials", "Foam", "values", "ThermalConductivity"}, 0.1);
    steps["steps"] = QJsonArray{object(R"({"name": "Warm", "kind": "heat", "loads": [{"group": "Top", "temperature": 300}]})")};
    CHECK(deckSays(steps, dir.path()) == "step Warm: a heat step with a scan of Block's inside is not checked yet");
    // Whichever solver it is for: no toolkit is handed a scan it would pass over.
    steps["steps"] = QJsonArray{object(R"({"name": "Air", "kind": "flow", "inlets": [{"group": "Bottom", "speed": 1}], "outlets": [{"group": "Top", "pressure": 0}]})")};
    CHECK(deckSays(with(steps, {"supports"}, QJsonValue()), dir.path()) == "step Air: a flow step with a scan of Block's inside is not checked yet");
}

CASE(each_element_has_its_own_way_in_the_deck)
{
    // The mesh itself as the scan, the grain turned by another angle in each cell.
    vtkUnstructuredGrid *g = box().points.front().grid;
    vtkNew<vtkUnstructuredGrid> cells;
    cells->CopyStructure(g);
    vtkNew<vtkDoubleArray> grain, rings;
    for (vtkDoubleArray *a : {grain.Get(), rings.Get()})
        a->SetNumberOfComponents(3);
    grain->SetName("grain");
    rings->SetName("rings");
    auto turned = [](vtkIdType c) { return double(c * 7 % 90) * 3.14159265358979 / 180; };
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
        grain->InsertNextTuple3(std::cos(turned(c)), 0, std::sin(turned(c)));
        rings->InsertNextTuple3(0, 1, 0);
    }
    cells->GetCellData()->AddArray(grain);
    cells->GetCellData()->AddArray(rings);
    QTemporaryDir dir;
    vtkNew<vtkXMLUnstructuredGridWriter> writer;
    writer->SetFileName(dir.filePath("own.vtu").toUtf8().constData());
    writer->SetInputData(cells);
    writer->Write();
    QJsonObject setup = with(slanted(), {"scans", "Block", "file"}, dir.filePath("own.vtu"));
    setup = with(setup, {"scans", "Block", "length"}, "mm");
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

CASE(where_the_grain_turns_fast_its_stresses_are_left_out)
{
    // Half the block's elements lie `degrees` off the others, all pulled alike along x.
    auto kept = [](double degrees, QString *note) {
        QString error;
        const Setup setup = readSetup(slanted(), &error);
        ResultsSeries s = box();
        gf::mesh::addGroupSets(s, setup, &error);
        auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
        g->ShallowCopy(s.points.front().grid);
        s.points.front().grid = g;
        vtkNew<vtkDoubleArray> way, stress;
        way->SetName(kScanAlong);
        way->SetNumberOfComponents(3);
        for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c) {
            const double a = (middle(g, c)[2] > 15 ? degrees : 0) * 3.14159265358979 / 180, sign = c % 2 ? -1 : 1;
            way->InsertNextTuple3(sign * std::cos(a), sign * std::sin(a), 0);
        }
        g->GetCellData()->AddArray(way);
        stress->SetName("STRESS");
        stress->SetNumberOfComponents(6);
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            const double t[6] = {10, 0, 0, 0, 0, 0};
            stress->InsertNextTuple(t);
        }
        g->GetPointData()->AddArray(stress);
        *note = gf::calculix::addGrainStresses(s, setup);
        vtkDataArray *along = g->GetPointData()->GetArray(gf::calculix::kAlongGrainName);
        int out = 0;
        for (vtkIdType p = 0; along && p < along->GetNumberOfTuples(); ++p)
            out += !std::isfinite(along->GetTuple1(p));
        return along ? out : -1;
    };
    QString note;
    CHECK(kept(9, &note) == 0 && note.isEmpty());
    const int out = kept(30, &note);
    CHECK(out > 0 && out < box().points.front().grid->GetNumberOfPoints() / 2 && note.startsWith(QString("at %1 of ").arg(out)));
}

CASE(a_scan_is_given_to_a_group_and_taken_out)
{
    QString error;
    ScanFile seen = lookAtScan(scans + "/slant.vti", &error);
    CHECK(error.isEmpty() && seen.arrays.size() == 2 && seen.arrays[0].name == "grain" && seen.arrays[0].parts == 3 && seen.places == 48);
    CHECK(std::abs(seen.size[2] - 0.03) < 1e-12);
    seen = lookAtScan(scans + "/gradient.vti", &error);
    CHECK(seen.arrays.size() == 1 && seen.arrays[0].parts == 1 && std::abs(seen.arrays[0].least - 0.3) < 1e-12 && std::abs(seen.arrays[0].most - 0.6) < 1e-12);
    CHECK(lookAtScan(scans + "/README.md", &error).arrays.empty() && error.startsWith("README.md: a scan is read from"));

    QTemporaryDir dir;
    QFile study(dir.filePath("study.json"));
    CHECK(study.open(QIODevice::WriteOnly));
    QJsonObject setup = with(slanted(), {"scans"}, QJsonValue());
    setup["directions"] = object(R"({"Block": {"along": {"x": 1}, "across": {"y": 1}}})");
    study.write(QJsonDocument(QJsonObject{{"format", "gridforge-study"}, {"version", "1.0"}, {"steps", QJsonArray{}}, {"setup", setup}}).toJson());
    study.close();
    // Its file kept, once however often it is given; another of its name beside it.
    QString kept;
    CHECK(keepScan(dir.path(), scans + "/slant.vti", &kept, &error) && kept == "inputs/slant.vti");
    CHECK(keepScan(dir.path(), scans + "/slant.vti", &kept, &error) && kept == "inputs/slant.vti");
    CHECK(keepScan(dir.path(), dir.filePath("inputs/slant.vti"), &kept, &error) && kept == "inputs/slant.vti");
    QDir().mkpath(dir.filePath("other"));
    CHECK(QFile::copy(scans + "/gradient.vti", dir.filePath("other/slant.vti")));
    CHECK(keepScan(dir.path(), dir.filePath("other/slant.vti"), &kept, &error) && kept == "inputs/slant-2.vti");

    // The grain in place of the way said by hand; the density only for a material that has its own.
    const Scan grain{"inputs/slant.vti", "m", "grain", "rings", {}, {}, {}}, density{"inputs/slant-2.vti", "mm", {}, {}, "density", "g/cm^3", {}};
    CHECK(giveScan(dir.path(), "Block", grain, {}, &error));
    Study now = readStudy(dir.path(), &error);
    CHECK(error.isEmpty() && now.setup.directions.empty() && now.setup.grainFromScan("Block"));
    CHECK(!giveScan(dir.path(), "Block", density, ByDensity{2, {}, 5e-10}, &error) && error.startsWith("give Wood its Density first"));
    CHECK(!giveScan(dir.path(), "Pulled", grain, {}, &error) && error == "give Pulled a material first");
    CHECK(removeScan(dir.path(), "Block", &error));
    now = readStudy(dir.path(), &error);
    CHECK(now.setup.scans.empty() && QFile::exists(dir.filePath("inputs/slant.vti")));

    CHECK(study.open(QIODevice::WriteOnly));
    study.write(QJsonDocument(QJsonObject{{"format", "gridforge-study"}, {"version", "1.0"}, {"steps", QJsonArray{}}, {"setup", with(with(pulled(), {"scans"}, QJsonValue()), {"materials", "Foam", "by density"}, QJsonValue())}}).toJson());
    study.close();
    CHECK(!giveScan(dir.path(), "Block", grain, {}, &error) && error.startsWith("Foam is as stiff all ways round"));
    CHECK(giveScan(dir.path(), "Block", density, ByDensity{2, {}, 5e-10}, &error));
    now = readStudy(dir.path(), &error);
    const Material *foam = now.setup.material("Foam");
    CHECK(foam && foam->byDensity && foam->byDensity->power == 2 && foam->byDensity->most == 5e-10 && now.setup.scans.at("Block").densityUnit == "g/cm^3");
}

CASE(a_scan_that_has_the_grain_is_asked_for_no_other)
{
    // Not said to be missing in the tree; and a material made stiffer one way is not laid where a scan lays it.
    QTemporaryDir dir;
    auto write = [&](const QJsonObject &setup) {
        QFile study(dir.filePath("study.json"));
        CHECK(study.open(QIODevice::WriteOnly));
        study.write(QJsonDocument(QJsonObject{{"format", "gridforge-study"}, {"version", "1.0"}, {"steps", QJsonArray{}}, {"setup", setup}}).toJson());
    };
    auto missing = [&] {
        QString error;
        for (const OutlineItem &item : studyOutline(readStudy(dir.path(), &error)))
            if (item.title == "Materials" && item.statusNote.contains("Which way"))
                return true;
        return false;
    };
    write(slanted());
    CHECK(!missing());
    write(with(slanted(), {"scans"}, QJsonValue()));
    CHECK(missing());
    write(with(slanted(), {"materials", "Wood", "values"}, object(R"({"YoungsModulus": 11000, "PoissonRatio": 0.3})")));
    QString error;
    CHECK(makeByDirection(dir.path(), "Wood", &error));
    const Study now = readStudy(dir.path(), &error);
    CHECK(error.isEmpty() && now.setup.directions.empty() && now.setup.scans.size() == 1);
}

CASE(a_group_renamed_keeps_its_scan_and_a_changed_scan_is_seen)
{
    QTemporaryDir dir;
    CHECK(QFile::copy(scans + "/gradient.vti", dir.filePath("gradient.vti")));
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
    CHECK(error.isEmpty() && now.setup.scans.size() == 1 && now.setup.scans.count("Core"));
    if (now.steps.empty()) {
        CHECK(!"the study has a step");
        return;
    }
    const QJsonObject before = fingerprint(now, now.steps.front(), {}, &error);
    CHECK(before["files"].toObject().contains("gradient.vti"));
    QFile scan(dir.filePath("gradient.vti"));
    CHECK(scan.open(QIODevice::Append));
    scan.write("\n");
    scan.close();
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
        std::printf("  the block grew by %.6f mm; by hand 0.026667\n", grew);
        off[finer] = std::abs(grew / (0.08 / 3) - 1);
        vtkDataArray *rho = g->GetCellData()->GetArray(kScanDensity);
        CHECK(rho && rho->GetRange()[0] > 2.9e-10 && rho->GetRange()[1] < 6.1e-10);  // beside the results, to be seen
    }
    CHECK(off[0] < 0.005 && off[1] < 0.0015 && off[1] < off[0] / 2.5);
    if (const auto g = solved(adapter, folder + "/slanted", slanted(), &said)) {
        // Lekhnitskii's: the strain along x, and what the pull is along and across the grain.
        const double ex = 11000, ey = 900, c2 = 0.75, s2 = 0.25;
        const double strain = 10 * (c2 * c2 / ex + s2 * s2 / ey + s2 * c2 * (1 / 700.0 - 2 * 0.37 / ex));
        vtkDataArray *u = g->GetPointData()->GetArray("DISP"), *along = g->GetPointData()->GetArray("stress along the grain (derived)"),
                     *across = g->GetPointData()->GetArray("largest pull across the grain (derived)"), *shear = g->GetPointData()->GetArray("shear along the grain (derived)");
        CHECK(u && along && across && shear);
        if (!u || !along || !across || !shear)
            return;
        double at[2] = {}, worst = 0;
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            const double *x = g->GetPoint(p);
            for (int end : {0, 1})
                if (std::abs(x[0] - 10 * end) < 1e-6 && std::abs(x[1]) < 1e-6 && std::abs(x[2]) < 1e-6)
                    at[end] = u->GetComponent(p, 0);
            const double off = std::max({std::abs(along->GetTuple1(p) - 7.5), std::abs(across->GetTuple1(p) - 2.5), std::abs(shear->GetTuple1(p) - 10 * std::sqrt(c2 * s2))});
            worst = std::isfinite(off) ? std::max(worst, off) : INFINITY;
        }
        CHECK(std::abs((at[1] - at[0]) / 10 / strain - 1) < 1e-4);
        CHECK(worst < 2e-3);
        if (std::abs((at[1] - at[0]) / 10 / strain - 1) >= 1e-4 || worst >= 2e-3)
            std::printf("  (strain %.8f, by hand %.8f; stresses off by %.3g)\n", (at[1] - at[0]) / 10, strain, worst);
    } else {
        CHECK(!"slanted solved");
    }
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
