// OpenFOAM®'s steady incompressible flow (openfoam/FlowCase, study spec
// 4.10): a flow step's set-up as the incompressibleFluid solver module's
// case files, worked by hand for a pipe's water; what it cannot do refused
// by name.

#include "core/Convergence.h"
#include "core/PolyMesh.h"
#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/StudyEdit.h"
#include "mesh/Dual.h"
#include "mesh/Mesher.h"
#include "openfoam/DualResults.h"
#include "openfoam/FlowCase.h"
#include "openfoam/InletProfile.h"
#include "openfoam/Install.h"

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
#include <vtkFieldData.h>
#include <vtkHDFReader.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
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

// The pipe's water (fixtures/step/pipe.step): wall face 1, outlet face 2
// at z = 200 mm, inlet face 3 at z = 0.
const gf::core::ResultsSeries &pipeTets()
{
    static gf::core::ResultsSeries tets = [] {
        QString error;
        return gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/pipe.step", {4, 1}, &error);
    }();
    return tets;
}

const PolyMesh &pipeDual()
{
    static PolyMesh dual = [] {
        QString error;
        return gf::mesh::dualMesh(pipeTets(), &error);
    }();
    return dual;
}

// Water in mm-N-s: 998 kg/m^3 is 9.98e-10 t/mm^3; 1.005e-6 m^2/s is
// 1.005 mm^2/s. `step` is the flow step's JSON, `material` the water's.
gf::core::Setup pipeSetup(const char *step, const char *material = R"({"Density": 9.98e-10, "KinematicViscosity": 1.005})",
                          const char *units = "mm-N-s")
{
    const QByteArray text = QString(R"({"units": "%3",
        "groups": {"Water": {"solids": [1]}, "Wall": {"faces": [1]}, "Outlet": {"faces": [2]}, "Inlet": {"faces": [3]}},
        "materials": {"Water": {"values": %2}},
        "assign": {"Water": "Water"},
        "steps": [%1]})")
                                 .arg(step, material, units)
                                 .toUtf8();
    QString error;
    gf::core::Setup s = gf::core::readSetup(QJsonDocument::fromJson(text).object(), &error);
    if (!error.isEmpty())
        std::printf("  (set-up: %s)\n", qPrintable(error));
    return s;
}

const char *flowStep = R"({"name": "Flow", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 0.1}],
                           "outlets": [{"group": "Outlet", "pressure": 0.001}]})";

// A patch's entry in a field file's text.
QString entry(const QString &file, const QString &patch)
{
    const qsizetype at = file.indexOf("    " + patch + "\n    {");
    return at < 0 ? QString() : file.mid(at, file.indexOf("}", at) - at).simplified();
}

QString file(const gf::openfoam::FlowCase &c, const char *path)
{
    return c.files.count(path) ? c.files.at(path) : QString();
}

} // namespace

// From still water at 0.003 MPa to 0.001: 2000 Pa over 998 kg/m^3 above the
// outlet's, which the case is solved about.
CASE(an_inlet_at_a_total_pressure_lets_the_flow_find_its_speed)
{
    QString error;
    for (const auto line : {gf::openfoam::Line::Foundation, gf::openfoam::Line::OpenCfd}) {
        const gf::openfoam::FlowCase c =
            gf::openfoam::flowCase(pipeSetup(R"({"name": "Flow", "kind": "flow",
                "inlets": [{"group": "Inlet", "total pressure": 0.003}], "outlets": [{"group": "Outlet", "pressure": 0.001}]})"),
                                   pipeDual(), &error, line);
        CHECK(error.isEmpty() && c.inlets == QStringList{"Face3"});
        CHECK(entry(file(c, "0/U"), "Face3") == "Face3 { type pressureInletOutletVelocity; value uniform (0 0 0);");
        const QRegularExpressionMatch p0 =
            QRegularExpression("type totalPressure; p0 uniform ([0-9.e+-]+); value uniform ([0-9.e+-]+);")
                .match(entry(file(c, "0/p"), "Face3"));
        CHECK(std::abs(p0.captured(1).toDouble() - 2000.0 / 998) < 1e-9 && p0.captured(1) == p0.captured(2));
        CHECK(entry(file(c, "0/p"), "Face2") == "Face2 { type fixedValue; value uniform 0;");
    }
}

// A slab of nx by ny squares, W wide and H high at z = 0 (patch "In"), with
// strips round it: "Y" at its bottom and top, "X" at its ends.
PolyMesh slot(int nx, int ny, double W, double H)
{
    PolyMesh m;
    for (int k = 0; k < 2; ++k)
        for (int j = 0; j <= ny; ++j)
            for (int i = 0; i <= nx; ++i)
                m.points.push_back({W * i / nx, H * j / ny, -double(k)});
    auto id = [&](int i, int j, int k) { return i + (nx + 1) * (j + (ny + 1) * k); };
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
            m.faces.push_back({id(i, j, 0), id(i + 1, j, 0), id(i + 1, j + 1, 0), id(i, j + 1, 0)});
    const int in = int(m.faces.size());
    for (int i = 0; i < nx; ++i)
        for (int j : {0, ny})
            m.faces.push_back({id(i, j, 0), id(i + 1, j, 0), id(i + 1, j, 1), id(i, j, 1)});
    const int y = int(m.faces.size());
    for (int j = 0; j < ny; ++j)
        for (int i : {0, nx})
            m.faces.push_back({id(i, j, 0), id(i, j + 1, 0), id(i, j + 1, 1), id(i, j, 1)});
    m.patches = {{"In", 0, in}, {"Y", in, y - in}, {"X", y, int(m.faces.size()) - y}};
    return m;
}

// Fully developed flow, by hand: a slot's parabola, 6 y (1 - y) of the mean;
// a square duct's middle at 2.0963 times it (Shah and London, 1978); a round
// pipe's 2 (1 - r^2/R^2), on the mesh's own faces.
CASE(a_developed_inlet_is_what_a_long_duct_of_its_shape_gives)
{
    QString error;
    const auto p = gf::openfoam::developedProfile(slot(4, 40, 1, 1), {"In"}, {"Y"}, &error);
    CHECK(error.isEmpty() && p.size() == 1 && p.at("In").size() == 160);
    double worst = 0;
    auto below = [](double y) { return 3 * y * y - 2 * y * y * y; };  // its integral
    for (int j = 0; error.isEmpty() && j < 40; ++j)
        worst = std::max(worst, std::abs(p.at("In")[size_t(4 * j)] - 40 * (below((j + 1) / 40.0) - below(j / 40.0))));
    CHECK(worst < 1e-3);
    const auto q = gf::openfoam::developedProfile(slot(41, 41, 3, 3), {"In"}, {"Y", "X"}, &error);
    CHECK(std::abs(q.at("In")[20 * 41 + 20] / 2.0963 - 1) < 2e-3);
    CHECK(gf::openfoam::developedProfile(slot(4, 4, 1, 1), {"In"}, {}, &error).empty() && error.contains("no wall meets the inlet"));

    // The pipe's inlet in the case: 0.1 mm/s on average, along z, into it.
    const gf::openfoam::FlowCase c = gf::openfoam::flowCase(
        pipeSetup(R"({"name": "Flow", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 0.1, "profile": "fully developed"}],
                      "outlets": [{"group": "Outlet"}]})"),
        pipeDual(), &error);
    CHECK(error.isEmpty());
    const PolyMesh &m = pipeDual();
    for (const gf::core::PolyPatch &patch : m.patches) {
        if (patch.name != "Face3")
            continue;
        const QString u = file(c, "0/U"), mine = u.mid(u.indexOf("    Face3\n"));
        const QStringList lines = mine.section("\n(\n", 1, 1).section("\n);", 0, 0).split('\n');
        CHECK(lines.size() == patch.size && mine.simplified().startsWith(QString("Face3 { type fixedValue; value nonuniform List<vector> %1 (").arg(patch.size)));
        double most = 0;
        for (int f = 0; f < patch.size && f < lines.size(); ++f) {
            const QStringList v = QString(lines[f]).remove('(').remove(')').split(' ');
            CHECK(v.size() == 3 && v.value(2).toDouble() >= 0 && std::abs(v.value(0).toDouble()) < 1e-12);
            double x = 0, y = 0;
            for (int k : m.faces[size_t(patch.start + f)])
                x += m.points[size_t(k)][0], y += m.points[size_t(k)][1];
            const double n = double(m.faces[size_t(patch.start + f)].size()), r = std::hypot(x / n, y / n) / 5;
            most = std::max(most, v.value(2).toDouble());
            if (r < 0.7)
                CHECK(std::abs(v.value(2).toDouble() / 1e-4 - 2 * (1 - r * r)) < 0.15);
        }
        CHECK(most > 1.85e-4 && most < 2.05e-4);
    }
}

// Over time: the step cut from 0.03 s to 0.025, four to each time kept; and
// one held to a Courant number, OpenCFD's by its own program.
// A step's passes that did not settle are counted, in the Foundation's words
// and in OpenCFD's; those that did are not.
CASE(a_step_left_before_it_settled_is_counted)
{
    gf::openfoam::FlowProgress p;
    gf::openfoam::followFlow(p, "Courant Number mean: 0.1 max: 2.5\nTime = 0.1s\n\nPIMPLE: Not converged within 20 iterations\n"
                                "Courant Number mean: 0.1 max: 1.5\nTime = 0.2s\n\nPIMPLE: Converged in 4 iterations\n"
                                "Time = 0.3\n\nPIMPLE: not converged within 20 iterations\nTime = 0.4\n\nPIMPLE: converged in 3 iterations\n");
    CHECK(p.iterations == 4 && p.unsettled == 2);
    CHECK(p.courant == 2.5 && p.time == 0.4);
}

// The steady flow a flow over time starts from is its first moment's, and only
// the inside of its fields is taken.
CASE(a_flow_starts_from_the_steady_flow_of_its_first_moment)
{
    const gf::core::Setup s = pipeSetup(R"({"name": "Flow", "kind": "flow", "outlets": [{"group": "Outlet"}],
        "inlets": [{"group": "Inlet", "speed": 0.1, "over time": [[0, 0.5], [1, 1]]}],
        "over time": {"duration": 1, "time step": 0.1, "starts from": "steady flow"}})");
    const gf::core::Setup first = gf::openfoam::firstMoment(s);
    CHECK(s.steps[0].overTime && s.steps[0].overTime->fromSteady && !first.steps[0].overTime);
    CHECK(std::abs(first.steps[0].inlets[0].speed - 0.05) < 1e-15 && first.steps[0].inlets[0].share.points.empty());
    CHECK(gf::openfoam::startingFrom("a\ninternalField   uniform 0;\nboundaryField { mine; }", "b\ninternalField nonuniform List<scalar>\n2\n(\n1\n2\n)\n;\nboundaryField { its; }")
          == "a\ninternalField nonuniform List<scalar>\n2\n(\n1\n2\n)\n;\nboundaryField { mine; }");
    CHECK(gf::openfoam::startingFrom("a\ninternalField   uniform 0;", "nothing").isEmpty());
}

// What a solver that ended by a signal is said to have ended by. The first
// line stands at the top of every log: a crash was told as numbers that grew
// without end (2026-12-28; the stack is that run's).
CASE(a_crash_is_not_told_as_numbers_that_grew)
{
    const QString top = "sigFpe : Enabling floating point exception trapping (FOAM_SIGFPE).\nTime = 510s\n";
    const QString stack = "#0  Foam::error::printStack(Foam::Ostream&) at ??:?\n#1  Foam::%1::sigHandler(int) at ??:?\n"
                          "#2  ? in \"/usr/lib/x86_64-linux-gnu/libc.so.6\"\n";
    CHECK(gf::openfoam::signalWords(top + stack.arg("sigSegv"), true).startsWith("OpenFOAM itself crashed"));
    CHECK(gf::openfoam::signalWords(top + stack.arg("sigFpe"), true).contains("grew without end, as they do where the mesh"));
    CHECK(gf::openfoam::signalWords(top + stack.arg("sigFpe"), false).endsWith("a finer or a more even mesh"));
    CHECK(gf::openfoam::signalWords(top, true).isEmpty());
}

