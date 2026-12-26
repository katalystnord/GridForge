// A run's results as the window reads them, from a .vtkhdf the core wrote
// from ccx's bar-increments results: four increments, the tip moving
// 0.025 mm in z each (fixtures/calculix/bar-increments/README.md).

#include "calculix/FrdToVtk.h"
#include "calculix/InpSets.h"
#include "gui/ResultsFile.h"
#include "core/Stress.h"
#include "core/Convergence.h"
#include "core/TestCurve.h"
#include "shear_flow.h"
#include "mesh/ResultsSizes.h"

#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkIntArray.h>
#include <vtkPointData.h>
#include <vtkPolyData.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using gf::gui::firstModeShown;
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

// A time without displacements among others with them (a spectrum's 1 sigma, or a step that
// did not ask for them) is drawn where the part was: moved by no value it was nowhere.
CASE(a_time_without_displacements_is_drawn_undeformed)
{
    QTemporaryDir dir;
    QString error;
    const QString bar = QString(GF_FIXTURES) + "/calculix/bar-increments/bar";
    gf::core::ResultsSeries s = gf::calculix::toSeries(gf::calculix::readFrd(bar + ".frd"), "bar.frd", &error);
    s.points[3].grid->GetPointData()->RemoveArray("DISP");
    const QString path = QDir(dir.path()).filePath("results.vtkhdf");
    CHECK(gf::core::writeVtkHdf(s, path, &error) && error.isEmpty());
    ResultsFile r;
    CHECK(r.open(path, &error));
    for (int k : {3, 2}) {
        const gf::gui::ResultsFrame f = r.frame(k, "von Mises stress (derived)", 10);
        double b[6];
        f.surface->GetBounds(b);
        CHECK(std::isfinite(b[0]) && std::isfinite(b[1]) && b[1] > b[0]);
        CHECK(f.moves == (k == 2) && f.deform == (k == 2 ? 10 : 0) && std::isfinite(f.largestDisplacement));
        r.model(k, "von Mises stress (derived)", 10)->GetBounds(b);
        CHECK(std::isfinite(b[0]) && std::isfinite(b[1]) && b[1] > b[0]);
    }
}

// The tightening asked for reactions, the pull after it did not: the pull was
// shown, and in ParaView too, with the tightening's (2026-12-25).
CASE(a_field_its_step_did_not_give_is_no_value_and_not_an_earlier_steps)
{
    QTemporaryDir dir;
    QString error;
    const QString bar = QString(GF_FIXTURES) + "/calculix/bar-increments/bar";
    for (const bool first : {true, false}) {  // in the first time point alone, and in the last alone
        gf::core::ResultsSeries s = gf::calculix::toSeries(gf::calculix::readFrd(bar + ".frd"), "bar.frd", &error);
        gf::calculix::addSets(s, gf::calculix::readInpSets(bar + ".inp"), "bar.inp");
        for (size_t k = 0; k < s.points.size(); ++k)
            if (k != (first ? 0 : 3))
                for (const char *name : {"von Mises stress (derived)", "FORC"})
                    s.points[k].grid->GetPointData()->RemoveArray(name);
        const QString path = QDir(dir.path()).filePath(first ? "first.vtkhdf" : "last.vtkhdf");
        CHECK(gf::core::writeVtkHdf(s, path, &error) && error.isEmpty());
        ResultsFile r;
        CHECK(r.open(path, &error) && r.fields().contains("von Mises stress (derived)"));
        for (int k : {3, 1, 0, 2}) {
            const bool has = k == (first ? 0 : 3);
            const auto g = r.model(k, "von Mises stress (derived)");
            CHECK(g);
            if (!g)
                continue;
            CHECK(g->GetPointData()->GetArray("shown") && std::isnan(shownAt(g, 20)) == !has && std::isnan(shownAt(g, 1)) == !has);
            const gf::gui::ResultsFrame f = r.frame(k, "von Mises stress (derived)", 0);
            CHECK(f.held == has && (f.range.second > 0) == has && std::isfinite(f.range.second));
            CHECK(r.range(k, "von Mises stress (derived)") == f.range);
            CHECK(f.overall.second > 0 && (!has || f.overall == f.range));
            CHECK(shownAt(r.model(k, "DISP (magnitude)"), 20) >= 0.025 * (k + 1));
        }
        // What is measured on the last one: none, and not the first one's.
        const gf::core::ResultPeaks peaks = gf::core::resultPeaks(path);
        CHECK(peaks.error.isEmpty() && peaks.displacement >= 0.1 && (peaks.vonMises > 0) == !first && (first ? peaks.vonMises == -1 : true));
        gf::core::predictedCurve(path, "PULLED", {0, 0, 0}, {1, 0, 0}, &error);
        CHECK(error.contains(first ? "time point 2 of the results holds no reactions" : "time point 1 of the results holds no reactions"));
        if (!error.contains("holds no reactions"))
            std::printf("  (%s)\n", qPrintable(error));
    }
}

