// A run's results as the window reads them, from a .vtkhdf the core wrote
// from ccx's bar-increments results: four increments, the tip moving
// 0.025 mm in z each (fixtures/calculix/bar-increments/README.md).

#include "calculix/FrdToVtk.h"
#include "calculix/InpSets.h"
#include "gui/ResultsFile.h"
#include "core/Convergence.h"
#include "core/TestCurve.h"
#include "mesh/ResultsSizes.h"

#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <vtkDataArray.h>
#include <vtkIntArray.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using gf::gui::ResultsFile;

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

// bar-increments' results written as the toolkit writes them.
QString barResults(QTemporaryDir &dir)
{
    const QString frd = QString(GF_FIXTURES) + "/calculix/bar-increments/bar.frd";
    QString error;
    gf::core::ResultsSeries s = gf::calculix::toSeries(gf::calculix::readFrd(frd), "bar.frd", &error);
    gf::calculix::addSets(s, gf::calculix::readInpSets(QString(GF_FIXTURES) + "/calculix/bar-increments/bar.inp"),
                          "bar.inp");
    const QString path = QDir(dir.path()).filePath("results.vtkhdf");
    gf::core::writeVtkHdf(s, path, &error);
    return path;
}

// The value of "shown" at ccx's node `id`.
double shownAt(vtkUnstructuredGrid *g, int id)
{
    vtkDataArray *ids = g->GetPointData()->GetArray("node id"), *shown = g->GetPointData()->GetArray("shown");
    for (vtkIdType p = 0; ids && shown && p < g->GetNumberOfPoints(); ++p)
        if (static_cast<int>(ids->GetTuple1(p)) == id)
            return shown->GetTuple1(p);
    return NAN;
}

} // namespace

// Each reading of a results file leaves it closed: VTK 9.5's reader left
// its groups open, so the file stayed open until the process ended, and
// Windows would not move or remove it (core::closeLeftOpen, 2026-12-13).
// Linux's own descriptors say what is open.
CASE(a_results_file_is_closed_once_each_reading_is_done)
{
#ifndef __linux__
    std::printf("  (skipped: the open files are read from /proc, Linux's)\n");
#else
    QTemporaryDir dir;
    const QString path = barResults(dir);
    auto open = [&] {
        QStringList held;
        for (const QFileInfo &fd : QDir("/proc/self/fd").entryInfoList(QDir::System | QDir::Files | QDir::NoDotAndDotDot))
            if (const QString target = fd.symLinkTarget(); target.startsWith(dir.path()))
                held << target;
        return held;
    };
    auto closed = [&](const char *by) {
        const QStringList held = open();
        if (!held.isEmpty())
            std::printf("  (after %s, still open: %s)\n", by, qPrintable(held.join(", ")));
        return held.isEmpty();
    };
    CHECK(closed("writing"));
    QString error;
    {
        ResultsFile f;
        CHECK(f.open(path, &error));
        ResultsFile again;
        CHECK(again.open(path, &error) && again.open(path, &error));  // a second file in its place
    }
    CHECK(closed("the window's results file"));
    CHECK(gf::core::resultPeaks(path).error.isEmpty());
    CHECK(closed("the convergence check's peaks"));
    gf::core::predictedCurve(path, "Pulled", {0, 0, 0}, {1, 0, 0}, &error);
    CHECK(closed("a predicted curve"));
    gf::mesh::errorSizes(path, 5, 1000, &error);
    CHECK(closed("sizes from a solve's error"));
#endif
}

CASE(the_increments_and_fields_are_read)
{
    QTemporaryDir dir;
    ResultsFile r;
    QString error;
    CHECK(r.open(barResults(dir), &error) && error.isEmpty());
    CHECK(r.timeCount() == 4);
    for (int k = 0; k < r.timeCount() && k < 4; ++k)
        CHECK(r.time(k) == 0.25 * (k + 1));
    const QStringList f = r.fields();
    CHECK(f.contains("DISP (magnitude)") && f.contains("von Mises stress (derived)"));
    CHECK(!f.contains("STRESS") && !f.contains("node id"));
    CHECK(r.preferredField() == "von Mises stress (derived)");  // no plastic strain here
}