// A solved field times the speeds' ratio: every value, inside and on the
// boundary, and nothing else (a list's length, a name with a number in it).
CASE(a_solved_field_is_multiplied_and_nothing_else)
{
    const QString phi = "location \"736\";\ndimensions [0 3 -1 0 0 0 0];\ninternalField   nonuniform List<scalar> \n3\n(\n-1e-3\n2\n0.5\n)\n;\n"
                        "boundaryField\n{\n    face1 { type calculated; value nonuniform List<scalar> 2(4 -6); }\n"
                        "    face12 { type calculated; value uniform 8; }\n    none { value nonuniform List<scalar> 0(); }\n}\n";
    CHECK(gf::openfoam::listedInside(phi) == 3);
    const QString twice = gf::openfoam::timesFactor(phi, 2);
    CHECK(twice.contains("[0 3 -1 0 0 0 0]") && twice.contains("736") && twice.contains("face1 {") && twice.contains("face12 {"));
    CHECK(gf::openfoam::listedInside(twice) == 3);
    CHECK(twice.contains("(\n-0.002") && twice.contains("\n4\n1\n)"));
    CHECK(twice.contains("2(8 -12)") && twice.contains("uniform 16;") && twice.contains("0()"));
    const QString u = "x\ninternalField   nonuniform List<vector>\n2\n(\n(1 2 3)\n(-4 5e0 0)\n)\n;\nboundaryField { }";
    CHECK(gf::openfoam::listedInside(u) == 2);
    CHECK(gf::openfoam::timesFactor(u, 0.5).contains("(0.5 1 1.5)\n(-2 2.5 0)\n)\n;\nboundaryField"));
    CHECK(gf::openfoam::timesFactor(u, 1) == u);
    CHECK(gf::openfoam::listedInside("x\ninternalField   uniform 0;") == 0);
    CHECK(gf::openfoam::powerOfSpeed("p") == 2 && gf::openfoam::powerOfSpeed("k") == 2);
    CHECK(gf::openfoam::powerOfSpeed("U") == 1 && gf::openfoam::powerOfSpeed("omega") == 1 && gf::openfoam::powerOfSpeed("phi") == 1);
}

// What a flow step says it is begun from is read whole, or refused by name.
CASE(a_flows_start_is_read_and_a_wrong_one_refused)
{
    auto read = [](const char *start, const char *more = "") {
        QJsonObject o = QJsonDocument::fromJson(QString(R"({"units": "mm-N-s", "groups": {"In": {"faces": [1]}, "Out": {"faces": [2]}},
            "steps": [{"name": "Flow", "kind": "flow", "inlets": [{"group": "In", "speed": 1}], "outlets": [{"group": "Out"}], %1 "start": %2}]})")
                                                    .arg(more, start).toUtf8()).object();
        QString error;
        const gf::core::Setup s = gf::core::readSetup(o, &error);
        return std::pair{s, error};
    };
    const auto [good, none] = read(R"({"folder": "start", "from": "case 3", "scale": 1.5, "sha256": "ab"})");
    CHECK(none.isEmpty() && good.steps[0].start && good.steps[0].start->from == "case 3" && good.steps[0].start->scale == 1.5);
    CHECK(read(R"({"folder": "../else", "from": "case 3", "sha256": "ab"})").second.contains("start.folder"));
    CHECK(read(R"({"folder": "start", "from": "case 3"})").second.contains("sha256"));
    CHECK(read(R"({"folder": "start", "from": "case 3", "scale": 0, "sha256": "ab"})").second.contains("start.scale"));
    CHECK(read(R"({"folder": "start", "from": "case 3", "sha256": "ab"})",
               R"("over time": {"duration": 1, "time step": 0.1},)").second.contains("only a steady flow"));
}

CASE(a_flow_over_time_lands_on_every_time_it_keeps)
{
    const char *step = R"({"name": "Flow", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 0.1}],
        "outlets": [{"group": "Outlet"}], "over time": {"duration": 1, "time step": 0.03, "keep every": 0.1%1}})";
    QString error;
    const gf::openfoam::FlowCase c =
        gf::openfoam::flowCase(pipeSetup(QString(step).arg("").toUtf8().constData()), pipeDual(), &error);
    CHECK(error.isEmpty() && std::abs(c.timeStep - 0.025) < 1e-15);
    const QString control = file(c, "system/controlDict");
    CHECK(control.contains("solver          incompressibleFluid;") && control.contains(QRegularExpression("endTime +1;")));
    CHECK(control.contains(QRegularExpression("\ndeltaT +0?\\.0025;")) && control.contains(QRegularExpression("\nmaxDeltaT +0?\\.025;")));
    CHECK(control.contains(QRegularExpression("\nmaxCo +1e\\+06;")) && control.contains("writeControl    adjustableRunTime;"));
    CHECK(file(c, "system/fvSchemes").contains("default         backward;"));
    CHECK(file(c, "system/fvSchemes").contains("div(phi,U)      Gauss linearUpwind grad(U);"));
    CHECK(file(c, "system/fvSolution").contains("PIMPLE\n{\n    nOuterCorrectors 20;\n    nCorrectors     2;"));
    CHECK(!file(c, "system/fvSolution").contains("SIMPLE"));

    const gf::openfoam::FlowCase d =
        gf::openfoam::flowCase(pipeSetup(QString(step).arg(R"(, "largest Courant number": 5)").toUtf8().constData()),
                               pipeDual(), &error, gf::openfoam::Line::OpenCfd);
    const QString held = file(d, "system/controlDict");
    CHECK(error.isEmpty() && d.solver == "pimpleFoam" && held.contains("application     pimpleFoam;"));
    // The passes' control under each one's own name.
    CHECK(file(d, "system/fvSolution").contains("\n    residualControl\n") && !file(d, "system/fvSolution").contains("outerCorrector"));
    CHECK(file(c, "system/fvSolution").contains("\n    outerCorrectorResidualControl\n"));
    CHECK(held.contains("writeControl    adjustableRunTime;") && held.contains("adjustTimeStep  yes;\nmaxCo           5;\nmaxDeltaT "));
}

CASE(the_pipe_becomes_a_flow_case_as_worked_by_hand)
{
    QString error;
    const gf::openfoam::FlowCase c = gf::openfoam::flowCase(pipeSetup(flowStep), pipeDual(), &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    // The velocity: 0.1 mm/s in through the inlet, along its normal; the
    // wall holds the water still; the outlet lets it go as it comes.
    const QString u = file(c, "0/U");
    CHECK(u.contains("dimensions      [0 1 -1 0 0 0 0];"));
    CHECK(entry(u, "Face3") == "Face3 { type flowRateInletVelocity; meanVelocity 1e-04; value uniform (0 0 0);");
    CHECK(entry(u, "Face1") == "Face1 { type noSlip;");
    CHECK(entry(u, "Face2") == "Face2 { type zeroGradient;");
    // The pressure, kinematic as the solver takes it: the outlet's 0.001
    // MPa, 1000 Pa, is what it is solved about.
    const QString p = file(c, "0/p");
    CHECK(p.contains("dimensions      [0 2 -2 0 0 0 0];"));
    CHECK(entry(p, "Face2") == "Face2 { type fixedValue; value uniform 0;");
    CHECK(entry(p, "Face1") == "Face1 { type zeroGradient;");
    // 1000 Pa, over 998 kg/m^3, is the pressure the case is solved about: near
    // 0 in the solver, added again to its results. An outlet at the air's
    // own pressure started a step of 100 m^2/s^2 away and crawled; at
    // 20 MPa the drop drowned in the digits (review 2026-12-23).
    CHECK(p.contains("internalField   uniform 0;"));
    CHECK(std::abs(c.referencePressure - 1000.0 / 998) < 1e-12);
    CHECK(c.patchTypes == (std::map<QString, QString>{{"Face1", "wall"}}));
    CHECK(c.inlets == QStringList{"Face3"} && c.outlets == QStringList{"Face2"} && c.walls == QStringList{"Face1"});
    CHECK(std::abs(c.density - 998) < 1e-9);
    // The water: its kinematic viscosity in m^2/s; laminar.
    CHECK(file(c, "constant/physicalProperties").contains("viscosityModel  constant;\nnu              1.005e-06;"));
    CHECK(file(c, "constant/momentumTransport").contains("simulationType  laminar;"));
    // Steady: SIMPLE until the residuals are under the control, at most
    // the step's iterations; the inlet's and outlet's averages each one.
    const QString control = file(c, "system/controlDict");
    CHECK(control.contains("solver          incompressibleFluid;") && control.contains("endTime         2000;"));
    CHECK(control.contains("    inletPressure\n    {\n        type            surfaceFieldValue;"));
    CHECK(control.contains("patches         (Face3);") && control.contains("patches         (Face2);"));
    CHECK(control.contains("operation       areaAverage;") && control.contains("operation       sum;"));
    const QString solution = file(c, "system/fvSolution");
    CHECK(solution.contains("residualControl\n    {\n        p               1e-05;\n        U               1e-06;"));
    CHECK(file(c, "system/fvSchemes").contains("div(phi,U)      bounded Gauss linearUpwind grad(U);"));
    CHECK(file(c, "system/fvSchemes").contains("grad(U)         leastSquares;"));
    // In SI, the same water and the same case.
    const gf::openfoam::FlowCase si = gf::openfoam::flowCase(
        pipeSetup(R"({"name": "Flow", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 0.0001}],
                      "outlets": [{"group": "Outlet", "pressure": 1000}], "iterations": 300})",
                  R"({"Density": 998, "KinematicViscosity": 1.005e-6})", "m-N-s"),
        pipeDual(), &error);
    CHECK(error.isEmpty() && entry(file(si, "0/U"), "Face3") == entry(u, "Face3")
          && entry(file(si, "0/p"), "Face2") == entry(p, "Face2")
          && std::abs(si.referencePressure - c.referencePressure) < 1e-12
          && file(si, "constant/physicalProperties").contains("viscosityModel  constant;\nnu              1.005e-06;")
          && file(si, "system/controlDict").contains("endTime         300;"));
}

CASE(a_turbulent_flow_has_its_models_fields_as_worked_by_hand)
{
    // 100 mm/s, 5 %: k = 1.5 (0.1 x 0.05)^2 = 3.75e-5 m^2/s^2; omega = k
    // over ten times 1.005e-6 = 3.731343283582 1/s.
    QString error;
    const gf::openfoam::FlowCase c = gf::openfoam::flowCase(
        pipeSetup(R"({"name": "Flow", "kind": "flow", "turbulence": "k-omega SST", "inlets": [{"group": "Inlet", "speed": 100}],
                      "outlets": [{"group": "Outlet"}]})"),
        pipeDual(), &error);
    CHECK(error.isEmpty());
    CHECK(file(c, "constant/momentumTransport").contains("simulationType  RAS;") && file(c, "constant/momentumTransport").contains("kOmegaSST;"));
    auto last = [](const QString &e) { return e.section("uniform ", -1).section(';', 0, 0).toDouble(); };
    const QString k = file(c, "0/k"), omega = file(c, "0/omega"), nut = file(c, "0/nut");
    CHECK(k.contains("dimensions      [0 2 -2 0 0 0 0];") && omega.contains("dimensions      [0 0 -1 0 0 0 0];")
          && nut.contains("dimensions      [0 2 -1 0 0 0 0];"));
    CHECK(entry(k, "Face3").contains("fixedValue") && std::abs(last(entry(k, "Face3")) - 3.75e-5) < 1e-15);
    CHECK(entry(omega, "Face3").contains("fixedValue") && std::abs(last(entry(omega, "Face3")) - 3.731343283582) < 1e-9);
    CHECK(entry(k, "Face2").contains("inletOutlet") && entry(omega, "Face2").contains("inletOutlet"));
    CHECK(entry(k, "Face1").contains("kqRWallFunction") && entry(omega, "Face1").contains("omegaWallFunction")
          && entry(nut, "Face1").contains("nutUSpaldingWallFunction") && entry(nut, "Face3").contains("calculated"));
    CHECK(file(c, "system/controlDict").contains("type            yPlus;"));
    CHECK(file(c, "system/fvSchemes").contains("grad(U)         leastSquares;\n    limited         cellLimited leastSquares 1;")
          && file(c, "system/fvSchemes").contains("div(phi,U)      bounded Gauss linearUpwind limited;")
          && file(c, "system/fvSchemes").contains("div(phi,omega)") && file(c, "system/fvSchemes").contains("meshWave"));
    CHECK(file(c, "system/fvSolution").contains("\"(U|k|omega)\"\n") && c.velocityResidual == 1e-3 && c.pressureResidual == 1e-5);
    // A laminar flow's files have none of it.
    const gf::openfoam::FlowCase still = gf::openfoam::flowCase(pipeSetup(flowStep), pipeDual(), &error);
    CHECK(!still.files.count("0/k") && !file(still, "system/controlDict").contains("yPlus")
          && !file(still, "system/fvSchemes").contains("omega") && !file(still, "system/fvSolution").contains("omega")
          && still.velocityResidual == 1e-6);
}

