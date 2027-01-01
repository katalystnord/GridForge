// A study's set-up read from study.json (docs/specs/study-v1.md, section
// 4): the spec's own example read as written, then each fault refused,
// saying what and where.

#include "core/Setup.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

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
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

// The spec's example (section 4), with the material's values given in the
// study (section 4.8's test).
const char *example = R"({
  "units": "mm-N-s",
  "groups": {
    "Steel part": {"solids": [1]},
    "Back":   {"faces": [1]},
    "Side":   {"faces": [3]},
    "Bottom": {"faces": [5]},
    "Pulled": {"faces": [2]}
  },
  "materials": {
    "Steel": {"card": "inputs/Steel-Generic.FCMat",
              "values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}
  },
  "assign": {"Steel part": "Steel"},
  "supports": [
    {"group": "Back",   "symmetry": true},
    {"group": "Side",   "symmetry": true},
    {"group": "Bottom", "symmetry": true}
  ],
  "steps": [
    {"name": "Pull", "kind": "static",
     "loads": [{"group": "Pulled", "displacement": {"x": 0.01}}],
     "output": ["displacement", "reaction", "stress", "strain"]}
  ]
})";

QJsonObject json(const char *text) { return QJsonDocument::fromJson(text).object(); }

// The example with one change: `path` (dot separated, [n] for arrays) set
// to `value` (JSON text), or removed when value is null.
QString errorWith(const QString &path, const char *value)
{
    QJsonObject root = json(example);
    std::function<QJsonValue(QJsonValue, QStringList)> set = [&](QJsonValue at, QStringList rest) -> QJsonValue {
        if (rest.isEmpty())
            return value ? QJsonDocument::fromJson(QByteArray("[") + value + "]").array().at(0) : QJsonValue();
        QString key = rest.takeFirst();
        int index = -1;
        if (key.contains('[')) {
            index = key.section('[', 1).chopped(1).toInt();
            key = key.section('[', 0, 0);
        }
        QJsonObject o = at.toObject();
        if (index >= 0) {
            QJsonArray a = o[key].toArray();
            a[index] = set(a[index], rest);
            o[key] = a;
        } else if (rest.isEmpty() && !value) {
            o.remove(key);
        } else {
            o[key] = set(o[key], rest);
        }
        return o;
    };
    root = set(root, path.split('.')).toObject();
    QString error;
    readSetup(root, &error);
    return error;
}

} // namespace

// What the reader does not know is refused, everywhere, and so is a value of
// another kind: each of these was passed over, and the part solved without it
// (review 2026-12-26).
CASE(a_word_or_a_value_misread_is_refused_and_not_passed_over)
{
    auto changed = [](const std::function<void(QJsonObject &)> &change) {
        QJsonObject o = json(example);
        change(o);
        QString error;
        readSetup(o, &error);
        return error;
    };
    auto load = [&](const char *text) {
        return changed([&](QJsonObject &o) {
            o["steps"] = QJsonArray{QJsonObject{{"name", "Pull"}, {"loads", QJsonArray{json(text)}}}};
        });
    };
    CHECK(changed([](QJsonObject &o) { o["support"] = o.take("supports"); }).startsWith("support: not a word here"));
    CHECK(changed([](QJsonObject &o) { o["contacts"] = QJsonArray(); }).startsWith("contacts: not a word here"));
    const char *movement = ": an object of x, y and z, one or more of them, as {\"y\": -1000}";
    for (const char *wrong : {"2500", "[0, 2500, 0]", "\"2500\"", "{}"})
        CHECK(load(qPrintable(QString(R"({"group": "Pulled", "force": %1})").arg(wrong)))
              == QString("steps[0].loads[0].force") + movement);
    CHECK(load(R"({"group": "Pulled", "displacement": 0.01})") == QString("steps[0].loads[0].displacement") + movement);
    CHECK(load(R"({"group": "Pulled", "pressure": 1, "presure": 2})").startsWith("steps[0].loads[0].presure: not a word"));
    CHECK(changed([](QJsonObject &o) {
              o["supports"] = QJsonArray{json(R"({"group": "Back", "fixed": "true"})")};
          }) == "supports[0].fixed: true or false");
    CHECK(changed([](QJsonObject &o) {
              o["supports"] = QJsonArray{json(R"({"group": "Back", "fixed": true, "displacement": {"x": 1}})")};
          }) == "supports[0]: says more than one of fixed, symmetry and a displacement");
    CHECK(changed([](QJsonObject &o) {
              o["materials"] = json(R"({"Steel": {"values": {"YoungsModulus": 1}, "Plastic": "a.txt"}})");
          }).startsWith("materials.Steel.Plastic: not a word here"));
    auto step = [&](const char *key, const QJsonValue &value) {
        return changed([&](QJsonObject &o) {
            QJsonObject s = o["steps"].toArray()[0].toObject();
            s[key] = value;
            o["steps"] = QJsonArray{s};
        });
    };
    CHECK(step("nonlinear geometry", "true") == "steps[0].nonlinear geometry: true or false");
    CHECK(step("replace", 1) == "steps[0].replace: true or false");
    CHECK(step("increments", QJsonObject{{"smallest", 0.1}}).startsWith("steps[0].increments.smallest: not a word here"));
}

// A name with a line end in it left the comment it was written in, and what
// followed was the solver's own input; OpenFOAM's can run programs.
CASE(a_name_is_one_line_of_text)
{
    QString error;
    for (const char *end : {"\n", "\r", "\v", "\u2028"}) {
        QJsonObject o = json(example);
        o["materials"] = QJsonObject{{QString("Steel") + end + "x", QJsonObject{{"values", QJsonObject{{"YoungsModulus", 1}}}}}};
        o["assign"] = QJsonObject();
        readSetup(o, &error);
        CHECK(error.startsWith("materials: a name is one line of text"));
        o = json(example);
        o["groups"] = QJsonObject{{QString("Back") + end, QJsonObject{{"faces", QJsonArray{1}}}}};
        readSetup(o, &error);
        CHECK(error.startsWith("groups: a name is one line of text"));
        o = json(example);
        QJsonObject s = o["steps"].toArray()[0].toObject();
        s["name"] = QString("Pull") + end + "*INCLUDE";
        o["steps"] = QJsonArray{s};
        readSetup(o, &error);
        CHECK(error.startsWith("steps[0].name: a name is one line of text"));
    }
    CHECK(oneLine("a\nb\tc") == "a b c");
}

CASE(a_mesh_steps_words_are_its_own_and_its_numbers_numbers)
{
    const Setup s = readSetup(json(example), nullptr);
    QString error;
    for (const char *wrong : {R"({"maxSize": 5, "Order": 2})", R"({"maxSize": 5, "refin": {"Pulled": 1}})",
                              R"({"maxSize": 5, "refine": ["Pulled", 1]})", R"({"maxSize": 5, "finer": "2"})",
                              R"({"maxSize": "5"})", R"({"maxSize": 5, "apart": "yes"})", R"({"maxSize": -5})"}) {
        CHECK(meshParameters(json(wrong), s, &error).isEmpty());
        CHECK(!error.isEmpty());
        if (error.isEmpty())
            std::printf("  (%s)\n", wrong);
    }
    CHECK(!meshParameters(json(R"({"maxSize": 5, "order": 2, "finer": 1.5})"), s, &error).isEmpty() && error.isEmpty());
}

CASE(the_specs_example_is_read_as_written)
{
    QString error;
    const Setup s = readSetup(json(example), &error);
    CHECK(error.isEmpty());
    CHECK(s.units == Units::MillimetreNewtonSecond);
    CHECK(s.groups.size() == 5);
    const Group *part = s.group("Steel part"), *pulled = s.group("Pulled");
    CHECK(part && part->solids == std::vector<int>({1}) && part->faces.empty());
    CHECK(pulled && pulled->faces == std::vector<int>({2}));
    const Material *steel = s.material("Steel");
    CHECK(steel && steel->card == "inputs/Steel-Generic.FCMat" && steel->plastic.isEmpty());
    CHECK(steel && steel->values.at("YoungsModulus") == 210000 && steel->values.at("PoissonRatio") == 0.3);
    CHECK(s.assign.size() == 1 && s.assign.at("Steel part") == "Steel");
    CHECK(s.supports.size() == 3 && s.supports[2].group == "Bottom" && s.supports[2].symmetry);
    CHECK(s.steps.size() == 1);
    if (s.steps.empty())
        return;
    const AnalysisStep &pull = s.steps[0];
    CHECK(pull.name == "Pull" && pull.kind == "static" && !pull.nonlinearGeometry && !pull.replace);
    CHECK(pull.loads.size() == 1 && pull.loads[0].group == "Pulled");
    CHECK(pull.loads.size() == 1 && pull.loads[0].displacement.x == 0.01
          && !pull.loads[0].displacement.y && !pull.loads[0].displacement.z);
    CHECK(pull.output == QStringList({"displacement", "reaction", "stress", "strain"}));
}

// A mesh step's "refine" names groups and a size for each; the mesher is
// given their faces, or their solids (core::meshParameters). A face or a
// solid in two such groups takes the smaller size.
CASE(a_mesh_steps_refine_is_resolved_to_its_groups_faces)
{
    QString error;
    const Setup s = readSetup(json(example), &error);
    QJsonObject mesh{{"maxSize", 5}, {"refine", QJsonObject{{"Pulled", 1}, {"Back", 0.5}}}};
    const QJsonObject resolved = meshParameters(mesh, s, &error);
    CHECK(error.isEmpty());
    CHECK(resolved["maxSize"].toDouble() == 5);
    CHECK(resolved["faceSizes"].toArray()
          == QJsonArray({QJsonArray{1, 0.5}, QJsonArray{2, 1}}));
    CHECK(!resolved.contains("refine"));
    // Nothing to refine: the parameters as they were.
    const QJsonObject plain{{"maxSize", 5}};
    CHECK(meshParameters(plain, s, &error) == plain);
    // Faults, said with what and where.
    auto fault = [&](const QJsonObject &refine) {
        QString e;
        const QJsonObject r = meshParameters(QJsonObject{{"maxSize", 5}, {"refine", refine}}, s, &e);
        return r.isEmpty() ? e : QString("(accepted)");
    };
    CHECK(fault({{"Top", 1}}) == "the mesh's refine: no group \"Top\"");
    // A group of solids: their sizes as solidSizes (added 2026-12-10;
    // before, refused).
    const QJsonObject solids = meshParameters(QJsonObject{{"maxSize", 5}, {"refine", QJsonObject{{"Steel part", 2}}}}, s, &error);
    CHECK(error.isEmpty() && solids["solidSizes"].toArray() == (QJsonArray() << QJsonArray{1, 2}) && !solids.contains("faceSizes"));
    CHECK(fault({{"Back", 0}}) == "the mesh's refine: \"Back\" asks a size of 0; a size is above 0");
    // An order or a count through a wall that is no whole number is
    // refused: an order of 2.5 was read as the default, 1 (review
    // 2026-11-28).
    auto given = [&](const char *key, const QJsonValue &v) {
        QString e;
        meshParameters(QJsonObject{{"maxSize", 5}, {key, v}}, s, &e);
        return e;
    };
    CHECK(given("order", 2.5) == "the mesh's order: 2.5; 1 (straight edges) or 2 (curved)");
    CHECK(given("order", 3) == "the mesh's order: 3; 1 (straight edges) or 2 (curved)");
    CHECK(given("order", 2).isEmpty());
    CHECK(given("throughWall", 1.5) == "the mesh's throughWall: 1.5; a whole number of elements, 0 or more");
    CHECK(given("throughWall", 3e9) == "the mesh's throughWall: 3e+09; a whole number of elements, 0 or more");
    CHECK(given("throughWall", 0).isEmpty());
    // Regions of space: a box by its corners, a ball by its centre and
    // radius, each with a size; anything else said by its number.
    auto regions = [&](const QJsonArray &a) { return given("regions", a); };
    const QJsonArray box{0, 0, 0, 10, 20, 4}, ball{5, 10, 15, 3};
    CHECK(regions({QJsonObject{{"box", box}, {"size", 1}}, QJsonObject{{"ball", ball}, {"size", 0.5}}}).isEmpty());
    CHECK(regions({QJsonObject{{"box", box}, {"size", 1}}, QJsonObject{{"ball", QJsonArray{5, 10, 15}}, {"size", 1}}})
          == "the mesh's regions: region 2: a ball is 4 numbers, its centre x, y, z and its radius above 0");
    CHECK(regions({QJsonObject{{"ball", QJsonArray{5, 10, 15, 0}}, {"size", 1}}})
          == "the mesh's regions: region 1: a ball is 4 numbers, its centre x, y, z and its radius above 0");
    CHECK(regions({QJsonObject{{"box", QJsonArray{0, 0, 5, 10, 20, 4}}, {"size", 1}}})
          == "the mesh's regions: region 1: a box is 6 numbers, its corners x0, y0, z0 and x1, y1, z1, each first "
             "below its second");
    CHECK(regions({QJsonObject{{"box", box}, {"size", 0}}})
          == "the mesh's regions: region 1: its size is 0; a size is above 0");
    CHECK(regions({QJsonObject{{"box", box}}}) == "the mesh's regions: region 1: its size is not given; a size is above 0");
    CHECK(regions({QJsonObject{{"cylinder", box}, {"size", 1}}})
          == "the mesh's regions: region 1: a region is a \"box\" or a \"ball\", with a \"size\"");
    CHECK(regions({QJsonObject{{"box", box}, {"ball", ball}, {"size", 1}}})
          == "the mesh's regions: region 1: a region is a \"box\" or a \"ball\", with a \"size\"");
    CHECK(given("regions", QJsonObject{}) == "the mesh's regions: a list of regions");
    // The fluid around the part: a box by its corners (added 2026-12-13).
    CHECK(given("around", QJsonArray{-10, -10, -10, 20, 30, 40}).isEmpty());
    const QString aroundFault = "the mesh's around: a box is 6 numbers, its corners x0, y0, z0 and x1, y1, z1, "
                                "each first below its second";
    CHECK(given("around", QJsonArray{-10, -10, -10, 20, 30}) == aroundFault);
    CHECK(given("around", QJsonArray{20, -10, -10, -10, 30, 40}) == aroundFault);
    CHECK(given("around", QJsonArray{-10, -10, -10, 20, 30, "40"}) == aroundFault);
    CHECK(given("around", 5) == aroundFault);
    // The fluid inside it: a wetted face and the openings' (2026-12-23).
    CHECK(given("inside", QJsonObject{{"wet", 12}, {"openings", QJsonArray{10, 3}}}).isEmpty());
    CHECK(given("inside", QJsonObject{{"openings", QJsonArray{10, 3}}})
          == "the mesh's inside: wet is the number of a face the fluid touches");
    CHECK(given("inside", QJsonObject{{"wet", 12}, {"openings", QJsonArray{10, 2.5}}})
          == "the mesh's inside: openings are the numbers of the flat faces around the openings, one or more");
    CHECK(given("inside", QJsonObject{{"wet", 12}}).contains("one or more"));
}

