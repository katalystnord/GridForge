// Heat across a contact (study spec 4.11): the deck's cards, what is refused, the
// heat worked out from the temperatures of its two sides, and the study's own
// edits. With "--sleeve GF_STUDY EXAMPLES OUT" the rod in its sleeve solved by the
// real ccx, for the heat and for the stress it makes, against the answer by hand.

#include "calculix/DeckWriter.h"
#include "calculix/HeatFlow.h"
#include "core/Setup.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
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
#include <QTemporaryDir>
#include <vtkUnstructuredGrid.h>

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

QJsonObject example()
{
    QFile f(QString(GF_EXAMPLES) + "/rod-in-sleeve/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    return QJsonDocument::fromJson(f.readAll()).object();
}

gf::core::Setup rod()
{
    QString error;
    const gf::core::Setup s = gf::core::readSetup(example()["setup"].toObject(), &error);
    CHECK(error.isEmpty());
    return s;
}

gf::core::ResultsSeries meshed(const gf::core::Setup &setup)
{
    QString error;
    gf::mesh::Recipe recipe{3, 2};
    recipe.apart = true;
    gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_EXAMPLES) + "/rod-in-sleeve/rod.step", recipe, &error);
    gf::mesh::addGroupSets(mesh, setup, &error);
    CHECK(error.isEmpty());
    return mesh;
}

CASE(a_heat_step_writes_every_contact_tied_with_its_conductance)
{
    gf::core::Setup s = rod();
    const gf::core::ResultsSeries mesh = meshed(s);
    QString error;
    const QString cards = "*GAP CONDUCTANCE\n3\n*CONTACT PAIR, INTERACTION=Contact1, TYPE=SURFACE TO SURFACE\nRod_outside, Sleeve_inside\n";
    for (const bool mortar : {false, true}) {
        s.contacts[0].mortar = mortar;  // ccx stops at heat with mortar
        const QString deck = analysisInp(s, mesh, "mesh.inp", &error);
        CHECK(error.isEmpty() && deck.contains("*SURFACE BEHAVIOR, PRESSURE-OVERCLOSURE=TIED\n1\n*FRICTION\n1, 1\n" + cards));
        CHECK(!deck.contains("TYPE=MORTAR"));
    }
    s = rod();
    s.steps[0].output << "contact";
    analysisInp(s, mesh, "mesh.inp", &error);
    CHECK(error == "step Hot bore: output \"contact\" is the gap and the pressure; a heat step moves nothing");
    s = rod();
    s.contacts[0].conductance.reset();
    analysisInp(s, mesh, "mesh.inp", &error);
    CHECK(error == "step Hot bore: how well does heat pass between Rod outside and Sleeve inside? Their contact needs a conductance; "
                   "without one ccx passes none");
    // The stress it makes: tied as given, or refused.
    s = rod();
    s.steps[0].kind = "thermal stress";
    s.steps[0].output = {"temperature", "stress"};
    for (auto &[name, value] : std::map<QString, double>{{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}, {"ThermalExpansionCoefficient", 1.2e-5}})
        s.materials[0].values[name] = value;
    s.contacts[0].stiffness = 1e7;
    analysisInp(s, mesh, "mesh.inp", &error);
    CHECK(error == "step Hot bore: Rod outside and Sleeve inside are not tied; ccx loses heat between faces free to part. Tie them, or "
                   "solve a heat step for the temperatures alone");
    s.contacts[0].tied = true;
    s.contacts[0].stickSlope = 1e7;
    gf::core::Support still;
    still.group = "Sleeve outside";
    still.fixed = true;
    s.supports = {still};
    const QString deck = analysisInp(s, mesh, "mesh.inp", &error);
    CHECK(error.isEmpty() && deck.contains("*SURFACE BEHAVIOR, PRESSURE-OVERCLOSURE=TIED\n1e+07\n*FRICTION\n1, 1e+07\n" + cards));
}

CASE(the_heat_across_a_contact_is_worked_out_from_its_two_sides)
{
    gf::core::Setup s = rod();
    gf::core::Group end;
    end.name = "Rod end";
    end.faces = {2};
    s.groups.push_back(end);
    const gf::core::ResultsSeries mesh = meshed(s);
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    // Rod at 350 K, sleeve at 330 K: 20 K over 200 pi mm^2 at 3.
    std::vector<double> kelvins(size_t(grid->GetNumberOfPoints()), 330);
    for (const gf::core::NamedSet &set : mesh.sets)
        if (set.nodes && set.name == "Rod")
            for (vtkIdType p : set.members)
                kelvins[size_t(p)] = 350;
    std::vector<ContactHeat> h = heatAcrossContacts(s, mesh, kelvins);
    CHECK(h.size() == 1);
    if (h.size() == 1) {
        CHECK(std::abs(h[0].flow / (3 * 20 * 200 * std::numbers::pi) - 1) < 2e-3);
        CHECK(std::abs(h[0].difference - 20) < 1e-9 && h[0].opposite > 0.999);
        CHECK(h[0].widest > 0 && h[0].widest < 0.05);  // two meshes on one round face
    }
    // The rod's end is not across from the sleeve's outside.
    s.contacts[0].dependent = "Rod end";
    s.contacts[0].independent = "Sleeve outside";
    h = heatAcrossContacts(s, mesh, kelvins);
    CHECK(h.size() == 1 && h[0].opposite < 1e-9 && h[0].flow == 0);
    CHECK(contactHeatWords({"A", "B", 0, 0, 0, 0}, s.units) == "A to B: no heat passes, as no part of them is across from the other");
    CHECK(contactHeatWords({"A", "B", -1500, -2.5, 0.5, 0.02}, s.units)
          == "B to A: 1500 mW across their contact, 2.5 K between them; 50 % of A is across from B, at most 0.02 mm apart");
}