// Over time the same model, its terms no longer bounded (that is for a steady
// flow, whose fluxes do not yet add up) and solved in every pass. An inlet's
// k goes with its share squared, its omega with the share: the swirls that
// come in keep their size. 100 mm/s, 5 %: k 3.75e-5 at 1, omega 3.7313.
CASE(a_turbulent_flow_over_time_brings_its_turbulence_with_its_speed)
{
    const char *step = R"({"name": "Flow", "kind": "flow", "turbulence": "k-omega SST", "outlets": [{"group": "Outlet"}],
        "inlets": [{"group": "Inlet", "speed": 100, "over time": [[0, 0], [1, 1], [3, 1], [4, 0.5]]}],
        "over time": {"duration": 5, "time step": 0.1}})";
    QString error;
    for (const auto line : {gf::openfoam::Line::Foundation, gf::openfoam::Line::OpenCfd}) {
        const gf::openfoam::FlowCase c = gf::openfoam::flowCase(pipeSetup(step), pipeDual(), &error, line);
        CHECK(error.isEmpty());
        const QString schemes = file(c, "system/fvSchemes"), solution = file(c, "system/fvSolution");
        CHECK(schemes.contains("default         backward;") && !schemes.contains("bounded"));
        CHECK(schemes.contains("    ddt(k)          Euler;\n    ddt(omega)      Euler;\n")
              && schemes.contains("laplacian(DomegaEff,omega) Gauss linear limited corrected 0.33;"));
        CHECK(schemes.contains("div(phi,U)      Gauss linearUpwind limited;") && schemes.contains("div(phi,k)      Gauss limitedLinear 1;"));
        CHECK(solution.contains("\"(U|k|omega).*\"\n") && solution.contains("turbOnFinalIterOnly no;"));
        auto at = [](const QString &e, double t) {
            static const QRegularExpression pair("\\(([-+.e\\d]+) ([-+.e\\d]+)\\)");
            for (auto it = pair.globalMatch(e); it.hasNext();)
                if (const auto m = it.next(); std::abs(m.captured(1).toDouble() - t) < 1e-9)
                    return m.captured(2).toDouble();
            return std::nan("");
        };
        const QString k = entry(file(c, "0/k"), "Face3"), omega = entry(file(c, "0/omega"), "Face3");
        CHECK(k.contains("uniformFixedValue") && omega.contains("uniformFixedValue"));
        CHECK(std::abs(at(k, 1) / 3.75e-5 - 1) < 1e-9 && std::abs(at(k, 3) / 3.75e-5 - 1) < 1e-9);
        CHECK(std::abs(at(k, 0.5) / 3.75e-5 - 0.25) < 1e-9 && std::abs(at(k, 4) / 3.75e-5 - 0.25) < 1e-9);
        CHECK(std::abs(at(omega, 0.5) / 3.731343283582 - 0.5) < 1e-9 && std::abs(at(omega, 4) / 3.731343283582 - 0.5) < 1e-9);
        CHECK(at(omega, 0) > 0 && at(k, 0) > 0);  // at rest, k over omega is still a number
    }
    // The steady flow of a moment at half the speed: the same k and omega.
    const QString half = QString(step).replace("[[0, 0], [1, 1]", "[[0, 0.5], [1, 1]").replace("\"time step\"", "\"starts from\": \"steady flow\", \"time step\"");
    const gf::openfoam::FlowCase first = gf::openfoam::flowCase(gf::openfoam::firstMoment(pipeSetup(half.toUtf8().constData())), pipeDual(), &error);
    auto last = [](const QString &e) { return e.section("uniform ", -1).section(';', 0, 0).toDouble(); };
    CHECK(error.isEmpty() && std::abs(last(entry(file(first, "0/k"), "Face3")) / 3.75e-5 - 0.25) < 1e-9);
    CHECK(std::abs(last(entry(file(first, "0/omega"), "Face3")) / 3.731343283582 - 0.5) < 1e-9);
    // One inlet of two still shut at that moment: its turbulence is next to nothing, and still a number.
    const QString shut = QString(step).replace("[[0, 0.5], [1, 1]", "[[0, 0], [1, 1]");
    const gf::openfoam::FlowCase none = gf::openfoam::flowCase(gf::openfoam::firstMoment(pipeSetup(shut.toUtf8().constData())), pipeDual(), &error);
    const double k0 = last(entry(file(none, "0/k"), "Face3")), omega0 = last(entry(file(none, "0/omega"), "Face3"));
    CHECK(error.isEmpty() && k0 > 0 && k0 < 1e-9 && omega0 > 0 && std::isfinite(k0 / omega0));
    // A laminar one over time has none of it.
    CHECK(!file(gf::openfoam::flowCase(pipeSetup(R"({"name": "Flow", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 1}],
        "outlets": [{"group": "Outlet"}], "over time": {"duration": 1, "time step": 0.1}})"), pipeDual(), &error), "system/fvSolution").contains("omega"));
}

// OpenCFD's OpenFOAM (v2512) solves the same case by simpleFoam: other
// names for the same things, the same numbers (its tutorials' pitzDaily,
// its surfaceNormalFixedValue's and surfaceFieldValue's own headers).
CASE(the_same_flow_is_written_for_opencfds_solver)
{
    QString error;
    const gf::core::Setup turbulent = pipeSetup(
        R"({"name": "Flow", "kind": "flow", "turbulence": "k-omega SST", "inlets": [{"group": "Inlet", "speed": 100}],
            "outlets": [{"group": "Outlet"}]})");
    const gf::openfoam::FlowCase a = gf::openfoam::flowCase(turbulent, pipeDual(), &error);
    const gf::openfoam::FlowCase b = gf::openfoam::flowCase(turbulent, pipeDual(), &error, gf::openfoam::Line::OpenCfd);
    CHECK(error.isEmpty() && a.solver == "incompressibleFluid" && b.solver == "simpleFoam");
    // Into the fluid is against the face's outward normal.
    CHECK(entry(file(b, "0/U"), "Face3") == "Face3 { type surfaceNormalFixedValue; refValue uniform -0.1; value uniform (0 0 0);");
    CHECK(file(b, "constant/transportProperties").contains("transportModel  Newtonian;\nnu              1.005e-06;"));
    CHECK(file(b, "constant/turbulenceProperties").contains("    RASModel        kOmegaSST;"));
    CHECK(!b.files.count("constant/physicalProperties") && !b.files.count("constant/momentumTransport"));
    const QString control = file(b, "system/controlDict");
    CHECK(control.contains("application     simpleFoam;") && !control.contains("incompressibleFluid"));
    CHECK(entry(control, "inletPressure").contains("regionType patch; names (Face3); operation areaAverage;"));
    CHECK(entry(control, "force1").contains("patches (Face1);"));
    CHECK(a.forceFile == "forces.dat" && b.forceFile == "force.dat");
    // All else the same.
    for (const char *path : {"0/p", "0/k", "0/omega", "0/nut", "system/fvSchemes", "system/fvSolution"})
        CHECK(!file(a, path).isEmpty() && file(a, path) == file(b, path));
    CHECK(a.files.size() == b.files.size());
    const gf::openfoam::FlowCase still =
        gf::openfoam::flowCase(pipeSetup(flowStep), pipeDual(), &error, gf::openfoam::Line::OpenCfd);
    CHECK(file(still, "constant/turbulenceProperties").contains("simulationType  laminar;"));
}

// OpenCFD's for Windows, started without its shell: v2512's own .bat names
// v2506's folder, so the folder the program is in says it.
CASE(opencfds_windows_build_is_given_its_environment)
{
    const QString bin = QDir::rootPath() + "ESI/v2512/OpenFOAM-v2512/platforms/win64MingwDPInt32Opt/bin";
    QProcessEnvironment base;
    base.insert("PATH", "before");
    base.insert("KEPT", "yes");
    const QProcessEnvironment e = gf::openfoam::nativeEnvironment(bin + "/simpleFoam.exe", base, ';');
    CHECK(e.value("PATH") == QDir::toNativeSeparators(bin) + ";before" && e.value("KEPT") == "yes");
    CHECK(e.value("WM_PROJECT_DIR") == QDir::rootPath() + "ESI/v2512/OpenFOAM-v2512");
    CHECK(e.value("WM_PROJECT_VERSION") == "v2512");
}

CASE(how_the_mesh_fits_the_wall_law_is_said_in_words)
{
    // As OpenFOAM 14 writes it; the last time's lines count.
    const QByteArray text = "# y+ ()\n# Time \tpatch\tmin\tmax\taverage\n"
                            "100\tFace1\t1\t2\t1.5\n519\tFace1\t2.4e+01\t5.5e+01\t3.4e+01\n519\tFace4\t2\t4\t3\n519\tFace5\t1\n";
    const std::vector<gf::openfoam::WallDistance> w = gf::openfoam::wallDistances(text);
    CHECK(w.size() == 2 && w[0].patch == "Face1" && w[0].least == 24 && w[0].most == 55 && w[0].average == 34
          && w[1].patch == "Face4");
    // Over time, the whole of what the wall saw; time 0 is before the flow.
    const std::vector<gf::openfoam::WallDistance> all = gf::openfoam::wallDistances("0\tFace1\t0\t0\t0\n" + text, true);
    CHECK(all.size() == 2 && all[0].patch == "Face1" && all[0].least == 1 && all[0].most == 55 && all[0].average == 17.75
          && all[1].patch == "Face4" && all[1].average == 3);
    using gf::openfoam::wallWords;
    CHECK(wallWords({w[0]}).text == "the mesh at the walls: y+ 34 on average on Face1 (24 to 55), right for the wall law, which "
                               "stands in for the flow closest to the wall (30 to 300)" && !wallWords({w[0]}).warning);
    CHECK(wallWords({{"Face1", 0.05, 0.3, 0.1}}).text.endsWith("fine enough to resolve the flow at the wall")
          && !wallWords({{"Face1", 0.05, 0.3, 0.1}}).warning);
    // y+ 1 is the usual advice, and 8 % low in a pipe: said.
    CHECK(wallWords({{"Face1", 0.5, 4, 1}}).warning
          && wallWords({{"Face1", 0.5, 4, 1}}).text.contains("up to 10 % low, as it does in a straight pipe; a first layer about 40 times"));
    CHECK(wallWords({{"Face1", 5, 20, 10}}).warning
          && wallWords({{"Face1", 5, 20, 10}}).text.contains("up to 30 % high, as it does in a straight pipe; a first layer about 4 times"));
    // The wall that fits worst speaks, not the one furthest out.
    CHECK(wallWords({{"Face1", 30, 60, 40}, {"Face2", 5, 20, 10}}).text.contains("on Face2"));
    CHECK(wallWords({{"Face1", 5, 900, 400}}).warning && wallWords({{"Face1", 5, 900, 400}}).text.contains("not to be trusted"));
    // Right on average and past the law in places.
    CHECK(wallWords({{"Face1", 5, 900, 120}}).warning
          && wallWords({{"Face1", 5, 900, 120}}).text.contains("right for the wall law")
          && wallWords({{"Face1", 5, 900, 120}}).text.contains("but Face1 has places over 300, up to 900"));
    CHECK(wallWords({}).text.isEmpty());
}

// Omega in some cells inside the flow far over what its walls and inlets have:
// the model blew up there, which OpenFOAM does not say.
CASE(a_turbulence_model_that_ran_away_is_found)
{
    const QString text = "FoamFile { version 2.0; format ascii; class volScalarField; object omega; }\n"
                         "dimensions [0 0 -1 0 0 0 0];\ninternalField nonuniform List<scalar>\n4\n(\n8\n4400\n%1\n12\n)\n;\n"
                         "boundaryField\n{\n    Face1 { type omegaWallFunction; value nonuniform List<scalar> 2(160 4400); }\n"
                         "    Face3 { type fixedValue; value uniform 8.6; }\n"
                         "    Side { type symmetry; value nonuniform List<scalar> 1(%1); }\n}\n";
    using gf::openfoam::omegaOverItsSources;
    using gf::openfoam::parseField;
    CHECK(omegaOverItsSources(parseField(text.arg("9").toUtf8()), {"Face1"}, {"Face3"}) == 1);
    const double ran = omegaOverItsSources(parseField(text.arg("3.01e+07").toUtf8()), {"Face1"}, {"Face3"});
    CHECK(std::abs(ran / (3.01e7 / 4400) - 1) < 1e-12 && ran > gf::openfoam::kRanAway);
    CHECK(omegaOverItsSources(parseField(text.arg("9").toUtf8()), {}, {}) == 0);
}

