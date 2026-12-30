// A solve stage's job folder (toolkits spec, section 4): written from a
// study's set-up and mesh, read back as the toolkit reads it, and holding
// everything it needs.

#include "core/Job.h"
#include "core/MaterialCard.h"
#include "core/PlasticCurve.h"
#include "core/Setup.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkPointData.h>

#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::core;

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
#endif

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

// The box, with a material from TenSense's card and plastic block, and
// the Poisson's ratio the card lacks given by hand.
const char *setupText = R"({
  "units": "mm-N-s",
  "groups": {"Part": {"solids": [1]}, "Back": {"faces": [1]}, "Pulled": {"faces": [2]}},
  "materials": {"Measured steel": {"card": "materials/tensense-ro.FCMat",
                                   "plastic": "materials/tensense-ro-plastic.inp",
                                   "values": {"PoissonRatio": 0.3}}},
  "assign": {"Part": "Measured steel"},
  "supports": [{"group": "Back", "fixed": true}],
  "steps": [{"name": "Pull", "kind": "static",
             "loads": [{"group": "Pulled", "displacement": {"x": 0.5}}],
             "output": ["displacement", "stress"]}]
})";

struct Written {
    QTemporaryDir dir;
    QString error;
    Setup setup;
    ResultsSeries mesh;
};

Written &written()
{
    static Written w = [] {
        Written x;
        const QJsonObject json = QJsonDocument::fromJson(setupText).object();
        x.setup = readSetup(json, &x.error);
        if (x.error.isEmpty())
            fillFromCards(x.setup, GF_FIXTURES, &x.error);
        x.mesh = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/box.step", {5, 2}, &x.error);
        if (x.error.isEmpty())
            gf::mesh::addGroupSets(x.mesh, x.setup, &x.error);
        if (x.error.isEmpty())
            writeSolveJob(x.dir.path(), "structural.static", x.setup, json, GF_FIXTURES, x.mesh, &x.error);
        return x;
    }();
    return w;
}

} // namespace

CASE(the_job_folder_holds_what_the_spec_lists)
{
    Written &w = written();
    CHECK(w.error.isEmpty());
    if (!w.error.isEmpty())
        std::printf("  (%s)\n", qPrintable(w.error));
    const QDir d(w.dir.path());
    CHECK(d.exists("job.json") && d.exists("mesh/mesh.vtu"));
    CHECK(d.exists("results") && d.exists("work"));
    CHECK(d.exists("materials/Measured_steel-plastic.inp"));
    QFile copied(d.filePath("materials/Measured_steel-plastic.inp")),
        original(QString(GF_FIXTURES) + "/materials/tensense-ro-plastic.inp");
    CHECK(copied.open(QIODevice::ReadOnly) && original.open(QIODevice::ReadOnly)
          && copied.readAll() == original.readAll());
}

CASE(job_json_holds_the_set_up_resolved)
{
    Written &w = written();
    QString error;
    const SolveJob job = readSolveJob(w.dir.path(), &error);
    CHECK(error.isEmpty() && job.kind == "structural.static");
    const QJsonObject m = job.setup["materials"].toObject()["Measured steel"].toObject();
    CHECK(!m.contains("card"));  // its values are in the job, not a file outside it
    CHECK(m["plastic"].toString() == "materials/Measured_steel-plastic.inp");
    CHECK(m["values"].toObject()["YoungsModulus"].toDouble() == 199900);
    CHECK(m["values"].toObject()["PoissonRatio"].toDouble() == 0.3);
    CHECK(m["source"].toObject()["YoungsModulus"].toString() == "199.9 GPa in tensense-ro.FCMat");
    CHECK(m["source"].toObject()["PoissonRatio"].toString() == "entered in the study");
    // The toolkit reads it as a set-up, with each value's source.
    const Setup s = readSetup(job.setup, &error);
    CHECK(error.isEmpty() && s.material("Measured steel")
          && s.material("Measured steel")->source.at("YoungsModulus") == "199.9 GPa in tensense-ro.FCMat");
}

CASE(what_a_material_takes_goes_with_the_job)
{
    QTemporaryDir dir;
    QString error;
    Setup setup = written().setup;
    setup.materials.front().limits = {{"X tension", 80}, {"X compression", 40}, {"YZ", 6}};
    CHECK(writeSolveJob(dir.path(), "structural.static", setup, QJsonDocument::fromJson(setupText).object(), GF_FIXTURES, written().mesh, &error));
    CHECK(readSetup(readSolveJob(dir.path(), &error).setup, &error).materials.front().limits == setup.materials.front().limits && error.isEmpty());
}

