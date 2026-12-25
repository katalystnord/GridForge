// A study's set-up as OpenFOAM's solid solver takes it (openfoam/
// SolidCase), its fields read back (openfoam/FieldFile) and given to the
// mesh's nodes (openfoam/DualResults). Held to the box's hand answer
// (tests/fixtures/calculix/box-gfmesh: uniaxial tension, 210 MPa) and to
// OpenFOAM 14's own files for it (tests/fixtures/openfoam/box-tension).

#include "core/PolyMesh.h"
#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "mesh/Dual.h"
#include "mesh/Mesher.h"
#include "openfoam/DualResults.h"
#include "openfoam/FieldFile.h"
#include "openfoam/SolidCase.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

#include <vtkDataArray.h>
#include <vtkDataAssembly.h>
#include <vtkHDFReader.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <vector>

namespace {

int failures = 0;
#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                              \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> list;
    return list;
}
struct Register {
    Register(const char *name, std::function<void()> f) { cases().emplace_back(name, std::move(f)); }
};
#define CASE(name)                                                                                                     \
    void name();                                                                                                       \
    Register register_##name(#name, name);                                                                             \
    void name()

using gf::core::PolyMesh;
using gf::core::ResultsSeries;

const PolyMesh &boxDual()
{
    static PolyMesh dual = [] {
        QString error;
        const ResultsSeries tets = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/box.step", {5, 1}, &error);
        return gf::mesh::dualMesh(tets, &error);
    }();
    return dual;
}

// The box's set-up (box-gfmesh): symmetry on x = 0 (face 1), y = 0 (face
// 3) and z = 0 (face 5), and `load` on x = 10 (face 2).
gf::core::Setup boxSetup(const char *load, const char *extra = "")
{
    const QByteArray text = QString(R"({"units": "mm-N-s",
        "groups": {"Part": {"solids": [1]}, "Back": {"faces": [1]}, "Side": {"faces": [3]},
                   "Bottom": {"faces": [5]}, "Pulled": {"faces": [2]}, "Top": {"faces": [6]}},
        "materials": {"Steel": {"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}},
        "assign": {"Part": "Steel"},
        "supports": [{"group": "Back", "symmetry": true}, {"group": "Side", "symmetry": true},
                     {"group": "Bottom", "symmetry": true}],
        "steps": [{"name": "Pull", "kind": "static", "loads": [%1], "output": ["displacement", "stress"]}]%2})")
                                 .arg(load, extra)
                                 .toUtf8();
    QString error;
    gf::core::Setup s = gf::core::readSetup(QJsonDocument::fromJson(text).object(), &error);
    if (!error.isEmpty())
        std::printf("  (set-up: %s)\n", qPrintable(error));
    return s;
}

// A patch's entry in a field file's text.
QString entry(const QString &file, const QString &patch)
{
    const qsizetype at = file.indexOf("    " + patch + "\n    {");
    return at < 0 ? QString() : file.mid(at, file.indexOf("}", at) - at).simplified();
}

bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

} // namespace

