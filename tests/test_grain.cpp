// Materials stiffer one way than another (core/Grain, study spec 4.3): their nine
// values, which way they lie, and what is refused.

#include "calculix/DeckWriter.h"
#include "core/Grain.h"
#include "core/MaterialCard.h"
#include "core/MaterialChoice.h"
#include "core/MaterialSave.h"
#include "core/Setup.h"
#include "core/StudyEdit.h"
#include "core/StudyOutline.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>
#include <functional>

using namespace gf::core;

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

bool near(double a, double b) { return std::abs(a - b) < 1e-12 * std::max({1.0, std::abs(a), std::abs(b)}); }

// A value by its name; not a number where there is none.
double given(const MaterialCard &card, const QString &name) { return card.values.count(name) ? card.values.at(name).value : NAN; }
double given(const Material &m, const QString &name) { return m.values.count(name) ? m.values.at(name) : NAN; }

const std::vector<double> wood{11000, 900, 500, 0.37, 0.47, 0.43, 700, 650, 35};
Material made(const std::vector<double> &v)
{
    Material m;
    m.name = "Wood";
    for (size_t k = 0; k < v.size(); ++k)
        m.values[valuesByDirection()[int(k)]] = v[k];
    return m;
}
QString refusal(std::vector<double> v, size_t at, double with)
{
    v[at] = with;
    QString why;
    return nineValues(made(v), &why) ? QString() : why;
}

QJsonObject setupJson()
{
    QFile f(QString(GF_FIXTURES) + "/calculix/box-grain/pull.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject() : QJsonObject();
}
QString readingSays(const QJsonObject &setup)
{
    QString error;
    readSetup(setup, &error);
    return error;
}
QJsonObject lying(const char *how)
{
    QJsonObject s = setupJson();
    s["directions"] = QJsonDocument::fromJson(how).object();
    return s;
}
QJsonObject with(QJsonObject s, const QString &key, const QJsonValue &value)  // beside the wood's values, or in them
{
    QJsonObject materials = s["materials"].toObject(), m = materials["Wood"].toObject(), v = m["values"].toObject();
    if (key == "plastic" || key == "card" || key == "hyperfoam")
        m[key] = value;
    else if (value.isNull())
        v.remove(key);
    else
        v[key] = value;
    m["values"] = v;
    materials["Wood"] = m;
    s["materials"] = materials;
    return s;
}
QString deckSays(const QJsonObject &json, QString *deck = nullptr)
{
    static QString error;
    static const ResultsSeries bare = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/box.step", {10, 2}, &error);
    QString why;
    const Setup setup = readSetup(json, &why);
    if (!why.isEmpty())
        return why;
    ResultsSeries box = bare;
    if (!gf::mesh::addGroupSets(box, setup, &why))
        return why;
    const QString text = gf::calculix::analysisInp(setup, box, "mesh.inp", &why);
    if (deck)
        *deck = text;
    return why;
}

} // namespace

CASE(nine_values_no_material_can_have_are_refused)
{
    QString why;
    CHECK(nineValues(made(wood), &why).has_value());
    CHECK(byDirection(made(wood)));
    CHECK(!byDirection(Material{}));
    CHECK(refusal(wood, 0, 0) == "YoungsModulusX is 0; it is above 0");
    CHECK(refusal(wood, 8, -35) == "ShearModulusYZ is -35; it is above 0");
    // The ratio XY may be above a half here (up to the root of 11000 / 900) and is right; but the
    // root of 900 / 11000, 0.286, is the most of the other one: given a card with X and Y swapped,
    // 0.37 is caught.
    CHECK(refusal(wood, 3, 1.1).isEmpty());
    const QString swapped = refusal({900, 11000, 500, 0.37, 0.47, 0.43, 700, 650, 35}, 8, 35);
    CHECK(swapped.startsWith("PoissonRatioXY is 0.37, and with these moduli no material has one of 0.286 or more"));
    // Each within its own, the three together too much: with moduli all alike, 0.6 thrice is
    // past the half where a block pressed from all sides stops pushing back.
    CHECK(refusal({100, 100, 100, 0.6, 0.6, 0.6, 40, 40, 40}, 8, 40).startsWith("its three Poisson's ratios are too large together"));
    CHECK(refusal({100, 100, 100, 0.499, 0.499, 0.499, 40, 40, 40}, 8, 40).isEmpty());
    Material lacks = made(wood);
    lacks.values.erase("ShearModulusYZ");
    CHECK(!nineValues(lacks, &why) && why == "its stiffness goes by direction, and that takes nine values; it lacks ShearModulusYZ");
}