// Wall layers in a study (study spec 2.1, "layers"): a mesh step names
// the groups of faces that get them, and the layers' count, first
// thickness and growth. The mesher is given the faces, every value said
// (the defaults too, so a run's fingerprint keeps them), the thickness in
// millimetres, and, with a core of cubes, the room the layers need.
// A finite-volume case mesh beside the mesh (added 2026-12-11): "dual",
// a polyhedron for each node of linear tetrahedra (with wall layers, the
// prisms kept), or "cells", the mesh's own linear cells (a core of cubes
// too). Kept as given; refused where it cannot be made.
CASE(a_mesh_steps_finite_volume_case_is_checked_before_meshing)
{
    QString error;
    const Setup s = readSetup(json(example), &error);
    auto with = [&](const QJsonObject &more) {
        QJsonObject p{{"maxSize", 5}};
        for (auto it = more.begin(); it != more.end(); ++it)
            p[it.key()] = it.value();
        return p;
    };
    for (const char *kind : {"dual", "cells"}) {
        const QJsonObject r = meshParameters(with({{"finiteVolume", kind}}), s, &error);
        CHECK(error.isEmpty() && r["finiteVolume"] == QJsonValue(kind));
    }
    CHECK(meshParameters(with({{"finiteVolume", "cells"}, {"hexCore", 2}}), s, &error)["finiteVolume"] == "cells"
          && error.isEmpty());
    auto fault = [&](const QJsonObject &more) {
        QString e;
        const QJsonObject x = meshParameters(with(more), s, &e);
        return x.isEmpty() ? e : QString("(accepted)");
    };
    CHECK(fault({{"finiteVolume", "polyhedra"}})
          == "the mesh's finiteVolume: \"polyhedra\"; \"dual\" (a polyhedron for each node) or \"cells\" (the "
             "mesh's own cells)");
    CHECK(fault({{"finiteVolume", "dual"}, {"order", 2}})
          == "the mesh's finiteVolume: a finite-volume mesh is of straight-edged cells; the mesh's order is 2, it "
             "needs 1");
    CHECK(fault({{"finiteVolume", "dual"}, {"elements", "hexahedra"}})
          == "the mesh's finiteVolume: the dual is made of tetrahedra; the mesh asks hexahedra (\"cells\" takes them)");
    CHECK(fault({{"finiteVolume", "dual"}, {"hexCore", 2}})
          == "the mesh's finiteVolume: the dual is made of tetrahedra; a core of cubes is for \"cells\"");
}

CASE(a_mesh_steps_wall_layers_are_resolved_to_their_faces)
{
    QString error;
    const Setup s = readSetup(json(example), &error);
    auto layered = [&](const QJsonObject &layers, const QJsonObject &more = {}) {
        QJsonObject p{{"maxSize", 5}, {"order", 1}, {"layers", layers}};
        for (auto it = more.begin(); it != more.end(); ++it)
            p[it.key()] = it.value();
        return p;
    };
    QJsonObject r = meshParameters(layered({{"on", QJsonArray{"Pulled", "Back"}}, {"count", 4},
                                            {"firstThickness", 0.1}, {"growth", 1.5}}), s, &error);
    CHECK(error.isEmpty());
    CHECK(r["layers"].toObject() == (QJsonObject{{"walls", QJsonArray{1, 2}}, {"count", 4},
                                                 {"firstThickness", 0.1}, {"growth", 1.5}}));
    r = meshParameters(layered({{"on", QJsonArray{"Pulled"}}, {"firstThickness", 0.2}}), s, &error);
    CHECK(error.isEmpty());
    CHECK(r["layers"].toObject() == (QJsonObject{{"walls", QJsonArray{2}}, {"count", 3},
                                                 {"firstThickness", 0.2}, {"growth", 1.2}}));
    // With a core of cubes, the room the layers take: 0.2 + 0.24 + 0.288.
    r = meshParameters(layered({{"on", QJsonArray{"Pulled"}}, {"firstThickness", 0.2}}, {{"hexCore", 2}}), s, &error);
    CHECK(error.isEmpty() && std::abs(r["hexCoreRoom"].toDouble() - 0.728) < 1e-12);
    // In metres: the thickness, as every length, in millimetres.
    QJsonObject o = json(example);
    o["units"] = "m-N-s";
    const Setup si = readSetup(o, &error);
    r = meshParameters(QJsonObject{{"maxSize", 0.005}, {"order", 1},
                                   {"layers", QJsonObject{{"on", QJsonArray{"Pulled"}}, {"firstThickness", 0.0002}}}},
                       si, &error);
    CHECK(error.isEmpty() && std::abs(r["layers"].toObject()["firstThickness"].toDouble() - 0.2) < 1e-12);
    // Faults, said with what and where.
    auto fault = [&](const QJsonObject &layers, const QJsonObject &more = {}) {
        QString e;
        const QJsonObject x = meshParameters(layered(layers, more), s, &e);
        return x.isEmpty() ? e : QString("(accepted)");
    };
    const QJsonArray pulled{"Pulled"};
    CHECK(fault({{"on", QJsonArray{"Top"}}, {"firstThickness", 0.1}}) == "the mesh's layers: no group \"Top\"");
    CHECK(fault({{"on", QJsonArray{"Steel part"}}, {"firstThickness", 0.1}})
          == "the mesh's layers: \"Steel part\" is a group of solids; layers go on faces");
    CHECK(fault({{"on", QJsonArray{}}, {"firstThickness", 0.1}})
          == "the mesh's layers: \"on\" names the groups of faces that get them");
    CHECK(fault({{"on", pulled}}) == "the mesh's layers: firstThickness, the layer on the wall, above 0");
    CHECK(fault({{"on", pulled}, {"firstThickness", -1}})
          == "the mesh's layers: firstThickness, the layer on the wall, above 0");
    CHECK(fault({{"on", pulled}, {"firstThickness", 0.1}, {"count", 0}})
          == "the mesh's layers: count is a whole number of layers, 1 or more; not 0");
    CHECK(fault({{"on", pulled}, {"firstThickness", 0.1}, {"count", 2.5}})
          == "the mesh's layers: count is a whole number of layers, 1 or more; not 2.5");
    CHECK(fault({{"on", pulled}, {"firstThickness", 0.1}, {"growth", 0}})
          == "the mesh's layers: growth, each layer over the one before, above 0; not 0");
    CHECK(fault({{"on", pulled}, {"firstThickness", 0.1}}, {{"order", 2}})
          == "the mesh's layers: wall layers go on straight-edged tetrahedra; the mesh's order is 2, layers need 1");
    CHECK(fault({{"on", pulled}, {"firstThickness", 0.1}}, {{"elements", "hexahedra"}})
          == "the mesh's layers: wall layers go on tetrahedra; the mesh asks hexahedra");
}

CASE(a_mesh_steps_film_is_checked_and_resolved)
{
    QString error;
    const Setup s = readSetup(json(example), &error);
    const QJsonObject film{{"from", "Pulled"},
                           {"layers", QJsonArray{QJsonObject{{"thickness", 0.01}}, QJsonObject{{"elements", 2}}}}};
    QJsonObject r = meshParameters(QJsonObject{{"maxSize", 1}, {"film", film}}, s, &error);
    CHECK(error.isEmpty() && r["order"].toInt() == 2);
    CHECK(r["film"].toObject()["from"].toInt() == 2 && r["film"].toObject()["layers"] == film["layers"]);
    CHECK(!meshParameters(QJsonObject{{"maxSize", 1}, {"film", QJsonObject{}}}, s, &error).isEmpty() && error.isEmpty());
    // In metres: each layer's thickness in millimetres, one without none still.
    QJsonObject o = json(example);
    o["units"] = "m-N-s";
    const Setup si = readSetup(o, &error);
    r = meshParameters(QJsonObject{{"maxSize", 0.001},
                                   {"film", QJsonObject{{"layers", QJsonArray{QJsonObject{{"thickness", 1e-5}},
                                                                                QJsonObject{{"elements", 2}}}}}}}, si, &error);
    const QJsonArray layers = r["film"].toObject()["layers"].toArray();
    CHECK(error.isEmpty() && layers.size() == 2 && std::abs(layers[0].toObject()["thickness"].toDouble() - 0.01) < 1e-12);
    CHECK(!layers[1].toObject().contains("thickness") && layers[1].toObject()["elements"].toInt() == 2);
    auto fault = [&](const QJsonObject &f, const QJsonObject &more = {}) {
        QJsonObject p{{"maxSize", 1}, {"film", f}};
        for (auto it = more.begin(); it != more.end(); ++it)
            p[it.key()] = it.value();
        QString e;
        return meshParameters(p, s, &e).isEmpty() ? e : QString("(accepted)");
    };
    auto of = [](const QJsonObject &layer) { return QJsonObject{{"layers", QJsonArray{layer}}}; };
    CHECK(fault({{"thick", 1}}).contains("unknown thick"));
    CHECK(fault({{"from", "Top"}}).contains("no group \"Top\""));
    CHECK(fault({{"thickness", -1}}).contains("thickness"));
    CHECK(fault({{"surface", "front"}}).contains("beside thickness"));
    CHECK(fault({{"thickness", 0.1}, {"surface", "top"}}).contains("middle"));
    const QJsonObject thick = meshParameters(QJsonObject{{"maxSize", 0.001}, {"film", QJsonObject{{"thickness", 1e-5}, {"surface", "back"}}}}, si, &error);
    CHECK(error.isEmpty() && std::abs(thick["film"].toObject()["thickness"].toDouble() - 0.01) < 1e-12);
    CHECK(fault({{"from", "Steel part"}}).contains("group of solids"));
    CHECK(fault(of({{"thickness", 0}})).contains("layer 1"));
    CHECK(fault(of({{"thickness", "thin"}})).contains("layer 1"));
    CHECK(fault(of({{"elements", 1.5}})).contains("layer 1"));
    CHECK(fault(of({{"material", "PET"}})).contains("unknown material"));
    CHECK(fault({{"layers", QJsonArray{QJsonObject{}, QJsonObject{}}}}).contains("2 layers"));
    CHECK(fault({}, {{"order", 1}}).contains("order 2"));
    CHECK(fault({}, {{"elements", "hexahedra"}}).contains("elements"));
    CHECK(fault({}, {{"hexCore", 1}}).contains("hexCore"));
    CHECK(fault({}, {{"apart", true}}).contains("one solid"));
}

CASE(a_material_that_shrinks_says_how_much_along_its_own_axes)
{
    auto with = [](const QJsonValue &shrinkage, QString *error) {
        QJsonObject o = json(example), materials = o["materials"].toObject();
        const QString name = materials.keys().front();
        QJsonObject m = materials[name].toObject();
        m["shrinkage"] = shrinkage;
        materials[name] = m;
        o["materials"] = materials;
        return readSetup(o, error);
    };
    QString error;
    const Setup s = with(QJsonObject{{"X", 0.01}, {"Y", -0.004}}, &error);
    CHECK(error.isEmpty() && !s.materials.empty());
    bool any = false;
    for (const Material &m : s.materials)
        any = any || (m.shrinkage && *m.shrinkage == std::array<double, 3>{0.01, -0.004, 0});
    CHECK(any);
    const Setup plain = readSetup(json(example), &error);
    CHECK(!shrinks(plain));
    for (const QJsonValue &wrong : {QJsonValue(0.01), QJsonValue(QJsonObject{}), QJsonValue(QJsonObject{{"W", 0.1}}),
                                    QJsonValue(QJsonObject{{"X", "1 %"}}), QJsonValue(QJsonObject{{"X", 5}}), QJsonValue(QJsonObject{{"X", 0}})}) {
        with(wrong, &error);
        CHECK(error.contains("shrinkage"));
    }
}

CASE(a_material_that_swells_says_its_charge_its_water_and_its_bath)
{
    auto with = [](const char *key, const QJsonValue &value, QString *error) {
        QJsonObject o = json(example), materials = o["materials"].toObject();
        for (const QString &name : materials.keys()) {
            QJsonObject m = materials[name].toObject();
            if (m.contains("plastic") || m.contains("hyperfoam"))
                continue;
            m[key] = value;
            materials[name] = m;
        }
        o["materials"] = materials;
        return readSetup(o, error);
    };
    const QJsonObject gel{{"fixed charge", 200}, {"water", 0.8}, {"bath", 300}};
    QString error;
    const Setup s = with("swelling", gel, &error);
    CHECK(error.isEmpty());
    const Material *m = swells(s);
    CHECK(m && m->swelling->charge == 200 && m->swelling->water == 0.8 && m->swelling->bath == 300 && m->swelling->temperature == kRoomTemperature);
    // By hand: R T (sqrt(200^2 + 300^2) - 300) at 293.15 K, and at half as much water again, where the charge is 200 / 1.5.
    CHECK(m && std::abs(m->swelling->pressure(1) - 8.314462618 * 293.15 * (std::sqrt(130000.0) - 300)) < 1e-6);
    CHECK(m && std::abs(m->swelling->pressure(1.4) - 8.314462618 * 293.15 * (std::sqrt(200 / 1.5 * 200 / 1.5 + 90000) - 300)) < 1e-6);
    CHECK(materialNotTaken(s, "CalculiX", {"shrinkage"}).contains("swells") && materialNotTaken(s, "FEBio", {"swelling"}).isEmpty());
    for (const auto &[key, value] : std::vector<std::pair<QString, QJsonValue>>{
             {"water", 1.2}, {"water", 0}, {"bath", 0}, {"fixed charge", -1}, {"fixed charge", "much"}, {"temperature", 0}, {"salt", 3}}) {
        QJsonObject wrong = gel;
        wrong[key] = value;
        with("swelling", wrong, &error);
        CHECK(error.contains("swelling"));
    }
    with("swelling", QJsonObject{{"water", 0.8}, {"bath", 300}}, &error);
    CHECK(error.contains("fixed charge"));
    const Setup law = with("law", "neo-Hookean", &error);
    CHECK(error.isEmpty() && materialNotTaken(law, "CalculiX").contains("neo-Hookean"));
    with("law", "rubbery", &error);
    CHECK(error.contains("law"));
    CHECK(materialNotTaken(readSetup(json(example), &error), "CalculiX").isEmpty());
}