CASE(what_has_torn_away_is_not_drawn)
{
    QTemporaryDir dir;
    QString error;
    gf::core::ResultsSeries s;
    {
        const QString bar = QString(GF_FIXTURES) + "/calculix/bar-increments/bar";
        s = gf::calculix::toSeries(gf::calculix::readFrd(bar + ".frd"), "bar.frd", &error);
    }
    for (size_t k = 0; k < s.points.size(); ++k) {
        vtkNew<vtkIntArray> torn;
        torn->SetName("torn (derived)");
        for (vtkIdType c = 0; c < s.points[k].grid->GetNumberOfCells(); ++c)
            torn->InsertNextValue(k > 0 && c == 0 ? 1 : 0);  // the first, from the second time on
        s.points[k].grid->GetCellData()->AddArray(torn);
    }
    const QString path = dir.filePath("results.vtkhdf");
    CHECK(gf::core::writeVtkHdf(s, path, &error));
    ResultsFile r;
    CHECK(r.open(path, &error));
    const vtkSmartPointer<vtkUnstructuredGrid> whole = r.model(0, "DISP (magnitude)"), rest = r.model(1, "DISP (magnitude)");
    CHECK(whole && whole->GetNumberOfCells() == 4 && rest && rest->GetNumberOfCells() == 3);
    CHECK(rest && rest->GetPointData()->GetArray("DISP"));
}