CASE(the_axes_lie_as_said_and_turn_round_the_pith)
{
    // Across is made square to along; the third by the right hand.
    const auto a = grainAxes({{0, 0, 2}, {3, 0, 5}, {}}, {7, 8, 9});
    CHECK(a && near((*a)[0][2], 1) && near((*a)[1][0], 1) && near((*a)[1][2], 0) && near((*a)[2][1], 1));
    // Round a pith through (1, 2, 0) along z: at (1, 5, 4), Y straight out is y.
    const Grain log{{0, 0, 1}, {}, std::array<double, 3>{1, 2, 0}};
    const auto b = grainAxes(log, {1, 5, 4});
    CHECK(b && near((*b)[1][1], 1) && near((*b)[2][0], -1));
    CHECK(!grainAxes(log, {1, 2, 30}));  // on the pith nothing is out from it
    CHECK(grainWords(log) == "along z, round the pith through 1, 2, 0");
    CHECK(grainWords({{-1, 0, 0}, {0, 1, 1}, {}}) == "along -x, across (0, 1, 1)");
}

CASE(what_does_not_say_which_way_it_lies_is_refused)
{
    CHECK(readingSays(setupJson()).isEmpty());
    CHECK(readingSays(lying(R"({"Plank": {"along": {"x": 1}, "across": {"y": 1}}})")) == "directions: no group \"Plank\"");
    CHECK(readingSays(lying(R"({"Pulled": {"along": {"x": 1}, "across": {"y": 1}}})")) == "directions: group \"Pulled\" holds no solids");
    CHECK(readingSays(lying(R"({"Block": {"across": {"y": 1}}})")).startsWith("directions.Block.along: not given"));
    CHECK(readingSays(lying(R"({"Block": {"along": {"x": 0}, "across": {"y": 1}}})")).startsWith("directions.Block.along: 0 long"));
    CHECK(readingSays(lying(R"({"Block": {"along": {"x": 1}}})")).startsWith("directions.Block: it takes \"across\""));
    CHECK(readingSays(lying(R"({"Block": {"along": {"x": 1}, "across": {"y": 1}, "center": {"x": 0}}})")).startsWith("directions.Block: it takes \"across\""));
    CHECK(readingSays(lying(R"({"Block": {"along": {"x": 1}, "across": {"x": -2}}})")) == "directions.Block.across: the same way as along; it goes across it");
    CHECK(readingSays(lying(R"({"Block": {"along": {"x": 1}, "across": {"y": 1}, "angle": 3}})")).startsWith("directions.Block.angle: not a word here"));
    // And one whose directions are not said at all, by the deck.
    CHECK(deckSays(lying("{}")).startsWith("material Wood's stiffness goes by direction, and the set-up does not say which way it lies in Block"));
}

