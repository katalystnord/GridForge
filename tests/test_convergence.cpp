// The mesh convergence check's arithmetic (core/Convergence), on values
// whose answer is known: f(h) = 10 + 2 h^2 is second order and 10 at
// h = 0, sampled at h = 2.25, 1.5 and 1 (r = 1.5).

#include "core/Convergence.h"

#include "core/ResultsSeries.h"

#include <QFile>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <vtkDoubleArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkUnstructuredGrid.h>

#include <cmath>
#include <cstdio>

using namespace gf::core;

namespace {
int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)
bool near(double a, double b) { return std::abs(a - b) <= 1e-9 * std::max(1.0, std::abs(b)); }
double f(double h) { return 10 + 2 * h * h; }
} // namespace

// A study meshed finer throughout: its mesh steps' `finer` multiplied, the
// wall layers' first thickness divided; nothing else touched.
void a_study_is_made_finer_with_its_wall_layers()
{
    const QJsonObject study = QJsonDocument::fromJson(R"({"setup": {"units": "mm-N-s"}, "steps": [
        {"id": "part", "kind": "input", "file": "part.step"},
        {"id": "a", "kind": "mesh", "parameters": {"maxSize": 24, "finer": 2,
            "layers": {"on": ["Wall"], "firstThickness": 0.3, "count": 4}}},
        {"id": "b", "kind": "mesh", "parameters": {"maxSize": 5}},
        {"id": "s", "kind": "solve", "parameters": {"kind": "fluid.incompressible.steady"}}]})").object();
    const QJsonArray was = study["steps"].toArray(), now = gf::core::finerStudy(study, 1.5)["steps"].toArray();
    const QJsonObject a = now[1].toObject()["parameters"].toObject(), b = now[2].toObject()["parameters"].toObject();
    CHECK(a["finer"].toDouble() == 3 && a["maxSize"].toDouble() == 24);
    CHECK(std::abs(a["layers"].toObject()["firstThickness"].toDouble() - 0.2) < 1e-15);
    CHECK(a["layers"].toObject()["count"].toInt() == 4);
    CHECK(b["finer"].toDouble() == 1.5 && !b.contains("layers"));
    CHECK(now[0] == was[0] && now[3] == was[3]);
    // A turbulent flow's first layer stays: its thickness is what the wall
    // law wants, and thinner it leaves the law's range (review 2026-12-23).
    QJsonObject turbulent = study;
    turbulent["setup"] = QJsonObject{
        {"steps", QJsonArray{QJsonObject{{"name", "Flow"}, {"kind", "flow"}, {"turbulence", "k-omega SST"}}}}};
    const QJsonArray kept = gf::core::finerStudy(turbulent, 1.5)["steps"].toArray();
    int layered = 0;
    for (int k = 0; k < kept.size(); ++k) {
        const QJsonObject p = kept[k].toObject()["parameters"].toObject(), q = was[k].toObject()["parameters"].toObject();
        if (!q.contains("layers"))
            continue;
        ++layered;
        CHECK(p["layers"] == q["layers"] && p["finer"].toDouble() == 1.5 * q["finer"].toDouble(1));
    }
    CHECK(layered > 0);
    CHECK(gf::core::finerStudy(study, 1) == study);
}