CASE(the_box_pulled_becomes_a_case_as_worked_by_hand)
{
    // Face 2 moved 0.01 mm in x, along its normal, free across: the
    // displacement's normal component set, the face sliding along itself.
    QString error;
    const gf::openfoam::SolidCase c =
        gf::openfoam::solidCase(boxSetup(R"({"group": "Pulled", "displacement": {"x": 0.01}})"), boxDual(), 1e-6, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    const QString d = c.files.count("0/D") ? c.files.at("0/D") : QString();
    CHECK(entry(d, "Face1") == "Face1 { type symmetry;");
    CHECK(entry(d, "Face3") == "Face3 { type symmetry;");
    CHECK(entry(d, "Face5") == "Face5 { type symmetry;");
    CHECK(entry(d, "Face2") == "Face2 { type fixedNormalSlip; fixedValue uniform (1e-05 0 0); value uniform (0 0 0);");
    for (const char *free : {"Face4", "Face6"})
        CHECK(entry(d, free)
              == QString("%1 { type tractionDisplacement; traction uniform (0 0 0); pressure uniform 0; value uniform (0 0 "
                         "0);")
                     .arg(free));
    CHECK(c.patchTypes == (std::map<QString, QString>{{"Face1", "symmetry"}, {"Face3", "symmetry"}, {"Face5", "symmetry"}}));
    CHECK(c.held == (std::set<QString>{"Face1", "Face2", "Face3", "Face5"}));
    // Steel in pascals; no density given, 1 written (a steady solve
    // does not use it).
    const QString properties = c.files.count("constant/physicalProperties") ? c.files.at("constant/physicalProperties") : "";
    CHECK(properties.contains(QRegularExpression("\\nE\\n\\{\\n    type            uniform;\\n    value           2.1e\\+11;")));
    CHECK(properties.contains(QRegularExpression("\\nnu\\n\\{\\n    type            uniform;\\n    value           0.3;")));
    CHECK(properties.contains("value           1;") && properties.contains("(none given: 1)"));
    CHECK(c.files.count("system/controlDict") && c.files.at("system/controlDict").contains("solver          solidDisplacement;"));
    CHECK(c.files.count("system/fvSolution") && c.files.at("system/fvSolution").contains("    D               1e-06;"));
    CHECK(c.files.count("0/T") && c.files.count("system/fvSchemes"));
}

CASE(a_force_is_spread_as_an_even_traction_over_its_groups_area)
{
    // 126000 N on face 2, 20 x 30 mm: 210 MPa, 2.1e8 Pa, the same as
    // pulling it 0.01 mm. The dual's patches tile a flat face exactly.
    QString error;
    const gf::openfoam::SolidCase c =
        gf::openfoam::solidCase(boxSetup(R"({"group": "Pulled", "force": {"x": 126000}})"), boxDual(), 1e-6, &error);
    CHECK(error.isEmpty());
    const QString e = entry(c.files.count("0/D") ? c.files.at("0/D") : QString(), "Face2");
    const QRegularExpressionMatch m =
        QRegularExpression("traction uniform \\(([^ ]+) ([^ ]+) ([^ ]+)\\); pressure uniform 0;").match(e);
    CHECK(m.hasMatch() && near(m.captured(1).toDouble(), 2.1e8, 2.1e8 * 1e-12) && m.captured(2) == "0"
          && m.captured(3) == "0");
    CHECK(c.said.filter("group \"Pulled\": a force of (126000 0 0) N as a traction of").size() == 1);
    // A pressure, in pascals: 50 MPa pushing on face 6.
    const gf::openfoam::SolidCase p = gf::openfoam::solidCase(
        boxSetup(R"({"group": "Pulled", "force": {"x": 126000}}, {"group": "Top", "pressure": 50})"), boxDual(), 1e-6,
        &error);
    CHECK(error.isEmpty());
    CHECK(entry(p.files.count("0/D") ? p.files.at("0/D") : QString(), "Face6")
          == "Face6 { type tractionDisplacement; traction uniform (0 0 0); pressure uniform 5e+07; value uniform (0 0 "
             "0);");
}

CASE(what_the_solid_solver_does_not_do_is_refused_by_name)
{
    QString error;
    auto refused = [&](const gf::core::Setup &s, const QString &words) {
        const gf::openfoam::SolidCase c = gf::openfoam::solidCase(s, boxDual(), 1e-6, &error);
        const bool ok = c.files.empty() && error.contains(words);
        if (!ok)
            std::printf("  (said: %s)\n", qPrintable(error));
        return ok;
    };
    const char *pull = R"({"group": "Pulled", "displacement": {"x": 0.01}})";
    gf::core::Setup s = boxSetup(pull);
    s.steps.push_back(s.steps.front());
    CHECK(refused(s, "solves one static step; the set-up has 2"));
    s = boxSetup(pull);
    s.steps.front().kind = "buckle";
    CHECK(refused(s, "solves a static step; \"Pull\" is buckle"));
    s = boxSetup(pull);
    s.steps.front().nonlinearGeometry = true;
    CHECK(refused(s, "is for small strains"));
    s = boxSetup(pull);
    s.materials.front().plastic = "inputs/steel.inp";
    CHECK(refused(s, "is linear elastic; \"Steel\" is plastic"));
    s = boxSetup(pull);
    s.materials.front().values.erase("PoissonRatio");
    CHECK(refused(s, "\"Steel\" needs Young's modulus and Poisson's ratio"));
    CHECK(refused(boxSetup(R"({"gravity": {"z": -9810}})"), "takes no gravity"));
    // Moved across its normal (y on a face square to x): no condition of
    // the solver's does that alone.
    CHECK(refused(boxSetup(R"({"group": "Pulled", "displacement": {"y": 0.01}})"), "group \"Pulled\" is moved otherwise"));
    CHECK(refused(boxSetup(R"({"group": "Back", "force": {"x": -1}})"),
                  "face 1 is both held by symmetry (group \"Back\") and loaded (group \"Back\")"));
    // (The set-up's reader refuses a force on solids already; made by hand.)
    s = boxSetup(R"({"group": "Pulled", "force": {"x": 1}})");
    s.steps.front().loads.front().group = "Part";
    CHECK(refused(s, "group \"Part\" is not of faces"));
}

CASE(openfoams_own_field_files_are_read)
{
    using gf::openfoam::parseField;
    // A list written inline, comments, a uniform patch value.
    gf::openfoam::FieldFile f = parseField(R"(FoamFile { version 2.0; format ascii; class volScalarField; object p; }
        // a comment
        dimensions [0 2 -2 0 0 0 0];
        internalField nonuniform List<scalar> 3(1 2.5 -3e-2); /* another */
        boundaryField { a { type fixedValue; value uniform 7; } b { type zeroGradient; } })");
    CHECK(f.ok() && f.components == 1 && !f.internal.uniform);
    CHECK(f.internal.data == (std::vector<double>{1, 2.5, -0.03}));
    CHECK(f.patches.size() == 1 && f.patches["a"].uniform && f.patches["a"].data == std::vector<double>{7});
    f = parseField(R"(FoamFile { class volSymmTensorField; }
        internalField nonuniform List<symmTensor> 2((1 2 3 4 5 6) (7 8 9 10 11 12));
        boundaryField { w { type calculated; value nonuniform List<symmTensor> 1((0 0 0 0 0 1)); } })");
    CHECK(f.ok() && f.components == 6 && f.internal.data.size() == 12 && f.internal.data[11] == 12);
    CHECK(f.patches["w"].data.size() == 6 && f.patches["w"].data[5] == 1);
    // Faults, by name.
    CHECK(parseField("FoamFile { class volScalarField; } internalField nonuniform List<scalar> 3(1 2);").error
          == "internalField: a List of 3 that breaks off at 2");
    CHECK(parseField("FoamFile { class volTensorField; } internalField uniform 0;").error.startsWith(
        "a field of class volTensorField"));
    CHECK(parseField("dimensions [0 0 0 0 0 0 0];").error == "no FoamFile header");
}

CASE(a_stress_comes_back_in_calculixs_order_of_components)
{
    // OpenFOAM writes a symmetric tensor (xx xy xz yy yz zz); the results
    // carry CalculiX's (xx yy zz xy yz zx). A uniform (1 2 3 4 5 6) MPa,
    // as OpenFOAM writes it, is xx 1, yy 4, zz 6, xy 2, yz 5, zx 3 at
    // every node; a uniform field has no gradient to carry.
    gf::openfoam::FieldFile d, sigma;
    d.components = 3;
    d.internal = {true, {0, 0, 0}};
    sigma.components = 6;
    sigma.internal = {true, {1e6, 2e6, 3e6, 4e6, 5e6, 6e6}};
    QString error;
    const ResultsSeries tets = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/box.step", {5, 1}, &error);
    const ResultsSeries r = gf::openfoam::dualResults(tets, boxDual(), d, sigma, 1000, 1e6, {}, &error);
    CHECK(error.isEmpty() && r.points.size() == 1);
    vtkDataArray *s = r.points.empty() ? nullptr : r.points.front().grid->GetPointData()->GetArray("stress");
    CHECK(s && s->GetNumberOfComponents() == 6);
    if (!s)
        return;
    const double want[6] = {1, 4, 6, 2, 5, 3};
    double worst = 0;
    for (vtkIdType p = 0; p < s->GetNumberOfTuples(); ++p)
        for (int k = 0; k < 6; ++k)
            worst = std::max(worst, std::abs(s->GetComponent(p, k) - want[k]));
    CHECK(worst < 1e-12);
    CHECK(QString(s->GetComponentName(1)) == "yy" && QString(s->GetComponentName(5)) == "zx");
}

CASE(openfoams_solution_of_the_box_is_the_hand_answer_at_every_node)
{
    // OpenFOAM 14's solidDisplacement solved the case solidCase writes
    // for the box pulled 0.01 mm (fixture box-tension, its README). At
    // every node by hand: u = (0.001 x, -0.0003 y, -0.0003 z) mm,
    // sxx = 210 MPa, every other component 0.
    const QString at = QString(GF_FIXTURES) + "/openfoam/box-tension/";
    const gf::openfoam::FieldFile d = gf::openfoam::readField(at + "1/D");
    const gf::openfoam::FieldFile sigma = gf::openfoam::readField(at + "1/sigma");
    CHECK(d.ok() && sigma.ok());
    if (!d.ok() || !sigma.ok())
        std::printf("  (%s %s)\n", qPrintable(d.error), qPrintable(sigma.error));
    QString error;
    const ResultsSeries tets = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/box.step", {5, 1}, &error);
    // Held: the symmetry faces 1, 3 and 5, and face 2, moved.
    const ResultsSeries r =
        gf::openfoam::dualResults(tets, boxDual(), d, sigma, 1000, 1e6, {"Face1", "Face2", "Face3", "Face5"}, &error);
    CHECK(error.isEmpty() && r.points.size() == 1 && r.sets.size() == tets.sets.size());
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    if (r.points.empty())
        return;
    vtkUnstructuredGrid *g = r.points.front().grid;
    vtkDataArray *u = g->GetPointData()->GetArray("displacement");
    vtkDataArray *s = g->GetPointData()->GetArray("stress");
    vtkDataArray *mises = g->GetPointData()->GetArray("von Mises stress (derived)");
    CHECK(u && s && mises && u->GetNumberOfTuples() == g->GetNumberOfPoints());
    if (!u || !s || !mises)
        return;
    double worstU = 0, worstS = 0, worstOther = 0, worstMises = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        double x[3], v[3], t[6];
        g->GetPoint(p, x);
        u->GetTuple(p, v);
        s->GetTuple(p, t);
        worstU = std::max({worstU, std::abs(v[0] - 0.001 * x[0]), std::abs(v[1] + 0.0003 * x[1]),
                           std::abs(v[2] + 0.0003 * x[2])});
        worstS = std::max(worstS, std::abs(t[0] - 210));
        for (int k = 1; k < 6; ++k)
            worstOther = std::max(worstOther, std::abs(t[k]));
        worstMises = std::max(worstMises, std::abs(mises->GetTuple1(p) - 210));
    }
    std::printf("  (box: worst |u - hand| %.3g mm, |sxx - 210| %.3g MPa, other components %.3g, von Mises %.3g)\n",
                worstU, worstS, worstOther, worstMises);
    CHECK(worstU < 1e-5 && worstS < 0.05 && worstOther < 0.05 && worstMises < 0.05);

    // Reactions, the force each hold puts on the part at its nodes: on
    // face 2 by hand 210 MPa x 20 x 30 mm = 126000 N in x, on face 1 the
    // same back; none on the free faces 4 and 6, nor inside.
    vtkDataArray *rf = g->GetPointData()->GetArray("reaction");
    CHECK(rf && rf->GetNumberOfComponents() == 3);
    if (!rf)
        return;
    auto total = [&](const char *set) {
        std::array<double, 3> f{0, 0, 0};
        for (const gf::core::NamedSet &n : r.sets)
            if (n.name == set && n.nodes)
                for (vtkIdType p : n.members)
                    for (int k = 0; k < 3; ++k)
                        f[size_t(k)] += rf->GetComponent(p, k);
        return f;
    };
    const std::array<double, 3> on2 = total("Face2"), on1 = total("Face1");
    std::printf("  (reactions: face 2 (%.3f %.3g %.3g) N, face 1 (%.3f %.3g %.3g) N)\n", on2[0], on2[1], on2[2], on1[0],
                on1[1], on1[2]);
    CHECK(near(on2[0], 126000, 126000 * 1e-4) && near(on1[0], -126000, 126000 * 1e-4));
    double off = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        double x[3];
        g->GetPoint(p, x);
        const bool held = near(x[0], 0, 1e-9) || near(x[0], 10, 1e-9) || near(x[1], 0, 1e-9) || near(x[2], 0, 1e-9);
        if (!held)
            for (int k = 0; k < 3; ++k)
                off = std::max(off, std::abs(rf->GetComponent(p, k)));
    }
    CHECK(off == 0);
}

