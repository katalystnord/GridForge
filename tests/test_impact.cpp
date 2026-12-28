// Parts that hit each other (study spec 4.15). With "--solved GF_STUDY EXAMPLES OUT",
// one steel bar flown into another by the real ccx, held to the theory of waves in
// bars: the force is half the impedance times the speed, they touch for twice the time
// sound takes along one, and the second goes on with all the speed of the first.

#include "calculix/DeckWriter.h"
#include "calculix/FrdReader.h"
#include "calculix/FrdToVtk.h"
#include "calculix/Impact.h"
#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
#include "core/StudyOutline.h"
#include "core/TimeTable.h"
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

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkExtractCells.h>
#include <vtkIdList.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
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

QJsonObject bars()
{
    QFile f(QString(GF_EXAMPLES) + "/colliding-bars/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    return QJsonDocument::fromJson(f.readAll()).object();
}

// The bars' set-up with its step's words changed; null takes one away.
QJsonObject with(const QJsonObject &changed, const QJsonObject &ofSetup = {})
{
    QJsonObject setup = bars()["setup"].toObject(), step = setup["steps"].toArray()[0].toObject();
    for (const QString &key : changed.keys())
        changed[key].isNull() ? step.remove(key) : void(step[key] = changed[key]);
    setup["steps"] = QJsonArray{step};
    for (const QString &key : ofSetup.keys())
        ofSetup[key].isNull() ? setup.remove(key) : void(setup[key] = ofSetup[key]);
    return setup;
}

QString whyNot(const QJsonObject &setup)
{
    QString error;
    gf::core::readSetup(setup, &error);
    return error;
}

QJsonArray one(const QJsonObject &o) { return QJsonArray{QJsonValue(o)}; }

CASE(an_impact_says_who_moves_and_how_long_to_follow)
{
    QString error;
    const gf::core::Setup s = gf::core::readSetup(with({}), &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].moving.size() == 1);
    CHECK(s.steps[0].moving[0].group == "Hammer" && s.steps[0].moving[0].velocity[0] == 1000 && s.steps[0].moving[0].velocity[1] == 0);
    CHECK(s.steps[0].overTime->duration == 1e-4 && s.steps[0].overTime->keepEvery == 2e-6);
    CHECK(s.contacts[0].stiffness == 0);
    const gf::core::Setup forty = gf::core::readSetup(with({{"over time", QJsonObject{{"duration", 0.004}}}}), &error);
    CHECK(error.isEmpty() && std::abs(forty.steps[0].overTime->keepEvery - 1e-4) < 1e-12);
    CHECK(whyNot(with({{"over time", QJsonValue()}})).contains("how long to follow it"));
    CHECK(whyNot(with({{"over time", QJsonObject{{"duration", 0.1}, {"time step", 0.01}}}})).contains("the solver finds it"));
    CHECK(whyNot(with({{"over time", QJsonObject{{"duration", 0.1}, {"keep every", 0.00001}}}})).contains("more than 1000 times"));
    CHECK(whyNot(with({{"nonlinear geometry", true}})).contains("always on"));
    CHECK(whyNot(with({{"moving", one({{"group", "Hammer face"}, {"velocity", QJsonObject{{"x", 1}}}})}})).contains("solids move"));
    CHECK(whyNot(with({{"moving", one({{"group", "Hammer"}, {"velocity", QJsonObject{{"x", 0}}}})}})).contains("does not move"));
    CHECK(whyNot(with({{"moving", QJsonArray{QJsonObject{{"group", "Hammer"}, {"velocity", QJsonObject{{"x", 1}}}},
                                              QJsonObject{{"group", "Hammer"}, {"velocity", QJsonObject{{"y", 1}}}}}}}))
              .contains("moves in \"Hammer\" already"));
    CHECK(whyNot(with({{"kind", "static"}, {"over time", QJsonValue()}})).contains("only an impact step or a response over time has parts that move"));
    CHECK(whyNot(with({{"loads", one({{"group", "Rod face"}, {"displacement", QJsonObject{{"x", 1}}}})}})).contains("takes a force, a moment, a pressure or gravity"));
}

CASE(what_is_not_checked_with_an_impact_is_refused)
{
    const QJsonObject pair{{"between", QJsonArray{"Hammer face", "Rod face"}}, {"stiffness", 1000}};
    QJsonObject mortar = pair, tied = pair;
    mortar["method"] = "mortar";
    tied["tied"] = true, tied["stick slope"] = 1000;
    CHECK(whyNot(with({}, {{"contact", one(mortar)}})).contains("mortar contact in an impact step is not checked"));
    CHECK(whyNot(with({}, {{"contact", one(tied)}})).isEmpty());
    CHECK(whyNot(with({}, {{"supports", one({{"group", "Rod face"}, {"displacement", QJsonObject{{"x", 1}}}})}})).contains("hold still"));
    QJsonObject setup = with({});
    setup["steps"] = QJsonArray{setup["steps"].toArray()[0], QJsonObject{{"name", "Then"}, {"kind", "static"}}};
    CHECK(whyNot(setup).contains("the only step of its set-up"));
}

const gf::core::ResultsSeries &mesh()
{
    static const gf::core::ResultsSeries made = [] {
        QString error;
        gf::core::ResultsSeries mesh = gf::mesh::meshStep(QString(GF_EXAMPLES) + "/colliding-bars/bars.step", gf::mesh::Recipe{10, 2}, &error);
        CHECK(gf::mesh::addGroupSets(mesh, gf::core::readSetup(with({}), &error), &error) && error.isEmpty());
        return mesh;
    }();
    return made;
}

QString deckOf(const QJsonObject &setup, QString *why = nullptr)
{
    QString error;
    const gf::core::Setup s = gf::core::readSetup(setup, &error);
    CHECK(error.isEmpty());
    const QString deck = analysisInp(s, mesh(), "mesh.inp", &error);
    if (why)
        *why = error;
    else
        CHECK(error.isEmpty());
    return deck;
}