// Water at 1 m/s in a pipe is turbulent, and solved as laminar its drop was
// 15 to 20 times too small, with "converged" the only word on it (review
// 2026-12-26). The Reynolds number is the inlet's, by 4 A / P.
CASE(a_laminar_flow_too_fast_to_be_one_is_warned_of)
{
    QString error;
    const gf::openfoam::FlowCase slow = gf::openfoam::flowCase(pipeSetup(flowStep), pipeDual(), &error);
    // The pipe is 10 mm across: D from the mesh's own inlet, a polygon.
    const double expected = 0.1 * 10 / 1.005;
    CHECK(error.isEmpty() && !slow.body && std::abs(slow.reynolds / expected - 1) < 0.05);
    if (std::abs(slow.reynolds / expected - 1) >= 0.05)
        std::printf("  (Reynolds %g, by hand %g)\n", slow.reynolds, expected);
    CHECK(gf::openfoam::reynoldsWords(slow).isEmpty() && gf::openfoam::speedWords(slow, 500).isEmpty());
    const char *fast = R"({"name": "Flow", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 1000}],
                           "outlets": [{"group": "Outlet"}]%1})";
    const gf::openfoam::FlowCase quick =
        gf::openfoam::flowCase(pipeSetup(QString(fast).arg("").toUtf8().constData()), pipeDual(), &error);
    CHECK(quick.reynolds > 9000 && gf::openfoam::reynoldsWords(quick).contains("choose the turbulence model"));
    const gf::openfoam::FlowCase modelled = gf::openfoam::flowCase(
        pipeSetup(QString(fast).arg(R"(, "turbulence": "k-omega SST")").toUtf8().constData()), pipeDual(), &error);
    CHECK(error.isEmpty() && modelled.reynolds > 9000 && gf::openfoam::reynoldsWords(modelled).isEmpty());
    // Air at 150 m/s, 1.2 kg/m^3: its density changes.
    const gf::openfoam::FlowCase air = gf::openfoam::flowCase(
        pipeSetup(flowStep, R"({"Density": 1.2e-12, "KinematicViscosity": 15.1})"), pipeDual(), &error);
    CHECK(gf::openfoam::speedWords(air, 150).contains("150 m/s") && gf::openfoam::speedWords(air, 90).isEmpty());
}

CASE(a_symmetry_plane_slides_and_more_faces_share_one_average)
{
    // The wall a plane of symmetry instead (as if half a channel), and the
    // inlet and wall each one patch per face of its group.
    QString error;
    gf::core::Setup s = pipeSetup(R"({"name": "Flow", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 1}],
                                      "outlets": [{"group": "Outlet"}], "symmetry": [{"group": "Wall"}]})");
    const gf::openfoam::FlowCase c = gf::openfoam::flowCase(s, pipeDual(), &error);
    CHECK(error.isEmpty());
    CHECK(entry(file(c, "0/U"), "Face1") == "Face1 { type symmetry;");
    CHECK(entry(file(c, "0/p"), "Face1") == "Face1 { type symmetry;");
    CHECK(c.patchTypes == (std::map<QString, QString>{{"Face1", "symmetry"}}));
    CHECK(c.walls.isEmpty());
    s.groups.push_back({"Ends", {2, 3}, {}, {}});
    s.steps[0].outlets = {};
    s.steps[0].inlets = {{"Ends", 1}};
    s.steps[0].symmetryPlanes = {};
    const gf::openfoam::FlowCase two = gf::openfoam::flowCase(s, pipeDual(), &error);
    CHECK(error == "OpenFOAM's incompressible solver (incompressibleFluid) needs an outlet; the step has none");
    s.groups.push_back({"Out", {1}, {}, {}});
    s.steps[0].outlets = {{"Out", 0}};
    const gf::openfoam::FlowCase both = gf::openfoam::flowCase(s, pipeDual(), &error);
    CHECK(error.isEmpty() && both.inlets == (QStringList{"Face2", "Face3"}));
    CHECK(file(both, "system/controlDict").contains("patches         (Face2 Face3);"));
}

CASE(what_the_flow_solver_does_not_do_is_refused_by_name)
{
    QString error;
    auto refused = [&](const gf::core::Setup &s) {
        const gf::openfoam::FlowCase c = gf::openfoam::flowCase(s, pipeDual(), &error);
        CHECK(c.files.empty());
        return error;
    };
    const QString solver = "OpenFOAM's incompressible solver (incompressibleFluid)";
    CHECK(refused(pipeSetup(flowStep, R"({"Density": 9.98e-10})"))
          == "\"Water\" needs its kinematic viscosity (KinematicViscosity) for a flow");
    CHECK(refused(pipeSetup(flowStep, R"({"KinematicViscosity": 1.005})"))
          == "\"Water\" needs its density, which gives the pressure back from the solver's pressure over density");
    CHECK(refused(pipeSetup(R"({"name": "Pull", "loads": [{"group": "Outlet", "pressure": 1}]})"))
          == solver + " solves a flow step; \"Pull\" is static");
}

// The solution given back at the mesh's nodes: the velocity in the
// study's lengths per second, the pressure in its pressure units (the
// solver's pressure over density times the density), the speed; on the
// walls the fluid is still, as the condition says. A uniform field makes
// it a sum by hand: 0.1 m/s along z is 100 mm/s; 2 m^2/s^2 over 998
// kg/m^3 is 1996 Pa, 0.001996 MPa.
CASE(the_flow_comes_back_at_the_nodes_still_on_the_walls)
{
    gf::openfoam::FieldFile u, p;
    u.cls = "volVectorField", u.components = 3, u.internal = {true, {0, 0, 0.1}};
    p.cls = "volScalarField", p.components = 1, p.internal = {true, {2}};
    QString error;
    const gf::core::ResultsSeries r =
        gf::openfoam::dualFlowResults(pipeTets(), pipeDual(), u, p, 1000, 998 * 1e-6, {"Face1"}, &error);
    CHECK(error.isEmpty() && r.points.size() == 1 && r.points[0].grid);
    if (r.points.empty() || !r.points[0].grid)
        return;
    vtkUnstructuredGrid *g = r.points[0].grid;
    // The mesh's own tables stay with the mesh: 1.8 GB of 1.9 with 160 times.
    CHECK(pipeTets().points[0].grid->GetFieldData()->GetNumberOfArrays() > 0 && g->GetFieldData()->GetNumberOfArrays() == 0);
    vtkDataArray *velocity = g->GetPointData()->GetArray("velocity"), *pressure = g->GetPointData()->GetArray("pressure"),
                 *speed = g->GetPointData()->GetArray("speed");
    CHECK(velocity && pressure && speed && velocity->GetNumberOfComponents() == 3);
    if (!velocity || !pressure || !speed)
        return;
    // A wall node: on the pipe's round face, r = 5 mm.
    int still = 0, moving = 0;
    double worst = 0;
    for (vtkIdType k = 0; k < g->GetNumberOfPoints(); ++k) {
        double x[3], v[3];
        g->GetPoint(k, x);
        velocity->GetTuple(k, v);
        const bool wall = std::abs(std::hypot(x[0], x[1]) - 5) < 1e-6;
        const double want = wall ? 0 : 100;
        worst = std::max({worst, std::abs(v[0]), std::abs(v[1]), std::abs(v[2] - want),
                          std::abs(speed->GetComponent(k, 0) - want)});
        worst = std::max(worst, std::abs(pressure->GetComponent(k, 0) - 0.001996) * 1e6);
        (wall ? still : moving)++;
    }
    CHECK(still > 0 && moving > 0);
    CHECK(worst < 1e-9);
    CHECK(r.sets.size() == pipeTets().sets.size());
}

// A node with two cells (at a part's sharp edge) has their mean: the
// pipe's dual, its node 0 said to have a second cell, the last.
CASE(a_node_with_several_cells_has_their_mean)
{
    gf::core::PolyMesh dual = pipeDual();
    std::vector<std::array<double, 3>> at(size_t(dual.cells));
    for (size_t c = 0; c < at.size(); ++c)
        pipeTets().points.front().grid->GetPoint(vtkIdType(c), at[c].data());
    gf::openfoam::FieldFile field;
    field.components = 1, field.internal.uniform = false;
    field.internal.data.assign(size_t(dual.cells), 1.0);
    QString error;
    dual.extraCellNodes = {0};
    at.pop_back();
    const std::vector<double> all = gf::openfoam::nodeValues(dual, at, field, &error);
    CHECK(error.isEmpty() && all.size() == size_t(dual.cells) - 1);
    CHECK(!all.empty() && std::abs(all[0] - 1) < 1e-12);
}

// The force of the fluid on each group of walls (OpenFOAM's own `forces`,
// caseDicts/functions/forces/forcesIncompressible): asked for by the
// group's patches, the density the fluid's. An inlet's group has none.
CASE(the_force_on_each_group_of_walls_is_asked_for)
{
    QString error;
    const gf::openfoam::FlowCase c = gf::openfoam::flowCase(pipeSetup(flowStep), pipeDual(), &error);
    CHECK(error.isEmpty() && c.forces.size() == 1);
    CHECK(c.forces.size() == 1 && c.forces[0].group == "Wall" && c.forces[0].function == "force1");
    const QString asked = entry(file(c, "system/controlDict"), "force1");
    CHECK(asked.contains("type forces;") && asked.contains("patches (Face1);") && asked.contains("rho rhoInf;")
          && std::abs(asked.section("rhoInf ", 1).section(";", 0, 0).toDouble() / 998 - 1) < 1e-12);
}

// The pressure a flow is solved about pushes on the walls too: 1000 Pa on
// the pipe's far end, closed here, is 1000 Pa times its area along z, a
// circle's of radius 5 mm less what its straight sides cut off.
CASE(the_pressure_solved_about_is_in_each_walls_force)
{
    QString error;
    const gf::openfoam::FlowCase c = gf::openfoam::flowCase(
        pipeSetup(R"({"name": "Flow", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 0.1}],
                      "outlets": [{"group": "Wall", "pressure": 0.001}]})"),
        pipeDual(), &error);
    CHECK(error.isEmpty() && c.forces.size() == 1 && c.forces[0].group == "Outlet");
    if (c.forces.size() != 1)
        return;
    const std::array<double, 3> f = c.forces[0].reference;
    const double circle = 1000 * 3.14159265358979 * 0.005 * 0.005;
    CHECK(std::abs(f[0]) < 1e-9 && std::abs(f[1]) < 1e-9 && f[2] < circle && f[2] > 0.95 * circle);
}

// A block on the ground: its underside has no fluid and so no patch. The
// force on its other faces is asked for all the same; it was left out.
CASE(a_group_with_a_dry_face_keeps_its_force)
{
    QString error;
    gf::core::Setup s = pipeSetup(flowStep);
    s.groups.push_back({"Block", {1, 9}, {}, {}});
    s.groups.push_back({"Dry", {9}, {}, {}});
    s.groups.push_back({"Mixed", {1, 2}, {}, {}});  // face 2 the outlet
    const gf::openfoam::FlowCase c = gf::openfoam::flowCase(s, pipeDual(), &error);
    CHECK(error.isEmpty() && c.forces.size() == 2);
    CHECK(c.forces.size() == 2 && c.forces[0].group == "Wall" && c.forces[1].group == "Block");
}

// Its forces.dat as OpenFOAM 14 wrote it for the sphere: the pressure's
// part and the friction's, in newtons.
CASE(a_forces_file_is_read_iteration_by_iteration)
{
    const QByteArray text =
        "# Forces                 \n# CofR                   : (0 0 0)\n"
        "# Time                   forces(pressure viscous)\tmoments(pressure viscous)\n"
        "137                      \t((1e-06 2e-09 3e-09) (4e-06 5e-09 6e-09)) ((0 0 0) (0 0 0))\n"
        "138                      \t((2.05130802073267591e-06 -9.76152636721809736e-09 -2.38082821157305436e-09) "
        "(2.27216568742980418e-06 -1.64262439145483221e-09 -5.45260381164514828e-09)) ((-1.2e-13 -5.8e-12 4.7e-12) "
        "(4.7e-12 -1.3e-10 1.3e-10))\n";
    const std::vector<gf::openfoam::ForceValue> v = gf::openfoam::forceValues(text);
    CHECK(v.size() == 2);
    CHECK(v.size() == 2 && v[0].time == 137 && v[0].pressure[0] == 1e-06 && v[0].friction[2] == 6e-09);
    CHECK(v.size() == 2 && v[1].pressure[1] == -9.76152636721809736e-09 && v[1].friction[0] == 2.27216568742980418e-06);
    CHECK(gf::openfoam::forceValues("# Time\n12 ((1 2\n").empty());
    // OpenCFD's force.dat (v2512, for the pipe): the whole first, then its parts.
    const std::vector<gf::openfoam::ForceValue> o = gf::openfoam::forceValues(
        "# Time                   \ttotal_x total_y total_z  \tpressure_x pressure_y pressure_z\tviscous_x viscous_y viscous_z\n"
        "130                       -1.99456693766425793e-08 -7.26520369584016457e-09 5.33587574549928724e-05 "
        "-2.40354871149925407e-08 7.21638105234686999e-10 6.82747773232878121e-08 4.08981773834996049e-09 "
        "-7.98684180107485157e-09 5.32904826776695818e-05\n");
    CHECK(o.size() == 1 && o[0].time == 130 && o[0].pressure[2] == 6.82747773232878121e-08
          && o[0].friction[2] == 5.32904826776695818e-05);
}