// The box solved end to end: the study box-tension's copy, its mesh made
// linear and its solve given to the OpenFOAM toolkit, run by gf-study
// (`gf-study run`), its results file read back and held to the hand
// answer at every node. 77 (skipped) where OpenFOAM is not installed.
int solveTheBoxThroughTheToolkit(const QString &gfStudy, const QString &out)
{
    bool here = !QStandardPaths::findExecutable("foamRun").isEmpty() || qEnvironmentVariableIsSet("GF_FOAMRUN");
    for (const QString &d : QDir("/opt").entryList({"openfoam*"}, QDir::Dirs))
        here = here || QFileInfo("/opt/" + d + "/etc/bashrc").isFile();
    if (!here) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    const QString from = QString(GF_FIXTURES) + "/studies/box-tension/";
    QFile::copy(from + "box.step", out + "/box.step");
    QFile in(from + "study.json");
    CHECK(in.open(QIODevice::ReadOnly));
    QJsonObject study = QJsonDocument::fromJson(in.readAll()).object();
    QJsonArray steps = study["steps"].toArray();
    for (qsizetype k = 0; k < steps.size(); ++k) {
        QJsonObject step = steps[k].toObject();
        if (step["kind"] == "mesh") {
            QJsonObject parameters = step["parameters"].toObject();
            parameters["order"] = 1;
            step["parameters"] = parameters;
        } else if (step["kind"] == "solve")
            step["by"] = QJsonObject{{"toolkit", "openfoam"}};
        steps[k] = step;
    }
    study["steps"] = steps;
    QFile json(out + "/study.json");
    CHECK(json.open(QIODevice::WriteOnly));
    json.write(QJsonDocument(study).toJson());
    json.close();

    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    run.waitForFinished(600000);
    const QString said = QString::fromUtf8(run.readAll());
    std::printf("%s", qPrintable(said));
    CHECK(run.exitCode() == 0);
    CHECK(said.contains(QRegularExpression("solve: run 1 made steps/solve/runs/1/results/results\\.vtkhdf \\(solved by "
                                           "OpenFOAM [0-9]+ \\(build [^)]+\\), solidDisplacement\\)")));

    const QString runDir = out + "/steps/solve/runs/1/";
    QFile reportFile(runDir + "results/results.json");
    CHECK(reportFile.open(QIODevice::ReadOnly));
    const QJsonObject report = QJsonDocument::fromJson(reportFile.readAll()).object();
    CHECK(report["toolkit"] == "openfoam" && report["trust"] == "solved" && report["deck"] == "work/case/0/D"
          && report["units"] == "mm-N-s");
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName((runDir + "results/results.vtkhdf").toUtf8().constData());
    reader->Update();
    auto *pdc = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
    // The Model block, at /Results/Model (core::writeVtkHdf).
    vtkDataAssembly *a = pdc ? pdc->GetDataAssembly() : nullptr;
    const int node = a ? a->GetFirstNodeByPath((QString("/") + a->GetRootNodeName() + "/Model").toUtf8().constData()) : -1;
    const std::vector<unsigned int> model = node < 0 ? std::vector<unsigned int>{} : a->GetDataSetIndices(node, false);
    vtkUnstructuredGrid *g = model.size() == 1 ? vtkUnstructuredGrid::SafeDownCast(pdc->GetPartition(model[0], 0)) : nullptr;
    CHECK(g && gf::core::setBlock(pdc, true, "Pulled"));
    vtkDataArray *u = g ? g->GetPointData()->GetArray("displacement") : nullptr;
    vtkDataArray *sigma = g ? g->GetPointData()->GetArray("stress") : nullptr;
    CHECK(u && sigma);
    if (!u || !sigma)
        return 1;
    double worstU = 0, worstS = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        double x[3], v[3], t[6];
        g->GetPoint(p, x);
        u->GetTuple(p, v);
        sigma->GetTuple(p, t);
        worstU = std::max({worstU, std::abs(v[0] - 0.001 * x[0]), std::abs(v[1] + 0.0003 * x[1]),
                           std::abs(v[2] + 0.0003 * x[2])});
        worstS = std::max(worstS, std::abs(t[0] - 210));
        for (int k = 1; k < 6; ++k)
            worstS = std::max(worstS, std::abs(t[k]));
    }
    std::printf("  (the box through the toolkit: %lld nodes; worst |u - hand| %.3g mm, stress off by %.3g MPa)\n",
                static_cast<long long>(g->GetNumberOfPoints()), worstU, worstS);
    // OpenFOAM's own values at its cells' centres are 8.6e-7 mm and 0.01
    // MPa from the hand answer (solved to a residual of 1e-6); carried to
    // the nodes, a few times that.
    CHECK(worstU < 1e-5 && worstS < 0.05);
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

int main(int argc, char *argv[])
{
    if (argc == 4 && QString(argv[1]) == "--solve")
        return solveTheBoxThroughTheToolkit(argv[2], argv[3]);
    for (const auto &[name, f] : cases()) {
        const int before = failures;
        f();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
