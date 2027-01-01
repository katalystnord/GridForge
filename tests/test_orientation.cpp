// Values by direction (core/Orientation, study spec 4.3): the nine of them, how a part's
// material is turned, what is taken where nobody says, and what is refused.

#include "calculix/DeckWriter.h"
#include "core/Orientation.h"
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

const std::vector<double> nine{11000, 900, 500, 0.37, 0.47, 0.43, 700, 650, 35};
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
    QFile f(QString(GF_FIXTURES) + "/calculix/box-by-direction/pull.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject() : QJsonObject();
}
QString readingSays(const QJsonObject &setup)
{
    QString error;
    readSetup(setup, &error);
    return error;
}
QJsonObject turned(const char *how)
{
    QJsonObject s = setupJson();
    s["orientations"] = QJsonDocument::fromJson(how).object();
    return s;
}
QJsonObject with(QJsonObject s, const QString &key, const QJsonValue &value)  // beside the material's values, or in them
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
    CHECK(nineValues(made(nine), &why).has_value());
    CHECK(byDirection(made(nine)));
    CHECK(!byDirection(Material{}));
    CHECK(refusal(nine, 0, 0) == "YoungsModulusX is 0; it is above 0");
    CHECK(refusal(nine, 8, -35) == "ShearModulusYZ is -35; it is above 0");
    // The ratio XY may be above a half here (up to the root of 11000 / 900) and is right; but the
    // root of 900 / 11000, 0.286, is the most of the other one: given a card with X and Y swapped,
    // 0.37 is caught.
    CHECK(refusal(nine, 3, 1.1).isEmpty());
    const QString swapped = refusal({900, 11000, 500, 0.37, 0.47, 0.43, 700, 650, 35}, 8, 35);
    CHECK(swapped.startsWith("PoissonRatioXY is 0.37, and with these moduli no material has one of 0.286 or more"));
    // Each within its own, the three together too much: with moduli all alike, 0.6 thrice is
    // past the half where a block pressed from all sides stops pushing back.
    CHECK(refusal({100, 100, 100, 0.6, 0.6, 0.6, 40, 40, 40}, 8, 40).startsWith("its three Poisson's ratios are too large together"));
    CHECK(refusal({100, 100, 100, 0.499, 0.499, 0.499, 40, 40, 40}, 8, 40).isEmpty());
    Material lacks = made(nine);
    lacks.values.erase("ShearModulusYZ");
    CHECK(!nineValues(lacks, &why) && why == "its stiffness goes by direction, and that takes nine values; it lacks ShearModulusYZ");
}

CASE(the_axes_are_turned_as_said_and_about_a_line)
{
    // Y is made square to X; Z by the right hand.
    const auto a = orientationAxes({{0, 0, 2}, {3, 0, 5}, {}}, {7, 8, 9});
    CHECK(a && near((*a)[0][2], 1) && near((*a)[1][0], 1) && near((*a)[1][2], 0) && near((*a)[2][1], 1));
    // About the line through (1, 2, 0) along z: at (1, 5, 4), Y straight out is y.
    const Orientation wound{{0, 0, 1}, {}, std::array<double, 3>{1, 2, 0}};
    const auto b = orientationAxes(wound, {1, 5, 4});
    CHECK(b && near((*b)[1][1], 1) && near((*b)[2][0], -1));
    CHECK(!orientationAxes(wound, {1, 2, 30}));  // on the line nothing is out from it
    CHECK(orientationWords(wound) == "X along z, Y out from the line through 1, 2, 0");
    CHECK(orientationWords({{-1, 0, 0}, {0, 1, 1}, {}}) == "X along -x, Y along (0, 1, 1)");
}