// An SI study's mesh sizes are in metres, as every length of the study
// (section 4.1); the geometry is read in millimetres (STEP as
// OpenCASCADE converts it, a .brep as FreeCAD writes it), so the mesher
// is given them in millimetres: 0.005 m is 5 mm.
CASE(an_si_studys_mesh_sizes_reach_the_mesher_in_millimetres)
{
    QString error;
    QJsonObject o = json(example);
    o["units"] = "m-N-s";
    const Setup s = readSetup(o, &error);
    CHECK(error.isEmpty());
    const QJsonObject resolved = meshParameters(
        QJsonObject{{"maxSize", 0.005}, {"hexCore", 0.0025}, {"hexCoreRoom", 0.001},
                    {"order", 2}, {"throughWall", 3}, {"finer", 1.5},
                    {"refine", QJsonObject{{"Pulled", 0.001}, {"Back", 0.0005}, {"Steel part", 0.002}}},
                    {"regions", QJsonArray{QJsonObject{{"ball", QJsonArray{0.005, 0.01, 0.015, 0.003}}, {"size", 0.00075}}}},
                    {"sizeFrom", "/runs/1/results.vtkhdf"}, {"targetError", 5}},
        s, &error);
    CHECK(error.isEmpty());
    auto near = [](const QJsonValue &v, double want) { return std::abs(v.toDouble() - want) <= 1e-12 * want; };
    CHECK(near(resolved["maxSize"], 5));
    CHECK(near(resolved["hexCore"], 2.5));
    CHECK(near(resolved["hexCoreRoom"], 1));
    const QJsonArray sizes = resolved["faceSizes"].toArray();
    CHECK(sizes.size() == 2);
    CHECK(sizes.at(0).toArray().at(0).toInt() == 1 && near(sizes.at(0).toArray().at(1), 0.5));
    CHECK(sizes.at(1).toArray().at(0).toInt() == 2 && near(sizes.at(1).toArray().at(1), 1));
    const QJsonArray solidSizes = resolved["solidSizes"].toArray();
    CHECK(solidSizes.size() == 1 && solidSizes.at(0).toArray().at(0).toInt() == 1
          && near(solidSizes.at(0).toArray().at(1), 2));
    // Results to size by: their lengths are the study's too; the target a
    // percentage, as it was.
    CHECK(resolved["sizeFrom"].toString() == "/runs/1/results.vtkhdf" && near(resolved["sizeFromScale"], 1000)
          && near(resolved["targetError"], 5));
    // A region's place and size are lengths too.
    const QJsonObject region = resolved["regions"].toArray().at(0).toObject();
    const QJsonArray at = region["ball"].toArray();
    CHECK(at.size() == 4 && near(at[0], 5) && near(at[1], 10) && near(at[2], 15) && near(at[3], 3));
    CHECK(near(region["size"], 0.75));
    // The box around the part for its fluid, likewise.
    const QJsonObject withAround = meshParameters(
        QJsonObject{{"maxSize", 0.005}, {"around", QJsonArray{-0.01, -0.01, -0.01, 0.02, 0.03, 0.04}}}, s, &error);
    const QJsonArray around = withAround["around"].toArray();
    const double inMillimetres[6] = {-10, -10, -10, 20, 30, 40};
    CHECK(error.isEmpty() && around.size() == 6);
    for (qsizetype k = 0; k < around.size() && k < 6; ++k)
        CHECK(std::abs(around[k].toDouble() - inMillimetres[k]) <= 1e-12 * 40);
    // Numbers that are not lengths, as they were.
    CHECK(resolved["order"].toInt() == 2 && resolved["throughWall"].toInt() == 3 && resolved["finer"].toDouble() == 1.5);
}

// A solver tells names apart by fewer marks than a study: ccx by letters,
// digits and a few marks, never by case (it upper-cases), a space or comma
// written as "_"; a file name likewise. Two groups or two materials one
// name there would be merged (two sets read as one) or the second given the
// first's values; a group named as the mesh's own sets (Face<n>, Solid<n>,
// NALL, EALL) would be merged with that set; a material named as a contact
// pair's interaction (Contact<n>, kept among ccx's materials) likewise. All
// refused when the set-up is read, so before any deck (review 2026-11-28).
CASE(names_a_solver_would_take_for_one_are_refused)
{
    CHECK(nameKey("Pulled grip") == "PULLED_GRIP" && nameKey("pulled,grip") == "PULLED_GRIP");
    CHECK(nameKey("Al 6061-T6.a") == "AL_6061-T6.A");
    auto refused = [](const QJsonObject &patch) {
        QJsonObject o = json(example);
        for (auto it = patch.begin(); it != patch.end(); ++it) {
            QJsonObject section = o.value(it.key()).toObject();
            const QJsonObject add = it.value().toObject();
            for (auto a = add.begin(); a != add.end(); ++a)
                section[a.key()] = a.value();
            o[it.key()] = section;
        }
        QString e;
        readSetup(o, &e);
        return e;
    };
    const QJsonObject face{{"faces", QJsonArray{4}}};
    CHECK(refused({{"groups", QJsonObject{{"Pulled grip", face}, {"Pulled_grip", face}}}})
          == "groups: \"Pulled grip\" and \"Pulled_grip\" are one name to a solver, which tells names apart by "
             "letters, digits, - and . only, not by case; name one otherwise");
    CHECK(refused({{"groups", QJsonObject{{"pulled", face}}}})
          == "groups: \"Pulled\" and \"pulled\" are one name to a solver, which tells names apart by "
             "letters, digits, - and . only, not by case; name one otherwise");
    CHECK(refused({{"groups", QJsonObject{{"face1", face}}}})
          == "groups.face1: the mesh's own set for face 1 has this name; name the group otherwise");
    CHECK(refused({{"groups", QJsonObject{{"solid2", face}}}})
          == "groups.solid2: the mesh's own set for solid 2 has this name; name the group otherwise");
    CHECK(refused({{"groups", QJsonObject{{"NALL", face}}}})
          == "groups.NALL: the mesh's own set of every node has this name; name the group otherwise");
    CHECK(refused({{"groups", QJsonObject{{"eall", face}}}})
          == "groups.eall: the mesh's own set of every element has this name; name the group otherwise");
    const QJsonObject steel{{"values", QJsonObject{{"YoungsModulus", 1000}, {"PoissonRatio", 0.3}}}};
    CHECK(refused({{"materials", QJsonObject{{"steel", steel}}}})
          == "materials: \"Steel\" and \"steel\" are one name to a solver, which tells names apart by "
             "letters, digits, - and . only, not by case; name one otherwise");
    CHECK(refused({{"materials", QJsonObject{{"Contact1", steel}}}})
          == "materials.Contact1: a contact pair's interaction has this name in a deck; name the material otherwise");
    // Names that only look alike are kept: a face set's name needs its
    // number, and a group is not a material.
    CHECK(refused({{"groups", QJsonObject{{"Face", face}, {"Faces 1", face}, {"Solid 2", face}, {"Steel", face}}}}).isEmpty());
}

CASE(si_units_are_read)
{
    QString error;
    QJsonObject o = json(example);
    o["units"] = "m-N-s";
    CHECK(readSetup(o, &error).units == Units::MetreNewtonSecond && error.isEmpty());
}

CASE(supports_and_step_details_are_read)
{
    QJsonObject o = json(example);
    o["supports"] = QJsonDocument::fromJson(R"([{"group": "Back", "fixed": true},
        {"group": "Side", "displacement": {"y": 0, "z": -0.5}}])").array();
    QJsonArray steps = o["steps"].toArray();
    QJsonObject step = steps[0].toObject();
    step["nonlinear geometry"] = false;
    step["replace"] = true;
    step["raw"] = QJsonArray{"*CONTROLS, PARAMETERS=TIME INCREMENTATION", "4, 8, 9, 200, 10, 4, 0, 10"};
    step["supports"] = QJsonDocument::fromJson(R"([{"group": "Bottom", "fixed": true}])").array();
    steps[0] = step;
    o["steps"] = steps;
    QString error;
    const Setup s = readSetup(o, &error);
    CHECK(error.isEmpty());
    CHECK(s.supports.size() == 2 && s.supports[0].fixed);
    CHECK(s.supports.size() == 2 && !s.supports[1].fixed && !s.supports[1].symmetry
          && !s.supports[1].displacement.x && s.supports[1].displacement.y == 0.0
          && s.supports[1].displacement.z == -0.5);
    CHECK(!s.steps.empty() && s.steps[0].nonlinearGeometry == false && s.steps[0].replace);
    CHECK(!s.steps.empty() && s.steps[0].raw.size() == 2);
    CHECK(!s.steps.empty() && s.steps[0].supports.size() == 1 && s.steps[0].supports[0].group == "Bottom");
}

#define HEAT_AND_FORCE "displacement, force, moment, pressure, gravity, spin, bolt, unbalance, temperature, heat flux, film, heat source or radiation"
CASE(each_fault_is_refused_saying_what_and_where)
{
    CHECK(errorWith("units", "\"in-lbf-s\"") == "units: \"in-lbf-s\" is not one of mm-N-s, m-N-s");
    CHECK(errorWith("units", nullptr) == "units: missing; mm-N-s or m-N-s");
    CHECK(errorWith("groups.Back", "{}") == "groups.Back: names no faces or solids");
    CHECK(errorWith("groups.Back", "{\"faces\": [0]}") == "groups.Back: face 0; faces are numbered from 1");
    CHECK(errorWith("assign.Steel part", "\"Brass\"") == "assign: no material \"Brass\"");
    CHECK(errorWith("assign.Pulled", "\"Steel\"") == "assign: group \"Pulled\" holds no solids");
    CHECK(errorWith("assign.Ghost", "\"Steel\"") == "assign: no group \"Ghost\"");
    CHECK(errorWith("supports[0].group", "\"Top\"") == "supports[0]: no group \"Top\"");
    CHECK(errorWith("supports[1].symmetry", nullptr)
          == "supports[1]: says neither fixed, symmetry, elastic nor a displacement");
    CHECK(errorWith("steps[0].kind", "3") == "steps[0].kind: not a word");
    CHECK(errorWith("steps[0].kind", "null") == "steps[0].kind: not a word");
    CHECK(errorWith("steps[0].kind", "\"modal\"") == "steps[0]: kind \"modal\" is not written yet; static, buckle, frequency, frequency response, response over time, impact, flow, heat, thermal stress, electric field, electric current, magnetic field, acoustic resonance, piezoelectric and piezoelectric resonance are");
    CHECK(errorWith("steps[0].loads[0].group", "\"Top\"") == "steps[0].loads[0]: no group \"Top\"");
    CHECK(errorWith("steps[0].loads[0].displacement", nullptr)
          == "steps[0].loads[0]: says none of " HEAT_AND_FORCE);
    CHECK(errorWith("steps[0].loads[0].pressure", "5")
          == "steps[0].loads[0]: says more than one of " HEAT_AND_FORCE);
    CHECK(errorWith("steps[0].loads[0]", "{\"group\": \"Steel part\", \"pressure\": 5}")
          == "steps[0].loads[0]: a pressure acts on faces; group \"Steel part\" has none");
    CHECK(errorWith("steps[0].loads[0]", "{\"group\": \"Pulled\", \"gravity\": {\"z\": -9810}}")
          == "steps[0].loads[0]: gravity acts on solids; group \"Pulled\" has none");
    CHECK(errorWith("steps[0].loads[0]", "{\"pressure\": 5}") == "steps[0].loads[0]: no group");
    CHECK(errorWith("steps[0].loads[0].displacement", "{\"w\": 1}")
          == "steps[0].loads[0].displacement: \"w\" is not x, y or z");
    CHECK(errorWith("materials.Steel.values", "{\"YoungsModulus\": \"stiff\"}")
          == "materials.Steel.values.YoungsModulus: not a number");
    CHECK(errorWith("steps", "[]") == "steps: none; a study needs at least one");
    // A value a material does not take is refused, not passed over (review
    // 2026-11-28): misspelt, a card's value was used in its place.
    CHECK(errorWith("materials.Steel.values.YoungModulus", "200000")
          == "materials.Steel.values.YoungModulus: not one of YoungsModulus, PoissonRatio, Density, KinematicViscosity, "
             "ThermalConductivity, ThermalExpansionCoefficient, SpecificHeat, RelativePermittivity, ElectricalConductivity, SpeedOfSound, RelativePermeability, "
             "or, by direction, YoungsModulusX, YoungsModulusY, YoungsModulusZ, PoissonRatioXY, PoissonRatioXZ, PoissonRatioYZ, "
             "ShearModulusXY, ShearModulusXZ, ShearModulusYZ");
    // Whole numbers beyond what the program counts in are refused, not cast
    // (review 2026-11-28: cast to int unchecked).
    CHECK(errorWith("groups.Back", "{\"faces\": [3e9]}")
          == "groups.Back: face 3e+09; faces are numbered from 1 to 2147483647");
    CHECK(errorWith("groups.Back", "{\"faces\": [2.5]}") == "groups.Back: a face number is not a whole number");
    // A link to a library card (study spec 4.3): beside the study's copy
    // of the card, as <library>:<card>.
    CHECK(errorWith("materials.Steel", "{\"library\": \"gridforge:A.FCMat\", \"values\": {\"YoungsModulus\": 1}}")
          == "materials.Steel.library: a link to a library card needs the study's copy of it (\"card\")");
    CHECK(errorWith("materials.Steel.library", "\"A.FCMat\"")
          == "materials.Steel.library: \"A.FCMat\" is not <library>:<card>");
}