// OpenFOAM's per-iteration averages (surfaceFieldValue.dat, as OpenFOAM
// 14 wrote it for the pipe): its comments skipped, each iteration's value.
CASE(a_surface_averages_file_is_read_iteration_by_iteration)
{
    const QByteArray text = "# Selection       : patch(Face3)\n# Faces           : 84\n"
                            "# Area            : 7.8003176534e-05\n# Time            \tareaAverage(p)\n"
                            "0                 \t0.0000000000e+00\n1                 \t7.8047553274e-04\n"
                            "125               \t7.2327957437e-04\n126               \t7.2327957437e-04\n";
    const std::vector<std::pair<double, double>> v = gf::openfoam::surfaceValues(text);
    CHECK(v.size() == 4 && v[1].first == 1 && v[1].second == 7.8047553274e-04 && v[3].first == 126
          && v[3].second == 7.2327957437e-04);
    CHECK(gf::openfoam::surfaceValues("# Time\tsum(phi)\n").empty());
}

// foamRun's log followed as it grows: each iteration's first residuals
// (the pressure is solved twice an iteration, with a non-orthogonal
// correction; SIMPLE's control takes the first), and its own word that
// it converged. Lines as OpenFOAM 14 wrote them for the pipe.
// Review 2026-12-23: OpenCFD's turbulent flows stay just over the pressure's
// residual with nothing moving any more, and were called not converged.
CASE(a_turbulent_flow_that_no_longer_moves_has_settled)
{
    gf::openfoam::FlowCase c;
    c.turbulence = "k-omega SST";
    c.velocityResidual = gf::openfoam::kTurbulentVelocityResidual;
    gf::openfoam::FlowProgress p;
    p.iterations = 1000;
    p.velocity = 2e-4;
    p.pressure = 3e-5;  // 1e-5 asked
    CHECK(gf::openfoam::settled(p, c, 1e-4));
    CHECK(!gf::openfoam::settled(p, c, 2e-3));  // still moving
    p.pressure = 2e-4;                          // too far from it
    CHECK(!gf::openfoam::settled(p, c, 1e-4));
    p.pressure = 3e-5;
    // Its turbulence still on the way, as behind a step where it never got there
    // (k at 8e-3 for 1e-4, review 2026-12-26).
    gf::openfoam::followFlow(p, "Time = 1001s\nsmoothSolver:  Solving for Ux, Initial residual = 2e-4, Final residual = 1e-5, No Iterations 2\n"
                                "smoothSolver:  Solving for omega, Initial residual = 8.1e-04, Final residual = 1e-05, No Iterations 2\n"
                                "smoothSolver:  Solving for k, Initial residual = 7.7e-03, Final residual = 1e-05, No Iterations 2\n");
    CHECK(p.turbulence == 7.7e-3 && p.velocity == 2e-4 && !gf::openfoam::settled(p, c, 1e-4));
    gf::openfoam::followFlow(p, "Time = 1002s\nsmoothSolver:  Solving for k, Initial residual = 5.5e-05, Final residual = 1e-06, No Iterations 2\n");
    CHECK(p.turbulence == 5.5e-5 && gf::openfoam::settled(p, c, 1e-4));
    p.iterations = 99;  // too soon to say
    CHECK(!gf::openfoam::settled(p, c, 1e-4));
    p.iterations = 1000;
    c.turbulence.clear();  // a laminar flow reaches its residuals
    CHECK(!gf::openfoam::settled(p, c, 1e-4));
}

CASE(the_flow_solvers_log_is_followed_iteration_by_iteration)
{
    gf::openfoam::FlowProgress p;
    gf::openfoam::followFlow(p, "Time = 1s\n\n"
                                "smoothSolver:  Solving for Ux, Initial residual = 0.9999999999, Final residual = 0.01, No Iterations 1\n"
                                "smoothSolver:  Solving for Uy, Initial residual = 0.5, Final residual = 0.02, No Iterations 1\n"
                                "smoothSolver:  Solving for Uz, Initial residual = 1, Final residual = 0.03, No Iterations 1\n"
                                "GAMG:  Solving for p, Initial residual = 1, Final residual = 0.04, No Iterations 4\n"
                                "GAMG:  Solving for p, Initial residual = 0.0283216295, Final residual = 0.001, No Iterations 1\n");
    CHECK(p.iterations == 1 && p.velocity == 1 && p.pressure == 1 && !p.converged);
    gf::openfoam::followFlow(p, "Time = 2s\n\n"
                                "smoothSolver:  Solving for Ux, Initial residual = 0.69, Final residual = 0.02, No Iterations 2\n"
                                "smoothSolver:  Solving for Uy, Initial residual = 0.7, Final residual = 0.02, No Iterations 2\n"
                                "smoothSolver:  Solving for Uz, Initial residual = 0.2, Final residual = 0.02, No Iterations 2\n"
                                "GAMG:  Solving for p, Initial residual = 0.3, Final residual = 0.01, No Iterations 3\n"
                                "GAMG:  Solving for p, Initial residual = 0.01, Final residual = 0.001, No Iterations 1\n");
    CHECK(p.iterations == 2 && p.velocity == 0.7 && p.pressure == 0.3 && !p.converged);
    gf::openfoam::followFlow(p, "\nSIMPLE solution converged in 126 iterations\n\nEnd\n");
    CHECK(p.converged && p.convergedAt == 126);
}

bool openFoamHere()
{
    // GF_OPENFOAM_HERE: installed where its installer puts it, to be found.
    if (qEnvironmentVariableIsSet("GF_SIMPLEFOAM") || qEnvironmentVariableIsSet("GF_OPENFOAM_HERE"))
        return true;
    bool here = !QStandardPaths::findExecutable("foamRun").isEmpty() || qEnvironmentVariableIsSet("GF_FOAMRUN");
    for (const QString &d : QDir("/opt").entryList({"openfoam*"}, QDir::Dirs))
        here = here || QFileInfo("/opt/" + d + "/etc/bashrc").isFile();
    return here;
}

// The mesh solved, with its fields, from a run's results file; null if it
// has none.
vtkSmartPointer<vtkUnstructuredGrid> solvedModel(const QString &runDir)
{
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName((runDir + "results/results.vtkhdf").toUtf8().constData());
    reader->Update();
    auto *pdc = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
    vtkDataAssembly *a = pdc ? pdc->GetDataAssembly() : nullptr;
    const int node = a ? a->GetFirstNodeByPath((QString("/") + a->GetRootNodeName() + "/Model").toUtf8().constData()) : -1;
    const std::vector<unsigned int> model = node < 0 ? std::vector<unsigned int>{} : a->GetDataSetIndices(node, false);
    return model.size() == 1 ? vtkUnstructuredGrid::SafeDownCast(pdc->GetPartition(model[0], 0)) : nullptr;
}

// The bent tube example (examples/pipe-bend): the part given hollow, its
// water found inside it. Re 199 round a bend of d / D = 0.0625, De 49.75:
// White's correlation (1929) makes the friction 1.2443 times a straight
// pipe's, 8 rho nu U / R^2 = 6.4191e-9 MPa per mm. Fitted over 100 to 170
// degrees of the bend, along its middle's 80 mm radius.
int solveTheBentTube(const QString &gfStudy, const QString &examples, const QString &out)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *f : {"study.json", "tube.step", "Water.FCMat"})
        CHECK(QFile::copy(examples + "/pipe-bend/" + f, out + "/" + f));
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    run.waitForFinished(1200000);
    std::printf("%s", run.readAll().constData());
    CHECK(run.exitCode() == 0);

    const QString runDir = out + "/steps/solve/runs/1/";
    QFile reportFile(runDir + "results/results.json");
    CHECK(reportFile.open(QIODevice::ReadOnly));
    const QJsonObject flow = QJsonDocument::fromJson(reportFile.readAll()).object()["flow"].toObject();
    // The bore's area, a little under pi R^2 for its facets, times 20 mm/s.
    const double in = flow["inflow"].toDouble(), outflow = flow["outflow"].toDouble();
    CHECK(flow["converged"].toBool() && std::abs(in - outflow) <= 1e-6 * in && in > 0.99 * 1570.796 && in < 1570.796);

    const vtkSmartPointer<vtkUnstructuredGrid> g = solvedModel(runDir);
    vtkDataArray *p = g ? g->GetPointData()->GetArray("pressure") : nullptr;
    CHECK(p);
    if (!p)
        return 1;
    double ss = 0, sp = 0, sss = 0, ssp = 0;
    int n = 0;
    for (vtkIdType k = 0; k < g->GetNumberOfPoints(); ++k) {
        double x[3];
        g->GetPoint(k, x);
        const double angle = std::atan2(-x[2], x[0]) * 180 / 3.14159265358979323846;
        if (angle < 100 || angle > 170)
            continue;
        const double along = 80 * angle * 3.14159265358979323846 / 180, pk = p->GetComponent(k, 0);
        ss += along, sp += pk, sss += along * along, ssp += along * pk, ++n;
    }
    CHECK(n > 10000);
    const double ratio = -(n * ssp - ss * sp) / (n * sss - ss * ss) / (8 * 9.98e-10 * 1.005 * 20 / 25);
    std::printf("  (the bent tube: %d nodes; its friction %.4f times a straight pipe's, White's 1.2443 (%+.2f%%))\n", n, ratio,
                (ratio / 1.2443 - 1) * 100);
    CHECK(std::abs(ratio / 1.2443 - 1) < 0.02);
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

// The pipe flow example (examples/pipe-flow) run end to end by gf-study
// through the OpenFOAM toolkit, its results file read back and held to
// Hagen-Poiseuille where the flow is developed: water at 10 mm/s in a
// 10 mm bore, Re = 99.5, the entrance about 0.06 Re D = 60 mm long. Over
// z = 80 to 180 mm the pressure falls by 8 rho nu U / R^2 = 3.2096e-9
// MPa per mm; on the axis the speed is 2U = 20 mm/s. What came in goes
// out. 77 (skipped) where OpenFOAM is not installed.
int solveThePipeThroughTheToolkit(const QString &gfStudy, const QString &examples, const QString &out)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *f : {"study.json", "pipe.step", "Water.FCMat"})
        CHECK(QFile::copy(examples + "/pipe-flow/" + f, out + "/" + f));
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    run.waitForFinished(1200000);
    const QString said = QString::fromUtf8(run.readAll());
    std::printf("%s", qPrintable(said));
    CHECK(run.exitCode() == 0);
    CHECK(said.contains(QRegularExpression(
        QString("solve: run 1 made steps/solve/runs/1/results/results\\.vtkhdf \\(solved by OpenFOAM [0-9]+ \\(build [^)]+\\), %1\\)")
            // OpenCFD's versions are a year and a month, simpleFoam's.
            .arg(said.contains(QRegularExpression("OpenFOAM [0-9]{4} ")) ? "simpleFoam" : "incompressibleFluid"))));

    const QString runDir = out + "/steps/solve/runs/1/";
    QFile reportFile(runDir + "results/results.json");
    CHECK(reportFile.open(QIODevice::ReadOnly));
    const QJsonObject report = QJsonDocument::fromJson(reportFile.readAll()).object();
    const QJsonObject flow = report["flow"].toObject();
    CHECK(report["toolkit"] == "openfoam" && report["trust"] == "solved" && report["deck"] == "work/case/0/U"
          && report["units"] == "mm-N-s");
    CHECK(flow["converged"].toBool() && flow["pressure unit"] == "MPa" && flow["flow unit"] == "mm^3/s");
    // In as out; the inlet's area is the faceted circle's, a little under
    // pi R^2, so the flow a little under pi R^2 U = 785.40 mm^3/s.
    const double in = flow["inflow"].toDouble(), outflow = flow["outflow"].toDouble();
    CHECK(std::abs(in - outflow) <= 1e-6 * in && in > 0.99 * 785.398 && in < 785.398);
    CHECK(flow["pressure drop moved over the last tenth"].toDouble() < 1e-3);

    const vtkSmartPointer<vtkUnstructuredGrid> g = solvedModel(runDir);
    vtkDataArray *u = g ? g->GetPointData()->GetArray("velocity") : nullptr;
    vtkDataArray *p = g ? g->GetPointData()->GetArray("pressure") : nullptr;
    CHECK(u && p);
    if (!u || !p)
        return 1;
    // The pressure along the developed part: a line fitted to the nodes
    // near the axis (r < 1 mm), its slope; the speed on the axis there.
    double sz = 0, sp = 0, szz = 0, szp = 0, centre = 0;
    int n = 0, onAxis = 0;
    for (vtkIdType k = 0; k < g->GetNumberOfPoints(); ++k) {
        double x[3];
        g->GetPoint(k, x);
        const double r = std::hypot(x[0], x[1]);
        if (x[2] < 80 || x[2] > 180 || r > 1)
            continue;
        const double pk = p->GetComponent(k, 0);
        sz += x[2], sp += pk, szz += x[2] * x[2], szp += x[2] * pk, ++n;
        if (r < 0.35) {
            centre += u->GetComponent(k, 2);
            ++onAxis;
        }
    }
    const double slope = (n * szp - sz * sp) / (n * szz - sz * sz);
    centre /= std::max(onAxis, 1);
    const double want = 8 * 9.98e-10 * 1.005 * 10 / 25;  // MPa per mm
    std::printf("  (the pipe: %d nodes near the axis; the pressure falls %.5g MPa/mm, Hagen-Poiseuille %.5g (%+.2f%%); "
                "the centre speed %.4g mm/s over %d nodes (%+.2f%% of 2U))\n",
                n, -slope, want, (-slope / want - 1) * 100, centre, onAxis, (centre / 20 - 1) * 100);
    CHECK(n > 50 && onAxis > 5);
    CHECK(std::abs(-slope / want - 1) < 0.01);
    CHECK(std::abs(centre / 20 - 1) < 0.01);
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