CASE(the_deck_flies_one_part_into_the_other_a_step_to_each_time_kept)
{
    const QString deck = deckOf(with({}));
    CHECK(deck.count("*DYNAMIC, EXPLICIT\n2e-06, 2e-06\n") == 50 && deck.count("*END STEP") == 50 && deck.count("NLGEOM") == 50);
    CHECK(deck.count("*NODE FILE, FREQUENCY=1000000000\nU, V\n") == 50 && deck.count("*CONTACT PRINT, SLAVE=Hammer_face, MASTER=Rod_face") == 50);
    CHECK(!deck.contains("TIME POINTS"));
    // Every node of the first bar, none of the other; along x alone.
    const QString speeds = deck.section("TYPE=VELOCITY\n", 1).section("\n**", 0, 0);
    vtkUnstructuredGrid *grid = mesh().points.front().grid;
    CHECK(speeds.split('\n', Qt::SkipEmptyParts).size() == speeds.count(", 1, 1000") && speeds.count(", 1, 1000") > 100
          && speeds.count(", 1, 1000") < grid->GetNumberOfPoints() * 6 / 10);
    // As stiff as the bar over an element: 10 mm at the most.
    const double k = deck.section("PRESSURE-OVERCLOSURE=LINEAR\n", 1).section('\n', 0, 0).toDouble();
    CHECK(k > 210000 / 12.0 && k < 210000 / 4.0);
    // One's own is kept.
    CHECK(deckOf(with({}, {{"contact", one({{"between", QJsonArray{"Hammer face", "Rod face"}}, {"stiffness", 1234}})}})).contains("LINEAR\n1234\n"));
}

CASE(an_impacts_loads_go_by_the_whole_time_and_are_there_from_the_first)
{
    const QJsonObject weight{{"gravity", QJsonObject{{"y", -9810}}}};
    const QJsonObject push{{"group", "Hammer face"}, {"force", QJsonObject{{"x", 10}}}, {"over time", QJsonArray{QJsonArray{0, 0}, QJsonArray{0.0001, 1}}}};
    const QString deck = deckOf(with({{"loads", QJsonArray{weight, push}}}));
    CHECK(deck.contains("*AMPLITUDE, NAME=L1, TIME=TOTAL TIME\n0, 1\n1e-04, 1\n") && deck.contains("*AMPLITUDE, NAME=L2, TIME=TOTAL TIME\n0, 0\n1e-04, 1\n"));
    CHECK(deck.contains("*DLOAD, AMPLITUDE=L1") && deck.contains("*CLOAD, AMPLITUDE=L2"));
    CHECK(deck.count("*DLOAD") == 1 && deck.count("*CLOAD") == 1);  // they stay on over the steps
}

CASE(a_deck_is_not_written_without_what_an_impact_needs)
{
    QString why;
    deckOf(with({}, {{"contact", QJsonValue()}}), &why);
    CHECK(why.contains("nothing can be hit"));
    deckOf(with({{"moving", QJsonValue()}}), &why);
    CHECK(why.contains("nothing moves"));
    QJsonObject light{{"Steel", QJsonObject{{"values", QJsonObject{{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}}}}}};
    deckOf(with({}, {{"materials", light}}), &why);
    CHECK(why.contains("no Density"));
    // A material that yields is taken, and where it has is told; a foam is not.
    QJsonObject steel = with({})["materials"].toObject()["Steel"].toObject();
    steel["plastic"] = "inputs/steel-plastic.inp";
    CHECK(deckOf(with({}, {{"materials", QJsonObject{{"Steel", steel}}}})).count("*EL FILE, FREQUENCY=1000000000\nS, PEEQ\n") == 50);
    const QJsonObject foam{{"values", QJsonObject{{"Density", 1e-10}}}, {"hyperfoam", QJsonArray{QJsonObject{{"mu", 1}, {"alpha", 2}, {"nu", 0.1}}}}};
    deckOf(with({}, {{"materials", QJsonObject{{"Steel", foam}}}}), &why);
    CHECK(why.contains("a hyperfoam, is not checked yet"));
}

QJsonObject struck(const QJsonObject &law)
{
    QJsonObject steel = with({})["materials"].toObject()["Steel"].toObject();
    steel["johnson cook"] = law;
    return QJsonObject{{"materials", QJsonObject{{"Steel", steel}}}};
}

CASE(two_struck_metals_of_like_names_stay_two)
{
    QJsonObject steel = with({})["materials"].toObject()["Steel"].toObject();
    steel["johnson cook"] = QJsonObject{{"A", 200}, {"B", 300}, {"n", 0.5}, {"C", 0.01}};
    QJsonObject harder = steel;
    harder["johnson cook"] = QJsonObject{{"A", 800}, {"B", 300}, {"n", 0.5}, {"C", 0.01}};
    const QString deck = deckOf(with({}, {{"materials", QJsonObject{{"Structural steel A", steel}, {"Structural steel B", harder}}},
                                          {"assign", QJsonObject{{"Hammer", "Structural steel A"}, {"Rod", "Structural steel B"}}}}));
    QStringList names;
    for (const QString &line : deck.split('\n'))
        if (line.startsWith("*MATERIAL, NAME="))
            names << line.mid(16);
    CHECK(names.size() == 2 && names.value(0).left(9) != names.value(1).left(9));
    CHECK(deck.contains("ELSET=Hammer, MATERIAL=" + names.value(0) + "\n") && deck.contains("ELSET=Rod, MATERIAL=" + names.value(1) + "\n"));
}

CASE(a_metal_struck_fast_yields_by_johnson_and_cooks_law)
{
    const QJsonObject law{{"A", 792}, {"B", 510}, {"n", 0.26}, {"C", 0.014}};
    const QString deck = deckOf(with({}, struck(law)));
    CHECK(deck.contains("*PLASTIC, HARDENING=JOHNSON COOK\n792, 510, 0.26, 1, 1.e10, 1.e9\n*RATE DEPENDENT, TYPE=JOHNSON COOK\n0.014, 1\n"));
    CHECK(deck.count("S, PEEQ\n") == 50);
    for (const char *key : {"A", "B", "n", "C"}) {
        QJsonObject less = law;
        less.remove(QString(key));
        CHECK(whyNot(with({}, struck(less))).contains(QString("johnson cook.%1: a number").arg(key)));
    }
    QJsonObject both = struck(law), materials = both["materials"].toObject(), steel = materials["Steel"].toObject();
    steel["plastic"] = "inputs/p.inp";
    materials["Steel"] = steel;
    CHECK(whyNot(with({}, {{"materials", materials}})).contains("yields by one of them"));
    QString why;
    deckOf(with({{"kind", "static"}, {"moving", QJsonValue()}, {"over time", QJsonValue()}},
                {{"materials", struck(law)["materials"]}, {"contact", QJsonValue()}}), &why);
    CHECK(why.contains("a law for parts struck fast"));
}

