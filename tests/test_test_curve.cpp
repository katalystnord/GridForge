// Measured against predicted (core/TestCurve): TenSense's analysed curve
// read as it wrote it, a results file's curve through a virtual
// extensometer and a group's reactions, and the two compared. The answers
// come from outside the code under test: the .vtp's text read with Python
// (fixtures/tensense/README.md), and box-plastic's own fields (the true
// stress over the deformed section, the displacements at the gauge
// points), read through the frd reader the other tests hold.

#include "calculix/FrdReader.h"
#include "calculix/FrdToVtk.h"
#include "calculix/InpSets.h"
#include "core/ResultsSeries.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
#include "core/TestCurve.h"

#include <algorithm>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <vtkDataArray.h>
#include <vtkDataAssembly.h>
#include <vtkFieldData.h>
#include <vtkPoints.h>
#include <vtkStringArray.h>
#include <vtkCellType.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkUnstructuredGrid.h>
#include <vtkPointData.h>

#include <cmath>
#include <cstdio>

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
bool near(double a, double b, double rel) { return std::abs(a - b) <= rel * std::max(std::abs(a), std::abs(b)); }
} // namespace

int main()
{
    const QString fixtures = GF_FIXTURES;
    QString error;

    // TenSense's curve of BAM's Zx3, as Python read it.
    const TestCurve zx3 = readTenSenseCurve(fixtures + "/tensense/Zx3.vtp", &error);
    CHECK(error.isEmpty());
    CHECK(zx3.strain.size() == 1906 && zx3.force.size() == 1906);
    if (zx3.strain.size() == 1906) {
        CHECK(zx3.strain.front() == -0.0002301 && zx3.strain.back() == 0.0390524);
        CHECK(near(zx3.force.front(), 205.36, 1e-12) && near(zx3.force.back(), 53164.14, 1e-12));
    }
    CHECK(zx3.source.contains("Zx3.vtp"));
    readTenSenseCurve(fixtures + "/step/box.step", &error);
    CHECK(!error.isEmpty());

    // Where the test begins on its strains, in TenSense's results beside the
    // curve: -0.0226 % (read from Zx3.json with Python). Results of another
    // analysis are not taken: one value otherwise, or another file's name.
    {
        const std::optional<double> zero = tenSenseStrainZero(fixtures + "/tensense/Zx3.vtp");
        CHECK(zero && near(*zero, -0.00022596234999686422, 1e-12));
        QTemporaryDir alone;
        const QString curve = alone.filePath("a.vtp");
        QFile::copy(fixtures + "/tensense/Zx3.vtp", curve);
        CHECK(!tenSenseStrainZero(curve));
        QFile given(fixtures + "/tensense/Zx3.json");
        CHECK(given.open(QIODevice::ReadOnly));
        QByteArray text = given.readAll();
        auto put = [&](const QString &name, const QByteArray &bytes) {
            QFile f(alone.filePath(name));
            CHECK(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size());
        };
        put("results.json", text);  // as a test record keeps it
        CHECK(tenSenseStrainZero(curve).has_value());
        CHECK(text.contains("60627.81"));
        put("results.json", QByteArray(text).replace("60627.81", "60628.81"));
        CHECK(!tenSenseStrainZero(curve));
        // Nor one that determined nothing to know it by, nor another program's.
        put("results.json", QByteArray(text).replace("\"determined\"", "\"not determined\""));
        CHECK(!tenSenseStrainZero(curve));
        put("results.json", QByteArray(text).replace("tensense-results", "other-results"));
        CHECK(!tenSenseStrainZero(curve));
        // TenSense is called MatterSense since its 0.5, and so is its file.
        put("results.json", QByteArray(text).replace("tensense-results", "mattersense-results"));
        CHECK(tenSenseStrainZero(curve).has_value());

        TestCurve moved{{-0.0002, 0, 0.01}, {0, 40, 50}, "m"}, as = moved;
        countFrom(moved, -0.0002);
        CHECK(moved.strain[0] == 0 && near(moved.strain[1], 0.0002, 1e-12) && near(moved.strain[2], 0.0102, 1e-12));
        CHECK(moved.source == "m, its strains counted from -0.02 %, where its elastic line has no force");
        countFrom(as, std::nullopt);
        CHECK(as.strain[0] == -0.0002 && as.source == "m, its strains as they were read");
    }

    // box-plastic: the box (x 0 to 10) pulled 0.5 mm along x over 50
    // increments. An extensometer from x = 2 to x = 8 on its axis, the
    // force on Pulled (x = 10).
    const QString job = fixtures + "/calculix/box-plastic/tension";
    ResultsSeries series = gf::calculix::toSeries(gf::calculix::readFrd(job + ".frd"), "tension.frd", &error);
    gf::calculix::addSets(series, gf::calculix::readInpSets(job + ".inp"), "tension.inp");
    QTemporaryDir dir;
    const QString results = dir.filePath("results.vtkhdf");
    CHECK(writeVtkHdf(series, results, &error));
    const std::array<double, 3> a{2, 10, 15}, b{8, 10, 15};
    const TestCurve box = predictedCurve(results, "Pulled", a, b, &error);
    CHECK(error.isEmpty());
    CHECK(box.strain.size() == series.points.size() + 1);
    if (box.strain.size() == series.points.size() + 1) {
        CHECK(box.strain[0] == 0 && box.force[0] == 0);
        for (size_t k = 0; k < series.points.size(); ++k) {
            vtkUnstructuredGrid *g = series.points[k].grid;
            vtkDataArray *u = g->GetPointData()->GetArray("DISP");
            vtkDataArray *s = g->GetPointData()->GetArray("STRESS");
            // The answer from the fields themselves: the stretch is uniform
            // (ux = 0.05 x at the end), so the gauge's strain is the end's
            // ux over 10; the force is the true sxx times the deformed
            // section, (20 + uy at y = 20) by (30 + uz at z = 30).
            double ux = 0, uy = 0, uz = 0, sxx = 0;
            for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
                double x[3];
                g->GetPoint(p, x);
                if (x[0] == 10)
                    ux = u->GetComponent(p, 0);
                if (x[1] == 20)
                    uy = u->GetComponent(p, 1);
                if (x[2] == 30)
                    uz = u->GetComponent(p, 2);
            }
            sxx = s->GetComponent(0, 0);
            const double strain = ux / 10, force = sxx * (20 + uy) * (30 + uz);
            if (!near(box.strain[k + 1], strain, 1e-5) || !near(box.force[k + 1], force, 2e-4)) {
                std::printf("  increment %zu: strain %.8g (%.8g), force %.8g (%.8g)\n", k + 1, box.strain[k + 1],
                            strain, box.force[k + 1], force);
                CHECK(false);
                break;
            }
        }
        CHECK(near(box.strain.back(), 0.05, 1e-5));
    }
    // A group named with letters and brackets VTK's node names drop, as the
    // deck writes it (spaces and commas to "_"): found by its own name
    // (review 2026-11-28: not found). And a set VTK would give the same
    // node name, "Dragen_nde", kept apart: one node of Pulled's only.
    {
        ResultsSeries named = series;
        for (NamedSet &set : named.sets)
            if (set.name == "Pulled")
                set.name = "Dragen_(\u00e4nde)";
        const auto pulled = std::find_if(series.sets.begin(), series.sets.end(),
                                         [](const NamedSet &n) { return n.name == "Pulled"; });
        CHECK(pulled != series.sets.end());
        if (pulled != series.sets.end())
            named.sets.insert(named.sets.begin(), NamedSet{"Dragen_nde", true, {pulled->members.front()}});
        const QString file = dir.filePath("named.vtkhdf");
        CHECK(writeVtkHdf(named, file, &error));
        const TestCurve found = predictedCurve(file, QString::fromUtf8("Dragen (\u00e4nde)"), a, b, &error);
        CHECK(error.isEmpty());
        CHECK(found.force.size() == box.force.size() && !found.force.empty()
              && found.force.back() == box.force.back());
        const TestCurve one = predictedCurve(file, "Dragen_nde", a, b, &error);
        CHECK(error.isEmpty());
        CHECK(!one.force.empty() && !box.force.empty() && std::abs(one.force.back()) < std::abs(box.force.back()) / 2);
    }

    // A file written before blocks carried their sets' names: a set found
    // by its node name, VTK's of the name asked for.
    {
        vtkNew<vtkDataAssembly> assembly;
        assembly->SetRootNodeName("Results");
        assembly->AddDataSetIndex(assembly->AddNode("Model"), 0);
        const int sets = assembly->AddNode("NodeSets");
        assembly->AddDataSetIndex(assembly->AddNode("Dragen_nde", sets), 1);
        vtkNew<vtkPartitionedDataSetCollection> c;
        c->SetNumberOfPartitionedDataSets(2);
        vtkNew<vtkUnstructuredGrid> model, set;
        c->SetPartition(0, 0, model);
        c->SetPartition(1, 0, set);
        c->SetDataAssembly(assembly);
        CHECK(setBlock(c, true, QString::fromUtf8("Dragen_(\u00e4nde)")) == set.Get());
        CHECK(setBlock(c, true, "Pulled") == nullptr);
        CHECK(setBlock(c, false, QString::fromUtf8("Dragen_(\u00e4nde)")) == nullptr);
    }

    // A results file read back is checked against what was written: the
    // model's points and each set, found by its own name, with all its
    // members (2026-12-08: HDF5 refused a set's link and the writer said
    // the file was written).
    {
        auto points = vtkSmartPointer<vtkPoints>::New();
        for (int i = 0; i < 3; ++i)
            points->InsertNextPoint(i, 0, 0);
        auto whole = vtkSmartPointer<vtkUnstructuredGrid>::New();
        whole->SetPoints(points);
        ResultsSeries written;
        written.points.push_back({1.0, whole, {}});
        written.sets = {{"A", true, {0}}, {"B", true, {1, 2}}};
        auto blockOf = [](const char *name, int members) {
            auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
            auto p = vtkSmartPointer<vtkPoints>::New();
            for (vtkIdType i = 0; i < members; ++i) {
                p->InsertNextPoint(double(i), 0, 0);
            }
            g->SetPoints(p);
            for (vtkIdType i = 0; i < members; ++i)
                g->InsertNextCell(VTK_VERTEX, 1, &i);
            vtkNew<vtkStringArray> n;
            n->SetName("set name");
            n->InsertNextValue(name);
            g->GetFieldData()->AddArray(n);
            return g;
        };
        auto read = [&](vtkUnstructuredGrid *model, const std::vector<std::pair<const char *, int>> &sets) {
            vtkNew<vtkDataAssembly> assembly;
            assembly->SetRootNodeName("Results");
            assembly->AddDataSetIndex(assembly->AddNode("Model"), 0);
            const int parent = assembly->AddNode("NodeSets");
            auto c = vtkSmartPointer<vtkPartitionedDataSetCollection>::New();
            c->SetNumberOfPartitionedDataSets(unsigned(sets.size() + 1));
            c->SetPartition(0, 0, model);
            for (size_t k = 0; k < sets.size(); ++k) {
                assembly->AddDataSetIndex(assembly->AddNode(sets[k].first, parent), unsigned(k + 1));
                c->SetPartition(unsigned(k + 1), 0, blockOf(sets[k].first, sets[k].second));
            }
            c->SetDataAssembly(assembly);
            return c;
        };
        CHECK(missingFrom(read(whole, {{"A", 1}, {"B", 2}}), written).isEmpty());
        CHECK(missingFrom(read(whole, {{"A", 1}}), written) == "the node set \"B\" is not in it");
        CHECK(missingFrom(read(whole, {{"A", 1}, {"B", 1}}), written) == "the node set \"B\" holds 1 of its 2 members");
        auto fewer = vtkSmartPointer<vtkUnstructuredGrid>::New();
        fewer->SetPoints(blockOf("x", 2)->GetPoints());
        CHECK(missingFrom(read(fewer, {{"A", 1}, {"B", 2}}), written) == "the model holds 2 of its 3 points");
        CHECK(missingFrom(nullptr, written) == "the model is not in it");
    }

    // Faults said: a set not there, a gauge point outside the part.
    predictedCurve(results, "Nothing", a, b, &error);
    CHECK(error == "no node set \"Nothing\" in the results");
    predictedCurve(results, "Pulled", {50, 10, 15}, b, &error);
    CHECK(error == "the extensometer's point (50, 10, 15) is outside the part");

    // The comparison: measured F = 1000 e; predicted 1 % over at 0.01, 2 %
    // under at 0.02, and one point beyond the measured strains.
    const TestCurve measured{{0, 0.005, 0.015, 0.03}, {0, 5, 15, 30}, "m"};
    const TestCurve predicted{{0, 0.01, 0.02, 0.05}, {0, 10.1, 19.6, 50}, "p"};
    const CurveComparison c = compareCurves(measured, predicted);
    CHECK(c.points.size() == 2 && c.outside == 1);
    if (c.points.size() == 2) {
        CHECK(near(c.points[0].measured, 10, 1e-12) && near(c.points[0].difference(), 0.01, 1e-9));
        CHECK(near(c.points[1].measured, 20, 1e-12) && near(c.points[1].difference(), -0.02, 1e-9));
    }
    CHECK(comparisonWords(c) == "predicted against measured, at 2 strains from 1 % to 2 %: at most 2 % apart "
                                "(under, at 2 %), 1.5 % on average; 1 predicted point beyond the measured "
                                "strains, not compared");
    // The first time the measured strain reaches a value: a curve that
    // goes back (unloading) is not read twice.
    // At 0.015: 15 on the way up, not 11.25 on the way back.
    const TestCurve back{{0, 0.02, 0.01, 0.03}, {0, 20, 5, 30}, "m"};
    const CurveComparison once = compareCurves(back, TestCurve{{0.015}, {15}, "p"});
    CHECK(once.points.size() == 1 && near(once.points[0].measured, 15, 1e-12));
    // A measured curve that starts above the strain asked is not
    // extrapolated back to it.
    const CurveComparison above = compareCurves(TestCurve{{0.02, 0.03}, {20, 30}, "m"}, TestCurve{{0.01}, {10}, "p"});
    CHECK(above.points.empty() && above.outside == 1);
    // Where the test measured no force there is no share of it to be apart by.
    const CurveComparison none = compareCurves(TestCurve{{0, 0.01, 0.02}, {0, 0, 10}, "m"}, TestCurve{{0.01, 0.02}, {1, 11}, "p"});
    CHECK(none.points.size() == 1 && none.forceless == 1);
    CHECK(comparisonWords(none) == "predicted against measured, at 1 strain from 2 % to 2 %: at most 10 % apart (over, at 2 %), 10 % on "
                                   "average; 1 predicted point where the test measured no force, not compared");

    // A comparison kept in a study (kind "compare") run on a solve's
    // results: the curves, the words, and its CSV in the compare step's
    // own folder, under the solve's run number.
    {
        QTemporaryDir study;
        const QString from = fixtures + "/studies/box-tension";
        for (const char *f : {"study.json", "box.step"})
            QFile::copy(from + "/" + f, study.filePath(f));
        QString id;
        CHECK(addComparison(study.path(), fixtures + "/tensense/Zx3.vtp", "Pulled", a, b, 4, &id, &error));
        const Study s = readStudy(study.path(), &error);
        CHECK(error.isEmpty());
        const StudyStep *step = s.step(id);
        CHECK(step);
        if (step) {
            const ComparisonRun run = runComparison(s, *step, results, 3, &error);
            CHECK(error.isEmpty());
            CHECK(run.measured.strain.size() == 1906 && run.predicted.strain.size() == series.points.size() + 1);
            // Its zero kept in the study, and still there once the gauge is changed.
            CHECK(near(step->parameters["strainZero"].toDouble(), -0.00022596234999686422, 1e-12));
            CHECK(near(run.measured.strain.front(), -0.0002301 + 0.00022596234999686422, 1e-9));
            CHECK(setComparison(study.path(), id, "Pulled", a, b, 2, &error));
            const Study changed = readStudy(study.path(), &error);
            CHECK(changed.step(id) && near(changed.step(id)->parameters["strainZero"].toDouble(), -0.00022596234999686422, 1e-12));
            CHECK(run.words == comparisonWords(compareCurves(run.measured, run.predicted)));
            CHECK(run.predicted.source.contains("its force times 4"));
            CHECK(run.file == QDir(study.path()).filePath("steps/" + id + "/runs/3/compare.csv"));
            CHECK(QFile::exists(run.file));
        }
    }
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