CASE(a_stiffness_is_by_direction_or_the_same_all_round)
{
    CHECK(readingSays(with(setupJson(), "YoungsModulus", 9000)).startsWith("materials.Wood.values.YoungsModulus: and a stiffness by direction (YoungsModulusX and the rest)"));
    CHECK(readingSays(with(setupJson(), "PoissonRatio", 0.3)).startsWith("materials.Wood.values.PoissonRatio: and a stiffness by direction"));
    CHECK(readingSays(with(setupJson(), "plastic", "inputs/a.inp")).contains("a plastic curve is one metal's"));
    CHECK(readingSays(with(setupJson(), "PoissonRatioYZ", 1.4)).startsWith("materials.Wood.values: PoissonRatioYZ is 1.4"));
    CHECK(readingSays(with(setupJson(), "ShearModulusZY", 1)).endsWith("PoissonRatioYZ, ShearModulusXY, ShearModulusXZ, ShearModulusYZ"));
    CHECK(deckSays(with(setupJson(), "ShearModulusYZ", QJsonValue())) == "material Wood: its stiffness goes by direction, and that takes nine values; it lacks ShearModulusYZ");
}

CASE(one_material_lies_two_ways_in_one_deck)
{
    QString deck;
    CHECK(deckSays(setupJson(), &deck).isEmpty());
    CHECK(deck.contains("*ELASTIC, TYPE=ENGINEERING CONSTANTS\n11000, 900, 500, 0.37, 0.47, 0.43, 700, 650\n35\n"));
    CHECK(deck.contains("*ORIENTATION, NAME=LIES1, SYSTEM=RECTANGULAR\n0, 0, 1, 1, 0, 0\n*SOLID SECTION, ELSET=Block, MATERIAL=Wood, ORIENTATION=LIES1\n"));
    // About a line ccx's first axis is out from it, its third along it: the wood's Y, Z and X,
    // its ratio XY read the other way round, 0.37 x 900 / 11000.
    CHECK(deckSays(with(lying(R"({"Block": {"along": {"z": 3}, "center": {"x": 5, "y": -40}}})"), "Density", 4.5e-10), &deck).isEmpty());
    CHECK(deck.contains("*ELASTIC, TYPE=ENGINEERING CONSTANTS\n900, 500, 11000, 0.43, 0.030272727272727"));
    CHECK(deck.contains("SYSTEM=CYLINDRICAL\n5, -40, 0, 5, -40, 1\n*SOLID SECTION, ELSET=Block, MATERIAL=ROUND1_Wood, ORIENTATION=LIES1\n"));
    CHECK(deck.count("*MATERIAL, NAME=") == 1 && deck.contains("*MATERIAL, NAME=ROUND1_Wood\n") && deck.count("*DENSITY") == 1);
}

CASE(what_is_not_checked_with_it_is_refused)
{
    QJsonObject s = with(with(setupJson(), "ThermalConductivity", 0.1), "ThermalExpansionCoefficient", 4e-6);
    s["steps"] = QJsonDocument::fromJson(R"([{"name": "Warm", "kind": "thermal stress", "start temperature": 293.15,
        "loads": [{"group": "Pulled", "temperature": 350}, {"group": "Back", "temperature": 300}]}])").array();
    CHECK(deckSays(s) == "step Warm: thermal stress with Wood, whose stiffness goes by direction, is not checked yet");
}