CASE(its_law_is_typed_in_properties_and_taken_off_again)
{
    QTemporaryDir dir;
    QFile f(dir.filePath("study.json"));
    CHECK(f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(bars()).toJson()) > 0);
    f.close();
    QFile::copy(QString(GF_EXAMPLES) + "/colliding-bars/bars.step", dir.filePath("bars.step"));
    QString error;
    auto fields = [&] {
        QStringList out;
        for (const auto &field : gf::core::editableFields(gf::core::readStudy(dir.path(), &error), "material:Steel"))
            if (field.name.startsWith("jc "))
                out << (field.value ? QString::number(*field.value) : QString("blank"));
        return out.join(' ');
    };
    CHECK(fields() == "blank blank blank blank blank");
    CHECK(!gf::core::editStudy(dir.path(), "material:Steel", {{"jc A", 792.0}}, &error) && error.contains("johnson cook.B"));
    CHECK(gf::core::editStudy(dir.path(), "material:Steel", {{"jc A", 792.0}, {"jc B", 510.0}, {"jc n", 0.26}, {"jc C", 0.014}, {"Density", 7.8e-9}}, &error));
    CHECK(fields() == "792 510 0.26 0.014 1");
    const gf::core::Setup s = gf::core::readStudy(dir.path(), &error).setup;
    CHECK(s.materials[0].values.at("Density") == 7.8e-9 && s.materials[0].strike);
    CHECK(gf::core::editStudy(dir.path(), "material:Steel", {{"jc A", {}}, {"jc B", {}}, {"jc n", {}}, {"jc C", {}}}, &error));
    CHECK(fields() == "blank blank blank blank blank" && !gf::core::readStudy(dir.path(), &error).setup.materials[0].strike);
}

// Steel that yields by the law, and tears in the solids asked for.
QJsonObject torn(const QJsonObject &tearing, const QStringList &which = {"Rod"})
{
    QJsonObject steel = with({})["materials"].toObject()["Steel"].toObject();
    steel["johnson cook"] = QJsonObject{{"A", 792}, {"B", 510}, {"n", 0.26}, {"C", 0.014}, {"reference rate", 2}};
    QJsonObject tears = steel;
    tears["tearing"] = tearing;
    QJsonObject assign{{"Hammer", "Steel"}, {"Rod", "Steel"}};
    for (const QString &group : which)
        assign[group] = "Tearing steel";
    return {{"materials", QJsonObject{{"Steel", steel}, {"Tearing steel", tears}}}, {"assign", assign},
            {"contact", one({{"between", QJsonArray{"Rod face", "Hammer face"}}})}};
}
const QJsonObject kTears{{"D1", 0.05}, {"D2", 3.44}, {"D3", -2.12}, {"D4", 0.002}};  // the 1985 paper's 4340 steel

CASE(a_metal_tears_by_johnson_and_cooks_law)
{
    const QString deck = deckOf(with({}, torn(kTears)));
    // ccx takes D3 the other way round from the paper.
    CHECK(deck.count("*DAMAGE INITIATION, CRITERION=JOHNSON COOK\n0.05, 3.44, 2.12, 0.002, 0, 1.e10, 1.e9, 2\n1\n") == 1);
    CHECK(deck.count("S, PEEQ, DUCT\n") == 50 && deck.count("*EL PRINT, ELSET=Rod, FREQUENCY=1000000000\nEVOL\n") == 50);
    CHECK(!deck.contains("ELSET=Hammer, FREQUENCY"));
    // Every face of every element of the part that tears: four to a tetrahedron. The hammer's outer ones alone.
    vtkUnstructuredGrid *grid = mesh().points.front().grid;
    qsizetype rod = 0;
    for (const gf::core::NamedSet &set : mesh().sets)
        if (set.name == "Rod" && !set.nodes)
            rod = qsizetype(set.members.size());
    auto faces = [&](const char *name) {
        return deck.section(QString("*SURFACE, NAME=%1, TYPE=ELEMENT\n").arg(name), 1).section('*', 0, 0).split('\n', Qt::SkipEmptyParts).size();
    };
    CHECK(rod > 0 && rod < grid->GetNumberOfCells() && faces("Rod_face") == 4 * rod && faces("Hammer_face") < 100);
    QString error;
    const gf::core::Setup s = gf::core::readSetup(with({}, torn(kTears)), &error);
    CHECK(std::abs(gf::core::strainAtTearing(*s.materials[1].tears, 1 / 3.0) - 1.747) < 0.001);  // 0.05 + 3.44 exp(-2.12 / 3)
    CHECK(needsRepairs(s).contains("Rod, which tears") && needsRepairs(gf::core::readSetup(with({}), &error)).isEmpty());
}

CASE(a_tearing_law_that_cannot_be_is_refused)
{
    QJsonObject odd = kTears;
    odd["D5"] = 0.6;
    CHECK(whyNot(with({}, torn(odd))).contains("tearing.D5"));
    CHECK(whyNot(with({}, torn({{"D1", 0.1}}))).contains("tearing.D2: a number"));
    CHECK(whyNot(with({}, torn({{"D1", -1}, {"D2", 0.5}}))).contains("above 0"));
    QJsonObject setup = with({}), materials = setup["materials"].toObject(), steel = materials["Steel"].toObject();
    steel["tearing"] = kTears;
    materials["Steel"] = steel;
    CHECK(whyNot(with({}, {{"materials", materials}})).contains("it needs a plastic curve or Johnson-Cook's law"));
}

CASE(what_is_not_checked_with_tearing_is_refused)
{
    QString why;
    const QJsonObject swapped{{"between", QJsonArray{"Hammer face", "Rod face"}}}, tied{{"between", QJsonArray{"Rod face", "Hammer face"}}, {"tied", true}};
    QJsonObject setup = torn(kTears);
    setup["contact"] = one(swapped);
    deckOf(with({}, setup), &why);
    CHECK(why.contains("swap Hammer face and Rod face"));
    setup["contact"] = one(tied);
    deckOf(with({}, setup), &why);
    CHECK(why.contains("joined to another is not checked"));
    deckOf(with({}, torn(kTears, {"Rod", "Hammer"})), &why);
    CHECK(why.contains("both tear"));
    deckOf(with({{"loads", one({{"group", "Rod face"}, {"pressure", 1}})}}, torn(kTears)), &why);
    CHECK(why.contains("a pressure on Rod, whose elements may tear away"));
    setup = torn(kTears);
    setup["supports"] = one({{"group", "Rod face"}, {"elastic", QJsonObject{{"stiffness", 10}}}});
    deckOf(with({}, setup), &why);
    CHECK(why.contains("an elastic support on Rod"));
}