CASE(the_mesh_comes_back_with_its_ids_and_sets)
{
    Written &w = written();
    QString error;
    const SolveJob job = readSolveJob(w.dir.path(), &error);
    CHECK(!job.mesh.points.empty());
    if (job.mesh.points.empty())
        return;
    vtkUnstructuredGrid *a = w.mesh.points.front().grid, *b = job.mesh.points.front().grid;
    CHECK(a->GetNumberOfPoints() == b->GetNumberOfPoints() && a->GetNumberOfCells() == b->GetNumberOfCells());
    bool same = true;
    for (vtkIdType p = 0; same && p < a->GetNumberOfPoints(); ++p) {
        double x[3], y[3];
        a->GetPoint(p, x);
        b->GetPoint(p, y);
        same = x[0] == y[0] && x[1] == y[1] && x[2] == y[2];  // bit for bit
    }
    CHECK(same);
    CHECK(b->GetPointData()->GetArray("node id") && b->GetCellData()->GetArray("element id"));
    // The sets come back as sets, not as arrays left on the grid.
    bool noFlags = true;
    for (int k = 0; k < b->GetPointData()->GetNumberOfArrays(); ++k)
        noFlags = noFlags && !QString(b->GetPointData()->GetArrayName(k)).startsWith("set ");
    for (int k = 0; k < b->GetCellData()->GetNumberOfArrays(); ++k)
        noFlags = noFlags && !QString(b->GetCellData()->GetArrayName(k)).startsWith("set ");
    CHECK(noFlags);
    CHECK(job.mesh.sets.size() == w.mesh.sets.size());
    for (const NamedSet &set : w.mesh.sets) {
        bool found = false;
        for (const NamedSet &read : job.mesh.sets)
            found = found || (read.name == set.name && read.nodes == set.nodes && read.members == set.members);
        CHECK(found);
        if (!found)
            std::printf("  (set %s, %s)\n", qPrintable(set.name), set.nodes ? "nodes" : "elements");
    }
}

CASE(a_folder_that_is_not_a_job_is_said)
{
    QTemporaryDir empty;
    QString error;
    const SolveJob job = readSolveJob(empty.path(), &error);
    CHECK(job.kind.isEmpty());
    CHECK(error == "no job.json in " + empty.path());
}

// A derive job (toolkits spec 4): job.json names the stage, its kind and
// parameters, and each input with the link it came from; the files are in
// inputs/<name>/, numbered so two of one name stay two.
CASE(a_derive_job_holds_its_inputs_and_where_they_came_from)
{
    QTemporaryDir dir, from;
    auto make = [&](const QString &name, const QByteArray &bytes) {
        QDir(from.path()).mkpath(QFileInfo(name).path());
        QFile f(QDir(from.path()).filePath(name));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write(bytes);
        return f.fileName();
    };
    const QString a = make("a/results.vtkhdf", "first"), b = make("b/results.vtkhdf", "second");
    const QString job = QDir(dir.path()).filePath("job");
    QString error;
    CHECK(writeDeriveJob(job, "derive.count", QJsonObject{{"what", "bytes"}},
                         {{"results", {{"solve.results", a}, {"other.results", b}}}}, &error));
    CHECK(error.isEmpty());
    QFile json(QDir(job).filePath("job.json"));
    CHECK(json.open(QIODevice::ReadOnly));
    const QJsonObject o = QJsonDocument::fromJson(json.readAll()).object();
    CHECK(o["format"].toString() == "gridforge-job" && o["stage"].toString() == "derive");
    CHECK(o["kind"].toString() == "derive.count" && o["parameters"].toObject()["what"].toString() == "bytes");
    const QJsonArray results = o["inputs"].toObject()["results"].toArray();
    CHECK(results.size() == 2);
    CHECK(results[0].toObject()["link"].toString() == "solve.results");
    CHECK(results[0].toObject()["file"].toString() == "inputs/results/1-results.vtkhdf");
    CHECK(results[1].toObject()["file"].toString() == "inputs/results/2-results.vtkhdf");
    QFile second(QDir(job).filePath("inputs/results/2-results.vtkhdf"));
    CHECK(second.open(QIODevice::ReadOnly) && second.readAll() == "second");
    for (const char *sub : {"results", "work"})
        CHECK(QDir(QDir(job).filePath(sub)).exists());
}