// A flow's values: the drop, and each wall's force by its size (3-4-0 is
// 5); none from a flow that had not converged, or from a solve of a part.
void a_flows_values_are_its_drop_and_the_forces_on_its_walls()
{
    QJsonObject flow = QJsonDocument::fromJson(R"({"converged": true, "pressure drop": 0.002, "pressure unit": "MPa",
        "force unit": "N", "forces": [{"on": "Sphere", "force": [3, -4, 0]}]})").object();
    QString error;
    const std::vector<gf::core::FlowValue> v = gf::core::flowValues({{"flow", flow}}, &error);
    CHECK(error.isEmpty() && v.size() == 2);
    CHECK(v.size() == 2 && v[0].quantity == "pressure drop" && v[0].unit == "MPa" && v[0].value == 0.002);
    CHECK(v.size() == 2 && v[1].quantity == "force on Sphere" && v[1].unit == "N" && v[1].value == 5);
    flow["converged"] = false;
    CHECK(gf::core::flowValues({{"flow", flow}}, &error).empty() && error.contains("had not converged"));
    CHECK(gf::core::flowValues({}, &error).empty() && !error.isEmpty());
    // How its mesh sat at the walls, said for each mesh; nothing for a
    // laminar flow or a part.
    CHECK(gf::core::wallDistanceWords({{"flow", flow}}).isEmpty() && gf::core::wallDistanceWords({}).isEmpty());
    flow["y+"] = QJsonDocument::fromJson(R"([{"on": "Wall", "least": 29.6, "most": 61.24, "average": 33.96},
        {"on": "Rod", "least": 1, "most": 3, "average": 2}])").array();
    CHECK(gf::core::wallDistanceWords({{"flow", flow}}) == "y+ 34 on Wall (29.6 to 61.2), 2 on Rod (1 to 3)");
}

// Meshes all but the same tell nothing: neither that a value settles (three
// equal ones were "the same on all three meshes") nor that it does not.
static void meshes_too_alike_give_no_verdict()
{
    for (const auto &[coarse, medium, fine] : {std::array{5.0, 5.0, 5.0}, std::array{0.054778, 0.054806, 0.054431},
                                              std::array{12.25, 11.5, 11.0}}) {
        const Convergence c = convergence(coarse, medium, fine, 1.0, 1.038);
        CHECK(c.kind == Convergence::Kind::TooAlike && !c.settles());
    }
    CHECK(convergence(5, 5, 5, 1.5, 1.05).kind == Convergence::Kind::TooAlike);
    CHECK(convergence(5, 5, 5, 1.1, 1.1).kind == Convergence::Kind::Unchanged);
    const QString words = gf::core::convergenceWords("pressure drop", "MPa", 5, 5, 5, 1.0, 1.038, true);
    std::printf("  (%s)\n", qPrintable(words));
    CHECK(words.contains("cannot tell") && words.contains("1.00 and 1.04") && !words.contains("same on all"));
}