CASE(what_has_torn_away_is_marked_and_weighed)
{
    QString error;
    const gf::core::Setup s = gf::core::readSetup(with({{"over time", QJsonObject{{"duration", 2e-6}, {"keep every", 1e-6}}}}, torn(kTears)), &error);
    std::vector<long long> rod;
    vtkDataArray *ids = mesh().points.front().grid->GetCellData()->GetArray("element id");
    for (const gf::core::NamedSet &set : mesh().sets)
        if (set.name == "Rod" && !set.nodes)
            for (vtkIdType c : set.members)
                rod.push_back(ids ? static_cast<long long>(ids->GetTuple1(c)) : c + 1);
    // As ccx prints them: a line to each element still there. The first is gone at the second time.
    QString dat;
    for (int k : {1, 2}) {
        dat += QString("\n volume (element, volume) for set ROD and time  0.%1000000E-05\n\n").arg(k);
        for (size_t n = k == 1 ? 0 : 1; n < rod.size(); ++n)
            dat += QString("%1  1.000000E+00\n").arg(rod[n], 10);
    }
    const std::vector<ImpactRow> rows = impactRows(dat, s);
    CHECK(rows.size() == 2 && rows[0].left.at("ROD").size() == rod.size() && rows[1].left.at("ROD").size() == rod.size() - 1);
    gf::core::ResultsSeries results = mesh();
    results.points.resize(2, results.points.front());
    for (int k : {0, 1}) {
        auto grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
        grid->ShallowCopy(mesh().points.front().grid);
        results.points[size_t(k)].grid = grid;
        results.points[size_t(k)].time = (k + 1) * 1e-6;
    }
    markTorn(results, s, mesh(), rows);
    int elements = -1;
    CHECK(tornCells(mesh(), results.points[0].grid).empty() && tornCells(mesh(), results.points[1].grid).size() == 1);
    CHECK(shareTorn(mesh(), results.points[1].grid, "Rod", &elements) > 0 && elements == 1);
    CHECK(shareTorn(mesh(), results.points[1].grid, "Hammer", &elements) == 0 && elements == 0);
    // Gone before the first time kept, it is not in ccx's results at all: torn all the same.
    vtkNew<vtkExtractCells> withoutIt;
    vtkNew<vtkIdList> kept;
    for (vtkIdType c = 0; c < results.points[1].grid->GetNumberOfCells(); ++c)
        if (results.points[1].grid->GetCellData()->GetArray(kTornName)->GetTuple1(c) == 0)
            kept->InsertNextId(c);
    withoutIt->SetInputData(results.points[1].grid);
    withoutIt->SetCellList(kept);
    withoutIt->Update();
    CHECK(withoutIt->GetOutput()->GetNumberOfCells() == mesh().points.front().grid->GetNumberOfCells() - 1);
    CHECK(tornCells(mesh(), withoutIt->GetOutput()).size() == 1);
    // Where nothing tears, nothing is marked.
    gf::core::ResultsSeries plain = mesh();
    markTorn(plain, gf::core::readSetup(with({}), &error), mesh(), rows);
    CHECK(!plain.points.front().grid->GetCellData()->GetArray(kTornName));
}

CASE(where_it_tears_is_typed_in_properties_and_taken_off_again)
{
    QTemporaryDir dir;
    QJsonObject study = bars();
    study["setup"] = with({}, torn(kTears));
    QFile f(dir.filePath("study.json"));
    CHECK(f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(study).toJson()) > 0);
    f.close();
    QFile::copy(QString(GF_EXAMPLES) + "/colliding-bars/bars.step", dir.filePath("bars.step"));
    QString error;
    auto fields = [&](const char *of) {
        QStringList out;
        for (const auto &field : gf::core::editableFields(gf::core::readStudy(dir.path(), &error), of))
            if (field.name.startsWith("tear "))
                out << (field.value ? QString::number(*field.value) : QString("blank"));
        return out.join(' ');
    };
    CHECK(fields("material:Tearing steel") == "0.05 3.44 -2.12 0.002 2" && fields("material:Steel") == "blank blank blank blank blank");
    CHECK(gf::core::editStudy(dir.path(), "material:Tearing steel", {{"tear D1", 0.1}, {"tear D4", {}}}, &error));
    CHECK(fields("material:Tearing steel") == "0.1 3.44 -2.12 0 2");
    CHECK(gf::core::editStudy(dir.path(), "material:Tearing steel", {{"tear D1", {}}, {"tear D2", {}}, {"tear D3", {}}}, &error));
    CHECK(fields("material:Tearing steel") == "blank blank blank blank blank");
    CHECK(gf::core::readStudy(dir.path(), &error).setup.materials[1].strike.has_value());  // the other law is kept
}

CASE(tied_parts_are_joined_node_by_node)
{
    const QJsonObject tied{{"between", QJsonArray{"Hammer face", "Rod face"}}, {"tied", true}};
    const QString deck = deckOf(with({{"output", QJsonArray{"displacement", "contact"}}}, {{"contact", one(tied)}}));
    CHECK(deck.contains("*TIE, NAME=Contact1, POSITION TOLERANCE=") && deck.contains("\nHammer_face, Rod_face\n"));
    CHECK(!deck.contains("*CONTACT") && !deck.contains("*SURFACE BEHAVIOR"));
    CHECK(gf::calculix::looseNodes("all is well").isEmpty());
    CHECK(gf::calculix::looseNodes(" *WARNING in gentiedmpc: no tied MPC\n          generated for node          12\n"
                                   " *WARNING in gentiedmpc:\n          DOF            1  of node            7  is not active;\n"
                                   " *WARNING in gentiedmpc:\n          DOF            2  of node            7  is not active;\n").startsWith("2 nodes"));
}

CASE(a_part_may_land_on_an_elastic_support_alone)
{
    const QString deck = deckOf(with({}, {{"contact", QJsonValue()}, {"supports", one({{"group", "Hammer face"}, {"elastic", QJsonObject{{"stiffness", 10}, {"pushes only", true}}}})}}));
    CHECK(deck.contains("*ELEMENT, TYPE=SPRING1, ELSET=GFPUSH") && deck.contains("*DYNAMIC, EXPLICIT") && !deck.contains("*CONTACT"));
    QString why;
    deckOf(with({}, {{"contact", QJsonValue()}}), &why);
    CHECK(why.contains("nothing can be hit"));
}