// The turbulent pipe example (examples/pipe-turbulent), the same way: Re
// 1e5, k-omega SST, the wall law. Its pressure's fall over the last nine
// diameters (z = 500 to 590 mm), where the flow has all but settled, held
// to Prandtl's law for smooth pipes, 1 / sqrt(f) = 2 log10(Re sqrt(f)) -
// 0.8: f = 0.017994, so f rho U^2 / (2 D) = 9.069e-5 MPa per mm.
int solveTheTurbulentPipe(const QString &gfStudy, const QString &examples, const QString &out)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *f : {"study.json", "pipe.step", "Water.FCMat"})
        CHECK(QFile::copy(examples + "/pipe-turbulent/" + f, out + "/" + f));
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    run.waitForFinished(1200000);
    const QString said = QString::fromUtf8(run.readAll());
    std::printf("%s", qPrintable(said));
    CHECK(run.exitCode() == 0);
    CHECK(said.contains("right for the wall law"));

    const QString runDir = out + "/steps/solve/runs/1/";
    QFile reportFile(runDir + "results/results.json");
    CHECK(reportFile.open(QIODevice::ReadOnly));
    const QJsonObject flow = QJsonDocument::fromJson(reportFile.readAll()).object()["flow"].toObject();
    const double y = flow["y+"].toArray().at(0).toObject()["average"].toDouble();
    CHECK(flow["converged"].toBool() && flow["turbulence"] == "k-omega SST" && y > 30 && y < 40);
    CHECK(flow["pressure drop moved over the last tenth"].toDouble() < 1e-3);

    const vtkSmartPointer<vtkUnstructuredGrid> g = solvedModel(runDir);
    vtkDataArray *p = g ? g->GetPointData()->GetArray("pressure") : nullptr;
    CHECK(p);
    if (!p)
        return 1;
    double sz = 0, sp = 0, szz = 0, szp = 0;
    int n = 0;
    for (vtkIdType k = 0; k < g->GetNumberOfPoints(); ++k) {
        double x[3];
        g->GetPoint(k, x);
        if (x[2] < 500 || x[2] > 590)
            continue;
        const double pk = p->GetComponent(k, 0);
        sz += x[2], sp += pk, szz += x[2] * x[2], szp += x[2] * pk, ++n;
    }
    const double slope = (n * szp - sz * sp) / (n * szz - sz * sz);
    const double want = 0.017994 * 9.98e-10 * 10050 * 10050 / (2 * 10);  // MPa per mm
    std::printf("  (the turbulent pipe: %d nodes; the pressure falls %.5g MPa/mm, Prandtl's law %.5g (%+.2f%%))\n", n, -slope,
                want, (-slope / want - 1) * 100);
    CHECK(n > 500);
    CHECK(std::abs(-slope / want - 1) < 0.04);
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

// The sphere example (examples/sphere-flow) run the same way: water at
// 5.025 mm/s past a sphere of 20 mm, Re = U D / nu = 100. Its drag is held
// to Schiller and Naumann's correlation, Cd = 24 / Re (1 + 0.15 Re^0.687)
// = 1.0917; across the stream the force is nothing, by symmetry.
// With `layers`, 1 mm on the sphere and four wall layers from 0.1333 mm:
// the toolkit solves on the dual with its layers (mesh/Dual's
// dualWithLayers). At the example's 1.5 mm their Cd is 3.1 % high, its
// pressure part too large as without layers; 1.0 % at 1 mm (2026-12-23).
int solveTheSphereThroughTheToolkit(const QString &gfStudy, const QString &examples, const QString &out, bool layers,
                                    bool half = false)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *f : {"study.json", "ball.step", "Water.FCMat"})
        CHECK(QFile::copy(examples + "/sphere-flow/" + f, out + "/" + f));
    if (layers) {
        QFile file(out + "/study.json");
        CHECK(file.open(QIODevice::ReadOnly));
        QJsonObject study = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        QJsonArray steps = study["steps"].toArray();
        QJsonObject mesh = steps[1].toObject(), with = mesh["parameters"].toObject();
        with["refine"] = QJsonObject{{"Sphere", 1.0}};
        QJsonArray regions = with["regions"].toArray();
        QJsonObject wake = regions[0].toObject();
        wake["size"] = 2;
        regions[0] = wake;
        with["regions"] = regions;
        with["layers"] = QJsonObject{
            {"on", QJsonArray{"Sphere"}}, {"firstThickness", 0.133333}, {"count", 4}, {"growth", 1.3}};
        mesh["parameters"] = with;
        steps[1] = mesh;
        study["steps"] = steps;
        CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QJsonDocument(study).toJson());
        file.close();
    }
    if (half) {
        // The box from y = 0, through the ball's middle, that side one of
        // the example's planes of symmetry already.
        QFile file(out + "/study.json");
        CHECK(file.open(QIODevice::ReadOnly));
        QJsonObject study = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        QJsonArray steps = study["steps"].toArray();
        QJsonObject mesh = steps[1].toObject(), with = mesh["parameters"].toObject();
        QJsonArray around = with["around"].toArray();
        around[1] = 0;
        with["around"] = around;
        mesh["parameters"] = with;
        steps[1] = mesh;
        study["steps"] = steps;
        CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QJsonDocument(study).toJson());
        file.close();
    }
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    run.waitForFinished(1200000);
    const QString said = QString::fromUtf8(run.readAll());
    std::printf("%s", qPrintable(said));
    CHECK(run.exitCode() == 0);
    CHECK(said.contains("the force on Sphere: "));
    QFile reportFile(out + "/steps/solve/runs/1/results/results.json");
    CHECK(reportFile.open(QIODevice::ReadOnly));
    const QJsonObject flow = QJsonDocument::fromJson(reportFile.readAll()).object()["flow"].toObject();
    const QJsonArray forces = flow["forces"].toArray();
    CHECK(flow["converged"].toBool() && flow["force unit"] == "N" && forces.size() == 1);
    const QJsonObject onSphere = forces.at(0).toObject();
    CHECK(onSphere["on"] == "Sphere" && onSphere["moved over the last tenth"].toDouble() < 1e-3);
    const QJsonArray f = onSphere["force"].toArray(), p = onSphere["pressure"].toArray(),
                     v = onSphere["friction"].toArray();
    const double pi = 3.14159265358979323846, rho = 998, u = 5.025e-3, d = 0.02, re = 100;
    const double cd = (half ? 2 : 1) * f.at(0).toDouble() / (0.5 * rho * u * u * pi * d * d / 4);
    const double want = 24 / re * (1 + 0.15 * std::pow(re, 0.687));
    std::printf("  (the sphere: Cd %.4f, Schiller and Naumann %.4f (%+.2f%%); friction %.1f%% of it)\n", cd, want,
                (cd / want - 1) * 100, 100 * v.at(0).toDouble() / f.at(0).toDouble());
    CHECK(std::abs(cd / want - 1) < 0.02);
    CHECK(std::abs(p.at(0).toDouble() + v.at(0).toDouble() - f.at(0).toDouble()) < 1e-12);
    // (Half a ball is pressed towards its plane or drawn from it, in y.)
    CHECK((half || std::abs(f.at(1).toDouble()) < 0.01 * f.at(0).toDouble()) && std::abs(f.at(2).toDouble()) < 0.01 * f.at(0).toDouble());
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

// The same pipe driven by a pressure, its fluid a hundred times as thick
// (Re 1), so that the water's own speed costs next to nothing: 6.42e-5
// MPa is what Hagen and Poiseuille ask for 10 mm/s, 8 rho nu U L / R^2,
// where half rho (2U)^2, on the axis, is 2e-7. The faceted bore lets a little less through than the round.
//
// Or from rest, `overTime`: its flow rate at every step held to Szymanski's
// series (1932), 1 - 32 sum exp(-l^2 nu t / R^2) / l^4 of the steady one, l
// the zeros of J0; R^2 / nu is 0.249 s. The first steps, under 0.004 s, are
// not held to it: one step of a flow set off at once is no fair time.
int driveThePipeByPressure(const QString &gfStudy, const QString &examples, const QString &out, bool overTime)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *f : {"study.json", "pipe.step", "Water.FCMat"})
        CHECK(QFile::copy(examples + "/pipe-flow/" + f, out + "/" + f));
    QFile file(out + "/study.json");
    CHECK(file.open(QIODevice::ReadOnly));
    QJsonObject study = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    QJsonObject setup = study["setup"].toObject(), step = setup["steps"].toArray()[0].toObject();
    const double nu = 100.5, drop = 8 * 9.98e-10 * nu * 10 * 200 / 25;
    step["inlets"] = QJsonArray() << QJsonObject{{"group", "Inlet"}, {"total pressure", drop}};
    if (overTime) {
        step["over time"] = QJsonObject{{"duration", 0.1}, {"time step", 0.0005}, {"keep every", 0.02}};
        QJsonArray steps = study["steps"].toArray();
        for (qsizetype k = 0; k < steps.size(); ++k) {
            QJsonObject s = steps[k].toObject(), p = s["parameters"].toObject();
            if (s["kind"] != "solve")
                continue;
            p["kind"] = "fluid.incompressible.transient";
            s["parameters"] = p;
            steps[k] = s;
        }
        study["steps"] = steps;
    }
    setup["steps"] = QJsonArray() << step;
    setup["materials"] = QJsonObject{{"Water", QJsonObject{{"values", QJsonObject{{"Density", 9.98e-10}, {"KinematicViscosity", nu}}}}}};
    study["setup"] = setup;
    CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(QJsonDocument(study).toJson());
    file.close();
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    run.waitForFinished(1200000);
    std::printf("%s", run.readAll().constData());
    CHECK(run.exitCode() == 0);
    QFile report(out + "/steps/solve/runs/1/results/results.json");
    CHECK(report.open(QIODevice::ReadOnly));
    const QJsonObject whole = QJsonDocument::fromJson(report.readAll()).object();
    const QJsonObject flow = whole["flow"].toObject();
    const double in = flow["inflow"].toDouble(), want = 785.398;
    if (overTime) {
        auto series = [&](double t) {
            double sum = 0;
            for (const double l : {2.404825557695773, 5.520078110286311, 8.653727912911012, 11.79153443901428, 14.93091770848779,
                                   18.07106396791092, 21.21163662987926, 24.35247153074930, 27.49347913204025, 30.63460646843198})
                sum += std::exp(-l * l * nu * t / 25) / (l * l * l * l);
            return want * (1 - 32 * sum);
        };
        QFile table(out + "/steps/solve/runs/1/results/over-time.csv");
        CHECK(table.open(QIODevice::ReadOnly));
        const QStringList lines = QString::fromUtf8(table.readAll()).split('\n', Qt::SkipEmptyParts);
        CHECK(lines.size() > 201 && lines.size() < 220 && lines[0].startsWith("time s,pressure drop MPa,flow in mm^3/s,flow out mm^3/s,force on Wall"));
        double worst = 0, atTime = 0;
        for (qsizetype k = 1; k < lines.size(); ++k) {
            const QStringList cells = lines[k].split(',');
            CHECK(cells.size() == 7);
            const double t = cells.value(0).toDouble(), off = cells.value(3).toDouble() / series(t) - 1;
            if (t > 0.0039 && std::abs(off) > std::abs(worst))
                worst = off, atTime = t;
            if ((k & (k - 1)) == 0 || k == lines.size() - 1)
                std::printf("  (%g s: %.5g mm^3/s, the series %.5g: %+.2f%%)\n", t, cells.value(3).toDouble(), series(t), 100 * off);
        }
        std::printf("  (from 0.004 s on, at most %+.2f%% from the series, at %g s)\n", 100 * worst, atTime);
        CHECK(std::abs(worst) < 0.012);  // 0.8 % by foamRun, 1.1 % by pimpleFoam
        CHECK(whole["time points"].toArray().size() == 5 && std::abs(whole["time points"].toArray()[0].toDouble() - 0.02) < 1e-9
              && std::abs(whole["time points"].toArray()[4].toDouble() - 0.1) < 1e-9);
        CHECK(flow["over time"]["steps"].toInt() == lines.size() - 1 && flow["over time"]["steps not settled"].toInt() == 0 && flow["over time"]["in and out apart at most"].toDouble() < 1e-3);
        CHECK(!flow.contains("converged") && flow["driven by pressure"].toBool());
        QString error;
        CHECK(!gf::core::flowValues(whole, &error).empty() && error.isEmpty());
        std::printf("%d failure(s)\n", failures);
        return failures == 0 ? 0 : 1;
    }
    std::printf("  (%.6g mm^3/s; Hagen and Poiseuille's %.6g: %+.2f%%)\n", in, want, 100 * (in / want - 1));
    CHECK(flow["converged"].toBool() && flow["driven by pressure"].toBool());
    CHECK(in < want && in > 0.98 * want);
    CHECK(std::abs(flow["outflow"].toDouble() / in - 1) < 1e-4);
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