int main()
{
    meshes_too_alike_give_no_verdict();
    a_study_is_made_finer_with_its_wall_layers();
    a_flows_values_are_its_drop_and_the_forces_on_its_walls();
    // Converging: order 2, 10 at zero size; R = 2.5 / 5.625; the band
    // 1.25 * (2.5 / 12) / (1.5^2 - 1).
    const Convergence c = convergence(f(2.25), f(1.5), f(1), 1.5, 1.5);
    CHECK(c.kind == Convergence::Kind::Converging);
    CHECK(near(c.order, 2));
    CHECK(near(c.extrapolated, 10));
    CHECK(near(c.ratio, 2.5 / 5.625));
    CHECK(near(c.band, 1.25 * (2.5 / 12) / 1.25));
    // From below as well as above: -f converges to -10.
    const Convergence below = convergence(-f(2.25), -f(1.5), -f(1), 1.5, 1.5);
    CHECK(below.kind == Convergence::Kind::Converging && near(below.extrapolated, -10) && near(below.order, 2));
    // First order: 10 + h.
    const Convergence first = convergence(12.25, 11.5, 11, 1.5, 1.5);
    CHECK(first.kind == Convergence::Kind::Converging && near(first.order, 1) && near(first.extrapolated, 10));
    // Unequal steps, as meshes give them: h = 2, 1.25, 1 (ratios 1.6 and
    // 1.25), the same second order and the same 10 at h = 0; the order
    // from f = f0 + C h^p itself, the band from the finest step.
    const Convergence unequal = convergence(f(2), f(1.25), f(1), 1.6, 1.25);
    CHECK(unequal.kind == Convergence::Kind::Converging);
    CHECK(std::abs(unequal.order - 2) < 1e-9);
    CHECK(std::abs(unequal.extrapolated - 10) < 1e-9);
    CHECK(near(unequal.band, 1.25 * (f(1.25) - f(1)) / f(1) / (1.25 * 1.25 - 1)));
    // A ratio from element counts: h as (volume / elements)^(1/3).
    CHECK(near(refinementRatio(1000, 8000), 2));
    // Hardly slowing: the coarse step (ratio 2) moved it only twice the fine
    // step (ratio 1.1), where any order above 0 asks for more than 7 times.
    CHECK(convergence(10, 10.2, 10.6, 2, 1.1).kind == Convergence::Kind::Diverging);
    CHECK(convergence(10, 10.2, 10.3, 2, 1.1).kind == Convergence::Kind::Climbing);
    // A peak that climbs nearly as much each time was "converging (order
    // 0.0), 2600 MPa at zero element size" (review 2026-12-23). Under order
    // 0.5 it is not converging (David, 2026-12-24); from there on it is.
    {
        const Convergence climbs = convergence(100, 150, 199, 1.5, 1.5);
        CHECK(climbs.kind == Convergence::Kind::Climbing && !climbs.settles());
        auto at = [](double order) {
            auto g = [&](double h) { return 10 - 5 * std::pow(h, order); };
            return convergence(g(2.25), g(1.5), g(1), 1.5, 1.5);
        };
        CHECK(at(0.49).kind == Convergence::Kind::Climbing);
        CHECK(at(0.51).kind == Convergence::Kind::Converging && at(0.51).settles());
        // Moves under 0.5 % are a node's scatter, whatever their order.
        CHECK(convergence(100, 100.3, 100.59, 1.5, 1.5).kind == Convergence::Kind::Scattered);
        CHECK(convergenceWords("force on Sphere", "N", 100, 150, 199, 1.5, 1.5, true)
              == "force on Sphere: 199 N on the finest mesh; NOT converging: it hardly slows with each finer mesh "
                 "(100, 150, 199 N; order 0.0, under 0.5). The meshes are still too coarse to tell where it settles: "
                 "start from a finer one");
        CHECK(convergenceWords("peak von Mises stress", "MPa", 100, 150, 199, 1.5, 1.5).contains("round the corner"));
    }
    // Faster than the elements can: a chance of three values, not a rate.
    // A plate's hole at order 7.3 was "within 1.1 %" of an answer 11.5 % away
    // (review 2026-12-26): the band is order 2's, times 3 for 1.25, and above
    // 5 % it does not settle.
    {
        const double r = std::pow(1.5, 7.3);
        const Convergence fast = convergence(100, 100 + 6 * r, 106 + 6 * r, 1.5, 1.5);
        CHECK(fast.kind == Convergence::Kind::Converging && fast.held && near(fast.order, 7.3));
        CHECK(near(fast.band, 3 * (6 / (106 + 6 * r)) / 1.25));
        CHECK(fast.band > 0.05 && !fast.settles());
        CHECK(convergenceWords("stress", "MPa", 100, 100 + 6 * r, 106 + 6 * r, 1.5, 1.5).contains("faster than the elements"));
        CHECK(!c.held && c.settles());
    }
    // Meshes 1.3 and then 1.5 apart: first order moves it more the second
    // time (10 + h at h = 1.95, 1.5, 1), and it converges all the same.
    {
        const Convergence uneven = convergence(11.95, 11.5, 11, 1.3, 1.5);
        CHECK(uneven.kind == Convergence::Kind::Converging && std::abs(uneven.order - 1) < 1e-9);
    }
    // An order above 10, which no element gives: said, not extrapolated.
    CHECK(convergence(10, 10.9, 11, 1.1, 2).kind == Convergence::Kind::Irregular);
    // Oscillating: up, then down.
    CHECK(convergence(10, 12, 11, 1.5, 1.5).kind == Convergence::Kind::Oscillating);
    // Diverging: a peak growing faster as the mesh is refined.
    const Convergence away = convergence(100, 150, 250, 1.5, 1.5);
    CHECK(away.kind == Convergence::Kind::Diverging && near(away.ratio, 2));
    // The same to the digits on every mesh.
    CHECK(convergence(5, 5, 5, 1.5, 1.5).kind == Convergence::Kind::Unchanged);
    // Changed only on the last mesh: no order to find (the coarse two
    // agree), so not called converging.
    CHECK(convergence(5, 5, 6, 1.5, 1.5).kind == Convergence::Kind::Diverging);
    // The hot tube's peak stress (examples/tube-heat at 4 mm, ccx 2.23): it
    // moves 0.1 % each time, a node's scatter and no sharp corner's growth.
    {
        const Convergence tube = convergence(281.782, 282.092, 282.404, 1.665, 1.345);
        CHECK(tube.kind == Convergence::Kind::Scattered && tube.settles() && !away.settles());
        const QString words = convergenceWords("stress", "MPa", 281.782, 282.092, 282.404, 1.665, 1.345);
        CHECK(words == "stress: 282.4 MPa on the finest mesh; it moves by 0.11 % at most between the meshes (281.78, "
                       "282.09, 282.4 MPa), with no steady trend to extrapolate");
        CHECK(convergence(5, 5, 5.01, 1.5, 1.5).kind == Convergence::Kind::Scattered);
        // Both moves small, or it is growth: 0.4 %, then 0.9 %.
        CHECK(convergence(100, 100.4, 101.3, 1.5, 1.5).kind == Convergence::Kind::Diverging);
    }

    CHECK(convergenceWords("largest displacement", "mm", f(2.25), f(1.5), f(1), 1.5, 1.5)
          == "largest displacement: 12 mm on the finest mesh; converging (order 2.0), 10 mm at zero element size, "
             "the finest mesh within 21 % of it (grid convergence index)");
    // A flow's drop or drag has no corner to blame: finer meshes, or more
    // room round the body, are what is left to try.
    CHECK(convergenceWords("force on Sphere", "N", 100, 150, 250, 1.5, 1.5, true)
          == "force on Sphere: 250 N on the finest mesh; NOT converging: it moves more with each finer mesh "
             "(100, 150, 250 N). The meshes are still too coarse to tell where it settles: start from a finer one");
    CHECK(convergenceWords("peak von Mises stress", "MPa", 100, 150, 250, 1.5, 1.5)
          == "peak von Mises stress: 250 MPa on the finest mesh; NOT converging: it moves more with each finer "
             "mesh (100, 150, 250 MPa). Either the meshes are still too coarse where it peaks, as round a "
             "hole or a fillet: mesh finer there (Refine by Error does). Or it peaks at a sharp corner, or at "
             "a load or support on an edge or a point, and grows without end: read the result away from "
             "there, or round the corner");
    CHECK(convergenceWords("largest displacement", "mm", 10, 12, 11, 1.5, 1.5)
          == "largest displacement: 11 mm on the finest mesh; oscillating (10, 12, 11 mm): no order to "
             "extrapolate with; the finest two differ by 9.1 %");
    CHECK(convergenceWords("largest displacement", "mm", 10, 10.9, 11, 1.1, 2)
          == "largest displacement: 11 mm on the finest mesh; settling (10, 10.9, 11 mm), but not at a steady "
             "rate: no order to extrapolate with; the finest two differ by 0.91 %");
    CHECK(convergenceWords("largest displacement", "mm", 5, 5, 5, 1.5, 1.5)
          == "largest displacement: 5 mm on the finest mesh; the same on all three meshes");
    // The peaks of a results file's last time point: two increments, the
    // second's largest displacement 5 (3, 4, 0) and von Mises 250.
    {
        ResultsSeries series;
        for (int k = 1; k <= 2; ++k) {
            auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
            vtkNew<vtkPoints> pts;
            for (int i = 0; i < 4; ++i)
                pts->InsertNextPoint(i == 1, i == 2, i == 3);
            g->SetPoints(pts);
            const vtkIdType tet[4] = {0, 1, 2, 3};
            g->InsertNextCell(VTK_TETRA, 4, tet);
            vtkNew<vtkDoubleArray> disp;
            disp->SetName("DISP");
            disp->SetNumberOfComponents(3);
            vtkNew<vtkDoubleArray> mises;
            mises->SetName("von Mises stress (derived)");
            for (int i = 0; i < 4; ++i) {
                const double d[3] = {i == 2 ? 3.0 * k / 2 : 0.1, i == 2 ? 4.0 * k / 2 : 0.0, 0};
                disp->InsertNextTuple(d);
                mises->InsertNextValue(i == 3 ? 125.0 * k : 10.0);
            }
            g->GetPointData()->AddArray(disp);
            g->GetPointData()->AddArray(mises);
            vtkNew<vtkDoubleArray> temperature;
            temperature->SetName("NDTEMP");
            for (int i = 0; i < 4; ++i)
                temperature->InsertNextValue(293.15 + 20 * i);
            g->GetPointData()->AddArray(temperature);
            series.points.push_back({double(k), g});
        }
        QTemporaryDir dir;
        QString error;
        const QString path = dir.filePath("results.vtkhdf");
        CHECK(writeVtkHdf(series, path, &error));
        const ResultPeaks peaks = resultPeaks(path);
        CHECK(peaks.error.isEmpty());
        CHECK(std::abs(peaks.displacement - 5) < 1e-6);
        CHECK(std::abs(peaks.vonMises - 250) < 1e-4);
        CHECK(std::abs(peaks.temperatures - 60) < 1e-4);
        CHECK(!resultPeaks(dir.filePath("none.vtkhdf")).error.isEmpty());
    }
    // A study's check read back, and told from one made before the study,
    // or a file it names, was changed.
    {
        QTemporaryDir dir;
        const QString study = dir.filePath("part");
        CHECK(QDir().mkpath(study));
        auto write = [](const QString &path, const QByteArray &text) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(text) == text.size();
        };
        const QByteArray asked = R"({"setup": {"materials": {"S": {"card": "S.FCMat"}}}, "steps": [{"file": "part.step"}]})";
        CHECK(write(study + "/study.json", asked) && write(study + "/part.step", "one") && write(study + "/S.FCMat", "steel"));
        CHECK(readMeshCheck(study).verdicts.empty());
        CHECK(meshCheckFolder(study) == dir.filePath("part-mesh-check"));
        CHECK(QDir().mkpath(meshCheckFolder(study)));
        const QString of = studyFingerprint(study, QJsonDocument::fromJson(asked).object());
        CHECK(write(meshCheckFolder(study) + "/convergence.json",
                    QJsonDocument(QJsonObject{{"verdicts", QJsonObject{{"a", "a: settles"}, {"b", "b: does not"}}},
                                              {"settles", QJsonObject{{"a", true}, {"b", false}}},
                                              {"fingerprint", of}}).toJson()));
        const MeshCheck check = readMeshCheck(study);
        CHECK(check.current && check.verdicts.size() == 2);
        CHECK(check.verdicts.size() == 2 && check.verdicts[0].words == "a: settles" && check.verdicts[0].settles
              && !check.verdicts[1].settles);
        CHECK(write(study + "/S.FCMat", "brass"));
        CHECK(!readMeshCheck(study).current && readMeshCheck(study).verdicts.size() == 2);
        CHECK(write(study + "/S.FCMat", "steel") && readMeshCheck(study).current);
        CHECK(write(study + "/study.json", R"({"setup": {}, "steps": [{"file": "part.step"}]})"));
        CHECK(!readMeshCheck(study).current);
        // A file of values place by place is of the study too: another scan under the same name is another study.
        const QJsonObject mapped = QJsonDocument::fromJson(R"({"setup": {"mapped": {"Block": {"file": "scan.vti"}}}})").object();
        CHECK(write(study + "/scan.vti", "one"));
        const QString first = studyFingerprint(study, mapped);
        CHECK(write(study + "/scan.vti", "two") && studyFingerprint(study, mapped) != first);
        CHECK(write(study + "/scan.vti", "one") && studyFingerprint(study, mapped) == first);
    }
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