CASE(the_softer_side_sets_how_stiff_the_contact_is)
{
    QJsonObject materials = with({})["materials"].toObject();
    QJsonObject soft = materials["Steel"].toObject(), values = soft["values"].toObject();
    values["YoungsModulus"] = 2100;
    soft["values"] = values;
    materials["Rubbery"] = soft;
    auto stiffness = [](const QString &deck) { return deck.section("PRESSURE-OVERCLOSURE=LINEAR\n", 1).section('\n', 0, 0).toDouble(); };
    const double both = stiffness(deckOf(with({})));
    for (const char *which : {"Hammer", "Rod"}) {
        QJsonObject assign{{"Hammer", "Steel"}, {"Rod", "Steel"}};
        assign[QString(which)] = "Rubbery";
        const double k = stiffness(deckOf(with({}, {{"materials", materials}, {"assign", assign}})));
        CHECK(std::abs(k / both - 0.01) < 0.0002);
    }
}

// As ccx 2.23 writes them.
const char *kDat = R"(
                        S T E P       1

 total kinetic energy for set EALL and time  0.1000000E-05

        3.925000E+01

 statistics for slave set HAMMER_FACE, master set ROD_FACE and time  0.2000006E-05

   total surface force (fx,fy,fz) and moment about the origin (mx,my,mz)

   -3.000000E+00 -4.000000E+00 -1.877988E-05  1.347610E-03 -1.676184E+04  1.049454E+04

 total kinetic energy for set EALL and time  0.2000006E-05

        3.000000E+01
)";

CASE(what_ccx_prints_is_read_by_its_times)
{
    QString error;
    const gf::core::Setup s = gf::core::readSetup(with({}), &error);
    const std::vector<ImpactRow> rows = impactRows(kDat, s);
    CHECK(rows.size() == 2);
    if (rows.size() == 2) {
        CHECK(rows[0].forces == std::vector<double>{0} && rows[0].moving == 39.25);  // not touching: ccx lists nothing
        CHECK(std::abs(rows[1].forces[0] - 5) < 1e-9 && rows[1].moving == 30);
    }
    CHECK(impactFraction("\n STEP            1\n\n", *s.steps[0].overTime) == 0);
    CHECK(std::abs(impactFraction("\n STEP            1\n x\n STEP            26\n", *s.steps[0].overTime) - 0.5) < 1e-12);
}

CASE(the_energy_it_starts_with_is_the_moving_parts_own)
{
    QString error;
    const gf::core::Setup s = gf::core::readSetup(with({}), &error);
    CHECK(std::abs(energyOfMotion(s, mesh()) - 7.85e-9 * 1e4 * 1e6 / 2) < 1e-6);
}

CASE(what_not_to_trust_is_said)
{
    QString error;
    gf::core::Setup s = gf::core::readSetup(with({}), &error);
    gf::core::TimeTable table;
    table.heads = {"time s"};
    table.columns = {{1e-6, 2e-6, 1e-4}};
    auto said = [&](const QJsonObject &pair, double most) {
        QJsonObject p = pair;
        p["between"] = QJsonArray{"A", "B"};
        return impactNotes({{"contacts", one(p)}, {"energy", QJsonObject{{"at the start", 100}, {"most", most}, {"at the end", 90}}}}, table, s).join('\n');
    };
    CHECK(said({{"times touching", 20}, {"to", 5e-5}}, 104).isEmpty());
    CHECK(said({{"times touching", 20}, {"to", 5e-5}}, 120).contains("20 % more energy"));
    CHECK(said({{"times touching", 0}}, 100).contains("they never met"));
    CHECK(said({{"times touching", 20}, {"to", 1e-4}}, 100).contains("still press on each other"));
    CHECK(said({{"times touching", 3}, {"to", 5e-5}}, 100).contains("at only 3 of the times"));
    table.heads << "largest plastic strain %";
    table.columns.push_back({0, 0, 0});
    CHECK(said({{"times touching", 20}, {"to", 5e-5}}, 100).isEmpty());
    table.columns[1][2] = 0.3;
    CHECK(said({{"times touching", 20}, {"to", 5e-5}}, 100).isEmpty());  // no such curve
    s.materials[0].plastic = "inputs/steel-plastic.inp";
    CHECK(said({{"times touching", 20}, {"to", 5e-5}}, 100).contains("a curve measured slowly"));
    table.columns[1][0] = NAN;  // a first time without a number hides nothing
    CHECK(said({{"times touching", 20}, {"to", 5e-5}}, 100).contains("a curve measured slowly"));
}

// ccx printed no forces for the first time kept: the rest are told all the
// same. 5 N at 2 us and 3 N at 3 us, by trapezoids from none at the start:
// 5 + 4 = 9 N us.
CASE(a_first_time_without_a_force_hides_no_other)
{
    QString error;
    const gf::core::Setup s = gf::core::readSetup(with({}), &error);
    gf::core::TimeTable table;
    table.heads = {"time s", "force between Hammer face and Rod face N", "speed of Hammer mm/s", "speed of Rod mm/s", "energy in motion mJ"};
    table.columns = {{1e-6, 2e-6, 3e-6}, {NAN, 5, 3}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}};
    const QJsonObject pair = impactReport(table, mesh(), s, mesh())["contacts"].toArray().at(0).toObject();
    CHECK(pair["most"].toDouble() == 5 && pair["most at"].toDouble() == 2e-6);
    CHECK(pair["times touching"].toInt() == 2 && pair["from"].toDouble() == 2e-6 && pair["to"].toDouble() == 3e-6);
    CHECK(std::abs(pair["impulse"].toDouble() - 9e-6) < 1e-15);
}