// The pipe with its water coming in fully developed: nothing left to develop,
// its pressure falls over the whole length as Hagen and Poiseuille have it,
// 6.4191e-7 MPa, where a uniform inlet costs 11 % more.
int solveThePipeDevelopedFromItsInlet(const QString &gfStudy, const QString &examples, const QString &out)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *f : {"study.json", "pipe.step", "Water.FCMat"})
        CHECK(QFile::copy(examples + "/pipe-flow/" + f, out + "/" + f));
    QString error;
    CHECK(gf::core::replaceItem(out, "inlet:0:0", QJsonObject{{"group", "Inlet"}, {"speed", 10}, {"profile", "fully developed"}}, &error)
          == "inlet:0:0");
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    run.waitForFinished(1200000);
    std::printf("%s", run.readAll().constData());
    CHECK(run.exitCode() == 0);
    QFile report(out + "/steps/solve/runs/1/results/results.json");
    CHECK(report.open(QIODevice::ReadOnly));
    const QJsonObject flow = QJsonDocument::fromJson(report.readAll()).object()["flow"].toObject();
    const double drop = flow["pressure drop"].toDouble(), want = 8 * 9.98e-10 * 1.005 * 10 * 200 / 25;
    std::printf("  (the drop %.5g MPa, Hagen and Poiseuille's %.5g: %+.2f%%; %.6g mm^3/s in)\n", drop, want, 100 * (drop / want - 1),
                flow["inflow"].toDouble());
    CHECK(flow["converged"].toBool() && std::abs(drop / want - 1) < 0.01);
    CHECK(flow["inflow"].toDouble() > 0.99 * 785.398 && flow["inflow"].toDouble() < 785.4);
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

// The shedding cylinder (examples/cylinder-shedding), to 6 s for the example's
// 8: benchmark 2D-2 of Schaefer and Turek, whose bounds are 3.22 to 3.24 for
// the largest drag coefficient, 0.99 to 1.01 for the lift's, 0.295 to 0.305 for
// the Strouhal number. Held to what so coarse a mesh is off by.
int solveTheSheddingCylinder(const QString &gfStudy, const QString &examples, const QString &out)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    CHECK(QFile::copy(examples + "/cylinder-shedding/channel.step", out + "/channel.step"));
    QFile from(examples + "/cylinder-shedding/study.json"), to(out + "/study.json");
    CHECK(from.open(QIODevice::ReadOnly) && to.open(QIODevice::WriteOnly));
    QByteArray text = from.readAll();
    CHECK(text.count("\"duration\": 8,") == 1);
    to.write(text.replace("\"duration\": 8,", "\"duration\": 6,"));
    to.close();
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    run.waitForFinished(1800000);
    const QByteArray said = run.readAll();
    std::printf("%s", said.right(2500).constData());
    CHECK(run.exitCode() == 0 && said.contains("force on Cylinder y repeats 2."));
    QFile report(out + "/steps/solve/runs/1/results/results.json");
    CHECK(report.open(QIODevice::ReadOnly));
    const QJsonObject overTime = QJsonDocument::fromJson(report.readAll()).object()["flow"].toObject()["over time"].toObject();
    CHECK(overTime["steps not settled"].toInt() == 0);
    double drag = 0, lift = 0, strouhal = 0;
    for (const QJsonValue &r : overTime["repeats"].toArray()) {
        CHECK(r["periods"].toInt() >= 3 && r["quantity"] != "force on Cylinder z");
        if (r["quantity"] == "force on Cylinder x")
            drag = r["most"].toDouble() / 0.0005;
        if (r["quantity"] == "force on Cylinder y")
            lift = r["most"].toDouble() / 0.0005, strouhal = r["frequency"].toDouble() * 0.1;
    }
    std::printf("  (drag %.4g, lift %.4g, Strouhal %.4g)\n", drag, lift, strouhal);
    CHECK(std::abs(drag / 3.23 - 1) < 0.02 && std::abs(lift - 1) < 0.1 && std::abs(strouhal / 0.3 - 1) < 0.04);
    // The mesh stored once, and none of its own tables: 1.4 GB with them.
    CHECK(QFileInfo(out + "/steps/solve/runs/1/results/results.vtkhdf").size() < 300e6);
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

// The square cylinder in a turbulent stream (examples/square-cylinder), to
// Lyn and Rodi's measurements at Re 21400 (ERCOFTAC case 43): a mean drag
// coefficient of 2.1, a Strouhal number of 0.132 +/- 0.004. Coarse, and flat
// where the real wake is not: the drag within 12 %, the Strouhal within 6 %.
int solveTheSquareCylinder(const QString &gfStudy, const QString &examples, const QString &out)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *f : {"study.json", "channel.step"})
        CHECK(QFile::copy(examples + "/square-cylinder/" + f, out + "/" + f));
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    run.waitForFinished(1800000);
    std::printf("%s", run.readAll().right(3000).constData());
    CHECK(run.exitCode() == 0);
    QFile report(out + "/steps/solve/runs/1/results/results.json");
    CHECK(report.open(QIODevice::ReadOnly));
    const QJsonObject flow = QJsonDocument::fromJson(report.readAll()).object()["flow"].toObject(), overTime = flow["over time"].toObject();
    CHECK(flow["turbulence"] == "k-omega SST" && flow["y+"].toArray().size() == 4 && overTime["steps not settled"].toInt() == 0);
    const double unit = 0.5 * 1000 * 0.535 * 0.535 * 0.04 * 0.01;  // N
    double drag = 0, strouhal = 0;
    // The drag's troughs are not alike: its mean is over the lift's periods.
    for (const char *list : {"repeats", "averages"})
        for (const QJsonValue &r : overTime[list].toArray()) {
            if (r["quantity"] == "force on Cylinder x")
                drag = r["mean"].toDouble() / unit;
            if (r["quantity"] == "force on Cylinder y" && r["frequency"].isDouble())
                strouhal = r["frequency"].toDouble() * 0.04 / 0.535;
        }
    std::printf("  (mean drag %.4g, measured 2.1; Strouhal %.4g, measured 0.132)\n", drag, strouhal);
    CHECK(std::abs(drag / 2.1 - 1) < 0.12 && std::abs(strouhal / 0.132 - 1) < 0.06);
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

// J0 and J1 of a complex number, by their series: good to a dozen digits for
// the |z| < 6 here.
std::array<std::complex<double>, 2> besselJ(std::complex<double> z)
{
    std::complex<double> j0 = 0, j1 = 0, a = 1, b = z / 2.0;
    for (int n = 0; n < 40; ++n) {
        j0 += a, j1 += b;
        const std::complex<double> q = -z * z / 4.0;
        a *= q / double((n + 1) * (n + 1)), b *= q / double((n + 1) * (n + 2));
    }
    return {j0, j1};
}

// An inlet that varies over time. The pipe under a pressure that pulses, 1 +
// 0.5 sin(2 pi t / 0.1 s) of its mean, from rest: past 0.3 s, when the start
// is over (e^-7), the flow is Womersley's (1955), at a Womersley number of 4,
// where it lags the pressure and swings by less than half. Then a fully
// developed inlet whose speed goes up, down and up again: what comes in is
// what the table says, at every step.
// And one from a steady flow: the pressure halved at once, the flow falls from
// its steady value to half of it as Szymanski's series has a start from rest,
// turned over.
// The turbulent pipe from its steady flow at 10.05 m/s, the speed raised by
// half within 10 ms and held: it has to stand still until then, and to come
// to the steady flow at the higher speed, whose pressure drop on this mesh is
// 0.11082 MPa (solved steady, 2026-12-24). Prandtl's law there (1 / sqrt(f) =
// 2 log10(Re sqrt(f)) - 0.8 at Re 150000: f 0.016559) is 5.9 % over it on this
// mesh, steady or not. y+ goes from 34 to about 50, inside the wall law's
// range throughout.
int speedUpTheTurbulentPipe(const QString &gfStudy, const QString &examples, const QString &out)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *f : {"pipe.step", "Water.FCMat"})
        CHECK(QFile::copy(examples + "/pipe-turbulent/" + f, out + "/" + f));
    QFile from(examples + "/pipe-turbulent/study.json"), to(out + "/study.json");
    CHECK(from.open(QIODevice::ReadOnly) && to.open(QIODevice::WriteOnly));
    QJsonObject study = QJsonDocument::fromJson(from.readAll().replace("fluid.incompressible.steady", "fluid.incompressible.transient")).object();
    QJsonObject setup = study["setup"].toObject(), step = setup["steps"].toArray()[0].toObject();
    step["inlets"] = QJsonArray{QJsonObject{{"group", "Inlet"}, {"speed", 10050},
        {"over time", QJsonArray{QJsonArray{0, 1}, QJsonArray{0.005, 1}, QJsonArray{0.015, 1.5}}}}};
    step["over time"] = QJsonObject{{"duration", 0.06}, {"time step", 0.001}, {"keep every", 0.03}, {"starts from", "steady flow"}};
    setup["steps"] = QJsonArray{step};
    study["setup"] = setup;
    to.write(QJsonDocument(study).toJson());
    to.close();
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    run.waitForFinished(1200000);
    const QString said = QString::fromUtf8(run.readAll());
    std::printf("%s", qPrintable(said.right(2500)));
    CHECK(run.exitCode() == 0 && said.contains("right for the wall law"));

    const QString runDir = out + "/steps/solve/runs/1/";
    QFile table(runDir + "results/over-time.csv");
    CHECK(table.open(QIODevice::ReadOnly));
    double least = INFINITY, most = -INFINITY, last = 0;
    for (const QString &line : QString::fromUtf8(table.readAll()).split('\n', Qt::SkipEmptyParts).mid(1))
        if (last = line.section(',', 1, 1).toDouble(); line.section(',', 0, 0).toDouble() < 0.0049) {
            least = std::min(least, line.section(',', 1, 1).toDouble());
            most = std::max(most, line.section(',', 1, 1).toDouble());
        }
    std::printf("  (before the speed is raised the pressure drop stays between %.6g and %.6g MPa)\n", least, most);
    CHECK(most / least - 1 < 0.004);  // 0.3 % in the first step, 0.05 % after it
    std::printf("  (at the end %.6g MPa, the steady flow's 0.11082)\n", last);
    CHECK(std::abs(last / 0.11082 - 1) < 0.01);
    const vtkSmartPointer<vtkUnstructuredGrid> g = solvedModel(runDir);
    vtkDataArray *p = g ? g->GetPointData()->GetArray("pressure") : nullptr;
    CHECK(p);
    if (!p)
        return 1;
    double sz = 0, sp = 0, szz = 0, szp = 0;
    int n = 0;
    for (vtkIdType k = 0; k < g->GetNumberOfPoints(); ++k) {
        double x[3];
        g->GetPoint(k, x);
        if (x[2] < 500 || x[2] > 590)
            continue;
        const double pk = p->GetComponent(k, 0);
        sz += x[2], sp += pk, szz += x[2] * x[2], szp += x[2] * pk, ++n;
    }
    double f = 0.02;
    for (int k = 0; k < 50; ++k)
        f = std::pow(2 * std::log10(150000 * std::sqrt(f)) - 0.8, -2);
    const double slope = -(n * szp - sz * sp) / (n * szz - sz * sz), want = f * 9.98e-10 * 15075 * 15075 / (2 * 10);
    std::printf("  (at the end: %d nodes; the pressure falls %.5g MPa/mm, Prandtl's law %.5g (%+.2f%%))\n", n, slope, want, (slope / want - 1) * 100);
    CHECK(n > 500 && std::abs(slope / want - 1) < 0.08);
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