CASE(a_groups_face_signatures_are_read_and_checked)
{
    QJsonObject o = json(example);
    QJsonObject groups = o["groups"].toObject();
    groups["Back"] = QJsonDocument::fromJson(
                         R"({"faces": [1], "signatures": {"1": {"kind": "plane", "area": 600, "centre": [0, 10, 15]}}})")
                         .object();
    o["groups"] = groups;
    QString error;
    const Setup s = readSetup(o, &error);
    CHECK(error.isEmpty());
    const Group *back = s.group("Back");
    CHECK(back && back->signatures.size() == 1 && back->signatures.count(1));
    if (back && back->signatures.count(1)) {
        const FaceSignature &f = back->signatures.at(1);
        CHECK(f.kind == "plane" && f.area == 600 && f.centre == (std::array<double, 3>{0, 10, 15}));
    }
    CHECK(s.group("Side") && s.group("Side")->signatures.empty());  // none written: none kept
    const char *one = R"({"kind": "plane", "area": 600, "centre": [0, 10, 15]})";
    CHECK(errorWith("groups.Back.signatures", (QByteArray("{\"2\": ") + one + "}").constData())
          == "groups.Back.signatures: face 2 is not in the group");
    CHECK(errorWith("groups.Back.signatures", (QByteArray("{\"one\": ") + one + "}").constData())
          == "groups.Back.signatures: \"one\" is not a face number");
    CHECK(errorWith("groups.Back.signatures", "{\"1\": {\"area\": 600, \"centre\": [0, 10, 15]}}")
          == "groups.Back.signatures.1.kind: missing");
    CHECK(errorWith("groups.Back.signatures", "{\"1\": {\"kind\": \"plane\", \"area\": 0, \"centre\": [0, 10, 15]}}")
          == "groups.Back.signatures.1.area: not a number above 0");
    CHECK(errorWith("groups.Back.signatures", "{\"1\": {\"kind\": \"plane\", \"area\": 600, \"centre\": [0, 10]}}")
          == "groups.Back.signatures.1.centre: not three numbers");
    CHECK(errorWith("groups.Back.signatures", "[1]") == "groups.Back.signatures: not an object of faces");
}

CASE(forces_pressure_and_gravity_are_read)
{
    QJsonObject o = json(example);
    QJsonArray steps = o["steps"].toArray();
    QJsonObject st = steps[0].toObject();
    st["loads"] = QJsonDocument::fromJson(R"([
        {"group": "Pulled", "force": {"x": 126000}},
        {"group": "Pulled", "pressure": -210},
        {"gravity": {"z": -9810}},
        {"group": "Steel part", "gravity": {"y": 1}}])").array();
    steps[0] = st;
    o["steps"] = steps;
    QString error;
    const Setup s = readSetup(o, &error);
    CHECK(error.isEmpty());
    if (s.steps.empty() || s.steps[0].loads.size() != 4)
        return;
    const auto &l = s.steps[0].loads;
    CHECK(l[0].kind == Load::Kind::Force && l[0].group == "Pulled" && l[0].vector.x == 126000.0
          && !l[0].vector.y);
    CHECK(l[1].kind == Load::Kind::Pressure && l[1].pressure == -210);
    CHECK(l[2].kind == Load::Kind::Gravity && l[2].group.isEmpty() && l[2].vector.z == -9810.0);
    CHECK(l[3].kind == Load::Kind::Gravity && l[3].group == "Steel part");
}

CASE(a_steps_increments_are_read)
{
    QJsonObject o = json(example);
    QJsonArray steps = o["steps"].toArray();
    QJsonObject st = steps[0].toObject();
    st["increments"] = QJsonObject{{"initial", 0.02}, {"period", 1}, {"min", 1e-5}, {"max", 0.05}};
    steps[0] = st;
    o["steps"] = steps;
    QString error;
    const Setup s = readSetup(o, &error);
    CHECK(error.isEmpty() && !s.steps.empty());
    if (s.steps.empty())
        return;
    const Increments &i = s.steps[0].increments;
    CHECK(i.initial == 0.02 && i.period == 1.0 && i.min == 1e-5 && i.max == 0.05);
    CHECK(!readSetup(json(example), &error).steps[0].increments.initial);  // none given: the solver's
    st["increments"] = QJsonObject{{"initial", 2}, {"period", 1}};
    steps[0] = st;
    o["steps"] = steps;
    readSetup(o, &error);
    CHECK(error == "steps[0].increments: the initial increment 2 is longer than the period 1");
}

CASE(a_solid_given_two_materials_is_refused)
{
    QJsonObject o = json(example);
    QJsonObject groups = o["groups"].toObject();
    groups["Also steel"] = QJsonObject{{"solids", QJsonArray{1}}};
    o["groups"] = groups;
    QJsonObject assign = o["assign"].toObject();
    assign["Also steel"] = "Steel";
    o["assign"] = assign;
    QString error;
    readSetup(o, &error);
    CHECK(error == "assign: solid 1 is in \"Also steel\" and \"Steel part\", both given a material");
}

CASE(a_buckling_step_is_read_and_checked)
{
    // Kind "buckle" (study spec 4.5): the factors its own loads are
    // multiplied by to buckle; how many modes, 1 if not said.
    QJsonObject o = json(example);
    o["steps"] = json(R"({"s": [{"name": "Buckle", "kind": "buckle", "modes": 3,
                                 "loads": [{"group": "Pulled", "force": {"x": -1}}]}]})")["s"];
    QString error;
    Setup s = readSetup(o, &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].kind == "buckle" && s.steps[0].modes == 3);
    o["steps"] = json(R"({"s": [{"name": "Buckle", "kind": "buckle",
                                 "loads": [{"group": "Pulled", "force": {"x": -1}}]}]})")["s"];
    s = readSetup(o, &error);
    CHECK(error.isEmpty() && s.steps[0].modes == 1);

    auto refused = [&](const char *steps) {
        QJsonObject x = json(example);
        x["steps"] = json((QByteArray(R"({"s": )") + steps + "}").constData())["s"];
        QString e;
        readSetup(x, &e);
        return e;
    };
    const char *load = R"("loads": [{"group": "Pulled", "force": {"x": -1}}])";
    CHECK(refused((QByteArray(R"([{"name": "B", "kind": "buckle", "modes": 0, )") + load + "}]").constData())
          == "steps[0].modes: 0; a buckling step finds 1 or more modes, a whole number");
    CHECK(refused((QByteArray(R"([{"name": "B", "kind": "buckle", "modes": 1.5, )") + load + "}]").constData())
          == "steps[0].modes: 1.5; a buckling step finds 1 or more modes, a whole number");
    CHECK(refused((QByteArray(R"([{"name": "B", "kind": "buckle", "modes": 3e9, )") + load + "}]").constData())
          == "steps[0].modes: 3000000000; a buckling step finds 1 or more modes, a whole number");
    CHECK(refused((QByteArray(R"([{"name": "B", "kind": "static", "modes": 2, )") + load + "}]").constData())
          == "steps[0].modes: only a buckling, a frequency or a frequency response step or a response over time has modes");
    // Without a load yet: read (added, then loaded), refused by the deck.
    CHECK(refused(R"([{"name": "B", "kind": "buckle"}])").isEmpty());
    CHECK(refused((QByteArray(R"([{"name": "B", "kind": "buckle", "increments": {"initial": 0.1}, )") + load + "}]").constData())
          == "steps[0].increments: a buckling step has none; ccx finds its factors in one go");
    CHECK(refused((QByteArray(R"([{"name": "B", "kind": "buckle", "nonlinear geometry": true, )") + load + "}]").constData())
          == "steps[0].nonlinear geometry: a buckling step is linear; large displacements cannot be on");
    CHECK(refused((QByteArray(R"([{"name": "B", "kind": "buckle", "replace": true, )") + load + "}]").constData())
          == "steps[0].replace: a buckling step takes only its own loads already");
    // Last: after one, ccx keeps its loads and not the ones before it,
    // which is not what the study would say (checked in ccx 2.23).
    CHECK(refused((QByteArray(R"([{"name": "B", "kind": "buckle", )") + load
                   + R"(}, {"name": "After", "kind": "static"}])").constData())
          == "steps[0]: a buckling step is the last step; after one, ccx keeps its loads and drops those before it");
    CHECK(refused(R"([{"name": "B", "kind": "modal"}])") == "steps[0]: kind \"modal\" is not written yet; static, buckle, frequency, frequency response, response over time, impact, flow, heat, thermal stress, electric field, electric current, magnetic field, acoustic resonance, piezoelectric and piezoelectric resonance are");
    // A preload: the loads of the steps before it (ccx's PERTURBATION).
    o["steps"] = json((QByteArray(R"({"s": [{"name": "Pre", "kind": "static", )") + load
                       + R"(}, {"name": "B", "kind": "buckle", "preload": true, )" + load + "}]}").constData())["s"];
    s = readSetup(o, &error);
    CHECK(error.isEmpty() && s.steps.size() == 2 && s.steps[1].preload && !s.steps[0].preload);
    CHECK(refused((QByteArray(R"([{"name": "B", "kind": "buckle", "preload": true, )") + load + "}]").constData())
          == "steps[0].preload: the loads of the steps before a buckling step; this one is the first");
    CHECK(refused((QByteArray(R"([{"name": "B", "kind": "static", "preload": true, )") + load + "}]").constData())
          == "steps[0].preload: only a buckling, a frequency or a frequency response step or a response over time takes a preload");
}

CASE(a_frequency_step_is_read_and_checked)
{
    // Kind "frequency" (study spec 4.5): the lowest natural frequencies
    // and their shapes; 10 modes if not said, as FreeCAD's.
    auto read = [](const char *steps, QString *e) {
        QJsonObject x = json(example);
        x["steps"] = json((QByteArray(R"({"s": )") + steps + "}").constData())["s"];
        return readSetup(x, e);
    };
    QString error;
    Setup s = read(R"([{"name": "F", "kind": "frequency", "modes": 6, "output": ["displacement"]}])", &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].kind == "frequency" && s.steps[0].modes == 6);
    s = read(R"([{"name": "F", "kind": "frequency"}])", &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].modes == 10);
    auto refused = [&](const char *steps) {
        QString e;
        read(steps, &e);
        return e;
    };
    // Only those in a range, either end of it alone too.
    s = read(R"([{"name": "F", "kind": "frequency", "from": 100, "to": 500.5}])", &error);
    CHECK(error.isEmpty() && s.steps[0].lowestFrequency == 100.0 && s.steps[0].highestFrequency == 500.5);
    s = read(R"([{"name": "F", "kind": "frequency", "to": 500}])", &error);
    CHECK(error.isEmpty() && !s.steps[0].lowestFrequency && s.steps[0].highestFrequency == 500.0);
    CHECK(refused(R"([{"name": "F", "kind": "frequency", "from": 500, "to": 100}])") == "steps[0].to: 100 Hz is not above the 500 Hz it starts from");
    CHECK(refused(R"([{"name": "F", "kind": "frequency", "from": "100"}])") == "steps[0].from: not a frequency above 0, in Hz");
    CHECK(refused(R"([{"name": "F", "kind": "frequency", "from": 0}])") == "steps[0].from: not a frequency above 0, in Hz");
    CHECK(refused(R"([{"name": "S", "kind": "static", "from": 100}])") == "steps[0].from: only a frequency or a frequency response step has it");
    CHECK(refused(R"([{"name": "F", "kind": "frequency", "points": 5}])") == "steps[0].points: only a frequency response step has it");
    CHECK(refused(R"([{"name": "F", "kind": "frequency", "modes": 0}])")
          == "steps[0].modes: 0; a frequency step finds 1 or more modes, a whole number");
    // ccx leaves a load out of the frequencies (checked in 2.23), so one
    // set here would be lost without a word.
    CHECK(refused(R"([{"name": "F", "kind": "frequency",
                       "loads": [{"group": "Pulled", "force": {"x": -1}}]}])")
          == "steps[0].loads: a frequency step takes none; with \"preload\" the loads of the steps before it change its frequencies");
    CHECK(refused(R"([{"name": "F", "kind": "frequency", "increments": {"initial": 0.1}}])")
          == "steps[0].increments: a frequency step has none; ccx finds its frequencies in one go");
    CHECK(refused(R"([{"name": "F", "kind": "frequency", "nonlinear geometry": true}])")
          == "steps[0].nonlinear geometry: a frequency step is linear; large displacements cannot be on");
    CHECK(refused(R"([{"name": "F", "kind": "frequency", "replace": true}])")
          == "steps[0].replace: a frequency step takes no earlier load already");
    CHECK(refused(R"([{"name": "F", "kind": "frequency", "preload": true}])")
          == "steps[0].preload: the loads of the steps before a frequency step; this one is the first");
    const char *pulled = R"([{"name": "P", "kind": "static", "loads": [{"group": "Pulled", "force": {"x": 1}}]}, )";
    s = read((QByteArray(pulled) + R"({"name": "F", "kind": "frequency", "preload": true}])").constData(), &error);
    CHECK(error.isEmpty() && s.steps.size() == 2 && s.steps[1].preload);
    CHECK(refused((QByteArray(pulled) + R"({"name": "F", "kind": "frequency", "preload": true, "supports": [{"group": "Pulled", "fixed": true}]}])").constData())
          == "steps[1].supports: a preloaded part held anew is not checked yet; give its supports before the loads");
    CHECK(refused(R"([{"name": "F", "kind": "frequency"}, {"name": "After", "kind": "static"}])")
          == "steps[0]: a frequency step is the last step");
}