CASE(the_window_makes_an_impact_a_step_at_a_time)
{
    QTemporaryDir dir;
    QJsonObject study = bars(), setup = study["setup"].toObject();
    setup["steps"] = one({{"name", "Step 1"}, {"kind", "static"}, {"output", QJsonArray{"displacement"}}});
    setup["contact"] = one({{"between", QJsonArray{"Hammer face", "Rod face"}}, {"stiffness", 1.05e7}});
    study["setup"] = setup;
    QFile f(dir.filePath("study.json"));
    CHECK(f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(study).toJson()) > 0);
    f.close();
    QFile::copy(QString(GF_EXAMPLES) + "/colliding-bars/bars.step", dir.filePath("bars.step"));
    QString error;
    CHECK(gf::core::addStep(dir.path(), "Hit", &error, gf::core::kImpact));
    gf::core::Study now = gf::core::readStudy(dir.path(), &error);
    CHECK(error.isEmpty() && now.setup.steps.size() == 1 && now.setup.steps[0].kind == gf::core::kImpact && now.setup.steps[0].moving.empty());
    CHECK(now.setup.contacts[0].stiffness == 0);  // the 50 times Young's is not left on it
    CHECK(gf::core::setMoving(dir.path(), 0, "Hammer", {1000, 0, 0}, &error));
    CHECK(gf::core::setMoving(dir.path(), 0, "Rod", {0, 0, -5}, &error));
    CHECK(gf::core::setMoving(dir.path(), 0, "Hammer", {500, 0, 0}, &error));
    now = gf::core::readStudy(dir.path(), &error);
    CHECK(now.setup.steps[0].moving.size() == 2 && now.setup.steps[0].moving[0].velocity[0] == 500 && now.setup.steps[0].moving[1].velocity[2] == -5);
    CHECK(gf::core::setMoving(dir.path(), 0, "Rod", {}, &error));
    CHECK(!gf::core::setMoving(dir.path(), 0, "Nobody", {1, 0, 0}, &error) && error.contains("no group"));
    now = gf::core::readStudy(dir.path(), &error);
    CHECK(now.setup.steps[0].moving.size() == 1);
    CHECK(!gf::core::addStep(dir.path(), "More", &error, "static") && error.contains("only step"));
    bool told = false, stiff = false;
    std::function<void(const std::vector<gf::core::OutlineItem> &)> look = [&](const std::vector<gf::core::OutlineItem> &items) {
        for (const auto &i : items) {
            told = told || (i.title == "Moving: Hammer" && i.detail == "x 500 mm/s as it starts");
            stiff = stiff || i.detail.contains("as stiff as the parts are");
            look(i.children);
        }
    };
    look(gf::core::studyOutline(now));
    CHECK(told && stiff);
}

// Two bars that yield: each takes half the speed, elastic up to the yield stress
// and the rest as a slower wave.
int dented(const QString &gfStudy, const QString &examples, const QString &out, bool byLaw)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out + "/inputs");
    CHECK(QFile::copy(examples + "/colliding-bars/bars.step", out + "/bars.step"));
    const double e = 210000, et = 21000, yields = 250, density = 7.85e-9, speed = 20000;
    QJsonObject study = bars(), setup = with({{"over time", QJsonObject{{"duration", 3.6e-5}, {"keep every", 2e-6}}},
                                              {"moving", one({{"group", "Hammer"}, {"velocity", QJsonObject{{"x", speed}}}})}});
    QJsonObject materials = setup["materials"].toObject(), steel = materials["Steel"].toObject();
    if (byLaw)  // the same straight hardening, no faster yield
        steel["johnson cook"] = QJsonObject{{"A", yields}, {"B", e * et / (e - et)}, {"n", 1}, {"C", 0}};
    else
        steel["plastic"] = "inputs/steel-plastic.inp";
    materials["Steel"] = steel;
    setup["materials"] = materials;
    study["setup"] = setup;
    QFile f(out + "/study.json"), curve(out + "/inputs/steel-plastic.inp");
    CHECK(f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(study).toJson()) > 0);
    CHECK(curve.open(QIODevice::WriteOnly) && curve.write(QString("*PLASTIC\n%1, 0\n%2, 1\n").arg(yields).arg(yields + e * et / (e - et)).toUtf8()) > 0);
    f.close(), curve.close();
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    CHECK(run.waitForFinished(500000) && run.exitCode() == 0);
    const QByteArray said = run.readAll();
    QFile report(out + "/steps/solve/runs/1/results/results.json"), csv(out + "/steps/solve/runs/1/results/over-time.csv");
    CHECK(report.open(QIODevice::ReadOnly) && csv.open(QIODevice::ReadOnly));
    if (!csv.isOpen()) {
        std::printf("%s\n", said.constData());
        return 1;
    }
    QString why;
    const gf::core::TimeTable table = gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &why);
    const double c = std::sqrt(e / density), slow = std::sqrt(et / density), elastic = yields / (density * c);
    const double force = (yields + density * slow * (speed / 2 - elastic)) * 100;
    double sum = 0;
    int rows = 0;
    for (size_t k = 0; k < table.rows(); ++k)
        if (table.columns[0][k] > 5e-6 && table.columns[0][k] < 3.5e-5)
            sum += table.columns[1][k], ++rows;
    const qsizetype dent = table.heads.indexOf("largest plastic strain %");
    std::printf("  %.0f N by hand, %.0f solved; plastic strain %.3f %%\n", force, sum / rows, dent > 0 ? table.columns[size_t(dent)].back() : -1);
    CHECK(rows > 10 && std::abs(sum / rows / force - 1) < 0.03);
    // Behind the slow wave, by hand: what the stress above yield leaves for good.
    const double strain = 100 * density * slow * (speed / 2 - elastic) * (e - et) / (e * et);
    CHECK(dent > 0 && table.columns[size_t(dent)].back() > 0.8 * strain);
    CHECK(QJsonDocument::fromJson(report.readAll()).object()["impact"].toObject()["energy"].toObject()["dents"].toBool());
    CHECK(said.contains("the rest went into denting it") && said.contains("a curve measured slowly") == !byLaw);
    return failures;
}

// A bar lands on a springy floor that only pushes. By hand it moves as its first
// natural movement on that spring, w L / c tan(w L / c) = k L / E, for half a
// period, and leaves as fast as it came.
int landed(const QString &gfStudy, const QString &examples, const QString &out)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    CHECK(QFile::copy(examples + "/colliding-bars/bars.step", out + "/bars.step"));
    const double bed = 800, c = std::sqrt(210000 / 7.85e-9), soft = bed * 100 / 210000;
    double x = std::sqrt(soft);
    for (int k = 0; k < 50; ++k)
        x = std::atan(soft / x) / 2 + x / 2;
    const double w = x * c / 100, leaves = 3.14159265358979 / w;
    QJsonObject study = bars();
    study["setup"] = with({{"over time", QJsonObject{{"duration", 1.2e-4}, {"keep every", 6e-6}}}},
                          {{"contact", QJsonValue()}, {"supports", one({{"group", "Hammer face"}, {"elastic", QJsonObject{{"stiffness", bed}, {"pushes only", true}}}})}});
    QFile f(out + "/study.json");
    CHECK(f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(study).toJson()) > 0);
    f.close();
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    CHECK(run.waitForFinished(500000) && run.exitCode() == 0);
    const QByteArray said = run.readAll();
    QFile csv(out + "/steps/solve/runs/1/results/over-time.csv"), report(out + "/steps/solve/runs/1/results/results.json");
    if (!csv.open(QIODevice::ReadOnly) || !report.open(QIODevice::ReadOnly)) {
        std::printf("%s\n", said.constData());
        return 1;
    }
    QString why;
    const gf::core::TimeTable table = gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &why);
    CHECK(table.heads.value(1) == "speed of Hammer mm/s" && table.rows() == 20);
    double off = 0;
    for (size_t k = 0; k < table.rows(); ++k) {
        const double at = table.columns[0][k];
        off = std::max(off, std::abs(table.columns[1][k] - (at < leaves ? 1000 * std::abs(std::cos(w * at)) : 1000)));
    }
    const double back = QJsonDocument::fromJson(report.readAll()).object()["impact"].toObject()["parts"].toArray()[0].toObject()["velocity at the end"].toArray()[0].toDouble();
    std::printf("  leaves after %.1f us by hand; the speed at most %.0f of 1000 off, %.0f at the end\n", 1e6 * leaves, off, back);
    CHECK(off < 40 && std::abs(back + 1000) < 20 && said.contains("what the elastic supports hold is not in it"));
    return failures;
}