CASE(what_contradicts_itself_is_refused_and_what_is_left_out_is_not)
{
    CHECK(readingSays(setupJson()).isEmpty());
    CHECK(readingSays(turned(R"({"Plank": {"X": {"x": 1}}})")) == "orientations: no group \"Plank\"");
    CHECK(readingSays(turned(R"({"Pulled": {"X": {"x": 1}}})")) == "orientations: group \"Pulled\" holds no solids");
    CHECK(readingSays(turned(R"({"Block": {"X": {"x": 0}}})")).startsWith("orientations.Block.X: 0 long"));
    CHECK(readingSays(turned(R"({"Block": {"X": {"x": 1}, "Y": {"y": 1}, "center": {"x": 0}}})")).startsWith("orientations.Block: \"Y\", which way"));
    CHECK(readingSays(turned(R"({"Block": {"X": {"x": 1}, "Y": {"x": -2}}})")).startsWith("orientations.Block.Y: the same way as X"));
    CHECK(readingSays(turned(R"({"Block": {"X": {"x": 1}, "angle": 3}})")).startsWith("orientations.Block.angle: not a word here"));
    // One of them alone is enough, the other along the model's axis most square to it.
    auto read = [](const char *how) {
        QString error;
        const Setup s = readSetup(turned(how), &error);
        return error.isEmpty() ? orientationWords(s.orientationOf("Block")) : error;
    };
    CHECK(read(R"({"Block": {"X": {"z": 1}}})") == "X along z, Y along x");
    CHECK(read(R"({"Block": {"Y": {"x": 1}}})") == "X along y, Y along x");
    CHECK(read(R"({"Block": {"center": {"y": 2}}})") == "X along x, Y out from the line through 0, 2, 0");
    CHECK(read("{}") == "X along x, Y along y");
}

CASE(nobody_says_how_it_is_turned_and_it_is_solved_as_the_models_and_says_so)
{
    QString said, unsaid;
    CHECK(deckSays(turned("{}"), &unsaid).isEmpty());
    CHECK(unsaid.contains("SYSTEM=RECTANGULAR\n1, 0, 0, 0, 1, 0\n*SOLID SECTION, ELSET=Block, MATERIAL=Wood, ORIENTATION=LIES1\n"));
    CHECK(unsaid.contains("** Wood in Block: X along x, Y along y (the study does not say, so as the model's)\n"));
    CHECK(deckSays(turned(R"({"Block": {"X": {"x": 1}, "Y": {"y": 1}}})"), &said).isEmpty());
    CHECK(said.contains("** Wood in Block: X along x, Y along y\n") && said == unsaid.replace(" (the study does not say, so as the model's)", ""));
}