// Heat (study spec 4.11): temperatures in kelvin in the file; a heat step
// takes heat's loads only, a thermal stress step the others too.
CASE(a_heat_and_a_thermal_stress_step_are_read_and_checked)
{
    using Kind = gf::core::Load::Kind;
    auto read = [](const char *steps, QString *e) {
        QJsonObject x = json(example);
        x["steps"] = json((QByteArray(R"({"s": )") + steps + "}").constData())["s"];
        return readSetup(x, e);
    };
    QString error;
    Setup s = read(R"([{"name": "H", "kind": "heat", "start temperature": 300, "loads": [
        {"group": "Back", "temperature": 393.15},
        {"group": "Pulled", "film": {"coefficient": 1, "temperature": 293.15}},
        {"group": "Pulled", "heat flux": -5},
        {"heat source": 0.1}], "output": ["temperature"]}])", &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].loads.size() == 4);
    if (s.steps.size() == 1 && s.steps[0].loads.size() == 4) {
        const auto &l = s.steps[0].loads;
        CHECK(s.steps[0].startTemperature == 300);
        CHECK(l[0].kind == Kind::Temperature && l[0].temperature == 393.15);
        CHECK(l[1].kind == Kind::Film && l[1].heat == 1 && l[1].temperature == 293.15);
        CHECK(l[2].kind == Kind::HeatFlux && l[2].heat == -5);
        CHECK(l[3].kind == Kind::HeatSource && l[3].heat == 0.1 && l[3].group.isEmpty());
    }
    CHECK(!s.steps.empty() && !s.steps[0].loads.back().total);
    // The heat a solid makes in all, as a component's power is known.
    s = read(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "temperature": 393.15},
        {"group": "Steel part", "heat source": {"power": 5000}}]}])", &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].loads.size() == 2 && s.steps[0].loads[1].total
          && s.steps[0].loads[1].heat == 5000 && s.steps[0].loads[1].group == "Steel part");
    s = read(R"([{"name": "T", "kind": "thermal stress", "loads": [
        {"group": "Back", "temperature": 393.15}, {"group": "Pulled", "force": {"x": 10}}]}])", &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].startTemperature == 293.15);
    auto refused = [&](const char *steps) {
        QString e;
        read(steps, &e);
        return e;
    };
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [{"heat source": {"watts": 5}}]}])")
          == "steps[0].loads[0].heat source: a number, per volume, or {\"power\": the heat in all}");
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "temperature": -20}]}])")
          == "steps[0].loads[0].temperature: -20; a temperature in kelvin, above 0");
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "film": {"coefficient": 0, "temperature": 300}}]}])")
          == "steps[0].loads[0].film.coefficient: a heat per area and kelvin, above 0");
    s = read(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "film": {"coefficient": 1, "temperature": 300}},
        {"group": "Back", "radiation": {"emissivity": 0.8, "temperature": 290}}]}])", &error);
    CHECK(error.isEmpty() && s.steps[0].loads[1].kind == Load::Kind::Radiation && s.steps[0].loads[1].heat == 0.8
          && s.steps[0].loads[1].temperature == 290 && setsTemperature(s.steps[0]));
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "radiation": {"emissivity": 1.2, "temperature": 290}}]}])")
          == "steps[0].loads[0].radiation.emissivity: a number above 0, up to 1");
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "radiation": {"emissivity": 1, "temperature": 290}},
        {"group": "Back", "radiation": {"emissivity": 0.5, "temperature": 290}}]}])").endsWith("radiates in \"Back\" already"));
    // In a cavity: closed without a temperature, which then sets no level.
    s = read(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "radiation": {"emissivity": 0.8, "cavity": "A"}}]}])", &error);
    CHECK(error.isEmpty() && s.steps[0].loads[0].cavity == "A" && s.steps[0].loads[0].closed && !gf::core::hasHeat(s.steps[0]));
    s = read(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "radiation": {"emissivity": 0.8, "cavity": "A", "temperature": 290}}]}])", &error);
    CHECK(error.isEmpty() && !s.steps[0].loads[0].closed && gf::core::hasHeat(s.steps[0]));
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "radiation": {"emissivity": 1, "cavity": "A"}},
        {"group": "Pulled", "radiation": {"emissivity": 0.5, "cavity": "A", "temperature": 290}}]}])")
              .contains("cavity \"A\" is closed in \"Back\""));
    CHECK(refused(R"([{"name": "H", "kind": "heat", "over time": {"duration": 9, "time step": 1}, "loads": [
        {"group": "Back", "radiation": {"emissivity": 1, "cavity": "A", "temperature": [[0, 290], [9, 300]]}}]}])")
              .contains("cannot change over time"));
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "film": {"coefficient": 1}}]}])")
          == "steps[0].loads[0].film.temperature: a temperature in kelvin");
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "force": {"x": 1}}]}])")
          == "steps[0].loads[0]: a heat step finds temperatures only; a thermal stress step takes forces and movements");
    CHECK(refused(R"([{"name": "S", "loads": [{"group": "Back", "temperature": 300}]}])")
          == "steps[0].loads[0]: heat, which a heat or a thermal stress step takes, not a static step");
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Back", "temperature": 300}, {"group": "Back", "temperature": 400}]}])")
          == "steps[0].loads[1]: face 1 is held at a temperature in \"Back\" already");
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [{"group": "Steel part", "temperature": 300}]}])")
          == "steps[0].loads[0]: a temperature is on faces; group \"Steel part\" has none");
    CHECK(refused(R"([{"name": "H", "kind": "heat"}, {"name": "After"}])")
          == "steps[1]: a heat step is the only step of its set-up");
    CHECK(refused(R"([{"name": "Before"}, {"name": "T", "kind": "thermal stress"}])")
          == "steps[1]: a thermal stress step is the only step of its set-up");
    CHECK(refused(R"([{"name": "S", "start temperature": 300}])")
          == "steps[0].start temperature: only a heat or a thermal stress step has one");
    CHECK(refused(R"([{"name": "H", "kind": "heat", "increments": {"initial": 0.1}}])")
          == "steps[0].increments: a heat step has none; it is steady, or has an \"over time\"");
    // Over time: how long, how fine, and what is kept, as a flow's.
    s = read(R"([{"name": "H", "kind": "heat", "over time": {"duration": 100, "time step": 2, "keep every": 25},
        "loads": [{"group": "Back", "heat flux": 5}]}])", &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].overTime && s.steps[0].overTime->duration == 100
          && s.steps[0].overTime->timeStep == 2 && s.steps[0].overTime->keepEvery == 25);
    // Warmed by a flux alone: no level is needed, which a steady one wants.
    CHECK(!s.steps.empty() && !gf::core::setsTemperature(s.steps[0]) && gf::core::hasHeat(s.steps[0]));
    if (!s.steps.empty()) {
        s.steps[0].overTime.reset();
        CHECK(!gf::core::hasHeat(s.steps[0]));
    }
    // Each value of heat's by a table: the values themselves, against time.
    s = read(R"([{"name": "H", "kind": "heat", "over time": {"duration": 100, "time step": 2}, "loads": [
        {"group": "Back", "temperature": [[0, 300], [10, 400], [20, 300]], "repeats": true},
        {"group": "Pulled", "film": {"coefficient": [[0, 1], [50, 1], [50.1, 0]], "temperature": 293.15}},
        {"heat source": {"power": [[0, -5], [60, 10]]}}]}])", &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].loads.size() == 3);
    if (!s.steps.empty() && s.steps[0].loads.size() == 3) {
        const gf::core::AnalysisStep at35 = gf::core::loadsAt(s.steps[0], 35), at60 = gf::core::loadsAt(s.steps[0], 60);
        CHECK(at35.loads[0].temperature == 350 && at60.loads[0].temperature == 300);  // the second round, half down
        CHECK(at35.loads[1].heat == 1 && at60.loads[1].heat == 0 && at60.loads[1].temperature == 293.15);
        CHECK(at35.loads[2].heat == 3.75 && at35.loads[2].total);
        CHECK(gf::core::spanOf(s.steps[0].loads[2].heats, 0) == (std::array<double, 2>{-5, 10}));
    }
    s = read(R"([{"name": "H", "kind": "heat", "over time": {"duration": 100, "time step": 2, "starts from": "steady heat"},
        "loads": [{"group": "Back", "film": {"coefficient": [[0, 1], [9, 0]], "temperature": 300}}]}])", &error);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].overTime->fromSteady);
    CHECK(refused(R"([{"name": "H", "kind": "heat", "over time": {"duration": 100, "time step": 2, "starts from": "steady heat"},
        "loads": [{"group": "Back", "film": {"coefficient": [[0, 0], [9, 1]], "temperature": 300}}]}])")
              .startsWith("steps[0].over time.starts from: nothing sets the temperature in the first moment"));
    CHECK(refused(R"([{"name": "H", "kind": "heat", "over time": {"duration": 100, "time step": 2, "starts from": "rest"}}])")
          == "steps[0].over time.starts from: rest; start temperature or steady heat");
    auto tabled = [&](const char *load, const char *over = R"("over time": {"duration": 100, "time step": 2},)") {
        return refused((QByteArray(R"([{"name": "H", "kind": "heat", )") + over + R"("loads": [)" + load + "]}]").constData());
    };
    CHECK(tabled(R"({"group": "Back", "temperature": [[0, 300], [9, 400]]})") == "");
    CHECK(tabled(R"({"group": "Back", "temperature": [[0, 300], [9, 400]]})", "")
          == "steps[0].loads[0].temperature: a table, and the step is steady; give it an \"over time\" too");
    CHECK(tabled(R"({"group": "Back", "temperature": [[0, 300], [9, -4]]})")
          == "steps[0].loads[0].temperature[1]: -4; a temperature in kelvin, above 0");
    CHECK(tabled(R"({"group": "Back", "heat flux": [[1, 300], [9, 4]]})") == "steps[0].loads[0].heat flux[0]: the first time is to be 0");
    CHECK(tabled(R"({"group": "Back", "heat flux": [[0, 3], [9, 4]], "repeats": true})")
          == "steps[0].loads[0].heat flux: what repeats is to end as it begins, or it would jump");
    CHECK(tabled(R"({"group": "Back", "heat flux": 3, "repeats": true})")
          == "steps[0].loads[0].repeats: nothing to repeat: the load has no table over time");
    CHECK(tabled(R"({"group": "Back", "heat flux": [[0, 0], [10, 0], [10.1, 5], [11, 5], [11.1, 0]]})")
          == "steps[0].loads[0].heat flux: it turns at 10.1 s and is back by 11.1 s, within one time step of 2 s; take shorter ones");
    CHECK(refused(R"([{"name": "H", "kind": "heat", "over time": {"duration": 100}}])")
          == "steps[0].over time.time step: not given; the longest step in time, in seconds, above 0");
    CHECK(refused(R"([{"name": "H", "kind": "heat", "over time": {"duration": 100, "time step": 2, "keep every": 30}}])")
              .startsWith("steps[0].over time.keep every: 30 s does not divide the duration, 100 s"));
    CHECK(refused(R"([{"name": "H", "kind": "heat", "over time": {"duration": 1, "time step": 1, "largest Courant number": 1}}])")
          == "steps[0].over time.largest Courant number: not a word of a heat over time's; those are duration, time step, keep every, starts from");
    CHECK(refused(R"([{"name": "S", "over time": {"duration": 1, "time step": 1}}])")
          == "steps[0].over time: only a flow, a heat, a thermal stress or an impact step or a response over time has it");
    CHECK(gf::core::toKelvin(120) == 393.15 && gf::core::toCelsius(393.15) == 120);
}

// Review 2026-12-23: what would have been dropped, or solved as another
// problem, without a word.
CASE(what_a_step_cannot_take_is_refused_not_dropped)
{
    auto refused = [](const char *steps) {
        QJsonObject x = json(example);
        x["steps"] = json((QByteArray(R"({"s": )") + steps + "}").constData())["s"];
        QString e;
        readSetup(x, &e);
        return e;
    };
    CHECK(refused(R"([{"name": "P", "loads": {"group": "Pulled", "pressure": 5}}])") == "steps[0].loads: not a list");
    CHECK(refused(R"([{"name": "P", "supports": {"group": "Back", "fixed": true}}])") == "steps[0].supports: not a list");
    CHECK(refused(R"([{"name": "P", "load": [{"group": "Pulled", "pressure": 5}]}])").startsWith(
        "steps[0].load: not a word of a step's"));
    CHECK(refused(R"([{"name": "W", "kind": "flow", "inlet": []}])").startsWith("steps[0].inlet: not a word of a step's"));
    CHECK(refused(R"([{"name": "H", "kind": "heat", "loads": [
        {"group": "Pulled", "film": {"coefficient": 10, "temperature": 300}},
        {"group": "Pulled", "film": {"coefficient": 20, "temperature": 300}}]}])")
          == "steps[0].loads[1]: face 2 has a film in \"Pulled\" already");
    QJsonObject x = json(example);
    x["supports"] = QJsonObject{};
    QString e;
    readSetup(x, &e);
    CHECK(e == "supports: not a list");
    for (const char *key : {"Density", "ThermalConductivity", "SpecificHeat"}) {
        x = json(example);
        QJsonObject materials = x["materials"].toObject();
        QJsonObject m = materials.begin().value().toObject();
        const QString name = materials.begin().key();
        QJsonObject v = m["values"].toObject();
        v[key] = -1;
        m["values"] = v;
        materials[name] = m;
        x["materials"] = materials;
        readSetup(x, &e);
        CHECK(e == QString("materials.%1.values.%2: -1; it is above 0").arg(name, key));
    }
}