// The bars glued end to end, one of them moving: by hand the speed goes over to
// the other in 2 L / c, and back in as long again.
int glued(const QString &gfStudy, const QString &examples, const QString &out)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    CHECK(QFile::copy(examples + "/colliding-bars/bars.step", out + "/bars.step"));
    QJsonObject study = bars();
    study["setup"] = with({{"over time", QJsonObject{{"duration", 8e-5}, {"keep every", 4e-6}}}},
                          {{"contact", one({{"between", QJsonArray{"Hammer face", "Rod face"}}, {"tied", true}})}});
    QFile f(out + "/study.json");
    CHECK(f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(study).toJson()) > 0);
    f.close();
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    CHECK(run.waitForFinished(500000) && run.exitCode() == 0);
    const QByteArray said = run.readAll();
    QFile csv(out + "/steps/solve/runs/1/results/over-time.csv");
    if (!csv.open(QIODevice::ReadOnly)) {
        std::printf("%s\n", said.constData());
        return 1;
    }
    QString why;
    const gf::core::TimeTable table = gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &why);
    const qsizetype rod = table.heads.indexOf("speed of Rod mm/s"), strain = table.heads.indexOf("energy in strain mJ");
    CHECK(rod == 2 && strain > 0 && table.rows() == 20);  // no force told
    double off = 0, energy = 0;
    const double over = 200 / std::sqrt(210000 / 7.85e-9);
    for (size_t k = 0; rod > 0 && strain > 0 && k < table.rows(); ++k) {
        const double at = table.columns[0][k] / over, hand = 1000 * std::abs(at < 1 ? at : 2 - at);
        off = std::max(off, std::abs(table.columns[size_t(rod)][k] - hand));
        energy = std::max(energy, std::abs((table.columns[size_t(strain)][k] + table.columns.back()[k]) / 39.25 - 1));
    }
    std::printf("  the glued bar's speed at most %.0f of 1000 off the one by hand, the energy %.1f %%\n", off, 100 * energy);
    CHECK(off < 40 && energy < 0.03 && !said.contains("not joined"));
    return failures;
}

// A bar pulled slowly tells how near to tearing it comes. By hand the share used up is
// the plastic strain over D1 + D2 exp(D3 / 3) where it is pulled one way alone.
int pulled(const QString &gfStudy, const QString &examples, const QString &out)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    CHECK(QFile::copy(examples + "/colliding-bars/bars.step", out + "/bars.step"));
    QDir().mkpath(out + "/inputs");
    QFile to(out + "/study.json"), curve(out + "/inputs/steel.inp");
    CHECK(to.open(QIODevice::WriteOnly) && curve.open(QIODevice::WriteOnly));
    curve.write("*PLASTIC\n400, 0\n1400, 1\n");
    // Both bars held at one end, their other ends drawn out by a hundredth.
    QJsonObject study = bars(), setup = with({}), groups = setup["groups"].toObject(), steel = setup["materials"].toObject()["Steel"].toObject();
    groups["Held"] = QJsonObject{{"faces", QJsonArray{1, 7}}};
    groups["Pulled"] = QJsonObject{{"faces", QJsonArray{2, 8}}};
    steel["plastic"] = "inputs/steel.inp";
    steel["tearing"] = QJsonObject{{"D1", 0.05}, {"D2", 0.4}, {"D3", -1.5}};
    setup["groups"] = groups;
    setup["materials"] = QJsonObject{{"Steel", steel}};
    setup.remove("contact");
    setup["supports"] = one({{"group", "Held"}, {"fixed", true}});
    setup["steps"] = one({{"name", "Pull"}, {"kind", "static"}, {"output", QJsonArray{"displacement", "stress", "plastic strain"}},
                          {"loads", one({{"group", "Pulled"}, {"displacement", QJsonObject{{"x", 1}, {"y", 0}, {"z", 0}}}})}});
    study["setup"] = setup;
    CHECK(to.write(QJsonDocument(study).toJson()) > 0);
    to.close(), curve.close();
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    CHECK(run.waitForFinished(500000) && run.exitCode() == 0);
    const QByteArray said = run.readAll();
    QString error;
    const gf::core::ResultsSeries s = toSeries(readFrd(out + "/steps/solve/runs/1/work/job.frd"), "job.frd", &error);
    if (s.points.empty()) {
        std::printf("%s\n", said.constData());
        CHECK(!"results");
        return failures;
    }
    vtkPointData *at = s.points.back().grid->GetPointData();
    vtkDataArray *near = at->GetArray("DUCT"), *strain = at->GetArray("PE"), *stress = at->GetArray("STRESS");
    CHECK(near && strain && stress);
    if (!near || !strain || !stress)
        return failures;
    const double byHand = 0.05 + 0.4 * std::exp(-0.5);
    double sum = 0;
    int nodes = 0;
    for (vtkIdType p = 0; p < near->GetNumberOfTuples(); ++p) {
        const double x = stress->GetComponent(p, 0);
        double across = 0;
        for (int c = 1; c < 6; ++c)
            across = std::max(across, std::abs(stress->GetComponent(p, c)));
        if (strain->GetTuple1(p) > 0.002 && across < 0.002 * x)
            sum += strain->GetTuple1(p) / near->GetTuple1(p), ++nodes;
    }
    std::printf("  tears at a strain of %.4f by hand, %.4f told (%d nodes)\n", byHand, sum / nodes, nodes);
    CHECK(nodes > 50 && std::abs(sum / nodes / byHand - 1) < 0.01);
    CHECK(said.contains("nothing would tear"));
    return failures;
}