int pulseThePipe(const QString &gfStudy, const QString &examples, const QString &out)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    const double pi = std::acos(-1.0), nu = 100.5, rho = 9.98e-10, drop = 8 * rho * nu * 10 * 200 / 25, period = 0.1;
    // Each run's table: the time and what came in.
    auto solve = [&](const QString &name, const QJsonObject &inlet, const QJsonObject &overTime) {
        const QString dir = out + "/" + name;
        QDir(dir).removeRecursively();
        QDir().mkpath(dir);
        CHECK(QFile::copy(examples + "/pipe-flow/pipe.step", dir + "/pipe.step"));
        QFile from(examples + "/pipe-flow/study.json"), to(dir + "/study.json");
        CHECK(from.open(QIODevice::ReadOnly) && to.open(QIODevice::WriteOnly));
        // Coarser than the example, for the suite's sake: on its 0.7 mm in
        // steps of 1 ms the pulse was 0.27 % of the mean off at most
        // (2026-12-24, in six minutes).
        QJsonObject study = QJsonDocument::fromJson(from.readAll()
                                                        .replace("fluid.incompressible.steady", "fluid.incompressible.transient")
                                                        .replace("\"maxSize\": 0.7", "\"maxSize\": 1"))
                                .object();
        QJsonObject setup = study["setup"].toObject(), step = setup["steps"].toArray()[0].toObject();
        step["inlets"] = QJsonArray() << inlet;
        step["over time"] = overTime;
        setup["steps"] = QJsonArray() << step;
        setup["materials"] = QJsonObject{{"Water", QJsonObject{{"values", QJsonObject{{"Density", rho}, {"KinematicViscosity", nu}}}}}};
        study["setup"] = setup;
        to.write(QJsonDocument(study).toJson());
        to.close();
        QProcess run;
        run.setProcessChannelMode(QProcess::MergedChannels);
        run.start(gfStudy, {"run", dir});
        run.waitForFinished(1200000);
        std::printf("%s", run.readAll().right(1200).constData());
        CHECK(run.exitCode() == 0);
        QFile table(dir + "/steps/solve/runs/1/results/over-time.csv");
        CHECK(table.open(QIODevice::ReadOnly));
        std::vector<std::array<double, 2>> rows;
        for (const QString &line : QString::fromUtf8(table.readAll()).split('\n', Qt::SkipEmptyParts).mid(1))
            rows.push_back({line.section(',', 0, 0).toDouble(), line.section(',', 2, 2).toDouble()});
        return rows;
    };

    QJsonArray pulse;
    for (int k = 0; k <= 50; ++k)
        pulse << QJsonArray{period * k / 50, k == 50 ? 1.0 : 1 + 0.5 * std::sin(2 * pi * k / 50)};
    const auto flow = solve("pulse", {{"group", "Inlet"}, {"total pressure", drop}, {"over time", pulse}, {"repeats", true}},
                            {{"duration", 0.4}, {"time step", 0.002}, {"keep every", 0.1}});
    const std::complex<double> i(0, 1);
    const double w = 2 * pi / period, mean = 785.398, gradient = drop / 200;
    const std::complex<double> z = std::pow(i, 1.5) * 5.0 * std::sqrt(w / nu);
    const auto [j0, j1] = besselJ(z);
    const std::complex<double> swing = pi * 25 * 0.5 * gradient / (i * w * rho) * (1.0 - 2.0 * j1 / (z * j0));
    double worst = 0;
    int late = 0;
    for (const auto &[t, q] : flow) {
        if (t < 0.3)
            continue;
        const double exact = mean + (swing * std::exp(i * w * t)).imag();
        worst = std::max(worst, std::abs(q - exact)), ++late;
        if (late % 5 == 1)
            std::printf("  (%g s: %.5g mm^3/s, Womersley's %.5g)\n", t, q, exact);
    }
    std::printf("  (a swing of %.4g mm^3/s, %.3g degrees behind the pressure, where a slow one's is %.4g; off by %.2g at most)\n",
                std::abs(swing), -std::arg(swing) * 180 / pi, mean / 2, worst);
    CHECK(late >= 50 && std::abs(swing) < 0.45 * mean && worst < 0.02 * mean);  // 1.5 % by either OpenFOAM

    const auto halved = solve("halved", {{"group", "Inlet"}, {"total pressure", drop}, {"over time", QJsonArray{QJsonArray{0, 1}, QJsonArray{1e-7, 0.5}}}},
                              {{"duration", 0.1}, {"time step", 0.001}, {"keep every", 0.05}, {"starts from", "steady flow"}});
    double furthest = 0;
    for (const auto &[t, q] : halved) {
        double sum = 0;
        for (const double l : {2.404825557695773, 5.520078110286311, 8.653727912911012, 11.79153443901428, 14.93091770848779,
                               18.07106396791092, 21.21163662987926, 24.35247153074930, 27.49347913204025, 30.63460646843198})
            sum += std::exp(-l * l * nu * t / 25) / (l * l * l * l);
        const double exact = mean * (0.5 + 16 * sum);
        furthest = std::max(furthest, std::abs(q - exact));
    }
    std::printf("  (from the steady flow, the pressure halved: %.5g mm^3/s at first and %.5g at last, off the series by %.2g at most)\n",
                halved.empty() ? 0 : halved.front()[1], halved.empty() ? 0 : halved.back()[1], furthest);
    CHECK(halved.size() > 100 && halved.front()[1] > 0.95 * mean && furthest < 0.02 * mean);
    QFile report(out + "/halved/steps/solve/runs/1/results/results.json");
    CHECK(report.open(QIODevice::ReadOnly)
          && QJsonDocument::fromJson(report.readAll()).object().value("flow")["over time"]["started from"].toString().startsWith("the steady flow of its first moment (converged in "));

    const auto shaped = solve("shaped", {{"group", "Inlet"}, {"speed", 10}, {"profile", "fully developed"},
                                         {"over time", QJsonArray{QJsonArray{0, 0}, QJsonArray{0.02, 1}, QJsonArray{0.05, 0.4}, QJsonArray{0.06, 0.8}}}},
                              {{"duration", 0.08}, {"time step", 0.002}, {"keep every", 0.04}});
    const double whole = shaped.empty() ? 0 : shaped.back()[1] / 0.8;
    CHECK(std::abs(whole / mean - 1) < 0.01);
    for (const auto &[t, q] : shaped) {
        const double share = t < 0.02 ? t / 0.02 : t < 0.05 ? 1 - 0.6 * (t - 0.02) / 0.03 : t < 0.06 ? 0.4 + 0.4 * (t - 0.05) / 0.01 : 0.8;
        CHECK(std::abs(q - share * whole) < 1e-4 * whole);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

// How far the pipe's pressure drop can be trusted against the mesh:
// gf-study converge on the study, at 2, 1.43 and 1.02 mm.
int convergeThePipe(const QString &gfStudy, const QString &examples, const QString &out)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out + "/pipe");
    for (const char *f : {"study.json", "pipe.step", "Water.FCMat"})
        CHECK(QFile::copy(examples + "/pipe-flow/" + f, out + "/pipe/" + f));
    QFile file(out + "/pipe/study.json");
    CHECK(file.open(QIODevice::ReadOnly));
    QByteArray study = file.readAll();
    file.close();
    CHECK(study.contains("\"maxSize\": 0.7"));
    study.replace("\"maxSize\": 0.7", "\"maxSize\": 2");
    CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(study);
    file.close();
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"converge", out + "/pipe", "--ratio", "1.4", "-o", out + "/check"});
    run.waitForFinished(1200000);
    const QString said = QString::fromUtf8(run.readAll());
    std::printf("%s", qPrintable(said));
    CHECK(run.exitCode() == 0);
    CHECK(said.contains(QRegularExpression("  pressure drop: [0-9.e-]+ MPa on the finest mesh; ")));
    CHECK(said.contains(QRegularExpression("  force on Wall: [0-9.e-]+ N on the finest mesh; ")));
    QFile report(out + "/check/convergence.json");
    CHECK(report.open(QIODevice::ReadOnly));
    const QJsonObject json = QJsonDocument::fromJson(report.readAll()).object();
    const QJsonArray meshes = json["meshes"].toArray();
    CHECK(meshes.size() == 3 && json["verdicts"].toObject().contains("pressure drop"));
    CHECK(meshes.size() == 3 && meshes[2].toObject()["elements"].toDouble() > 3 * meshes[0].toObject()["elements"].toDouble());
    // The study itself is left as it was.
    CHECK(!QFileInfo::exists(out + "/pipe/steps"));
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

// Three speeds of the pipe flow example, each begun from its nearest solved
// case and then from still fluid: the same answers, in fewer iterations.
int sweepThePipeBothWays(const QString &gfStudy, const QString &examples, const QString &out)
{
    if (!openFoamHere()) {
        std::printf("no OpenFOAM here: skipped\n");
        return 77;
    }
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    struct Case {
        double drop = 0;
        int iterations = 0;
        QString from;
    };
    std::map<QString, std::vector<Case>> got;
    for (const QString &start : {QString("nearest"), QString("still")}) {
        QFile plan(out + "/" + start + ".json");
        CHECK(plan.open(QIODevice::WriteOnly));
        plan.write(QJsonDocument(QJsonObject{{"format", "gridforge-parameter-study"},
                                             {"version", "1.0"},
                                             {"study", QDir(examples).absoluteFilePath("pipe-flow")},
                                             {"start", start},
                                             {"parameters", QJsonArray{QJsonObject{{"name", "speed"}, {"item", "inlet:0:0"}, {"field", "speed"},
                                                                                   {"values", QJsonArray{9, 10, 11}}}}}})
                       .toJson());
        plan.close();
        for (int go = 0; go < 2; ++go) {  // the second leaves every case as it is
            QProcess run;
            run.setProcessChannelMode(QProcess::MergedChannels);
            run.start(gfStudy, {"sweep", plan.fileName(), "-o", out + "/" + start});
            run.waitForFinished(600000);
            std::printf("%s", run.readAll().constData());
            CHECK(run.exitCode() == 0);
        }
        for (int k = 1; k <= 3; ++k) {
            const QString runs = out + QString("/%1/cases/00%2/steps/solve/runs/").arg(start).arg(k);
            CHECK(!QFile::exists(runs + "2"));
            QFile report(runs + "1/results/results.json");
            CHECK(report.open(QIODevice::ReadOnly));
            const QJsonObject flow = QJsonDocument::fromJson(report.readAll()).object()["flow"].toObject();
            CHECK(flow["converged"].toBool());
            got[start].push_back({flow["pressure drop"].toDouble(), flow["iterations"].toInt(), flow["started from"].toString()});
        }
    }
    for (size_t k = 0; k < 3; ++k) {
        const Case &warm = got["nearest"][k], &cold = got["still"][k];
        std::printf("  (case %zu: %d iterations for %d; pressure drop apart %.2g; from \"%s\")\n", k + 1, warm.iterations, cold.iterations,
                    std::abs(warm.drop / cold.drop - 1), qPrintable(warm.from));
        CHECK(cold.from.isEmpty() && cold.drop > 0 && std::abs(warm.drop / cold.drop - 1) < 1e-5);
        CHECK(k == 1 ? warm.from.isEmpty() && warm.iterations == cold.iterations
                     : warm.from.startsWith("case 2, its speeds times ") && warm.iterations < 0.9 * cold.iterations);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

int main(int argc, char *argv[])
{
    if (argc == 5 && QString(argv[1]) == "--sweep-pipe")
        return sweepThePipeBothWays(argv[2], argv[3], argv[4]);
    if (argc == 5 && (QString(argv[1]) == "--drive-pipe" || QString(argv[1]) == "--pipe-from-rest"))
        return driveThePipeByPressure(argv[2], argv[3], argv[4], QString(argv[1]) == "--pipe-from-rest");
    if (argc == 5 && QString(argv[1]) == "--developed-pipe")
        return solveThePipeDevelopedFromItsInlet(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--shedding-cylinder")
        return solveTheSheddingCylinder(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--pulse-pipe")
        return pulseThePipe(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--converge-pipe")
        return convergeThePipe(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--solve-bent-tube")
        return solveTheBentTube(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--solve-turbulent-pipe")
        return solveTheTurbulentPipe(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--speed-up-turbulent-pipe")
        return speedUpTheTurbulentPipe(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--square-cylinder")
        return solveTheSquareCylinder(argv[2], argv[3], argv[4]);
    if (argc == 5 && QString(argv[1]) == "--solve-sphere")
        return solveTheSphereThroughTheToolkit(argv[2], argv[3], argv[4], false);
    if (argc == 5 && QString(argv[1]) == "--solve-sphere-layers")
        return solveTheSphereThroughTheToolkit(argv[2], argv[3], argv[4], true);
    if (argc == 5 && QString(argv[1]) == "--solve-half-sphere")
        return solveTheSphereThroughTheToolkit(argv[2], argv[3], argv[4], false, true);
    if (argc == 5 && QString(argv[1]) == "--solve")
        return solveThePipeThroughTheToolkit(argv[2], argv[3], argv[4]);
    for (const auto &[name, f] : cases()) {
        const int before = failures;
        f();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