CASE(the_halves_of_a_cycle_are_not_offered)
{
    QTemporaryDir dir;
    QString error;
    const QString bar = QString(GF_FIXTURES) + "/calculix/bar-increments/bar";
    gf::core::ResultsSeries s = gf::calculix::toSeries(gf::calculix::readFrd(bar + ".frd"), "bar.frd", &error);
    for (gf::core::TimePoint &t : s.points)
        for (const char *name : {gf::core::kCycleShapeName, "DISPI", "FORC", "FORCI"}) {
            vtkSmartPointer<vtkDataArray> a;
            a.TakeReference(t.grid->GetPointData()->GetArray("DISP")->NewInstance());
            a->DeepCopy(t.grid->GetPointData()->GetArray("DISP"));
            a->SetName(name);
            t.grid->GetPointData()->AddArray(a);
        }
    const QString path = dir.filePath("results.vtkhdf");
    CHECK(gf::core::writeVtkHdf(s, path, &error));
    ResultsFile r;
    CHECK(r.open(path, &error));
    const QStringList fields = r.fields();
    CHECK(fields.contains(QString(gf::core::kCycleShapeName) + " (magnitude)"));
    for (const char *half : {"DISP", "DISPI", "FORC", "FORCI"})
        CHECK(!fields.contains(QString(half) + " (magnitude)"));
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

// One color means one value at every time point (docs/pictures-and-animations.md):
// the bar's tip moves 0.025 mm further at each of the four, so over all of
// them the range is the last one's, whichever is shown. Read straight from
// the file, the same as from each model; a field one step alone gave has
// that one's.
CASE(the_range_over_every_time_point_is_told_beside_each_ones_own)
{
    QTemporaryDir dir;
    ResultsFile r;
    QString error;
    CHECK(r.open(barResults(dir), &error));
    for (const QString &field : r.fields()) {
        double lo = 1e300, hi = -1e300;
        for (int k = 0; k < 4; ++k)
            lo = std::min(lo, r.range(k, field).first), hi = std::max(hi, r.range(k, field).second);
        CHECK(r.overall(field) == std::pair(lo, hi));
    }
    const gf::gui::ResultsFrame first = r.frame(0, "DISP (magnitude)", 0);
    CHECK(first.range.second > 0.0249 && first.range.second < 0.0251);
    CHECK(first.overall == r.range(3, "DISP (magnitude)") && first.overall.second > 0.0999);
    CHECK(r.overall("no such field") == std::pair(0.0, 0.0));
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

// A part held nowhere has up to six modes near 0 Hz, its free movements
// (ccx 2.23, the column unsupported: 0, 0, 0, 0.00136, 0.00173, 0.00278,
// then 1317.6 Hz): the first shown is the first that bends it.
CASE(the_first_mode_shown_is_the_first_that_bends_the_part)
{
    CHECK(firstModeShown({0, 0, 0, 0.00136322, 0.00172932, 0.00278172, 1317.555, 1317.585}) == 6);
    CHECK(firstModeShown({209.2576, 209.2588, 1296.702}) == 0);
    CHECK(firstModeShown({0, 0}) == 0);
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

// A flow's slice (docs/flow-quick-look.md, step 1): offered when the
// results hold a velocity; across the axis asked, at the fraction of the
// model's extent asked, colored by the field.
CASE(a_flow_is_sliced_across_an_axis_and_colored_by_its_field)
{
    QTemporaryDir dir;
    ResultsFile r, bar;
    QString error;
    CHECK(r.open(gf::test::shearFlowResults(dir.path()), &error));
    CHECK(r.hasVelocity());
    QTemporaryDir barDir;
    CHECK(bar.open(barResults(barDir), &error) && !bar.hasVelocity());
    const double bounds[6] = {0, 10, 0, 20, 0, 30};
    CHECK(gf::gui::sliceAt(bounds, 0, 0.5) == 5 && gf::gui::sliceAt(bounds, 2, 0.25) == 7.5);
    const gf::gui::ResultsFrame f = r.frame(0, "speed", 0, {true, 0, 0.5, false});
    CHECK(f.slice && f.slice->GetNumberOfPolys() > 0);
    CHECK(f.sliceAxis == 0 && f.slicedAt == 5);
    vtkDataArray *shown = f.slice ? f.slice->GetPointData()->GetArray("shown") : nullptr;
    CHECK(shown != nullptr);
    for (vtkIdType i = 0; shown && i < f.slice->GetNumberOfPoints(); ++i) {
        double x[3];
        f.slice->GetPoint(i, x);
        CHECK(std::abs(x[0] - 5) < 1e-9);
        CHECK(std::abs(shown->GetTuple1(i) - x[1]) < 1e-9);  // the speed is y
    }
    CHECK(!f.arrows);  // not asked
    CHECK(f.outline && f.outline->GetNumberOfLines() > 0);  // the part's edges, drawn round the faint part
    // Not asked, or no velocity: no slice.
    CHECK(!r.frame(0, "speed", 0).slice);
    CHECK(!bar.frame(3, "DISP (magnitude)", 0, {true, 0, 0.5, true}).slice);
}

// Arrows on the slice (step 3): on an even grid over it, each along the
// velocity there and as long as its speed, the longest one grid step.
CASE(arrows_on_a_slice_are_even_along_the_velocity_and_as_long_as_its_speed)
{
    CHECK(gf::gui::arrowSpacing(20, 30) == std::sqrt(20.0 * 30 / 400));
    CHECK(gf::gui::arrowSpacing(10, 200) == 2);  // five across the narrow side at least
    QTemporaryDir dir;
    ResultsFile r;
    QString error;
    r.open(gf::test::shearFlowResults(dir.path()), &error);
    const gf::gui::ResultsFrame f = r.frame(0, "speed", 0, {true, 0, 0.5, true});
    CHECK(f.arrowSpacing == gf::gui::arrowSpacing(20, 30));
    CHECK(std::abs(f.longestSpeed - 20) < 1e-9);
    CHECK(f.arrowBases && f.arrowBases->GetNumberOfPoints() > 300);
    vtkDataArray *v = f.arrowBases ? f.arrowBases->GetPointData()->GetArray("velocity") : nullptr;
    CHECK(v != nullptr);
    for (vtkIdType i = 0; v && i < f.arrowBases->GetNumberOfPoints(); ++i) {
        double x[3], u[3];
        f.arrowBases->GetPoint(i, x);
        v->GetTuple(i, u);
        CHECK(std::abs(x[0] - 5) < 1e-9);
        // The file keeps the velocity in single precision, and VTK's probe
        // interpolates it so: right to a few parts in 1e8.
        CHECK(std::abs(u[0]) < 1e-6 && std::abs(u[1]) < 1e-6 && std::abs(u[2] - x[1]) < 1e-6);
        // On the grid: in the middle of a step, counted from the slice's
        // corner (never on its edge, where a probe may miss the mesh).
        for (double c : {x[1], x[2]}) {
            const double steps = c / f.arrowSpacing - 0.5;
            CHECK(std::abs(steps - std::round(steps)) < 1e-6);
        }
    }
    // The arrows drawn: along +z, each one step at the slice's top speed.
    CHECK(f.arrows && f.arrows->GetNumberOfPolys() > 0);
    if (f.arrows && f.arrowBases && v) {
        double top = 0;
        for (vtkIdType i = 0; i < f.arrowBases->GetNumberOfPoints(); ++i) {
            double x[3], u[3];
            f.arrowBases->GetPoint(i, x);
            v->GetTuple(i, u);
            top = std::max(top, x[2] + f.arrowSpacing * u[2] / f.longestSpeed);
        }
        double drawn[6];
        f.arrows->GetBounds(drawn);
        CHECK(std::abs(drawn[5] - top) < 1e-6);
    }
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