CASE(freecads_card_gives_the_nine_and_takes_them_back)
{
    QTemporaryDir dir;
    QFile card(dir.filePath("Oak.FCMat"));
    CHECK(card.open(QIODevice::WriteOnly));
    card.write("---\nGeneral:\n  UUID: \"0b9fd4f7-3a0c-4d43-9b8e-0a2f0c0f4a11\"\n  Name: \"Oak\"\nModels:\n"
               "  OrthotropicLinearElastic:\n    UUID: \"b19ccc6b-a431-418e-91c2-0ac8c649d146\"\n"
               "    YoungsModulusX: \"11 GPa\"\n    YoungsModulusY: \"900000 kPa\"\n    YoungsModulusZ: \"500 MPa\"\n"
               "    PoissonRatioXY: \"0.37\"\n    PoissonRatioXZ: \"0.47\"\n    PoissonRatioYZ: \"0.43\"\n"
               "    ShearModulusXY: \"700 MPa\"\n    ShearModulusXZ: \"650 MPa\"\n    ShearModulusYZ: \"35 MPa\"\n"
               "  LinearElastic:\n    UUID: \"7b561d1d-fb9b-44f6-9da9-56a4f74d7536\"\n    YoungsModulus: \"9 GPa\"\n    Density: \"450 kg/m^3\"\n");
    card.close();
    const MaterialCard read = readMaterialCard(card.fileName(), Units::MillimetreNewtonSecond);
    CHECK(read.ok() && read.values.size() == 11);
    CHECK(near(given(read, "YoungsModulusX"), 11000) && near(given(read, "ShearModulusYZ"), 35));

    // By direction where the card gives both; the study's own word goes first.
    auto filled = [&](const std::map<QString, double> &typed) {
        Setup s;
        Material m;
        m.name = "Oak";
        m.card = "Oak.FCMat";
        m.values = typed;
        s.materials.push_back(m);
        QString error;
        CHECK(fillFromCards(s, dir.path(), &error));
        return s;
    };
    const Setup own = filled({});
    CHECK(own.materials[0].values.size() == 10 && !own.materials[0].values.count("YoungsModulus") && nineValues(own.materials[0], nullptr));
    CHECK(given(filled({{"YoungsModulusX", 12000}}).materials[0], "YoungsModulusX") == 12000);
    const Setup round = filled({{"PoissonRatio", 0.3}});
    CHECK(!byDirection(round.materials[0]) && near(given(round.materials[0], "YoungsModulus"), 9000) && round.materials[0].values.size() == 3);

    // Written again as FreeCAD's, and read back the same.
    const SavedCard saved = saveMaterialCard(own, dir.path(), "Oak", dir.filePath("mine"), QDate(2026, 12, 29));
    CHECK(saved.error.isEmpty() && saved.left.isEmpty());
    const MaterialCard back = readMaterialCard(saved.path, Units::MetreNewtonSecond);
    CHECK(back.ok() && back.values.size() == 10 && near(given(back, "YoungsModulusY") / 9e8, 1) && near(given(back, "PoissonRatioYZ"), 0.43));

    // A card with the nine lacks nothing a solid's step needs.
    LibraryCard choice;
    choice.card = read;
    CHECK(unusableReason(choice, {"YoungsModulus", "PoissonRatio", "Density"}).isEmpty());
    choice.card.values.erase("ShearModulusXZ");
    CHECK(unusableReason(choice, {"YoungsModulus", "PoissonRatio"}) == "no shear modulus XZ");
}

CASE(a_group_renamed_keeps_which_way_it_lies)
{
    QTemporaryDir dir;
    QFile study(dir.filePath("study.json"));
    CHECK(study.open(QIODevice::WriteOnly));
    study.write(QJsonDocument(QJsonObject{{"format", "gridforge-study"}, {"version", "1.0"}, {"steps", QJsonArray{}}, {"setup", setupJson()}}).toJson());
    study.close();
    QString error;
    CHECK(renameGroup(dir.path(), "Block", "Plank", &error));
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    const Study now = readStudy(dir.path(), &error);
    CHECK(now.setup.directions.size() == 1 && now.setup.directions.count("Plank"));
    // Its nine values are edited in place of the two.
    QStringList names;
    for (const EditableField &f : editableFields(now, "material:Wood"))
        names << f.name;
    CHECK(names.contains("ShearModulusYZ") && !names.contains("YoungsModulus") && !names.contains("PoissonRatio"));
}

CASE(a_direction_is_typed_as_an_axis_or_three_numbers)
{
    using V = std::array<double, 3>;
    CHECK(parseWay(" -Y ") == V({0, -1, 0}) && parseWay("x") == V({1, 0, 0}) && parseWay("0.5, 0 ; -2") == V({0.5, 0, -2}));
    CHECK(!parseWay("") && !parseWay("w") && !parseWay("0 0 0") && !parseWay("1, 2") && !parseWay("1 2 nan"));
    CHECK(parseThree("0, 0, 0") == V({0, 0, 0}));
    CHECK(wayText({0, 0, -3}) == "-z" && wayText({0.5, 0, -2}) == "0.5, 0, -2" && parseWay(wayText({0.1, 0.2, 0.3})) == V({0.1, 0.2, 0.3}));
}

