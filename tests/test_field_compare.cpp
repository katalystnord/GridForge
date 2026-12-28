// A measured field beside a solve's (core/FieldCompare). The answers come
// from outside the code under test: the strain fit against SurView's own, in
// a file it wrote (fixtures/field/README.md); the comparison against the box
// pulled plastic, whose movement is a stretch along each axis, photographed
// from a side chosen here, turned and moved by amounts chosen here.

#include "calculix/FrdReader.h"
#include "calculix/FrdToVtk.h"
#include "calculix/InpSets.h"
#include "core/FieldCompare.h"
#include "core/ResultsSeries.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
#include "core/TestCurve.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>

#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkStringArray.h>
#include <vtkXMLUnstructuredGridReader.h>
#include <vtkXMLUnstructuredGridWriter.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

using namespace gf::core;

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
#endif

namespace {
int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)
bool near(double a, double b, double by) { return std::abs(a - b) <= by; }

// A file of a measured field, its values as the test says them.
struct Photograph {
    std::vector<Pixel> at, moved;
    std::vector<double> zncc;
    std::map<QString, double> numbers;
    std::map<QString, QString> words;
    std::vector<Landmark> marks;
    std::vector<Place> strain;
};
QString write(const Photograph &p, const QString &path)
{
    vtkNew<vtkUnstructuredGrid> g;
    vtkNew<vtkPoints> points;
    vtkNew<vtkDoubleArray> u, z, s, floor, e[3];
    u->SetName("displacement");
    u->SetNumberOfComponents(3);
    z->SetName("zncc");
    s->SetName("solved");
    floor->SetName("displacement_noise_floor");
    static const char *const names[3] = {"strain_exx", "strain_eyy", "strain_exy"};
    for (size_t i = 0; i < p.at.size(); ++i) {
        const vtkIdType id = points->InsertNextPoint(p.at[i][0], p.at[i][1], 0);
        g->InsertNextCell(1, 1, &id);
        u->InsertNextTuple3(p.moved[i][0], p.moved[i][1], 0);
        z->InsertNextValue(p.zncc.empty() ? 1 : p.zncc[i]);
        s->InsertNextValue(std::isnan(p.moved[i][0]) ? 0 : 1);
        floor->InsertNextValue(0.01);
    }
    g->SetPoints(points);
    for (vtkDoubleArray *a : {u.Get(), z.Get(), s.Get(), floor.Get()})
        g->GetPointData()->AddArray(a);
    for (int c = 0; c < 3 && !p.strain.empty(); ++c) {
        e[c]->SetName(names[c]);
        for (const Place &x : p.strain)
            e[c]->InsertNextValue(x[c]);
        g->GetPointData()->AddArray(e[c]);
    }
    for (const auto &[name, value] : p.numbers) {
        vtkNew<vtkDoubleArray> a;
        a->SetName(name.toUtf8().constData());
        a->InsertNextValue(value);
        g->GetFieldData()->AddArray(a);
    }
    for (const auto &[name, value] : p.words) {
        vtkNew<vtkStringArray> a;
        a->SetName(name.toUtf8().constData());
        a->InsertNextValue(value.toStdString());
        g->GetFieldData()->AddArray(a);
    }
    if (!p.marks.empty()) {
        vtkNew<vtkStringArray> n;
        vtkNew<vtkDoubleArray> at;
        n->SetName("landmark_names");
        at->SetName("landmark_px");
        at->SetNumberOfComponents(2);
        for (const Landmark &m : p.marks) {
            n->InsertNextValue(m.name.toStdString());
            at->InsertNextTuple2(m.at[0], m.at[1]);
        }
        g->GetFieldData()->AddArray(n);
        g->GetFieldData()->AddArray(at);
    }
    vtkNew<vtkXMLUnstructuredGridWriter> w;
    w->SetFileName(path.toUtf8().constData());
    w->SetInputData(g);
    w->Write();
    return path;
}
} // namespace