CASE(a_contact_passes_heat_by_its_conductance)
{
    QFile f(QString(GF_EXAMPLES) + "/rod-in-sleeve/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonObject sound = QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject();
    QString error;
    const Setup s = readSetup(sound, &error);
    // A heat step moves nothing: no stiffness asked.
    CHECK(error.isEmpty() && s.contacts.size() == 1 && s.contacts[0].conductance == 3.0 && s.contacts[0].stiffness == 0);
    CHECK(conductanceUnit(s.units) == "mW/(mm^2 K)" && conductanceUnit(Units::MetreNewtonSecond) == "W/(m^2 K)");
    auto with = [&](const QString &key, const QJsonValue &value, const QString &kind = "heat") {
        QJsonObject o = sound;
        QJsonArray pairs = o["contact"].toArray(), steps = o["steps"].toArray();
        QJsonObject pair = pairs[0].toObject(), step = steps[0].toObject();
        if (!key.isEmpty())
            pair[key] = value;
        step["kind"] = kind;
        pairs[0] = pair;
        steps[0] = step;
        o["contact"] = pairs;
        o["steps"] = steps;
        QString e;
        readSetup(o, &e);
        return e;
    };
    CHECK(with("conductance", 0) == "contact[0].conductance: 0; the heat passed per area and per degree between the faces, above 0");
    CHECK(with("conductance", "good").startsWith("contact[0].conductance: good; "));
    CHECK(with("", {}, "thermal stress") == "contact[0].stiffness: none; the contact pressure per length of overclosure, above 0");
}

CASE(a_contact_pair_is_read_and_checked)
{
    // Two groups of faces that may touch (study spec 4.9): the first the
    // dependent, the second the independent; a stiffness; friction if any.
    QJsonObject o = json(example);
    o["contact"] = json(R"({"c": [{"between": ["Back", "Side"], "stiffness": 1e6},
                                  {"between": ["Bottom", "Pulled"], "stiffness": 2e5, "friction": 0.2,
                                   "stick slope": 1000}]})")["c"];
    QString error;
    const Setup s = readSetup(o, &error);
    CHECK(error.isEmpty());
    CHECK(s.contacts.size() == 2);
    if (s.contacts.size() == 2) {
        CHECK(s.contacts[0].dependent == "Back" && s.contacts[0].independent == "Side"
              && s.contacts[0].stiffness == 1e6 && !s.contacts[0].friction && !s.contacts[0].stickSlope);
        CHECK(s.contacts[1].friction == 0.2 && s.contacts[1].stickSlope == 1000.0);
    }
    // Contact needs the solids meshed apart: the mesher is told so.
    CHECK(meshParameters(QJsonObject{{"maxSize", 2}}, s, &error)["apart"] == true && error.isEmpty());
    CHECK(!meshParameters(QJsonObject{{"maxSize", 2}}, readSetup(json(example), &error), &error).contains("apart"));
    CHECK(errorWith("contact", "{}") == "contact: a list of pairs, each between two groups of faces");
    CHECK(errorWith("contact", R"([{"between": ["Back"], "stiffness": 1}])")
          == "contact[0].between: two groups of faces, the dependent first");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Top"], "stiffness": 1}])")
          == "contact[0].between: no group \"Top\"");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Steel part"], "stiffness": 1}])")
          == "contact[0].between: contact is between faces; group \"Steel part\" has none");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Back"], "stiffness": 1}])")
          == "contact[0].between: \"Back\" twice; contact is between two groups");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"]}])")
          == "contact[0].stiffness: none; the contact pressure per length of overclosure, above 0");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "stiffness": -1}])")
          == "contact[0].stiffness: -1; the contact pressure per length of overclosure, above 0");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "stiffness": 1, "friction": 0}])")
          == "contact[0].friction: 0; a friction coefficient above 0, or none for frictionless");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "stiffness": 1, "stick slope": 5}])")
          == "contact[0].stick slope: given without friction");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "stiffness": 1, "friction": 0.1, "stick slope": 0}])")
          == "contact[0].stick slope: 0; a stress per length of slip, above 0");
    // Tied: holding in tension too; a stick slope, no friction (ccx 2.23
    // stops without the one; the other means nothing to tied faces).
    o["contact"] = json(R"({"c": [{"between": ["Back", "Side"], "stiffness": 1e6, "tied": true,
                                   "stick slope": 2e5}]})")["c"];
    const Setup tied = readSetup(o, &error);
    CHECK(error.isEmpty() && tied.contacts.size() == 1 && tied.contacts[0].tied
          && tied.contacts[0].stickSlope == 2e5 && !s.contacts[0].tied);
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "stiffness": 1, "tied": true}])")
          == "contact[0].stick slope: none; tied faces need it (ccx stops without it), the shear stress per length "
             "of slip");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "stiffness": 1, "tied": true, "stick slope": 1,
                                   "friction": 0.2}])")
          == "contact[0].friction: tied faces do not slide; a friction coefficient means nothing to them");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "stiffness": 1, "tied": "yes"}])")
          == "contact[0].tied: true or false");
    // Mortar (ccx's TYPE=MORTAR): hard without a stiffness.
    o["contact"] = json(R"({"c": [{"between": ["Back", "Side"], "method": "mortar"},
                                  {"between": ["Bottom", "Pulled"], "method": "mortar", "stiffness": 2e5}]})")["c"];
    const Setup mortar = readSetup(o, &error);
    CHECK(error.isEmpty() && mortar.contacts.size() == 2 && mortar.contacts[0].mortar && mortar.contacts[0].stiffness == 0
          && mortar.contacts[1].stiffness == 2e5 && !s.contacts[0].mortar);
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "method": "glue"}])")
          == "contact[0].method: \"glue\" is not one of face to face, mortar");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "method": "mortar", "tied": true, "stick slope": 1}])")
          == "contact[0].tied: ccx ties faces face to face only, not by mortar");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "method": "mortar", "friction": 0.2}])")
          == "contact[0].friction: with mortar contact, not checked yet");
    CHECK(errorWith("contact", R"([{"between": ["Back", "Side"], "method": "mortar"},
                                   {"between": ["Bottom", "Pulled"], "stiffness": 1}])")
          == "contact[1].method: face to face, where contact 1 is mortar; ccx takes one kind of contact in a deck");
}

CASE(a_foams_terms_are_read_and_checked)
{
    QJsonObject o = json(example);
    o["materials"] = json(R"({"Steel": {"hyperfoam": [{"mu": 0.164, "alpha": 8.88, "nu": 0.1},
                                                      {"mu": -0.02, "alpha": -2.5, "nu": 0}]}})");
    QString error;
    const gf::core::Setup s = readSetup(o, &error);
    CHECK(error.isEmpty());
    const gf::core::Material *m = s.material("Steel");
    CHECK(m && m->hyperfoam.size() == 2);
    if (m && m->hyperfoam.size() == 2) {
        CHECK(m->hyperfoam[0].mu == 0.164 && m->hyperfoam[0].alpha == 8.88 && m->hyperfoam[0].nu == 0.1);
        CHECK(m->hyperfoam[1].mu == -0.02 && m->hyperfoam[1].alpha == -2.5 && m->hyperfoam[1].nu == 0);
    }

    const char *term = "{\"mu\": 0.164, \"alpha\": 8.88, \"nu\": 0.1}";
    CHECK(errorWith("materials.Steel.hyperfoam", "[]") == "materials.Steel.hyperfoam: 1 to 3 terms, not 0");
    CHECK(errorWith("materials.Steel.hyperfoam", (QByteArray("[") + term + "," + term + "," + term + "," + term
                                                  + "]").constData())
          == "materials.Steel.hyperfoam: 1 to 3 terms, not 4");
    CHECK(errorWith("materials.Steel.hyperfoam", "{\"mu\": 1}")
          == "materials.Steel.hyperfoam: a list of terms, each with mu, alpha and nu");
    CHECK(errorWith("materials.Steel.hyperfoam", "[{\"mu\": 0.164, \"nu\": 0.1}]")
          == "materials.Steel.hyperfoam[0]: no alpha");
    CHECK(errorWith("materials.Steel.hyperfoam", "[{\"mu\": \"soft\", \"alpha\": 8.88, \"nu\": 0.1}]")
          == "materials.Steel.hyperfoam[0].mu: not a number");
    CHECK(errorWith("materials.Steel.hyperfoam", "[{\"mu\": 0.164, \"alpha\": 0, \"nu\": 0.1}]")
          == "materials.Steel.hyperfoam[0].alpha: 0, and alpha divides the energy; it cannot be 0");
    CHECK(errorWith("materials.Steel.hyperfoam", "[{\"mu\": 0.164, \"alpha\": 8.88, \"nu\": 0.5}]")
          == "materials.Steel.hyperfoam[0].nu: 0.5; a Poisson's ratio lies above -1 and below 0.5");
    CHECK(errorWith("materials.Steel.hyperfoam", "[{\"mu\": 0.164, \"alpha\": 8.88, \"nu\": -1}]")
          == "materials.Steel.hyperfoam[0].nu: -1; a Poisson's ratio lies above -1 and below 0.5");
    CHECK(errorWith("materials.Steel.hyperfoam", "[{\"mu\": -0.1, \"alpha\": 8.88, \"nu\": 0.1}]")
          == "materials.Steel.hyperfoam: the terms' mu add up to -0.1, the foam's initial shear modulus; "
             "it must be above 0");

    // Its stiffness is in its terms, so no elastic values and no plastic block.
    o["materials"] = json(R"({"Steel": {"hyperfoam": [{"mu": 0.164, "alpha": 8.88, "nu": 0.1}],
                               "values": {"YoungsModulus": 1}}})");
    readSetup(o, &error);
    CHECK(error == "materials.Steel.values.YoungsModulus: a foam's stiffness is in its hyperfoam terms");
    o["materials"] = json(R"({"Steel": {"hyperfoam": [{"mu": 0.164, "alpha": 8.88, "nu": 0.1}],
                               "plastic": "inputs/S355-plastic.inp"}})");
    readSetup(o, &error);
    CHECK(error == "materials.Steel: a hyperfoam takes no plastic block");
    // A density may be given, for gravity.
    o["materials"] = json(R"({"Steel": {"hyperfoam": [{"mu": 0.164, "alpha": 8.88, "nu": 0.1}],
                               "values": {"Density": 3e-11}}})");
    readSetup(o, &error);
    CHECK(error.isEmpty());
}

// No such solid is stable, and ccx refuses it only once the part is meshed.
CASE(elastic_constants_no_solid_can_have_are_refused)
{
    CHECK(errorWith("materials.Steel.values", R"({"YoungsModulus": 210000, "PoissonRatio": 0.7})")
          == "materials.Steel.values.PoissonRatio: 0.7; a Poisson's ratio lies above -1 and below 0.5");
    CHECK(errorWith("materials.Steel.values", R"({"YoungsModulus": 210000, "PoissonRatio": 0.5})")
          == "materials.Steel.values.PoissonRatio: 0.5; a Poisson's ratio lies above -1 and below 0.5");
    CHECK(errorWith("materials.Steel.values", R"({"YoungsModulus": 0, "PoissonRatio": 0.3})")
          == "materials.Steel.values.YoungsModulus: 0; a Young's modulus is above 0");
    CHECK(errorWith("materials.Steel.values", R"({"YoungsModulus": 210000, "PoissonRatio": -0.2})").isEmpty());
}

CASE(a_loads_direction_is_read_and_checked_against_its_numbers)
{
    QJsonObject o = json(example);
    QJsonArray steps = o["steps"].toArray();
    QJsonObject st = steps[0].toObject();
    st["loads"] = QJsonDocument::fromJson(R"([
        {"group": "Pulled", "displacement": {"x": 0, "z": 2}, "direction": "+z"},
        {"group": "Pulled", "force": {"y": -50}, "direction": "-y"},
        {"group": "Pulled", "force": {"x": 3, "z": 4}, "direction": "outward normal of face 2"}])").array();
    steps[0] = st;
    o["steps"] = steps;
    QString error;
    const Setup s = readSetup(o, &error);
    CHECK(error.isEmpty());
    if (s.steps.empty() || s.steps[0].loads.size() != 3)
        return;
    const auto &l = s.steps[0].loads;
    CHECK(l[0].direction && l[0].direction->from == Direction::From::Axis && l[0].direction->axis == 2);
    CHECK(l[1].direction && l[1].direction->reversed);
    CHECK(l[2].direction && l[2].direction->from == Direction::From::Normal && l[2].direction->number == 2);

    const QString at = "steps[0].loads[0]";
    CHECK(errorWith(at + ".direction", "\"sideways\"")
          == at + ".direction: \"sideways\" is not +x, -x, +y, -y, +z, -z, \"outward normal of face <n>\", "
                  "\"inward normal of face <n>\", \"along edge <n>\" or \"against edge <n>\"");
    // The numbers must say what the direction says.
    CHECK(errorWith(at + ".direction", "\"-x\"") == at + ": says -x, but its displacement's x is 0.01");
    CHECK(errorWith(at + ".direction", "\"+y\"") == at + ": says +y, but its displacement has x 0.01");
    CHECK(errorWith(at, R"({"group": "Pulled", "pressure": 5, "direction": "+x"})")
          == at + ": a direction is for a displacement, a force, a moment or an unbalance");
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

// A steady flow (study spec 4.10, added 2026-12-13): the fluid comes in
// through its inlets at a speed, leaves through its outlets at a
// pressure, slides along its symmetry planes; every other face is a wall.
// The fluid is a material with a kinematic viscosity.
const char *pipeFlow = R"({
  "units": "mm-N-s",
  "groups": {
    "Water":  {"solids": [1]},
    "Wall":   {"faces": [1]},
    "Outlet": {"faces": [2]},
    "Inlet":  {"faces": [3]}
  },
  "materials": {"Water": {"values": {"Density": 9.98e-10, "KinematicViscosity": 1.005}}},
  "assign": {"Water": "Water"},
  "steps": [{"name": "Flow", "kind": "flow",
             "inlets": [{"group": "Inlet", "speed": 0.1}],
             "outlets": [{"group": "Outlet", "pressure": 0}]}]
})";

// The electric field in what fills the solids (study spec 4.16): some
// groups of faces held at a potential, no charge on the others.
const char *capacitor = R"({
  "units": "mm-N-s",
  "groups": {
    "Gap":   {"solids": [1]},
    "Outer": {"faces": [1]},
    "Inner": {"faces": [2]},
    "Both":  {"faces": [1, 2]}
  },
  "materials": {"Oil": {"values": {"RelativePermittivity": 2.2}}},
  "assign": {"Gap": "Oil"},
  "steps": [{"name": "Charged", "kind": "electric field",
             "potentials": [{"group": "Inner", "potential": 1000}, {"group": "Outer", "potential": 0}]}]
})";