CASE(a_face_picked_lays_one_way_and_the_other_follows)
{
    using V = std::array<double, 3>;
    // The first: the other along the part's axis most square to it.
    const Grain a = laidAlong({}, {0, 0, 1});
    CHECK(a.across == V({1, 0, 0}) && !a.center);
    // Across said next, the grain stays; along laid the same way as across, across moves.
    const Grain b = laidAcross(a, {0, -1, 0});
    CHECK(b.along == V({0, 0, 1}) && b.across == V({0, -1, 0}));
    const Grain c = laidAlong(b, {0, 1, 0});
    CHECK(c.along == V({0, 1, 0}) && c.across == V({1, 0, 0}));
    const Grain d = laidAcross(b, {0, 0, 1});
    CHECK(d.along == V({1, 0, 0}) && d.across == V({0, 0, 1}));
    // A log keeps its pith as its grain turns; its Y said, it is a plank.
    const Grain log{{0, 0, 1}, {}, V{1, 2, 3}};
    CHECK(laidAlong(log, {1, 0, 0}).center && !laidAcross(log, {1, 0, 0}).center);
}

CASE(a_material_the_same_all_round_is_made_one_by_direction)
{
    QTemporaryDir dir;
    QFile study(dir.filePath("study.json"));
    CHECK(study.open(QIODevice::WriteOnly));
    QJsonObject setup = setupJson();
    setup.remove("directions");
    setup["materials"] = QJsonObject{{"Wood", QJsonObject{{"values", QJsonObject{{"YoungsModulus", 9000}, {"PoissonRatio", 0.25}, {"Density", 4.5e-10}}}}}};
    study.write(QJsonDocument(QJsonObject{{"format", "gridforge-study"}, {"version", "1.0"}, {"steps", QJsonArray{}}, {"setup", setup}}).toJson());
    study.close();
    QString error;
    CHECK(makeByDirection(dir.path(), "Wood", &error));
    const Study now = readStudy(dir.path(), &error);
    const Material &m = now.setup.materials.at(0);
    CHECK(m.values.size() == 10 && given(m, "YoungsModulusZ") == 9000 && given(m, "PoissonRatioXZ") == 0.25 && near(given(m, "ShearModulusYZ"), 3600));
    CHECK(now.setup.directions.size() == 1 && nineValues(m, nullptr));
    CHECK(!makeByDirection(dir.path(), "Wood", &error) && error == "Wood's stiffness goes by direction already");
    CHECK(layGrain(dir.path(), "Block", {{0, 0, 1}, {}, std::array<double, 3>{1, 2, 0}}, &error));
    CHECK(grainWords(readStudy(dir.path(), &error).setup.directions.at("Block")) == "along z, round the pith through 1, 2, 0");
    CHECK(!layGrain(dir.path(), "Block", {{0, 0, 1}, {0, 0, 2}, {}}, &error) && error.contains("the same way as along"));

    // One given without its directions is said in the tree.
    QJsonObject root = QJsonDocument::fromJson([&] { QFile f(dir.filePath("study.json")); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }()).object();
    QJsonObject bare = root["setup"].toObject();
    bare.remove("directions");
    root["setup"] = bare;
    QFile again(dir.filePath("study.json"));
    CHECK(again.open(QIODevice::WriteOnly | QIODevice::Truncate));
    again.write(QJsonDocument(root).toJson());
    again.close();
    QString note;
    for (const OutlineItem &item : studyOutline(readStudy(dir.path(), &error)))
        if (item.title == "Materials")
            note = item.status + ": " + item.statusNote;
    CHECK(note == "missing: Which way Wood lies in Block is not said yet");
}

int main()
{
    for (const auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "ok  " : "FAIL", name);
    }
    return failures ? 1 : 0;
}