int main()
{
    const QString fixtures = GF_FIXTURES;
    QTemporaryDir dir;
    QString error;
    const double none = std::numeric_limits<double>::quiet_NaN();

    // SurView's own file: every fact of it read, and its strains given again
    // by this fit from its movements.
    {
        const MeasuredField m = readMeasuredField(fixtures + "/field/surview-tension.vtu", &error);
        CHECK(error.isEmpty());
        CHECK(m.at.size() == m.strain.size() && m.at.size() > 500);
        CHECK(m.radius && *m.radius == 45 && m.fewest > 2 && near(m.floor, 0.9, 1e-6) && m.fit == "plane");
        CHECK(m.landmarks.size() == 2 && m.force && *m.force == 1000);
        std::vector<bool> usable(m.at.size());
        for (size_t i = 0; i < usable.size(); ++i)
            usable[i] = m.solved[i] && m.zncc[i] >= m.floor;
        const std::vector<Place> again = m.radius ? fitStrain(m.at, m.moved, usable, *m.radius, m.fewest, m.greenLagrange) : std::vector<Place>{};
        double worst = 0;
        int fitted = 0;
        for (size_t i = 0; i < again.size(); ++i)
            for (int c = 0; c < 3; ++c) {
                CHECK(std::isfinite(again[i][c]) == std::isfinite(m.strain[i][c]));
                if (std::isfinite(again[i][c])) {
                    worst = std::max(worst, std::abs(again[i][c] - m.strain[i][c]));
                    ++fitted;
                }
            }
        std::printf("  SurView's strains fitted again: %d, at most %.2g apart\n", fitted, worst);
        CHECK(fitted > 1500 && worst < 2e-6);
    }

    // The fit's rules, each by hand. On a grid 5 apart, 25 around: strictly
    // nearer, so a quadratic's slope at the edge says which points it took.
    {
        std::vector<Pixel> at, moved;
        for (int i = 0; i <= 20; ++i)
            for (int j = 0; j <= 20; ++j) {
                at.push_back({5. * i, 5. * j});
                moved.push_back({1e-4 * 25 * i * i, 2e-3 * 5 * i + 4e-3 * 5 * j});
            }
        std::vector<bool> all(at.size(), true);
        const std::vector<Place> e = fitStrain(at, moved, all, 25, 5, false);
        const size_t middle = 10 * 21 + 10, edge = 10;
        CHECK(near(e[middle][0], 2 * 1e-4 * 50, 1e-12) && near(e[middle][1], 4e-3, 1e-12) && near(e[middle][2], 1e-3, 1e-12));
        // At x = 0: columns 0 to 4 of 9, 9, 9, 7, 5 points (the 69's right
        // half); with the edge itself counted in, 11, 9, 9, 9, 7, 1.
        const double count[5] = {9, 9, 9, 7, 5};
        double n = 0, sx = 0, sxx = 0, su = 0, sxu = 0;
        for (int i = 0; i < 5; ++i) {
            const double x = 5 * i, u = 1e-4 * x * x;
            n += count[i];
            sx += count[i] * x;
            sxx += count[i] * x * x;
            su += count[i] * u;
            sxu += count[i] * x * u;
        }
        CHECK(near(e[edge][0], (n * sxu - sx * su) / (n * sxx - sx * sx), 1e-12));
        const std::vector<Place> g = fitStrain(at, moved, all, 25, 5, true);
        CHECK(near(g[middle][0], 0.01 + (0.01 * 0.01 + 0.002 * 0.002) / 2, 1e-12) && near(g[middle][2], (0.002 + 0.002 * 0.004) / 2, 1e-12));
        // Too small a radius: the nearest `fewest` instead; and one that may
        // not be used leaves too few of them.
        const std::vector<Place> few = fitStrain(at, moved, all, 5, 5, false);
        CHECK(near(few[middle][0], 0.01, 1e-12));
        std::vector<bool> but = all;
        but[middle + 1] = false;
        CHECK(std::isnan(fitStrain(at, moved, but, 5, 5, false)[middle][0]) && std::isnan(fitStrain(at, moved, but, 25, 5, false)[middle + 1][0]));
    }

    // The box, 10 x 20 x 30, pulled along x to a stretch of 1.05.
    const QString job = fixtures + "/calculix/box-plastic/tension";
    ResultsSeries series = gf::calculix::toSeries(gf::calculix::readFrd(job + ".frd"), "tension.frd", &error);
    gf::calculix::addSets(series, gf::calculix::readInpSets(job + ".inp"), "tension.inp");
    const QString results = dir.filePath("results.vtkhdf");
    CHECK(writeVtkHdf(series, results, &error));
    double across = 0, force = 0;  // uy at y = 20 at the end; the force on x = 10
    {
        vtkUnstructuredGrid *g = series.points.back().grid;
        vtkDataArray *u = g->GetPointData()->GetArray("DISP"), *s = g->GetPointData()->GetArray("STRESS");
        double uz = 0;
        for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
            double x[3];
            g->GetPoint(p, x);
            across = x[1] == 20 ? u->GetComponent(p, 1) : across;
            uz = x[2] == 30 ? u->GetComponent(p, 2) : uz;
        }
        force = s->GetComponent(0, 0) * (20 + across) * (30 + uz);
    }
    const double pulled = 0.05, narrowed = across / 20;
    CHECK(narrowed < -0.02 && force > 2e5);

    // Photographed on its face z = 0 (Bottom), whose outside is -z: the
    // camera under it, 0.05 mm to a pixel, turned by 30 degrees. Seen from
    // there x to the right has y going DOWN the photograph (x cross y is +z,
    // away from the camera), so no mirror is needed; a part's (x, y) is at
    //   px = middle + R(30) (x, y) / 0.05.
    const double k = 0.05, turn = M_PI / 6;
    auto pixel = [&](double x, double y) {
        return Pixel{400 + (std::cos(turn) * x - std::sin(turn) * y) / k, 50 + (std::sin(turn) * x + std::cos(turn) * y) / k};
    };
    // The movement in the photograph of a point that ends at stretch times
    // (1 + pulled, 1 + narrowed), the whole then turned by `grips` about the
    // corner and shifted by 3, -2 px.
    const double grips = 0.01;
    Photograph shot;
    std::vector<Place> made;  // the part's places
    for (double x = 0.6; x <= 12; x += 0.25)  // beyond x = 10: off the part
        for (double y = 0.5; y < 20; y += 0.25) {
            const Pixel p = pixel(x, y), q = pixel(x * (1 + pulled), y * (1 + narrowed)), o = pixel(0, 0);
            const double c = std::cos(grips), s = std::sin(grips);
            const Pixel end{o[0] + c * (q[0] - o[0]) - s * (q[1] - o[1]) + 3, o[1] + s * (q[0] - o[0]) + c * (q[1] - o[1]) - 2};
            shot.at.push_back(p);
            shot.moved.push_back({end[0] - p[0], end[1] - p[1]});
            made.push_back({x, y, 0});
        }
    shot.moved[40] = {none, none};
    shot.numbers = {{"format_version", 1}, {"frame", 7}, {"frame_force_N", force}, {"reference_force_N", 0}, {"mm_per_px", k},
                    {"strain_fit_radius_px", 26}, {"strain_fit_min_points", 5}, {"strain_fit_zncc_floor", 0.9}};
    shot.words = {{"coordinates", "reference_px_y_down"}, {"strain_measure", "green_lagrange"}, {"strain_fit", "plane"}, {"frame_force_source", "typed"}};
    const Pixel corner = pixel(0, 0), far = pixel(10, 20), other = pixel(10, 0);
    shot.marks = {{"Corner", {corner[0], corner[1], 0}}, {"far corner", {far[0], far[1], 0}}, {"right", {other[0], other[1], 0}}};
    // Its strains, turned into the photograph's axes, by hand.
    const double ex = pulled + pulled * pulled / 2, ey = narrowed + narrowed * narrowed / 2, ct = std::cos(turn), st = std::sin(turn);
    shot.strain.assign(shot.at.size(), {ct * ct * ex + st * st * ey, st * st * ex + ct * ct * ey, ct * st * (ex - ey)});
    const FieldQuestion ask{"Bottom", {{"corner", {0, 0, 0}}, {"Far  Corner", {10, 20, 0}}}, "Pulled", 1, {}, 1, {}};
    auto compared = [&](const Photograph &p, const FieldQuestion &q) {
        const MeasuredField m = readMeasuredField(write(p, dir.filePath("shot.vtu")), &error);
        CHECK(error.isEmpty());
        return compareField(m, results, q, &error);
    };
    auto off = [](const FieldComparison &c, const QString &name) {
        for (const auto &a : c.agreements)
            if (a.name.contains(name))
                return a.rms;
        return 1e9;
    };
    {
        const FieldComparison c = compared(shot, ask);
        std::printf("  %s\n", qPrintable(error.isEmpty() ? c.words : error));
        CHECK(error.isEmpty() && c.grid);
        CHECK(near(c.placement.scale, k, 1e-9) && c.placement.off < 1e-9);
        CHECK(near(c.turn, grips, 1e-5) && near(c.time, series.points.back().time, 1e-3));
        CHECK(c.unsolved == 1 && c.outside == 8 * 78 && c.compared == int(shot.at.size()) - 1 - 8 * 78);
        CHECK(off(c, "movement") < 2e-5 && off(c, "along") < 1e-5 && off(c, "down") < 1e-5 && off(c, "shear") < 1e-5);
        CHECK(c.notes.isEmpty() && c.within == 1);
        // Written, and there again for ParaView.
        const QString file = dir.filePath("out.vtu");
        CHECK(writeFieldComparison(c, file).isEmpty());
        vtkNew<vtkXMLUnstructuredGridReader> r;
        r->SetFileName(file.toUtf8().constData());
        r->Update();
        CHECK(r->GetOutput()->GetNumberOfPoints() == vtkIdType(shot.at.size()) && r->GetOutput()->GetPointData()->GetArray("difference of strain exx"));
        CHECK(!writeFieldComparison(c, dir.filePath("no/such/folder.vtu")).isEmpty());
    }
    // A measurement that differs by a known amount is said to: a tenth more
    // stretch in the photograph's own x.
    {
        Photograph more = shot;
        for (size_t i = 0; i < more.at.size(); ++i) {
            more.moved[i][0] += 0.005 * more.at[i][0];
            more.strain[i][0] += 0.005;
        }
        const FieldComparison c = compared(more, ask);
        CHECK(near(off(c, "along"), 0.005, 2e-4) && c.within < 0.9);
    }
    // Half the force: when the solve reached it, not at its end. And from a
    // reference photograph taken under load.
    {
        Photograph half = shot;
        half.numbers["frame_force_N"] = force / 2;
        const FieldComparison c = compared(half, ask);
        CHECK(error.isEmpty() && c.time > 0 && c.time < 0.1 * series.points.back().time);
        FieldQuestion quarter = ask;
        quarter.modelShare = 4;
        half.numbers["frame_force_N"] = 4 * force;
        CHECK(near(compared(half, quarter).time, series.points.back().time, 1e-3));
        half.numbers["frame_force_N"] = 1.0005 * force;  // the end, but for rounding
        CHECK(compared(half, ask).time == series.points.back().time);
        half.numbers["frame_force_N"] = 1.2 * force;
        CHECK(!compared(half, ask).grid && error.contains("goes to"));
        Photograph loaded = shot;
        loaded.numbers["reference_force_N"] = force;
        const FieldComparison nothingLeft = compared(loaded, ask);
        for (const auto &a : nothingLeft.agreements)
            if (a.name.contains("along"))
                CHECK(std::abs(a.there) < 1e-5);
        loaded.numbers.erase("reference_force_N");
        CHECK(compared(loaded, ask).notes.join(' ').contains("taken as none"));
    }
    // No force: the solve's time, given; asked for when it is not.
    {
        Photograph quiet = shot;
        quiet.numbers.erase("frame_force_N");
        CHECK(!compared(quiet, ask).grid && error.contains("give the solve's time"));
        FieldQuestion then = ask;
        then.time = series.points.back().time;
        CHECK(off(compared(quiet, then), "along") < 1e-5);
        then.time = 99;
        CHECK(!compared(quiet, then).grid && error.contains("no time 99"));
    }
    // What the file does not say is said, and the rest compared.
    {
        Photograph little = shot;
        little.numbers.erase("strain_fit_radius_px");
        const FieldComparison c = compared(little, ask);
        CHECK(c.agreements.size() == 1 && off(c, "movement") < 2e-5 && c.notes.join(' ').contains("over what radius"));
        little = shot;
        little.words["strain_fit"] = "quadratic";
        CHECK(compared(little, ask).notes.join(' ').contains("quadratic"));
        little = shot;
        for (Place &e : little.strain)
            e[0] *= 1.1;
        CHECK(compared(little, ask).notes.join(' ').contains("fitted again"));
        little = shot;
        little.numbers["mm_per_px"] = 0.06;
        CHECK(compared(little, ask).notes.join(' ').contains("own scale is 0.06"));
        // A mark put three pixels off, beside two good ones.
        little = shot;
        little.marks[2].at[0] += 12;
        FieldQuestion three = ask;
        three.marks.push_back({"right", {10, 0, 0}});
        CHECK(compared(shot, three).placement.off < 1e-9);
        CHECK(compared(little, three).notes.join(' ').contains("off their points"));
        // Seen from the other side, or two marks' points exchanged: no
        // comparison, and why.
        three.marks[1].at = {10, 0, 0};
        three.marks[2].at = {10, 20, 0};
        CHECK(!compared(shot, three).grid && error.contains("do not fit their points"));
        // Neighbors the measurement left out are left out of the prediction's
        // strain too.
        little = shot;
        little.zncc.assign(little.at.size(), 1);
        little.zncc[1000] = 0.5;
        const FieldComparison less = compared(little, ask);
        CHECK(std::isnan(less.grid->GetPointData()->GetArray("predicted strain exx")->GetTuple1(1000)));
    }
    // A quarter of the piece: the photograph's other three from the model
    // mirrored in its two symmetry faces, Back (x = 0) and Side (y = 0).
    {
        Photograph whole = shot;
        whole.at.clear();
        whole.moved.clear();
        whole.strain.clear();
        for (double x = -9.9; x < 10; x += 0.55)
            for (double y = -19.9; y < 20; y += 0.55) {
                const Pixel p = pixel(x, y), q = pixel(x * (1 + pulled), y * (1 + narrowed));
                whole.at.push_back(p);
                whole.moved.push_back({q[0] - p[0], q[1] - p[1]});
                whole.strain.push_back(shot.strain[0]);
            }
        FieldQuestion mirrored = ask;
        const int quarter = compared(whole, mirrored).outside;
        mirrored.mirrors = {"Back", "Side"};
        const FieldComparison c = compared(whole, mirrored);
        CHECK(quarter > int(whole.at.size()) / 2 && c.outside == 0 && c.compared == int(whole.at.size()));
        CHECK(off(c, "movement") < 1e-4 && off(c, "along") < 1e-5 && off(c, "down") < 1e-5 && off(c, "shear") < 1e-5);
        mirrored.mirrors = {"Back", "Steel_part"};
        CHECK(!compared(whole, mirrored).grid && error.contains("not flat"));
        mirrored.mirrors = {"Mirror"};
        CHECK(!compared(whole, mirrored).grid && error.contains("\"Mirror\""));
    }
    // Refused, by name.
    {
        FieldQuestion q = ask;
        q.face = "Nowhere";
        CHECK(!compared(shot, q).grid && error.contains("Nowhere"));
        q = ask;
        q.marks[0].name = "left hole";
        CHECK(!compared(shot, q).grid && error.contains("left hole") && error.contains("Corner, far corner, right"));
        q = ask;
        q.marks.pop_back();
        CHECK(!compared(shot, q).grid && error.contains("two landmarks"));
        q = ask;
        q.marks[1].at = q.marks[0].at;
        CHECK(!compared(shot, q).grid && error.contains("one place"));
        Photograph old = shot;
        old.numbers.erase("format_version");
        readMeasuredField(write(old, dir.filePath("old.vtu")), &error);
        CHECK(error.contains("format_version"));
        old = shot;
        old.words["coordinates"] = "specimen_mm";
        readMeasuredField(write(old, dir.filePath("old.vtu")), &error);
        CHECK(error.contains("specimen_mm"));
        for (Pixel &p : old.moved)
            p = {none, none};
        old.words["coordinates"] = "reference_px_y_down";
        readMeasuredField(write(old, dir.filePath("old.vtu")), &error);
        CHECK(error.contains("nothing was measured"));
        readMeasuredField(fixtures + "/step/box.step", &error);
        CHECK(!error.isEmpty());
    }

    // Kept in a study: read and checked, run, its groups followed.
    {
        QTemporaryDir study;
        const QDir at(study.path());
        CHECK(at.mkpath("inputs"));
        write(shot, at.filePath("inputs/shot.vtu"));
        const QString kept = at.filePath("study.json");
        auto put = [&](const QByteArray &parameters) {
            QFile f(kept);
            CHECK(f.open(QIODevice::WriteOnly) && f.write(R"({"format": "gridforge-study", "version": "1.0",
              "setup": {"units": "mm-N-s", "groups": {"All": {"solids": [1]}, "Bottom": {"faces": [5]}, "Pulled": {"faces": [2]}, "Back": {"faces": [1]}, "Side": {"faces": [3]}},
                "materials": {"Steel": {"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}}, "assign": {"All": "Steel"},
                "supports": [{"group": "Side", "fixed": true}],
                "steps": [{"name": "Pull", "kind": "static", "loads": [{"group": "Pulled", "displacement": {"x": 0.01}}]}]},
              "steps": [{"id": "part", "kind": "input", "file": "inputs/shot.vtu"}, {"id": "mesh", "kind": "mesh", "by": "gridforge", "inputs": {"geometry": "part.file"}},
                {"id": "solve", "kind": "solve", "by": {"toolkit": "calculix"}, "inputs": {"mesh": "mesh.mesh"}}, {"id": "photo", "kind": "input", "file": "inputs/shot.vtu"},
                {"id": "seen", "kind": "compare", "by": "gridforge", "inputs": {"results": "solve.results", "measured": "photo.file"}, "parameters": )"
                                                             + parameters + "}]}") > 0);
            f.close();
            return readStudy(kept, &error);
        };
        const QByteArray good = R"({"seenOn": "Bottom", "landmarks": {"corner": [0, 0, 0], "far corner": [10, 20, 0]}, "forceOn": "Pulled", "mirrors": ["Back"]})";
        const Study read = put(good);
        if (!error.isEmpty())
            std::printf("  (%s)\n", qPrintable(error));
        CHECK(error.isEmpty());
        const StudyStep *step = read.step("seen");
        CHECK(step != nullptr);
        if (step) {
            const ComparisonRun run = runComparison(read, *step, results, 3, &error);
            CHECK(error.isEmpty() && run.words.startsWith("measured against predicted at 2963 points"));
            CHECK(run.file == at.filePath("steps/seen/runs/3/compare.vtu") && QFile::exists(run.file));
            CHECK(fieldQuestion(read, *step).mirrors == QStringList{"Back"} && fieldQuestion(read, *step).mmPerLength == 1);
        }
        CHECK(renameGroup(study.path(), "Bottom", "Under", &error) && renameGroup(study.path(), "Back", "Middle", &error));
        const Study after = readStudy(kept, &error);
        CHECK(error.isEmpty() && after.step("seen") && after.step("seen")->parameters["seenOn"].toString() == "Under");
        CHECK(after.step("seen") && after.step("seen")->parameters["mirrors"].toArray().at(0).toString() == "Middle");
        CHECK(!deleteGroup(study.path(), "Middle", &error) && error.contains("comparison seen"));
        CHECK(!deleteGroup(study.path(), "Under", &error) && error.contains("comparison seen"));
        for (const auto &[from, to, said] : std::vector<std::array<QByteArray, 3>>{
                 {"\"Bottom\"", "\"All\"", "parameters.seenOn: a group of faces; All is solids"},
                 {"\"Bottom\"", "\"Top\"", "parameters.seenOn: no group \"Top\""},
                 {", \"far corner\": [10, 20, 0]", "", "parameters.landmarks: two or more"},
                 {"[10, 20, 0]", "[10, 20]", "\"far corner\" is a point on the part"},
                 {"\"forceOn\": \"Pulled\", ", "", "or a \"time\" of the solve"},
                 {"\"Pulled\"", "\"Pushed\"", "parameters.forceOn: no group \"Pushed\""},
                 {"[\"Back\"]", "[\"Front\"]", "parameters.mirrors: no group \"Front\""}}) {
            put(QByteArray(good).replace(from, to));
            if (!error.contains(QString::fromUtf8(said)))
                std::printf("  said: %s\n", qPrintable(error));
            CHECK(error.contains(QString::fromUtf8(said)));
        }
    }

    std::printf(failures ? "FAIL a_measured_field_is_compared_with_a_solve\n" : "PASS a_measured_field_is_compared_with_a_solve\n");
    return failures ? 1 : 0;
}