// A job written from the box study with the set-up's units and its
// material's plastic file swapped, from the study folder given.
QString writeWithPlastic(const QString &units, const QString &plastic, const QString &studyDir, const QString &folder)
{
    QJsonObject json = QJsonDocument::fromJson(setupText).object();
    json["units"] = units;
    QJsonObject materials = json["materials"].toObject();
    materials["Measured steel"] = QJsonObject{
        {"plastic", plastic},
        {"values", QJsonObject{{"YoungsModulus", 2e11}, {"PoissonRatio", 0.3}, {"Density", 7.85e3}}}};
    json["materials"] = materials;
    QString error;
    Setup setup = readSetup(json, &error);
    if (!error.isEmpty())
        return error;
    ResultsSeries mesh = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/box.step", {5, 2}, &error);
    if (error.isEmpty())
        gf::mesh::addGroupSets(mesh, setup, &error);
    if (error.isEmpty())
        writeSolveJob(folder, "structural.static", setup, json, studyDir, mesh, &error);
    return error;
}

CASE(a_value_by_temperature_reaches_the_job_as_its_table)
{
    QTemporaryDir dir;
    QJsonObject json = QJsonDocument::fromJson(setupText).object();
    const QJsonArray table{QJsonArray{293.15, 2.1e5}, QJsonArray{693.15, 1.5e5}};
    QJsonObject materials = json["materials"].toObject();
    materials["Measured steel"] = QJsonObject{{"values", QJsonObject{{"YoungsModulus", table}, {"PoissonRatio", 0.3}}}};
    json["materials"] = materials;
    QString error;
    const Setup setup = readSetup(json, &error);
    CHECK(error.isEmpty());
    ResultsSeries mesh = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/box.step", {5, 2}, &error);
    CHECK(gf::mesh::addGroupSets(mesh, setup, &error));
    CHECK(writeSolveJob(dir.path(), "structural.static", setup, json, GF_FIXTURES, mesh, &error));
    const gf::core::SolveJob job = gf::core::readSolveJob(dir.path(), &error);
    CHECK(job.setup["materials"].toObject()["Measured steel"].toObject()["values"].toObject()["YoungsModulus"].toArray() == table);
}

CASE(an_earlier_solves_results_are_not_left_in_the_job)
{
    // Review 2026-12-23: a solve that failed in a folder used before left
    // the earlier one's results there, to be taken for its own.
    QTemporaryDir dir;
    CHECK(writeWithPlastic("mm-N-s", "materials/tensense-ro-plastic.inp", GF_FIXTURES, dir.path()).isEmpty());
    const QDir d(dir.path());
    for (const char *name : {"results/results.json", "results/results.vtkhdf"}) {
        QFile f(d.filePath(name));
        CHECK(f.open(QIODevice::WriteOnly) && f.write("old") == 3);
    }
    CHECK(writeWithPlastic("mm-N-s", "materials/tensense-ro-plastic.inp", GF_FIXTURES, dir.path()).isEmpty());
    CHECK(!d.exists("results/results.json") && !d.exists("results/results.vtkhdf"));
}

CASE(a_plastic_file_in_megapascals_reaches_an_m_N_s_job_in_pascals)
{
    // TenSense's block says "Units: MPa"; a study in m-N-s named it by
    // hand. The job's copy is in Pa, says so, and the study's is untouched.
    QTemporaryDir dir;
    const QString error = writeWithPlastic("m-N-s", "materials/tensense-ro-plastic.inp", GF_FIXTURES, dir.path());
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    QFile copied(QDir(dir.path()).filePath("materials/Measured_steel-plastic.inp"));
    CHECK(copied.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString text = QString::fromUtf8(copied.readAll());
    CHECK(text.contains("** Derived by TenSense 0.3.0 from ro-continuous.csv"));
    CHECK(text.contains("** Stresses converted by GridForge from MPa into the study's Pa (times 1e6)"));
    QString why;
    const auto curve = readPlasticText(text, &why);
    CHECK(curve && curve->points.size() == 20 && statedStressUnit(*curve) == "Pa");
    CHECK(curve && curve->points.front() == (PlasticPoint{301.05504e6, 0}));
    QFile original(QString(GF_FIXTURES) + "/materials/tensense-ro-plastic.inp");
    CHECK(original.open(QIODevice::ReadOnly) && original.readAll().contains("\n301.05504, 0\n"));
}

CASE(a_plastic_file_that_is_not_a_curve_stops_the_job_by_name)
{
    QTemporaryDir study, job;
    QDir(study.path()).mkpath("materials");
    QFile bad(QDir(study.path()).filePath("materials/not-plastic.inp"));
    CHECK(bad.open(QIODevice::WriteOnly) && bad.write("*ELASTIC\n200000, 0.3\n") > 0);
    bad.close();
    const QString error = writeWithPlastic("mm-N-s", "materials/not-plastic.inp", study.path(), job.path());
    CHECK(error.startsWith("material Measured steel: materials/not-plastic.inp: "));
    CHECK(error.contains("*ELASTIC is not a plastic curve"));
    if (!error.contains("*ELASTIC"))
        std::printf("  (%s)\n", qPrintable(error));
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