// A current (study spec 4.17): the same, one group given its amperes.
// What a space rings at (study spec 4.18): the faces open to the air, and how
// many of the lowest.
CASE(an_acoustic_resonance_step_is_read_with_its_openings)
{
    QString error;
    auto step = [&](const QByteArray &steps, const QByteArray &air = "343") {
        QJsonObject o = json(capacitor);
        o["steps"] = QJsonDocument::fromJson("[" + steps + "]").array();
        o["materials"] = json(R"({"Oil": {"values": {"SpeedOfSound": )" + air + "}}}");
        return readSetup(o, &error);
    };
    const Setup s = step(R"({"name": "R", "kind": "acoustic resonance", "modes": 6, "openings": [{"group": "Outer"}]})");
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].modes == 6 && s.steps[0].open == QStringList{"Outer"});
    CHECK(isAcoustic(s) && byOpenCfs(s) && !isElectric(s) && s.material("Oil")->values.at("SpeedOfSound") == 343);
    CHECK(step(R"({"kind": "acoustic resonance"})").steps[0].modes == 10 && error.isEmpty());
    step(R"({"kind": "acoustic resonance", "modes": 0})");
    CHECK(error == "steps[0].modes: 0; an acoustic resonance step finds 1 or more modes, a whole number");
    step(R"({"kind": "acoustic resonance", "openings": [{"group": "Gap"}]})");
    CHECK(error == "steps[0].openings[0]: an opening is a group of faces; group \"Gap\" has none");
    step(R"({"kind": "acoustic resonance", "openings": [{"group": "Outer"}, {"group": "Both"}]})");
    CHECK(error == "steps[0].openings[1]: face 1 is in \"Outer\" and in \"Both\"; it is one opening's");
    step(R"({"kind": "acoustic resonance", "potentials": []})");
    CHECK(error == "steps[0].potentials: an acoustic resonance step has none");
    step(R"({"kind": "electric field"}, {"name": "B", "kind": "acoustic resonance"})");
    CHECK(error == "steps[1]: an acoustic resonance step is the only step of its set-up");
    step(R"({"kind": "static", "openings": []})");
    CHECK(error == "steps[0].openings: only an acoustic resonance step has them");
    step(R"({"kind": "acoustic resonance"})", "0");
    CHECK(error == "materials.Oil.values.SpeedOfSound: 0; it is above 0");
}

CASE(an_electric_current_step_is_read_with_its_current)
{
    QString error;
    auto step = [&](const QByteArray &potentials, const QByteArray &kind = "electric current") {
        QJsonObject o = json(capacitor);
        o["steps"] = json("{\"s\": [{\"name\": \"I\", \"kind\": \"" + kind + "\", \"potentials\": " + potentials + "}]}")["s"];
        o["materials"] = json(R"({"Oil": {"values": {"ElectricalConductivity": 5.96e7}}})");
        return readSetup(o, &error);
    };
    const Setup s = step(R"([{"group": "Inner", "current": 100}, {"group": "Outer", "potential": 0}])");
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].kind == kElectricCurrent && s.steps[0].potentials.size() == 2);
    CHECK(s.steps[0].potentials[0].amps == 100.0 && !s.steps[0].potentials[1].amps && electricDriven(s.steps[0]));
    CHECK(s.material("Oil")->values.at("ElectricalConductivity") == 5.96e7);
    CHECK(!electricDriven(step(R"([{"group": "Inner", "current": 100}])").steps[0]));
    CHECK(!electricDriven(step(R"([{"group": "Inner", "potential": 100}])").steps[0]));
    CHECK(electricDriven(step(R"([{"group": "Inner", "potential": 1}, {"group": "Outer", "potential": 0}])").steps[0]));
    step(R"([{"group": "Inner", "current": 100, "potential": 1}])");
    CHECK(error == "steps[0].potentials[0]: a potential and a current; one settles the other");
    step(R"([{"group": "Inner", "current": 0}])");
    CHECK(error == "steps[0].potentials[0].current: not a number other than 0, in amperes");
    step(R"([{"group": "Inner", "current": 100}])", "electric field");
    CHECK(error.startsWith("steps[0].potentials[0]") && error.contains("current"));
}

// The magnetic field round a current (study spec 4.19): the current's own
// potentials, in a space whose every solid has a permeability.
CASE(a_magnetic_field_step_is_read_with_its_current)
{
    QString error;
    auto step = [&](const QByteArray &steps, const QByteArray &mu = "1000") {
        QJsonObject o = json(capacitor);
        o["steps"] = QJsonDocument::fromJson("[" + steps + "]").array();
        o["materials"] = json(R"({"Oil": {"values": {"ElectricalConductivity": 1e7, "RelativePermeability": )" + mu + "}}}");
        return readSetup(o, &error);
    };
    const QByteArray driven = R"({"name": "M", "kind": "magnetic field", "potentials": [{"group": "Inner", "current": 100}, {"group": "Outer", "potential": 0}]})";
    const Setup s = step(driven);
    CHECK(error.isEmpty() && s.steps.size() == 1 && s.steps[0].kind == kMagneticField && s.steps[0].potentials.size() == 2);
    CHECK(isMagnetic(s) && byOpenCfs(s) && takesCurrent(s.steps[0]) && !isAcoustic(s) && electricDriven(s.steps[0]));
    CHECK(s.steps[0].potentials[0].amps == 100.0 && s.material("Oil")->values.at("RelativePermeability") == 1000);
    step(driven, "0.999994");  // copper's, a little below empty space's
    CHECK(error.isEmpty());
    step(driven, "0");
    CHECK(error == "materials.Oil.values.RelativePermeability: 0; it is above 0");
    step(R"({"kind": "magnetic field", "loads": []})");
    CHECK(error == "steps[0].loads: a magnetic field step takes none; its potentials drive it");
    step(R"({"kind": "magnetic field", "modes": 3})");
    CHECK(error == "steps[0].modes: a magnetic field step has none");
    step(R"({"kind": "electric current"}, {"name": "B", "kind": "magnetic field"})");
    CHECK(error == "steps[1]: a magnetic field step is the only step of its set-up");
    step(R"({"kind": "static", "potentials": []})");
    CHECK(error == "steps[0].potentials: only an electric field, electric current, magnetic field or piezoelectric step has them");
}

// Piezoelectric ceramic (study spec 4.20): its material by name, which way it is
// poled, its electrodes, and what presses it.
CASE(a_piezoelectric_step_is_read_with_its_poling_and_electrodes)
{
    QString error;
    auto step = [&](const QByteArray &steps, const QByteArray &material = R"({"ceramic": "PZT-5A"})") {
        return readSetup(json(R"({"units": "mm-N-s", "groups": {"Disc": {"solids": [1]}, "Top": {"faces": [1]}, "Bottom": {"faces": [2]}},
                                  "materials": {"M": )" + material + R"(}, "assign": {"Disc": "M"}, "steps": [)" + steps + "]}"), &error);
    };
    const QByteArray poling = R"("poling": [{"group": "Disc", "along": {"z": -1}, "direction": "-z"}])";
    const Setup s = step(R"({"name": "P", "kind": "piezoelectric", )" + poling + R"(, "potentials": [{"group": "Top", "unconnected": true},
        {"group": "Bottom", "potential": -5}], "loads": [{"group": "Top", "pressure": 2}, {"group": "Top", "force": {"z": -3}}]})");
    CHECK(error.isEmpty() && s.steps.size() == 1 && isPiezo(s) && byOpenCfs(s) && !isElectric(s) && s.material("M")->ceramic == "PZT-5A");
    const AnalysisStep &p = s.steps.at(0);
    CHECK(p.potentials.size() == 2 && p.potentials[0].unconnected && !p.potentials[1].unconnected && p.potentials[1].volts == -5);
    CHECK(p.poling.size() == 1 && p.poling[0].group == "Disc" && p.poling[0].along == (std::array<double, 3>{0, 0, -1}) && p.poling[0].direction);
    CHECK(p.loads.size() == 2 && p.loads[0].pressure == 2 && p.loads[1].kind == Load::Kind::Force && p.loads[1].vector.z == -3.0);
    const Setup r = step(R"({"name": "R", "kind": "piezoelectric resonance", )" + poling + R"(, "modes": 4, "potentials": [{"group": "Top", "potential": 0}]})");
    CHECK(error.isEmpty() && isPiezo(r) && r.steps.at(0).modes == 4);
    CHECK(step(R"({"kind": "piezoelectric resonance"})").steps.at(0).modes == 10);

    auto refused = [&](const QByteArray &inside, const QByteArray &kind = "piezoelectric") {
        step(R"({"kind": ")" + kind + "\", " + inside + "}");
        return error;
    };
    CHECK(refused(R"("potentials": [{"group": "Top", "potential": 5}])", "piezoelectric resonance").contains("goes by no voltage"));
    CHECK(refused(R"("loads": [])", "piezoelectric resonance").contains("goes by no load"));
    CHECK(refused(R"("potentials": [{"group": "Top", "potential": 5, "unconnected": true}])").contains("it is one of them"));
    CHECK(refused(R"("potentials": [{"group": "Top"}])").contains("not a number, in volts"));
    CHECK(refused(R"("poling": [{"group": "Top", "along": {"z": 1}}])").contains("solids are poled"));
    CHECK(refused(R"("poling": [{"group": "Disc", "along": {"z": 0}}])").contains("which way it is poled"));
    CHECK(refused(R"("poling": [{"group": "Disc", "along": {"z": 1}, "direction": "-z"}])").contains("says -z"));
    CHECK(refused(R"("poling": [{"group": "Disc", "along": {"z": 1}}, {"group": "Disc", "along": {"x": 1}}])").contains("poled in \"Disc\" already"));
    CHECK(refused(R"("loads": [{"group": "Top", "gravity": {"z": -1}}])").contains("gravity"));
    CHECK(refused(R"("poling": [])", "static") == "steps[0].poling: only a piezoelectric step has it");
    step(R"({"kind": "piezoelectric"})", R"({"ceramic": "PZT-9"})");
    CHECK(error == "materials.M.ceramic: \"PZT-9\" is not one of PZT-4, PZT-5A, PZT-5H, PZT-8");
    step(R"({"kind": "piezoelectric"})", R"({"ceramic": "PZT-4", "values": {"Density": 1}})");
    CHECK(error.startsWith("materials.M.values: a ceramic's numbers are all its own"));
}

CASE(an_electric_field_step_is_read_with_its_potentials)
{
    QString error;
    const Setup s = readSetup(json(capacitor), &error);
    CHECK(error.isEmpty());
    CHECK(s.steps.size() == 1 && s.steps[0].kind == kElectricField && s.steps[0].potentials.size() == 2);
    CHECK(s.steps[0].potentials[0].group == "Inner" && s.steps[0].potentials[0].volts == 1000);
    CHECK(s.steps[0].potentials[1].group == "Outer" && s.steps[0].potentials[1].volts == 0);
    CHECK(s.material("Oil")->values.at("RelativePermittivity") == 2.2);
    CHECK(loadsSet(s));
    auto step = [&](const QByteArray &text) {
        QJsonObject o = json(capacitor);
        o["steps"] = json("{\"s\": [" + text + "]}")["s"];
        return readSetup(o, &error);
    };
    // Not set yet: read, as a flow without its inlets is; nothing drives it.
    CHECK(!loadsSet(step(R"({"name": "E", "kind": "electric field"})")) && error.isEmpty());
    // Each fault, by what and where.
    step(R"({"kind": "electric field", "potentials": [{"group": "Lid", "potential": 1}]})");
    CHECK(error == "steps[0].potentials[0]: no group \"Lid\"");
    step(R"({"kind": "electric field", "potentials": [{"group": "Gap", "potential": 1}]})");
    CHECK(error == "steps[0].potentials[0]: a potential is on a group of faces; group \"Gap\" has none");
    step(R"({"kind": "electric field", "potentials": [{"group": "Inner"}]})");
    CHECK(error == "steps[0].potentials[0].potential: not a number, in volts");
    step(R"({"kind": "electric field", "potentials": [{"group": "Inner", "potential": 1, "volts": 1}]})");
    CHECK(error.startsWith("steps[0].potentials[0]") && error.contains("volts"));
    step(R"({"kind": "electric field", "potentials": [{"group": "Inner", "potential": 1}, {"group": "Both", "potential": 0}]})");
    CHECK(error == "steps[0].potentials[1]: face 2 is in \"Inner\" and in \"Both\"; a face has one potential");
    step(R"({"kind": "electric field", "loads": []})");
    CHECK(error == "steps[0].loads: an electric field step takes none; its potentials drive it");
    step(R"({"kind": "electric field", "supports": []})");
    CHECK(error == "steps[0].supports: an electric field step takes none; nothing moves in it");
    step(R"({"kind": "electric field", "modes": 3})");
    CHECK(error == "steps[0].modes: an electric field step has none");
    step(R"({"kind": "static", "potentials": []})");
    CHECK(error == "steps[0].potentials: only an electric field, electric current, magnetic field or piezoelectric step has them");
    step(R"({"kind": "electric field"}, {"name": "B", "kind": "static"})");
    CHECK(error == "steps[1]: an electric field step is the only step of its set-up");
    step(R"({"kind": "static"}, {"name": "B", "kind": "electric field"})");
    CHECK(error == "steps[1]: an electric field step is the only step of its set-up");
    // Below 1 would be less than empty space.
    QJsonObject o = json(capacitor);
    o["materials"] = json(R"({"Oil": {"values": {"RelativePermittivity": 0.7}}})");
    readSetup(o, &error);
    CHECK(error == "materials.Oil.values.RelativePermittivity: 0.7; a relative permittivity is 1 (empty space) or above");
}