CASE(the_model_at_each_increment_carries_the_field_asked_for)
{
    QTemporaryDir dir;
    ResultsFile r;
    QString error;
    r.open(barResults(dir), &error);
    for (int k = 0; k < 4; ++k) {
        vtkSmartPointer<vtkUnstructuredGrid> g = r.model(k, "DISP (magnitude)");
        CHECK(g && g->GetNumberOfPoints() == 20 && g->GetNumberOfCells() == 4);
        if (!g)
            continue;
        // The tip's z is 0.025 (k + 1); x and y contract a little, so the
        // magnitude is a hair above it.
        const double m = shownAt(g, 20);
        CHECK(m >= 0.025 * (k + 1) && m < 0.025 * (k + 1) * 1.001);
    }
    const auto [lo, hi] = r.range(3, "DISP (magnitude)");
    CHECK(lo == 0 && hi >= 0.1 && hi < 0.1001);
}

// What the window draws, read once on a worker: the same as model() and
// range() give, with the sizes Auto needs, the surface moved as asked.
CASE(a_frame_is_the_increment_drawn_with_its_sizes)
{
    QTemporaryDir dir;
    ResultsFile r;
    QString error;
    r.open(barResults(dir), &error);
    CHECK(r.firstShown() == 3);  // the last increment
    const gf::gui::ResultsFrame f = r.frame(3, "DISP (magnitude)", 2);
    CHECK(f.k == 3 && f.field == "DISP (magnitude)" && f.deform == 2);
    CHECK(f.range == r.range(3, "DISP (magnitude)"));
    CHECK(f.largestDisplacement == r.largestDisplacement(3));
    CHECK(f.largestDisplacementVector == r.largestDisplacementVector(3));
    CHECK(std::abs(f.largestDisplacementVector[2] - 0.1) < 1e-6);  // the tip, along z
    vtkSmartPointer<vtkUnstructuredGrid> undeformed = r.model(3, {}), deformed = r.model(3, {}, 2);
    CHECK(undeformed && deformed && f.length == undeformed->GetLength());
    CHECK(f.surface && f.surface->GetNumberOfPolys() > 0 && f.surface->GetPointData()->GetArray("shown"));
    double drawn[6], moved[6];
    if (f.surface && deformed) {
        f.surface->GetBounds(drawn);
        deformed->GetBounds(moved);
        for (int i = 0; i < 6; ++i)
            CHECK(drawn[i] == moved[i]);
    }
}

// Drawn with the frame (docs/window-redesign.md, steps 4 and 10): the
// part's undeformed outline, where it was before it moved, and the mesh's
// edges on the deformed surface, to draw faintly over the colours.
CASE(a_frame_carries_the_undeformed_outline_and_the_mesh_edges)
{
    QTemporaryDir dir;
    ResultsFile r;
    QString error;
    r.open(barResults(dir), &error);
    const gf::gui::ResultsFrame f = r.frame(3, "DISP (magnitude)", 50);
    vtkSmartPointer<vtkUnstructuredGrid> undeformed = r.model(3, {});
    CHECK(f.outline && f.outline->GetNumberOfLines() > 0);
    CHECK(f.edges && f.edges->GetNumberOfLines() > 0);
    if (f.outline && undeformed && f.edges && f.surface) {
        double outline[6], before[6], edges[6], drawn[6];
        f.outline->GetBounds(outline);
        undeformed->GetBounds(before);
        f.edges->GetBounds(edges);
        f.surface->GetBounds(drawn);
        for (int i = 0; i < 6; ++i) {
            CHECK(std::abs(outline[i] - before[i]) < 1e-9);  // the outline does not move
            // The edges move with the shape (in single precision: drawn only).
            CHECK(std::abs(edges[i] - drawn[i]) < 1e-5);
        }
        CHECK(std::abs(drawn[5] - before[5]) > 1);  // the tip moved 50 x 0.1 mm
    }
    // Undeformed: no outline to draw beside the shape it would match.
    const gf::gui::ResultsFrame g = r.frame(3, "DISP (magnitude)", 0);
    CHECK(!g.outline || g.outline->GetNumberOfLines() == 0);
    CHECK(g.edges && g.edges->GetNumberOfLines() > 0);
}

