// FEBio behind the toolkit door (febio/Model, PlotFile, Results, the adapter gf-febio; docs/febio.md): a
// static study as its input, what it cannot do refused by name, its plot file read (fixtures/febio, written
// by FEBio with the job that made it), and blocks solved through gf-study to answers known by hand.
//
//   test_febio                                  the cases below
//   test_febio --solve GF_STUDY GEL FOLDER      solved (77: no FEBio); GEL: examples/swelling-gel

#include "core/Job.h"
#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/Toolkit.h"
#include "febio/Model.h"
#include "febio/PlotFile.h"
#include "febio/Results.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <vtkDataArray.h>
#include <vtkHDFReader.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

namespace {

using namespace gf::core;
using namespace gf::febio;

int failures = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> list;
    return list;
}
struct Register {
    Register(const char *name, std::function<void()> f) { cases().emplace_back(name, std::move(f)); }
};
#define CASE(name)                         \
    void name();                           \
    Register register_##name(#name, name); \
    void name()

const QString kJob = QString(GF_FIXTURES) + "/febio/gel";

QByteArray bytes(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// The fixture's job with its set-up changed by `change`.
Model made(const std::function<void(QJsonObject &)> &change, QString *error)
{
    SolveJob job = readSolveJob(kJob, error);
    QJsonObject o = job.setup;
    change(o);
    const Setup setup = readSetup(o, error);
    return error->isEmpty() ? febioModel(setup, job.mesh, error) : Model{};
}
void stepIs(QJsonObject &o, const char *key, const QJsonValue &value)
{
    QJsonArray steps = o["steps"].toArray();
    QJsonObject s = steps[0].toObject();
    s[key] = value;
    steps[0] = s;
    o["steps"] = steps;
}
void materialIs(QJsonObject &o, const char *key, const QJsonValue &value)
{
    QJsonObject all = o["materials"].toObject(), m = all["Gel"].toObject();
    m[key] = value;
    all["Gel"] = m;
    o["materials"] = all;
}

CASE(a_gel_swells_first_and_is_loaded_then)
{
    QString error;
    const Model m = made([](QJsonObject &) {}, &error);
    CHECK(m.ok() && error.isEmpty());
    CHECK(m.swollen == 1 && m.ends == std::vector<double>{2});
    CHECK(m.text.contains("type=\"Donnan equilibrium\"") && m.text.contains("<cF0 lc=\"1\">200</cF0>"));
    CHECK(m.text.contains("<pt>1,0</pt><pt>2,1</pt>"));  // the pressure's own curve
    CHECK(m.text.contains("<R>8.3144626179999"));        // in N and mm, e-06
    const Model dry = made([](QJsonObject &o) { materialIs(o, "swelling", QJsonValue::Undefined); }, &error);
    CHECK(dry.ok() && dry.swollen == 0 && dry.ends == std::vector<double>{1} && !dry.text.contains("Donnan") && !dry.text.contains("Globals"));
    CHECK(made([](QJsonObject &o) { materialIs(o, "law", "neo-Hookean"); }, &error).text.contains("type=\"neo-Hookean\""));
}

CASE(what_febio_is_not_given_yet_is_refused_by_name)
{
    QString error;
    const std::vector<std::pair<const char *, std::function<void(QJsonObject &)>>> wrong{
        {"buckle", [](QJsonObject &o) { stepIs(o, "kind", "buckle"); }},
        {"by hand", [](QJsonObject &o) { stepIs(o, "raw", QJsonArray{"*NODE PRINT"}); }},
        {"elastic support", [](QJsonObject &o) { o["supports"] = QJsonArray{QJsonObject{{"group", "X0"}, {"elastic", QJsonObject{{"stiffness", 10}}}}}; }},
        {"foam", [](QJsonObject &o) {
             materialIs(o, "swelling", QJsonValue::Undefined);
             materialIs(o, "hyperfoam", QJsonArray{QJsonObject{{"mu", 1}, {"alpha", 2}, {"nu", 0.1}}});
         }},
        {"shrinks", [](QJsonObject &o) {
             materialIs(o, "swelling", QJsonValue::Undefined);
             materialIs(o, "shrinkage", QJsonObject{{"X", 0.01}});
         }},
        {"spin", [](QJsonObject &o) {
             stepIs(o, "loads", QJsonArray{QJsonObject{{"spin", QJsonObject{{"rpm", 100}, {"axis", QJsonObject{{"z", 1}}}, {"at", QJsonObject{{"x", 0}, {"y", 0}, {"z", 0}}}}}}});
         }},
        {"free before", [](QJsonObject &o) {
             QJsonArray steps = o["steps"].toArray();
             steps.append(QJsonObject{{"name", "Two"}, {"kind", "static"}, {"loads", QJsonArray{QJsonObject{{"group", "End"}, {"displacement", QJsonObject{{"y", 1}}}}}}});
             o["steps"] = steps;
         }},
    };
    for (const auto &[what, change] : wrong) {
        error.clear();
        const Model m = made(change, &error);
        if (m.ok() || !error.contains(what))
            std::printf("  for \"%s\": %s\n", what, qPrintable(error));
        CHECK(!m.ok() && error.contains(what));
    }
}

CASE(its_plot_file_is_read_back_onto_the_mesh)
{
    QString error;
    const SolveJob job = readSolveJob(kJob, &error);
    const Setup setup = readSetup(job.setup, &error);
    const Model model = febioModel(setup, job.mesh, &error);
    const QByteArray file = bytes(kJob + "/work/job.xplt");
    const std::vector<PlotState> states = readPlotFile(file, &error);
    CHECK(error.isEmpty() && states.size() > 2 && std::abs(states.back().time - 2) < 1e-6);
    const ResultsSeries results = febioResults(setup, job.mesh, model, states, &error);
    CHECK(error.isEmpty() && !results.points.empty());
    if (results.points.empty())
        return;
    vtkPointData *at = results.points.back().grid->GetPointData();
    double most = 0;
    for (vtkIdType p = 0; p < at->GetArray("DISP")->GetNumberOfTuples(); ++p) {
        most = std::max(most, at->GetArray("DISP")->GetComponent(p, 2));
        CHECK(std::abs(at->GetArray("STRESS")->GetComponent(p, 0) + 0.02) < 1e-7);  // as pressed
    }
    CHECK(std::abs(most - 3.1465787) < 1e-6);  // by hand, docs/febio.md
    CHECK(std::any_of(results.points.begin(), results.points.end(), [](const TimePoint &p) { return p.time == 1 && p.name.contains("swollen"); }));

    // Cut off in its last state, as a stopped run leaves it: the whole ones are kept.
    CHECK(readPlotFile(file.left(file.size() - 100), &error).size() == states.size() - 1);
    CHECK(readPlotFile("FEBio", &error).empty() && !error.isEmpty());
    // Another mesh's: refused, not read past its end.
    std::vector<PlotState> short_ = states;
    short_.back().values["nodal stress"][1].resize(6);
    error.clear();
    CHECK(febioResults(setup, job.mesh, model, short_, &error).points.empty() && error.contains("stress"));
}

// --- solved ------------------------------------------------------------------------------------------------

double root(const std::function<double(double)> &f, double a, double b)
{
    for (int k = 0; k < 200; ++k)
        (f(a) * f((a + b) / 2) <= 0 ? b : a) = (a + b) / 2;
    return a;
}

int solved(const QString &study, const QString &gel, const QString &folder)
{
    const auto named = namedProgram("febio4");
    if (!named || named->isEmpty()) {
        std::printf("no FEBio (GF_FEBIO4)\n");
        return 77;
    }
    const double E = 0.5, nu = 0.2, mu = E / 2 / (1 + nu), lam = E * nu / (1 + nu) / (1 - 2 * nu);
    const Swelling wet{200, 0.8, 300, kRoomTemperature};
    auto p = [&](double J) { return 1e-6 * wet.pressure(J); };
    struct Want {
        const char *name;
        std::function<void(QJsonObject &)> change;
        double x, y, z;  // the far corner's movement; the block is 10 x 20 x 30
        double stress;   // along x, everywhere
    };
    // Free: the solid's pull, alike all ways, is the water's push.
    const double free = root([&](double l) { return 3 * (lam + 2 * mu / 3) * (l * l - 1) / 2 / l - p(l * l * l); }, 1, 2) - 1;
    const double neo = root([&](double l) { return (mu * (l * l - 1) + 3 * lam * std::log(l)) / (l * l * l) - p(l * l * l); }, 1, 2) - 1;
    // Held along x and y: it can only rise.
    const double rises = root([&](double l) { return (lam + 2 * mu) * (l * l - 1) / 2 * l - p(l); }, 1, 2);
    // Pressed along x by 0.02: the sides free.
    auto side = [&](double lx) {
        return root([&](double t) { return (lam * ((lx * lx - 1) / 2 + t * t - 1) + mu * (t * t - 1)) / lx - p(lx * t * t); }, 0.9, 2);
    };
    const double lx = root([&](double l) { const double t = side(l); return (lam * ((l * l - 1) / 2 + t * t - 1) + mu * (l * l - 1)) * l / t / t - p(l * t * t) + 0.02; }, 0.8, 1.5);
    const double t = side(lx);
    const std::vector<Want> all{
        {"pressed", [](QJsonObject &) {}, 10 * (lx - 1), 20 * (t - 1), 30 * (t - 1), -0.02},
        {"free", [](QJsonObject &o) { stepIs(o, "loads", QJsonArray{}); }, 10 * free, 20 * free, 30 * free, 0},
        {"neo", [](QJsonObject &o) { stepIs(o, "loads", QJsonArray{}); materialIs(o, "law", "neo-Hookean"); }, 10 * neo, 20 * neo, 30 * neo, 0},
        {"sides-held", [](QJsonObject &o) {
             stepIs(o, "loads", QJsonArray{});
             QJsonObject groups = o["groups"].toObject();
             groups["Y1"] = QJsonObject{{"faces", QJsonArray{4}}};
             o["groups"] = groups;
             QJsonArray held = o["supports"].toArray();
             held << QJsonObject{{"group", "End"}, {"symmetry", true}} << QJsonObject{{"group", "Y1"}, {"symmetry", true}};
             o["supports"] = held;
         }, 0, 0, 30 * (rises - 1), lam * (rises * rises - 1) / 2 / rises - p(rises)},
        // No water: pulled to 11 mm, E = 0.5; Green's strain 0.105, and the sides' -0.2 of it.
        {"pulled", [](QJsonObject &o) {
             materialIs(o, "swelling", QJsonValue::Undefined);
             stepIs(o, "loads", QJsonArray{QJsonObject{{"group", "End"}, {"displacement", QJsonObject{{"x", 1}}}}});
         }, 1, 20 * (std::sqrt(1 - 0.042) - 1), 30 * (std::sqrt(1 - 0.042) - 1), 0.5 * 0.105 * 1.1 / (1 - 0.042)},
    };
    QDir(folder).removeRecursively();
    for (const Want &w : all) {
        const QDir to(folder + "/" + w.name);
        QDir().mkpath(to.path());
        QFile::copy(gel + "/gel.step", to.filePath("gel.step"));
        QJsonObject o = QJsonDocument::fromJson(bytes(gel + "/study.json")).object(), setup = o["setup"].toObject();
        w.change(setup);
        o["setup"] = setup;
        QFile out(to.filePath("study.json"));
        CHECK(out.open(QIODevice::WriteOnly) && out.write(QJsonDocument(o).toJson()) > 0);
        out.close();
        QProcess run;
        run.setProcessChannelMode(QProcess::MergedChannels);
        run.start(study, {"run", to.path()});
        if (!run.waitForFinished(120000) || run.exitCode() != 0) {
            std::printf("%s\n", run.readAll().constData());
            CHECK(!"gf-study run");
            continue;
        }
        vtkNew<vtkHDFReader> reader;
        reader->SetFileName(to.filePath("steps/solve/runs/1/results/results.vtkhdf").toLocal8Bit().constData());
        reader->UpdateInformation();
        reader->SetStep(reader->GetNumberOfSteps() - 1);
        reader->Update();
        vtkUnstructuredGrid *grid = modelBlock(vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0)));
        CHECK(grid);
        if (!grid)
            continue;
        const double want[3] = {w.x, w.y, w.z};
        double off = 0, stress = 0, pushed = 0;
        for (vtkIdType k = 0; k < grid->GetNumberOfPoints(); ++k) {
            const double *x = grid->GetPoint(k);
            const double size[3] = {10, 20, 30};
            for (int d = 0; d < 3; ++d)  // straight through the block
                off = std::max(off, std::abs(grid->GetPointData()->GetArray("DISP")->GetComponent(k, d) - want[d] * x[d] / size[d]));
            stress = std::max(stress, std::abs(grid->GetPointData()->GetArray("STRESS")->GetComponent(k, 0) - w.stress));
            if (x[0] < 1e-9)
                pushed += grid->GetPointData()->GetArray("FORC")->GetComponent(k, 0);
        }
        const double area = (20 + w.y) * (30 + w.z);
        std::printf("%-10s by hand %.7f %.7f %.7f mm, %.7f MPa; furthest off %.1e mm, %.1e MPa; held by %.5f N, by hand %.5f\n", w.name, w.x, w.y, w.z, w.stress, off,
                    stress, pushed, -w.stress * area);
        CHECK(off < 5e-6 && stress < 1e-6 && std::abs(pushed + w.stress * area) < 2e-4);
    }
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc == 5 && QString(argv[1]) == "--solve")
        return solved(argv[2], argv[3], argv[4]);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