CASE(a_flow_step_is_read_with_its_inlets_and_outlets)
{
    QString error;
    const Setup s = readSetup(json(pipeFlow), &error);
    CHECK(error.isEmpty());
    CHECK(s.steps.size() == 1 && s.steps[0].kind == "flow");
    CHECK(s.steps[0].inlets.size() == 1 && s.steps[0].inlets[0].group == "Inlet" && s.steps[0].inlets[0].speed == 0.1);
    CHECK(s.steps[0].outlets.size() == 1 && s.steps[0].outlets[0].group == "Outlet"
          && s.steps[0].outlets[0].pressure == 0);
    CHECK(s.steps[0].symmetryPlanes.isEmpty() && s.steps[0].iterations == 2000);
    CHECK(s.material("Water")->values.at("KinematicViscosity") == 1.005);
    // An outlet's pressure, absent: 0; symmetry planes and the iterations.
    QJsonObject o = json(pipeFlow);
    o["groups"] = json(R"({"g": {"Water": {"solids": [1]}, "Wall": {"faces": [1]}, "Outlet": {"faces": [2]},
                                 "Inlet": {"faces": [3]}, "Middle": {"faces": [4]}}})")["g"];
    o["steps"] = json(R"({"s": [{"name": "Flow", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 2}],
                                 "outlets": [{"group": "Outlet"}], "symmetry": [{"group": "Middle"}],
                                 "iterations": 500}]})")["s"];
    const Setup t = readSetup(o, &error);
    CHECK(error.isEmpty() && t.steps[0].outlets[0].pressure == 0 && t.steps[0].symmetryPlanes == QStringList{"Middle"}
          && t.steps[0].iterations == 500);
    CHECK(t.steps[0].turbulence.isEmpty());  // laminar unless said
}

CASE(a_turbulent_flow_names_its_model_and_what_comes_in)
{
    QString error;
    auto with = [&](const QByteArray &step) {
        QJsonObject o = json(pipeFlow);
        o["steps"] = json("{\"s\": [" + step + "]}")["s"];
        return readSetup(o, &error);
    };
    const QByteArray rest = R"("outlets": [{"group": "Outlet"}], "turbulence": "k-omega SST"})";
    const Setup plain = with(R"({"name": "F", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 2}], )" + rest);
    CHECK(error.isEmpty() && plain.steps.size() == 1 && plain.steps[0].turbulence == kOmegaSst
          && plain.steps[0].inlets[0].turbulenceIntensity == 0.05 && plain.steps[0].inlets[0].viscosityRatio == 10);
    const Setup given = with(R"({"name": "F", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 2,
                                 "turbulence intensity": 0.01, "viscosity ratio": 2}], )" + rest);
    CHECK(error.isEmpty() && given.steps.size() == 1 && given.steps[0].inlets[0].turbulenceIntensity == 0.01
          && given.steps[0].inlets[0].viscosityRatio == 2);
    with(R"({"name": "F", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 2, "turbulence intensity": 5}], )" + rest);
    CHECK(error == "steps[0].inlets[0].turbulence intensity: 5; a number above 0 and at most 1 (0.05: 5 %)");
    with(R"({"name": "F", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 2, "viscosity ratio": 0}], )" + rest);
    CHECK(error == "steps[0].inlets[0].viscosity ratio: 0; a number above 0 (absent: 10)");
    with(R"({"name": "F", "kind": "flow", "inlets": [{"group": "Inlet", "speed": 2, "turbulence intensity": 0.05}]})");
    CHECK(error == "steps[0].inlets[0].turbulence intensity: a laminar flow has none; the step names no turbulence model");
    with(R"({"name": "F", "kind": "flow", "turbulence": "k-epsilon"})");
    CHECK(error == "steps[0].turbulence: \"k-epsilon\" is not a turbulence model here; \"k-omega SST\" is, and absent is laminar");
}

CASE(a_flow_steps_faults_are_refused_saying_what_and_where)
{
    auto withSteps = [](const char *steps, const char *extra = nullptr) {
        QJsonObject o = json(pipeFlow);
        o["steps"] = json((QByteArray(R"({"s": )") + steps + "}").constData())["s"];
        if (extra) {
            const QJsonObject e = json(extra);
            for (auto it = e.begin(); it != e.end(); ++it)
                o[it.key()] = it.value();
        }
        QString error;
        readSetup(o, &error);
        return error;
    };
    const QByteArray in = R"("inlets": [{"group": "Inlet", "speed": 0.1}])";
    const QByteArray out = R"("outlets": [{"group": "Outlet"}])";
    auto flow = [&](const QByteArray &rest) {
        return QByteArray(R"([{"name": "F", "kind": "flow", )") + rest + "}]";
    };
    // Read without its inlet or outlet, which may come after the step, as
    // a buckling step's load may; the case refuses it (FlowCase).
    CHECK(withSteps(flow(out)).isEmpty() && withSteps(flow(in)).isEmpty());
    CHECK(withSteps(flow(R"("inlets": [{"group": "Inlet", "speed": 0}], )" + out))
          == "steps[0].inlets[0].speed: 0; a speed above 0, into the fluid across the face");
    CHECK(withSteps(flow(R"("inlets": [{"group": "Inlet"}], )" + out))
          == "steps[0].inlets[0].speed: not given; a speed above 0, into the fluid across the face, or a \"total pressure\"");
    CHECK(withSteps(flow(R"("inlets": [{"group": "Inlet", "total pressure": 0.002}], )" + out)).isEmpty());
    CHECK(withSteps(flow(R"("inlets": [{"group": "Inlet", "total pressure": 0.002, "speed": 1}], )" + out))
          == "steps[0].inlets[0]: a speed or a total pressure, not both");
    CHECK(withSteps(flow(R"("inlets": [{"group": "Inlet", "total pressure": "high"}], )" + out))
          == "steps[0].inlets[0].total pressure: not a number");
    auto profile = [&](const QByteArray &rest) { return withSteps(flow(R"("inlets": [{"group": "Inlet", "profile": )" + rest + "}], " + out)); };
    CHECK(profile(R"("fully developed", "speed": 1)").isEmpty() && profile(R"("uniform", "speed": 1)").isEmpty());
    CHECK(profile(R"("parabolic", "speed": 1)") == "steps[0].inlets[0].profile: parabolic; uniform or fully developed");
    CHECK(profile(R"("fully developed", "total pressure": 1)").startsWith("steps[0].inlets[0].profile: a speed's;"));
    CHECK(withSteps(flow(R"("turbulence": "k-omega SST", "inlets": [{"group": "Inlet", "profile": "fully developed", "speed": 1}], )" + out))
              .contains("is a laminar one here"));
    // Over time: every word of it, and a last time that is kept.
    auto over = [&](const QByteArray &t) { return withSteps(flow(in + ", " + out + R"(, "over time": )" + t)); };
    CHECK(over(R"({"duration": 10, "time step": 0.05, "largest Courant number": 5, "keep every": 2})").isEmpty());
    // An inlet's share over time.
    auto share = [&](const QByteArray &t, const QByteArray &time = R"(, "over time": {"duration": 1, "time step": 0.1})") {
        QByteArray inlet = in;
        inlet.replace("\"group\": \"Inlet\"", "\"group\": \"Inlet\", " + t);
        CHECK(inlet != in);
        return withSteps(flow(inlet + ", " + out + time));
    };
    CHECK(share(R"("over time": [[0, 0], [0.5, 1]])") == "");
    CHECK(share(R"("over time": [[0, 1], [0.2, 0.4], [0.5, 1]], "repeats": true)") == "");
    CHECK(share(R"("over time": [[0, 0], [0.5, 1]])", "") == "steps[0].inlets[0].over time: the flow is steady; give its step an \"over time\" too");
    CHECK(share(R"("over time": [[0, 0]])").startsWith("steps[0].inlets[0].over time: two or more pairs"));
    CHECK(share(R"("over time": [[0.1, 0], [0.5, 1]])") == "steps[0].inlets[0].over time[0]: the first time is to be 0");
    CHECK(share(R"("over time": [[0, 0], [0.5, 1], [0.5, 2]])") == "steps[0].inlets[0].over time[2]: each time is to be after the one before");
    CHECK(share(R"("over time": [[0, 0], [0.5, -1]])").startsWith("steps[0].inlets[0].over time[1]: -1; an inlet's speed is into the fluid"));
    CHECK(share(R"("over time": [[0, 0], [0.5]])").startsWith("steps[0].inlets[0].over time[1]: not a pair of numbers"));
    CHECK(share(R"("over time": [[0, 0], [0.5, 0]])").startsWith("steps[0].inlets[0].over time: 0 all the time"));
    CHECK(share(R"("over time": [[0, 0], [0.5, 1]], "repeats": true)") == "steps[0].inlets[0].over time: what repeats is to end as it begins, or it would jump");
    CHECK(share(R"("repeats": true)").startsWith("steps[0].inlets[0].repeats: nothing to repeat"));
    const QByteArray steadily = R"(, "over time": {"duration": 1, "time step": 0.1, "starts from": "steady flow"})";
    CHECK(share(R"("over time": [[0, 0.5], [0.5, 1]])", steadily) == "");
    CHECK(share(R"("over time": [[0, 0], [0.5, 1]])", steadily) == "steps[0].over time.starts from: every inlet starts at a share of 0, so the steady flow of that moment is rest");
    CHECK(over(R"({"duration": 1, "time step": 0.1, "starts from": "noon"})") == "steps[0].over time.starts from: noon; rest or steady flow");
    // Gone through again, no point twice; held where it does not repeat.
    using Points = std::vector<std::array<double, 2>>;
    CHECK((gf::core::unrolled({{{0, 1}, {1, 3}, {4, 1}}, true}, 8.5) == Points{{0, 1}, {1, 3}, {4, 1}, {5, 3}, {8, 1}, {9, 3}, {12, 1}}));
    CHECK((gf::core::unrolled({{{0, 1}, {1, 3}}, false}, 8.5) == Points{{0, 1}, {1, 3}}));
    CHECK(over("10") == R"(steps[0].over time: not an object: {"duration": 10, "time step": 0.05}, in seconds)");
    CHECK(over(R"({"time step": 0.05})") == "steps[0].over time.duration: not given; how long, in seconds, above 0");
    CHECK(over(R"({"duration": 1})") == "steps[0].over time.time step: not given; the longest step in time, in seconds, above 0");
    CHECK(over(R"({"duration": 1, "time step": 2})") == "steps[0].over time.time step: longer than the duration");
    CHECK(over(R"({"duration": 1, "time step": 0.1, "step": 2})").startsWith("steps[0].over time.step: not a word of"));
    CHECK(over(R"({"duration": 1, "time step": 0.1, "largest Courant number": 0})").startsWith("steps[0].over time.largest Courant number: 0;"));
    CHECK(over(R"({"duration": 1, "time step": 0.1, "keep every": 0.3})").contains("would not be kept"));
    CHECK(over(R"({"duration": 1, "time step": 0.1, "keep every": 3})").contains("would not be kept"));
    CHECK(over(R"({"duration": 1, "time step": 0.1}, "iterations": 5)").startsWith("steps[0].iterations: a steady flow's"));
    CHECK(over(R"({"duration": 1, "time step": 0.1}, "turbulence": "k-omega SST")").isEmpty());
    CHECK(withSteps(R"([{"name": "S", "over time": {}}])").contains("only a flow, a heat, a thermal stress or an impact step or a response over time has it"));
    CHECK(withSteps(flow(R"("turbulence": "k-omega SST", "inlets": [{"group": "Inlet", "total pressure": 1}], )" + out))
          == "steps[0].inlets[0].total pressure: a turbulent flow needs its inlet's speed, which its turbulence is given by");
    CHECK(withSteps(flow(R"("inlets": [{"group": "Pipe", "speed": 1}], )" + out))
          == "steps[0].inlets[0]: no group \"Pipe\"");
    CHECK(withSteps(flow(R"("inlets": [{"group": "Water", "speed": 1}], )" + out))
          == "steps[0].inlets[0]: an inlet is a group of faces; group \"Water\" has none");
    CHECK(withSteps(flow(in + R"(, "outlets": [{"group": "Outlet", "pressure": "high"}])"))
          == "steps[0].outlets[0].pressure: not a number");
    CHECK(withSteps(flow(in + R"(, "outlets": [{"group": "Inlet"}])"))
          == "steps[0]: face 3 is in the inlet \"Inlet\" and in the outlet \"Inlet\"; a face takes one "
             "condition");
    CHECK(withSteps(flow(in + ", " + out + R"(, "symmetry": [{"group": "Wall"}, {"group": "Outlet"}])"))
          == "steps[0]: face 2 is in the outlet \"Outlet\" and in the symmetry plane \"Outlet\"; a face "
             "takes one condition");
    CHECK(withSteps(flow(in + ", " + out + R"(, "iterations": 0)"))
          == "steps[0].iterations: 0; the most iterations, a whole number, 1 or more");
    CHECK(withSteps(flow(in + ", " + out + R"(, "loads": [{"group": "Wall", "pressure": 1}])"))
          == "steps[0].loads: a flow step takes none; its inlets and outlets drive it");
    CHECK(withSteps(flow(in + ", " + out + R"(, "supports": [{"group": "Wall", "fixed": true}])"))
          == "steps[0].supports: a flow step takes none; every face not an inlet, outlet or symmetry plane is a "
             "wall");
    CHECK(withSteps(flow(in + ", " + out), R"({"supports": [{"group": "Wall", "fixed": true}]})")
          == "supports: a flow takes none; every face not an inlet, outlet or symmetry plane is a wall");
    CHECK(withSteps((QByteArray(R"([{"name": "F", "kind": "flow", )") + in + ", " + out
                     + R"(}, {"name": "P", "loads": [{"group": "Wall", "pressure": 1}]}])")
                        .constData())
          == "steps[1]: a flow step is the only step of its set-up");
    CHECK(withSteps(R"([{"name": "P", "inlets": [{"group": "Inlet", "speed": 1}],
                         "loads": [{"group": "Wall", "pressure": 1}]}])")
          == "steps[0].inlets: only a flow step has them");
    CHECK(withSteps(flow(in + ", " + out), R"({"contact": [{"between": ["Wall", "Inlet"], "stiffness": 1}]})")
          == "contact: a flow takes none");
    // A material's kinematic viscosity is a value a study may give.
    QJsonObject o = json(pipeFlow);
    o["materials"] = json(R"({"m": {"Water": {"values": {"KinematicViscosity": -1}}}})")["m"];
    QString error;
    readSetup(o, &error);
    CHECK(error == "materials.Water.values.KinematicViscosity: -1; a viscosity is above 0");
}