CASE(a_material_without_values_by_direction_hears_nothing_of_it)
{
    // Not in the deck, the tree or the fields to edit.
    QJsonObject s = turned("{}");
    s["materials"] = QJsonObject{{"Wood", QJsonObject{{"values", QJsonObject{{"YoungsModulus", 9000}, {"PoissonRatio", 0.25}}}}}};
    QString deck;
    CHECK(deckSays(s, &deck).isEmpty() && deck.contains("*ELASTIC\n") && !deck.contains("ORIENTATION") && !deck.contains("X along"));
    QTemporaryDir dir;
    QFile study(dir.filePath("study.json"));
    CHECK(study.open(QIODevice::WriteOnly));
    study.write(QJsonDocument(QJsonObject{{"format", "gridforge-study"}, {"version", "1.0"}, {"steps", QJsonArray{}}, {"setup", s}}).toJson());
    study.close();
    QString error;
    const Study now = readStudy(dir.path(), &error);
    for (const OutlineItem &item : studyOutline(now))
        CHECK(!(item.title + item.detail + item.statusNote).contains("direction"));
    for (const EditableField &f : editableFields(now, "material:Wood"))
        CHECK(!valuesByDirection().contains(f.name));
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

CASE(one_material_is_turned_two_ways_in_one_deck)
{
    QString deck;
    CHECK(deckSays(setupJson(), &deck).isEmpty());
    CHECK(deck.contains("*ELASTIC, TYPE=ENGINEERING CONSTANTS\n11000, 900, 500, 0.37, 0.47, 0.43, 700, 650\n35\n"));
    CHECK(deck.contains("*ORIENTATION, NAME=LIES1, SYSTEM=RECTANGULAR\n0, 0, 1, 1, 0, 0\n*SOLID SECTION, ELSET=Block, MATERIAL=Wood, ORIENTATION=LIES1\n"));
    // About a line ccx's first axis is out from it, its third along it: the material's Y, Z and X,
    // its ratio XY read the other way round, 0.37 x 900 / 11000.
    CHECK(deckSays(with(turned(R"({"Block": {"X": {"z": 3}, "center": {"x": 5, "y": -40}}})"), "Density", 4.5e-10), &deck).isEmpty());
    CHECK(deck.contains("*ELASTIC, TYPE=ENGINEERING CONSTANTS\n900, 500, 11000, 0.43, 0.030272727272727"));
    CHECK(deck.contains("SYSTEM=CYLINDRICAL\n5, -40, 0, 5, -40, 1\n*SOLID SECTION, ELSET=Block, MATERIAL=ROUND1_Wood, ORIENTATION=LIES1\n"));
    CHECK(deck.count("*MATERIAL, NAME=") == 1 && deck.contains("*MATERIAL, NAME=ROUND1_Wood\n") && deck.count("*DENSITY") == 1);
}

CASE(what_shrinks_is_written_along_the_materials_own_axes)
{
    auto shrinking = [](QJsonObject s) {
        QJsonObject materials = s["materials"].toObject(), wood = materials["Wood"].toObject();
        wood["shrinkage"] = QJsonObject{{"X", 0.01}, {"Y", 0.004}, {"Z", -0.002}};
        materials["Wood"] = wood;
        s["materials"] = materials;
        return s;
    };
    QString deck;
    CHECK(deckSays(shrinking(setupJson()), &deck).isEmpty());
    CHECK(deck.contains("*EXPANSION, TYPE=ORTHO, ZERO=0\n-0.01, -0.004, 0.002\n"));
    CHECK(deck.count("*INITIAL CONDITIONS, TYPE=TEMPERATURE\nNALL, 0\n") == 1 && deck.count("*TEMPERATURE\nNALL, 1\n") == 1);
    CHECK(deck.contains("*STEP, NLGEOM") && deck.contains("turned on by itself: Wood shrinks"));
    // About a line ccx's axes are the material's Y, Z and X.
    const char *round = R"({"Block": {"X": {"z": 3}, "center": {"x": 5, "y": -40}}})";
    CHECK(deckSays(shrinking(turned(round)), &deck).isEmpty());
    CHECK(deck.contains("*EXPANSION, TYPE=ORTHO, ZERO=0\n-0.004, 0.002, -0.01\n") && deck.count("*EXPANSION") == 1);
    // A material the same all ways round is turned for its shrinkage.
    QJsonObject even = turned(round);
    even["materials"] = QJsonObject{{"Wood", QJsonObject{{"values", QJsonObject{{"YoungsModulus", 9000}, {"PoissonRatio", 0.25}}}}}};
    CHECK(deckSays(shrinking(even), &deck).isEmpty());
    CHECK(deck.contains("*ELASTIC\n") && deck.contains("-0.004, 0.002, -0.01\n") && deck.contains("MATERIAL=ROUND1_Wood, ORIENTATION=LIES1\n"));
    // Steps other than static ones are not made with it yet.
    QJsonObject rings = shrinking(setupJson());
    rings["steps"] = QJsonDocument::fromJson(R"([{"name": "Ring", "kind": "frequency", "modes": 3}])").array();
    CHECK(deckSays(rings).contains("step Ring: material Wood shrinks"));
}

// Filled in two goes, the second wrote into the name, and the orientation was named "%4".
CASE(a_name_with_a_percent_sign_leaves_the_deck_whole)
{
    const QByteArray plain = QJsonDocument(setupJson()).toJson();
    QString deck, usual;
    CHECK(deckSays(setupJson(), &usual).isEmpty());
    const QJsonObject named = QJsonDocument::fromJson(QByteArray(plain).replace("Block", "Fill 20%1").replace("Wood", "Mix 5%2")).object();
    CHECK(named != setupJson() && deckSays(named, &deck).isEmpty());
    CHECK(deck.contains("** Mix 5%2 in Fill 20%1: "));
    CHECK(deck.replace("Fill_20%1", "Block").replace("Mix_5%2", "Wood").replace("Fill 20%1", "Block").replace("Mix 5%2", "Wood") == usual);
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

CASE(a_group_renamed_keeps_how_it_is_turned)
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
    CHECK(now.setup.orientations.size() == 1 && now.setup.orientations.count("Plank"));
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

CASE(a_face_picked_turns_one_axis_and_the_other_follows)
{
    using V = std::array<double, 3>;
    // The first: the other along the part's axis most square to it.
    const Orientation a = turnedX({}, {0, 0, 1});
    CHECK(a.y == V({1, 0, 0}) && !a.center);
    // Y said next, X stays; X turned the way Y goes, Y moves.
    const Orientation b = turnedY(a, {0, -1, 0});
    CHECK(b.x == V({0, 0, 1}) && b.y == V({0, -1, 0}));
    const Orientation c = turnedX(b, {0, 1, 0});
    CHECK(c.x == V({0, 1, 0}) && c.y == V({1, 0, 0}));
    const Orientation d = turnedY(b, {0, 0, 1});
    CHECK(d.x == V({1, 0, 0}) && d.y == V({0, 0, 1}));
    // About a line, it keeps the line as its X turns; its Y said, it is straight.
    const Orientation wound{{0, 0, 1}, {}, V{1, 2, 3}};
    CHECK(turnedX(wound, {1, 0, 0}).center && !turnedY(wound, {1, 0, 0}).center);
}

CASE(a_material_the_same_in_all_directions_is_given_values_by_direction)
{
    QTemporaryDir dir;
    QFile study(dir.filePath("study.json"));
    CHECK(study.open(QIODevice::WriteOnly));
    QJsonObject setup = setupJson();
    setup.remove("orientations");
    setup["materials"] = QJsonObject{{"Wood", QJsonObject{{"values", QJsonObject{{"YoungsModulus", 9000}, {"PoissonRatio", 0.25}, {"Density", 4.5e-10}}}}}};
    study.write(QJsonDocument(QJsonObject{{"format", "gridforge-study"}, {"version", "1.0"}, {"steps", QJsonArray{}}, {"setup", setup}}).toJson());
    study.close();
    QString error;
    CHECK(makeByDirection(dir.path(), "Wood", &error));
    const Study now = readStudy(dir.path(), &error);
    const Material &m = now.setup.materials.at(0);
    CHECK(m.values.size() == 10 && given(m, "YoungsModulusZ") == 9000 && given(m, "PoissonRatioXZ") == 0.25 && near(given(m, "ShearModulusYZ"), 3600));
    CHECK(now.setup.orientations.empty() && nineValues(m, nullptr));
    CHECK(!makeByDirection(dir.path(), "Wood", &error) && error == "Wood's stiffness goes by direction already");
    CHECK(orient(dir.path(), "Block", {{0, 0, 1}, {}, std::array<double, 3>{1, 2, 0}}, &error));
    CHECK(orientationWords(readStudy(dir.path(), &error).setup.orientations.at("Block")) == "X along z, Y out from the line through 1, 2, 0");
    CHECK(!orient(dir.path(), "Block", {{0, 0, 1}, {0, 0, 2}, {}}, &error) && error.contains("the same way as X"));

    // As the model's again; and the tree says nothing is missing for it.
    CHECK(removeOrientation(dir.path(), "Block", &error));
    const Study bare = readStudy(dir.path(), &error);
    CHECK(error.isEmpty() && bare.setup.orientations.empty() && !bare.setupJson.contains("orientations"));
    for (const OutlineItem &item : studyOutline(bare))
        if (item.title == "Materials")
            CHECK(item.status == "done");
}

CASE(a_step_is_asked_for_the_stress_in_the_materials_axes)
{
    QTemporaryDir dir;
    QFile study(dir.filePath("study.json"));
    CHECK(study.open(QIODevice::WriteOnly));
    study.write(QJsonDocument(QJsonObject{{"format", "gridforge-study"}, {"version", "1.0"}, {"steps", QJsonArray{}}, {"setup", setupJson()}}).toJson());
    study.close();
    QString error;
    auto outputs = [&] { return readStudy(dir.path(), &error).setup.steps.front().output; };
    const QStringList before = outputs();
    CHECK(!before.contains(kStressInMaterialAxes));
    CHECK(setStepOutput(dir.path(), 0, kStressInMaterialAxes, true, &error) && setStepOutput(dir.path(), 0, kStressInMaterialAxes, true, &error));
    CHECK(outputs() == before + QStringList{kStressInMaterialAxes});
    // Asked of ccx once, as its stress is what it is worked out from.
    QString deck;
    CHECK(deckSays(readStudy(dir.path(), &error).setupJson, &deck).isEmpty() && deck.contains("*EL FILE\nS, E\n"));
    CHECK(setStepOutput(dir.path(), 0, kStressInMaterialAxes, false, &error) && outputs() == before);
    CHECK(!setStepOutput(dir.path(), 4, kStressInMaterialAxes, true, &error) && error == "there is no step 5");
}

CASE(what_a_material_takes_is_said_in_the_study_and_nobody_asks_for_it)
{
    auto limited = [](const char *how) {
        QJsonObject s = setupJson(), materials = s["materials"].toObject(), m = materials["Wood"].toObject();
        m["limits"] = QJsonDocument::fromJson(how).object();
        materials["Wood"] = m;
        s["materials"] = materials;
        return s;
    };
    QString error;
    const Setup bare = readSetup(setupJson(), &error), held = readSetup(limited(R"({"X": {"tension": 80, "compression": 40}, "Y": {"tension": 3}, "XY": 6})"), &error);
    CHECK(error.isEmpty() && !hasLimits(bare) && hasLimits(held) && limitsNotLookedAt(bare).isEmpty() && !limitsNotLookedAt(held).isEmpty());
    CHECK(held.materials.at(0).limits == (std::map<QString, double>{{"X tension", 80}, {"X compression", 40}, {"Y tension", 3}, {"XY", 6}}));
    CHECK(readingSays(limited(R"({"X": {"compression": -40}})")).contains("without a sign"));
    CHECK(readingSays(limited(R"({"X": 40})")).contains("limits.X"));
    CHECK(readingSays(limited(R"({"X": {"pull": 40}})")).contains("pull"));
    CHECK(readingSays(limited(R"({"YX": 6})")).contains("YX"));

    // The stress is asked of ccx where there are limits to hold it against, and only there.
    auto told = [](QJsonObject s) {
        QJsonArray steps = s["steps"].toArray();
        QJsonObject step = steps[0].toObject();
        step["output"] = QJsonArray{"displacement"};
        steps[0] = step;
        s["steps"] = steps;
        QString deck;
        const QString says = deckSays(s, &deck);
        return says.isEmpty() ? deck : says;
    };
    CHECK(told(limited(R"({"XY": 6})")).contains("*EL FILE\nS\n") && !told(setupJson()).contains("*EL FILE"));

    // Edited, and all taken out again.
    QTemporaryDir dir;
    QFile study(dir.filePath("study.json"));
    CHECK(study.open(QIODevice::WriteOnly));
    study.write(QJsonDocument(QJsonObject{{"format", "gridforge-study"}, {"version", "1.0"}, {"steps", QJsonArray{}}, {"setup", setupJson()}}).toJson());
    study.close();
    const auto before = readStudy(dir.path(), &error).setupJson;
    CHECK(setLimits(dir.path(), "Wood", held.materials.at(0).limits, &error) && readStudy(dir.path(), &error).setup.materials.at(0).limits == held.materials.at(0).limits);
    CHECK(setLimits(dir.path(), "Wood", {}, &error) && readStudy(dir.path(), &error).setupJson == before);
    CHECK(!setLimits(dir.path(), "Oak", {}, &error) && error == "there is no material named Oak");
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