// A shot through a plate that tears easily (examples/shot-plate): what tears is gone, the
// shot goes on through what lies behind, slower, and no energy comes from nowhere.
int shot(const QString &gfStudy, const QString &examples, const QString &out)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *file : {"study.json", "parts.step"})
        CHECK(QFile::copy(examples + "/shot-plate/" + file, out + "/" + file));
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    CHECK(run.waitForFinished(1700000) && run.exitCode() == 0);
    const QByteArray said = run.readAll();
    QFile report(out + "/steps/solve/runs/1/results/results.json"), csv(out + "/steps/solve/runs/1/results/over-time.csv");
    if (!report.open(QIODevice::ReadOnly) || !csv.open(QIODevice::ReadOnly)) {
        std::printf("%s\n", said.constData());
        CHECK(!"results");
        return failures;
    }
    const QJsonObject hit = QJsonDocument::fromJson(report.readAll()).object()["impact"].toObject(), energy = hit["energy"].toObject(),
                      gone = hit["torn"].toArray().at(0).toObject();
    double left = 0;
    for (const QJsonValue &p : hit["parts"].toArray())
        if (p["group"].toString() == "Shot")
            left = p["velocity at the end"].toArray()[2].toDouble();
    std::printf("  the shot goes on at %.0f m/s; %d elements torn, %.0f %% of the plate; energy %.4g, at most %.4g, %.4g at the end\n", left / 1000,
                gone["elements"].toInt(), gone["share %"].toDouble(), energy["at the start"].toDouble(), energy["most"].toDouble(),
                energy["at the end"].toDouble());
    CHECK(left < -250000 && left > -800000);
    CHECK(gone["elements"].toInt() > 50 && gone["share %"].toDouble() > 5 && gone["share %"].toDouble() < 60);
    CHECK(energy["most"].toDouble() < 1.02 * energy["at the start"].toDouble());
    for (const QJsonValue &p : hit["parts"].toArray())
        CHECK(p["velocity at the end"].toArray()[2].isDouble());  // of what is left of the plate, too
    CHECK(said.contains("Plate tears, from") && said.contains("depends on the mesh"));
    // What is torn stays torn.
    QString why;
    const gf::core::TimeTable table = gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &why);
    const qsizetype at = table.heads.indexOf("torn from Plate %");
    CHECK(at > 0 && std::is_sorted(table.columns[size_t(at)].begin(), table.columns[size_t(at)].end()));
    return failures;
}

int solved(const QString &gfStudy, const QString &examples, const QString &out)
{
    QDir(out).removeRecursively();
    QDir().mkpath(out);
    for (const char *file : {"study.json", "bars.step"})
        CHECK(QFile::copy(examples + "/colliding-bars/" + file, out + "/" + file));
    QProcess run;
    run.setProcessChannelMode(QProcess::MergedChannels);
    run.start(gfStudy, {"run", out});
    CHECK(run.waitForFinished(500000) && run.exitCode() == 0);
    if (run.exitCode() != 0) {
        std::printf("%s\n", run.readAll().constData());
        return 1;
    }
    const QString results = out + "/steps/solve/runs/1/results/";
    QFile f(results + "results.json"), csv(results + "over-time.csv");
    CHECK(f.open(QIODevice::ReadOnly) && csv.open(QIODevice::ReadOnly));
    const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object(), hit = all["impact"].toObject();
    const double c = std::sqrt(210000 / 7.85e-9), force = 7.85e-9 * c * 1000 * 100 / 2, touching = 200 / c;
    const QJsonObject pair = hit["contacts"].toArray()[0].toObject();
    const double impulse = pair["impulse"].toDouble(), most = pair["most"].toDouble(), from = pair["from"].toDouble(), to = pair["to"].toDouble();
    const double first = hit["parts"].toArray()[0].toObject()["velocity at the end"].toArray()[0].toDouble(),
                 second = hit["parts"].toArray()[1].toObject()["velocity at the end"].toArray()[0].toDouble();
    std::printf("  %.0f N by hand, %.0f in the mean, %.0f at most; touching %.1f us by hand, %.1f to %.1f told; speeds %.1f and %.1f of 0 and 1000\n",
                force, impulse / touching, most, 1e6 * touching, 1e6 * from, 1e6 * to, first, second);
    CHECK(std::abs(impulse / touching / force - 1) < 0.03);
    CHECK(most > force && most < 1.15 * force);  // a square bar's front overshoots a little
    CHECK(std::abs(from - 1e-5) <= 4.1e-6 && std::abs(to - 1e-5 - touching) <= 4.1e-6);  // the times kept are 2 us apart
    CHECK(std::abs(first) < 20 && std::abs(second - 1000) < 20 && std::abs(first + second - 1000) < 1);
    const QJsonObject energy = hit["energy"].toObject();
    CHECK(std::abs(energy["at the start"].toDouble() - 39.25) < 0.01 && std::abs(energy["at the end"].toDouble() / 39.25 - 1) < 0.02
          && energy["most"].toDouble() < 39.25 * 1.02);
    CHECK(all["notes"].toArray().isEmpty());
    QString why;
    const gf::core::TimeTable table = gf::core::readTimeTable(QString::fromUtf8(csv.readAll()), &why);
    CHECK(table.rows() == 50 && table.heads.contains("speed of Rod mm/s"));
    return failures;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && QString(argv[1]) == "--solved")
        return solved(argv[2], argv[3], argv[4]) ? 1 : 0;
    if (argc == 5 && QString(argv[1]) == "--pulled")
        return pulled(argv[2], argv[3], argv[4]) ? 1 : 0;
    if (argc == 5 && QString(argv[1]) == "--shot")
        return shot(argv[2], argv[3], argv[4]) ? 1 : 0;
    if (argc == 5 && QString(argv[1]) == "--landed")
        return landed(argv[2], argv[3], argv[4]) ? 1 : 0;
    if (argc == 5 && QString(argv[1]) == "--glued")
        return glued(argv[2], argv[3], argv[4]) ? 1 : 0;
    if (argc == 5 && QString(argv[1]).startsWith("--dented"))
        return dented(argv[2], argv[3], argv[4], QString(argv[1]) == "--dented-by-law") ? 1 : 0;
    for (const auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "ok  " : "FAIL", name);
    }
    return failures ? 1 : 0;
}
