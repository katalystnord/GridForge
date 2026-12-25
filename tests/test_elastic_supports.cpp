// Elastic supports (study spec 4.6): what is read, refused, written for ccx and
// shown, and, with "--solved GF_STUDY EXAMPLES OUT", by the real ccx: a beam on an
// elastic bed, a pad, a bounce, a tube in a springy surround and a warm pad.

#include "core/LoadChoice.h"
#include "core/StudyEdit.h"
#include "calculix/FrequencyResponse.h"
#include "calculix/DeckWriter.h"
#include "core/Setup.h"
#include "core/Study.h"
#include "core/StudyOutline.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkFieldData.h>
#include <vtkHDFReader.h>
#include <vtkInformation.h>
#include <vtkNew.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkTetra.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <vector>

using namespace gf::calculix;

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
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

const QString kBed = QString(GF_EXAMPLES) + "/elastic-bed";

QJsonObject studyAt(const QString &folder)
{
    QFile f(folder + "/study.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
}

// A study's set-up with other supports, steps or values.
QJsonObject with(QJsonObject study, const QString &key, const QJsonValue &value)
{
    QJsonObject setup = study["setup"].toObject();
    setup[key] = value;
    study["setup"] = setup;
    return study;
}

QJsonArray onSprings(const QString &group, double stiffness, QJsonArray supports)
{
    QJsonArray out;
    for (const QJsonValue &s : supports)
        if (!s.toObject().contains("elastic"))
            out << s;
    out << QJsonObject{{"group", group}, {"elastic", QJsonObject{{"stiffness", stiffness}}}};
    return out;
}

QJsonArray supportsOf(const QJsonObject &study) { return study["setup"].toObject()["supports"].toArray(); }

// The beam pressed from above by 5 MPa: its groups with "Over".
QJsonObject pad()
{
    QJsonObject study = studyAt(kBed), groups = study["setup"].toObject()["groups"].toObject();
    groups["Over"] = QJsonObject{{"faces", QJsonArray{6}}};
    const auto pressed = [](const char *name, double p) {
        return QJsonObject{{"name", name}, {"kind", "static"}, {"loads", QJsonArray{QJsonObject{{"group", "Over"}, {"pressure", p}}}}, {"output", QJsonArray{"displacement"}}};
    };
    QJsonObject second = pressed("Half", 2.5);
    second["replace"] = true;
    return with(with(study, "groups", groups), "steps", QJsonArray{pressed("Whole", 5), second});
}

CASE(an_elastic_support_is_read_and_checked)
{
    QString error;
    const QJsonObject study = studyAt(kBed);
    auto read = [&](const QJsonObject &support) {
        gf::core::readSetup(with(study, "supports", QJsonArray{support})["setup"].toObject(), &error);
        return error;
    };
    const gf::core::Setup setup = gf::core::readSetup(study["setup"].toObject(), &error);
    CHECK(error.isEmpty() && setup.supports.size() == 3 && setup.supports[2].elastic == 11.2 && !setup.supports[0].elastic);
    for (double k : {0.0, -1.0})
        CHECK(read({{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", k}}}}).startsWith("supports[0].elastic.stiffness: a number above 0"));
    CHECK(read({{"group", "Under"}, {"elastic", QJsonObject{}}}).startsWith("supports[0].elastic.stiffness"));
    CHECK(read({{"group", "Under"}, {"fixed", true}, {"elastic", QJsonObject{{"stiffness", 1}}}}).contains("stands alone"));
    CHECK(read({{"group", "Under"}}) == "supports[0]: says neither fixed, symmetry, elastic nor a displacement");
    QJsonArray steps = study["setup"].toObject()["steps"].toArray();
    QJsonObject step = steps[0].toObject();
    step["supports"] = QJsonArray{QJsonObject{{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", 1}}}}};
    gf::core::readSetup(with(study, "steps", QJsonArray{step})["setup"].toObject(), &error);
    CHECK(error.startsWith("steps[0].supports[0].elastic: an elastic support is there from the start"));
}

CASE(springs_are_written_at_the_faces_points)
{
    QString error;
    const gf::core::Setup setup = gf::core::readSetup(pad()["setup"].toObject(), &error);
    CHECK(error.isEmpty());
    for (int order : {1, 2}) {
        gf::core::ResultsSeries mesh = gf::mesh::meshStep(kBed + "/beam.step", gf::mesh::Recipe{10, order}, &error);
        gf::mesh::addGroupSets(mesh, setup, &error);
        const QString deck = analysisInp(setup, mesh, "mesh.inp", &error);
        CHECK(error.isEmpty());
        // Every equation's roots, squared and summed over its own nodes' shares,
        // come to the stiffness times the area: 11.2 x 200 x 10.
        double sum = 0;
        int springs = 0;
        const QStringList lines = deck.split('\n');
        for (qsizetype i = 0; i < lines.size(); ++i) {
            if (lines[i] != "*EQUATION")
                continue;
            ++springs;
            const int terms = lines[i + 1].toInt();
            QStringList words;
            for (qsizetype k = i + 2; words.size() < 3 * terms; ++k) {
                CHECK(lines[k].split(", ").size() <= 12);
                words << lines[k].split(", ");
            }
            CHECK(words.size() == 3 * terms && words[1] == "1" && words[2] == "-1");
            double root = 0;
            for (int t = 1; t < terms; ++t) {
                CHECK(words[3 * t + 1] == "3");  // the bed is square to z
                root += words[3 * t + 2].toDouble();
            }
            sum += root * root;
        }
        CHECK(springs > 0 && std::abs(sum - 11.2 * 2000) < 1e-6 * 22400);
        CHECK(deck.contains("*SPRING, ELSET=GFSPRING\n1\n1.\n") && deck.count("*ELEMENT, TYPE=SPRING1") == 1);
        // Held again where a step replaces what is held.
        CHECK(deck.count("GFSPRINGS, 2, 3\n") == 2 && !deck.contains("GFSPRINGS, 11"));
    }
}

CASE(an_elastic_support_is_shown_and_edited)
{
    QString error;
    gf::core::LoadChoice choice;
    choice.kind = gf::core::LoadChoice::Kind::Elastic;
    choice.group = "Under";
    CHECK(gf::core::entryOf(choice, &error).isEmpty() && error == "an elastic support needs a stiffness above 0");
    choice.magnitude = 3;
    const QJsonObject entry = gf::core::entryOf(choice, &error);
    CHECK(entry == (QJsonObject{{"group", "Under"}, {"elastic", QJsonObject{{"stiffness", 3}}}}));
    CHECK(gf::core::choiceOf(entry, true).kind == choice.kind && gf::core::choiceOf(entry, true).magnitude == 3);
    QTemporaryDir dir;
    for (const char *name : {"beam.step", "study.json"})
        CHECK(QFile::copy(kBed + "/" + name, dir.filePath(name)));
    gf::core::Study study = gf::core::readStudy(dir.path(), &error);
    const auto fields = gf::core::editableFields(study, "support:2");
    CHECK(fields.size() == 1 && fields[0].name == "stiffness" && fields[0].value == 11.2 && fields[0].unit == "MPa/mm");
    CHECK(gf::core::editStudy(dir.path(), "support:2", {{"stiffness", 20.0}}, &error) && error.isEmpty());
    study = gf::core::readStudy(dir.path(), &error);
    CHECK(study.setup.supports[2].elastic == 20.0);
    QStringList said;
    for (const auto &item : gf::core::studyOutline(study))
        for (const auto &child : item.children)
            said << child.title + ": " + child.detail;
    CHECK(said.contains("Elastic: Under: gives 20 MPa at 1 mm, across the faces"));
    CHECK(gf::core::addItem(dir.path(), "supports", entry, &error) == "support:3");
}

// Solved by the real ccx.

struct Solved {
    QJsonObject report;
    vtkSmartPointer<vtkHDFReader> reader;
    vtkUnstructuredGrid *at(double time)
    {
        reader->UpdateTimeStep(time);
        auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
        return c ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(0, 0)) : nullptr;
    }
};

Solved solve(const QString &gfStudy, const QString &from, const QString &part, const QString &to, const QJsonObject &study)
{
    QDir(to).removeRecursively();
    QDir().mkpath(to);
    QFile file(to + "/study.json");
    CHECK(QFile::copy(from + "/" + part, to + "/" + part) && file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(study).toJson()) > 0);
    file.close();
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(gfStudy, {"run", to});
    CHECK(p.waitForFinished(500000));
    std::printf("%s\n", p.readAll().constData());
    CHECK(p.exitCode() == 0);
    Solved s;
    QFile json(to + "/steps/solve/runs/1/results/results.json");
    CHECK(json.open(QIODevice::ReadOnly));
    s.report = QJsonDocument::fromJson(json.readAll()).object();
    s.reader = vtkSmartPointer<vtkHDFReader>::New();
    s.reader->SetFileName((to + "/steps/solve/runs/1/results/results.vtkhdf").toUtf8().constData());
    s.reader->UpdateInformation();
    return s;
}

// The least and the most of `of` (a point, its movement) over the points `where`.
struct Range {
    double least = 1e300, most = -1e300;
};
Range over(vtkUnstructuredGrid *g, const std::function<bool(const double *)> &where, const std::function<double(const double *, const double *)> &of)
{
    Range r;
    vtkDataArray *u = g ? g->GetPointData()->GetArray("DISP") : nullptr;
    CHECK(u);
    for (vtkIdType p = 0; u && p < g->GetNumberOfPoints(); ++p) {
        double x[3], d[3];
        g->GetPoint(p, x);
        u->GetTuple(p, d);
        if (where(x)) {
            r.least = std::min(r.least, of(x, d));
            r.most = std::max(r.most, of(x, d));
        }
    }
    return r;
}

bool near(const Range &r, double by, double share) { return std::abs(r.least / by - 1) < share && std::abs(r.most / by - 1) < share; }

int solved(const QString &gfStudy, const QString &examples, const QString &out)
{
    const auto down = [](const double *, const double *d) { return d[2]; };
    const auto under = [](const double *x) { return x[2] < 1e-6; };
    const auto above = [](const double *x) { return x[2] > 10 - 1e-6; };
    const QString bed = examples + "/elastic-bed";
    const QJsonObject beam = studyAt(bed);

    // A beam on an elastic bed (Winkler's), with its shear (Timoshenko's), 400 mm
    // long, pressed by 1000 N at its middle: its equations solved by Ritz's method.
    Solved s = solve(gfStudy, bed, "beam.step", out + "/beam", beam);
    const Range middle = over(s.at(1), [&](const double *x) { return under(x) && x[0] < 1e-6; }, down);
    const Range end = over(s.at(1), [&](const double *x) { return under(x) && x[0] > 200 - 1e-6; }, down);
    std::printf("the middle goes down %g to %g mm, by hand 0.0907; the end up %g to %g, by hand 0.00426\n", -middle.most, -middle.least, end.least, end.most);
    CHECK(near(middle, -0.0907, 0.01) && near(end, 0.00426, 0.01));

    // Pressed evenly it sinks by the pressure over the stiffness, and its top by
    // p h / E more; half of that by half the pressure, in a step that replaces the first.
    s = solve(gfStudy, bed, "beam.step", out + "/pad", pad());
    for (int k : {1, 2}) {
        CHECK(near(over(s.at(k), under, down), -5 / 11.2 / k, 1e-5));
        CHECK(near(over(s.at(k), above, down), -(5 / 11.2 + 50.0 / 210000) / k, 1e-5));
    }

    // On soft springs it bounces whole, at sqrt(k / (rho h)) / 2 pi.
    const QJsonObject soft = with(with(beam, "supports", onSprings("Under", 0.1, supportsOf(beam))), "steps",
                                  QJsonArray{QJsonObject{{"name", "Bounces"}, {"kind", "frequency"}, {"modes", 2}, {"output", QJsonArray{"displacement"}}}});
    solve(gfStudy, bed, "beam.step", out + "/soft", soft);
    QFile dat(out + "/soft/steps/solve/runs/1/work/job.dat");
    QString error;
    CHECK(dat.open(QIODevice::ReadOnly));
    const std::vector<double> f = naturalFrequencies(QString::fromLatin1(dat.readAll()), &error);
    const double bounce = std::sqrt(0.1 / 7.85e-8) / (2 * std::numbers::pi);
    std::printf("bounces at %g Hz, by hand %g\n", f.empty() ? 0 : f[0], bounce);
    CHECK(!f.empty() && std::abs(f[0] / bounce - 1) < 1e-4);

    // Warm, too: 100 K more, and it grows 0.012 mm in height, off the springs.
    QJsonObject steel = beam["setup"].toObject()["materials"].toObject()["Steel"].toObject(), values = steel["values"].toObject();
    values["ThermalExpansionCoefficient"] = 1.2e-5;
    values["ThermalConductivity"] = 50;
    steel["values"] = values;
    const QJsonObject warm = with(with(pad(), "materials", QJsonObject{{"Steel", steel}}), "steps",
                                  QJsonArray{QJsonObject{{"name", "Warm"}, {"kind", "thermal stress"}, {"start temperature", 293.15},
                                                         {"loads", QJsonArray{QJsonObject{{"group", "Over"}, {"temperature", 393.15}}, QJsonObject{{"group", "Over"}, {"pressure", 5}}}},
                                                         {"output", QJsonArray{"displacement", "temperature"}}}});
    s = solve(gfStudy, bed, "beam.step", out + "/warm", warm);
    CHECK(near(over(s.at(1), under, down), -5 / 11.2, 1e-5) && near(over(s.at(1), above, down), -(5 / 11.2 + 50.0 / 210000 - 0.012), 1e-5));

    // Lame's thick tube, 100 MPa inside, its outside against springs all round:
    // the pressure there is the stiffness times how far it is pushed out.
    constexpr double a = 20, b = 40, E = 210000, nu = 0.3, p = 100, k = 2000, g = (1 + nu) / E;
    // Radial stress A - B / r^2, movement g ((1 - 2 nu) A r + B / r).
    const double m = 1 + k * g * (1 - 2 * nu) * b, n = k * g / b - 1 / (b * b), B = p / (1 / (a * a) + n / m), A = -n * B / m;
    const auto moved = [&](double r) { return g * ((1 - 2 * nu) * A * r + B / r); };
    const QJsonObject tube = studyAt(examples + "/tube-heat");
    s = solve(gfStudy, examples + "/tube-heat", "tube.step", out + "/tube",
              with(with(tube, "supports", onSprings("Outside", k, supportsOf(tube))), "steps",
                   QJsonArray{QJsonObject{{"name", "Pressed"}, {"kind", "static"}, {"loads", QJsonArray{QJsonObject{{"group", "Inside"}, {"pressure", p}}}}, {"output", QJsonArray{"displacement"}}}}));
    const auto outward = [](const double *x, const double *d) { return (x[0] * d[0] + x[1] * d[1]) / std::hypot(x[0], x[1]); };
    const Range in = over(s.at(1), [](const double *x) { return std::hypot(x[0], x[1]) < 20 + 1e-3; }, outward);
    const Range outside = over(s.at(1), [](const double *x) { return std::hypot(x[0], x[1]) > 40 - 1e-3; }, outward);
    std::printf("the tube's inside moves %g to %g mm, by hand %g; its outside %g to %g, by hand %g\n", in.least, in.most, moved(a), outside.least,
                outside.most, moved(b));
    CHECK(near(in, moved(a), 0.001) && near(outside, moved(b), 0.001));
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && QString(argv[1]) == "--solved")
        return solved(argv[2], argv[3], argv[4]);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