CASE(a_contact_added_to_a_heat_study_carries_its_conductance)
{
    QTemporaryDir dir;
    for (const char *f : {"study.json", "rod.step"})
        CHECK(QFile::copy(QString(GF_EXAMPLES) + "/rod-in-sleeve/" + f, dir.filePath(f)));
    QString error;
    CHECK(gf::core::removeContact(dir.path(), 0, &error));
    gf::core::Contact c{"Rod outside", "Sleeve inside"};
    c.conductance = 5;
    CHECK(gf::core::addContact(dir.path(), c, &error) && error.isEmpty());
    gf::core::Study s = gf::core::readStudy(dir.path(), &error);
    CHECK(error.isEmpty() && s.setup.contacts.size() == 1 && s.setup.contacts[0].conductance == 5.0);
    CHECK(!s.setup.steps[0].output.contains("contact"));  // it has no gap or pressure to give
    CHECK(gf::core::editStudy(dir.path(), "contact:0", {{"conductance", 7.0}}, &error) && error.isEmpty());
    s = gf::core::readStudy(dir.path(), &error);
    QString said;
    for (const gf::core::OutlineItem &item : gf::core::studyOutline(s))
        for (const gf::core::OutlineItem &child : item.children)
            if (child.key == "contact:0")
                said = child.detail;
    CHECK(said == "for heat alone, passes 7 mW/(mm^2 K)");
}

int solveSleeve(const QString &study, const QString &examples, const QString &out)
{
    const double pi = std::numbers::pi;
    const double byHand = 100 / (std::log(2) / (2 * pi * 50 * 10) + 1 / (2 * pi * 10 * 10 * 3) + std::log(1.5) / (2 * pi * 50 * 10));
    for (const bool stress : {false, true}) {
        QDir(out).removeRecursively();
        QDir().mkpath(out);
        QFile::copy(examples + "/rod-in-sleeve/rod.step", out + "/rod.step");
        QJsonObject root = example(), setup = root["setup"].toObject();
        if (stress) {
            setup["materials"] = QJsonObject{{"Steel", QJsonObject{{"values", QJsonObject{{"ThermalConductivity", 50}, {"YoungsModulus", 210000},
                {"PoissonRatio", 0.3}, {"ThermalExpansionCoefficient", 1.2e-5}}}}}};
            setup["supports"] = QJsonArray{QJsonObject{{"group", "Sleeve outside"}, {"fixed", true}}};
            QJsonObject pair = setup["contact"].toArray()[0].toObject(), step = setup["steps"].toArray()[0].toObject();
            pair["tied"] = true;
            pair["stiffness"] = pair["stick slope"] = 1e7;
            step["kind"] = "thermal stress";
            step["output"] = QJsonArray{"displacement", "stress", "temperature", "heat flow", "contact"};
            setup["contact"] = QJsonArray{pair};
            setup["steps"] = QJsonArray{step};
            root["setup"] = setup;
        }
        QFile json(out + "/study.json");
        CHECK(json.open(QIODevice::WriteOnly));
        json.write(QJsonDocument(root).toJson());
        json.close();
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.setWorkingDirectory(out);
        p.start(study, {"run", "."});
        p.waitForFinished(600000);
        std::printf("%s", p.readAllStandardOutput().constData());
        CHECK(p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0);
        QFile results(out + "/steps/solve/runs/1/results/results.json");
        CHECK(results.open(QIODevice::ReadOnly));
        const QJsonObject heat = QJsonDocument::fromJson(results.readAll()).object()["heat"].toObject();
        const double in = heat["held"][0]["heat in"].toDouble(), across = heat["contacts"][0]["heat"].toDouble();
        std::printf("  (%.1f mW in, %.1f across, by hand %.1f)\n", in, across, byHand);
        CHECK(std::abs(in / byHand - 1) < 1e-3 && std::abs(heat["held"][1]["heat in"].toDouble() / -byHand - 1) < 1e-3);
        CHECK(std::abs(across / byHand - 1) < 2e-3);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && QString(argv[1]) == "--sleeve")
        return solveSleeve(argv[2], argv[3], argv[4]);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