CASE(a_single_time_point_keeps_its_time)
{
    // box-setup's tension: one increment at time 1 (ccx's), which VTK's
    // reader does not list as a time step.
    QTemporaryDir dir;
    QString error;
    gf::core::ResultsSeries s = gf::calculix::toSeries(
        gf::calculix::readFrd(QString(GF_FIXTURES) + "/calculix/box-setup/tension.frd"), "tension.frd", &error);
    const QString path = QDir(dir.path()).filePath("one.vtkhdf");
    gf::core::writeVtkHdf(s, path, &error);
    {
        ResultsFile r;
        CHECK(r.open(path, &error));
        CHECK(r.timeCount() == 1 && r.time(0) == 0.0);  // nothing says otherwise
    }
    // The toolkit's results.json beside it lists the time points.
    QFile report(QDir(dir.path()).filePath("results.json"));
    CHECK(report.open(QIODevice::WriteOnly));
    report.write(R"({"format": "gridforge-results", "time points": [1]})");
    report.close();
    ResultsFile r;
    CHECK(r.open(path, &error));
    CHECK(r.timeCount() == 1 && r.time(0) == 1.0);
}

// column-preload: times 1, 0, then the modes' factors; the file numbers
// its time points 1 to 5 (core::writeVtkHdf), the run's results.json lists
// their own times and names. Each point is shown as its own, under its own
// time (review 2026-11-28: the 5000 N press had been lost).
CASE(time_points_that_do_not_increase_are_each_shown_under_their_own_time)
{
    QTemporaryDir dir;
    QString error;
    gf::core::ResultsSeries s = gf::calculix::toSeries(
        gf::calculix::readFrd(QString(GF_FIXTURES) + "/calculix/column-preload/preload.frd"), "preload.frd", &error);
    CHECK(s.points.size() == 5);
    const QString path = QDir(dir.path()).filePath("results.vtkhdf");
    CHECK(gf::core::writeVtkHdf(s, path, &error));
    QJsonArray times, names;
    for (const gf::core::TimePoint &t : s.points) {
        times.append(t.time);
        names.append(t.name);
    }
    QFile report(QDir(dir.path()).filePath("results.json"));
    CHECK(report.open(QIODevice::WriteOnly));
    report.write(QJsonDocument(QJsonObject{{"format", "gridforge-results"}, {"time points", times},
                                           {"time point names", names}})
                     .toJson());
    report.close();
    ResultsFile r;
    CHECK(r.open(path, &error));
    CHECK(r.timeCount() == 5);
    auto largest = [](vtkUnstructuredGrid *g) {
        vtkDataArray *u = g ? g->GetPointData()->GetArray("DISP") : nullptr;
        double m = 0;
        for (vtkIdType p = 0; u && p < u->GetNumberOfTuples(); ++p)
            m = std::max(m, std::abs(u->GetComponent(p, 2)));
        return m;
    };
    for (int k = 0; k < r.timeCount() && k < 5; ++k) {
        CHECK(r.time(k) == s.points[size_t(k)].time);
        CHECK(r.name(k) == s.points[size_t(k)].name);
        vtkSmartPointer<vtkUnstructuredGrid> g = r.model(k, {});
        CHECK(g && largest(g) == double(float(largest(s.points[size_t(k)].grid))));
    }
}

CASE(a_file_that_cannot_be_read_is_said)
{
    ResultsFile r;
    QString error;
    CHECK(!r.open("/no/such/results.vtkhdf", &error));
    CHECK(error == "cannot read /no/such/results.vtkhdf");
}

// A node's place in a model.
static std::array<double, 3> pointAt(vtkUnstructuredGrid *g, int id)
{
    vtkDataArray *ids = g->GetPointData()->GetArray("node id");
    for (vtkIdType p = 0; ids && p < g->GetNumberOfPoints(); ++p)
        if (static_cast<int>(ids->GetTuple1(p)) == id) {
            std::array<double, 3> x;
            g->GetPoint(p, x.data());
            return x;
        }
    return {NAN, NAN, NAN};
}

CASE(the_model_is_deformed_by_its_displacements_times_a_factor)
{
    QTemporaryDir dir;
    ResultsFile r;
    QString error;
    r.open(barResults(dir), &error);
    CHECK(r.canDeform());
    const auto at = pointAt(r.model(3, "DISP (magnitude)"), 20);  // undeformed by default
    // The tip moves 0.1 in z at the last increment (the bar's known answer).
    const auto once = pointAt(r.model(3, "DISP (magnitude)", 1.0), 20);
    const auto tenfold = pointAt(r.model(3, "DISP (magnitude)", 10.0), 20);
    CHECK(std::abs(once[2] - at[2] - 0.1) < 1e-6);
    CHECK(std::abs(tenfold[2] - at[2] - 1.0) < 1e-5);
    // The colour is of the field, not moved by the factor.
    CHECK(shownAt(r.model(3, "DISP (magnitude)", 10.0), 20) == shownAt(r.model(3, "DISP (magnitude)"), 20));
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
