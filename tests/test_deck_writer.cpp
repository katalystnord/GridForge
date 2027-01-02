// A CalculiX job's deck from a study's set-up (study spec, section 4): the
// groups as sets of GridForge's mesh, then the analysis deck around it.
// The spec's example on the box must give the deck that the hand-written
// fixtures/calculix/box-gfmesh/tension.inp is (by group names, not face
// numbers); ccx solving it is fixture box-setup (test_mesh_to_ccx).

#include "CellChecks.h"
#include "calculix/DeckWriter.h"
#include "core/MaterialCard.h"
#include "core/Setup.h"
#include "core/SideFaces.h"
#include "gmsh/MshReader.h"
#include "gmsh/MshToVtk.h"
#include "mesh/Groups.h"
#include "mesh/Mesher.h"
#include "mesh/Surface.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <vtkCellType.h>
#include <vtkPoints.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include <vector>

using namespace gf::calculix;
using gf::core::NamedSet;
using gf::core::ResultsSeries;
using gf::core::Setup;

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

// The spec's example, the material's values given in the study (4.8).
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
    "Steel": {"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}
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

Setup setup(const QJsonObject &o)
{
    QString error;
    const Setup s = gf::core::readSetup(o, &error);
    if (!error.isEmpty())
        std::printf("  (set-up: %s)\n", qPrintable(error));
    return s;
}
QJsonObject json(const char *text) { return QJsonDocument::fromJson(text).object(); }

ResultsSeries mesh(const char *file, double size = 5)
{
    QString error;
    ResultsSeries m = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/" + file, {size, 2}, &error);
    if (!error.isEmpty())
        std::printf("  (%s: %s)\n", file, qPrintable(error));
    return m;
}

const NamedSet *setOf(const ResultsSeries &s, const QString &name, bool nodes)
{
    for (const NamedSet &n : s.sets)
        if (n.name == name && n.nodes == nodes)
            return &n;
    return nullptr;
}

// The deck for the example with one change to its JSON, on the box.
QString deckWith(const std::function<void(QJsonObject &)> &change, QString *error, const char *file = "box.step")
{
    QJsonObject o = json(example);
    change(o);
    Setup s = setup(o);
    if (!gf::core::fillFromCards(s, GF_FIXTURES, error))
        return {};
    ResultsSeries m = mesh(file);
    if (!gf::mesh::addGroupSets(m, s, error))
        return {};
    return analysisInp(s, m, "mesh.inp", error);
}

QStringList body(const QString &deck)
{
    QStringList out;
    for (const QString &l : deck.split('\n'))
        if (!l.startsWith("**") && !l.isEmpty())
            out << l;
    return out;
}

} // namespace

CASE(groups_become_sets_named_as_the_groups)
{
    const Setup s = setup(json(example));
    ResultsSeries m = mesh("box.step");
    QString error;
    CHECK(gf::mesh::addGroupSets(m, s, &error) && error.isEmpty());
    const NamedSet *back = setOf(m, "Back", true), *face1 = setOf(m, "Face1", true);
    CHECK(back && face1 && back->members == face1->members);
    const NamedSet *part = setOf(m, "Steel part", false), *solid = setOf(m, "Solid1", false);
    CHECK(part && solid && part->members == solid->members);
    CHECK(setOf(m, "Steel part", true) && !setOf(m, "Back", false));
}

CASE(a_group_of_several_faces_holds_the_nodes_of_all)
{
    QJsonObject o = json(example);
    QJsonObject groups = o["groups"].toObject();
    groups["Ends"] = QJsonObject{{"faces", QJsonArray{1, 2}}};
    o["groups"] = groups;
    ResultsSeries m = mesh("box.step");
    QString error;
    CHECK(gf::mesh::addGroupSets(m, setup(o), &error));
    const NamedSet *ends = setOf(m, "Ends", true), *a = setOf(m, "Face1", true), *b = setOf(m, "Face2", true);
    CHECK(ends && a && b && ends->members.size() == a->members.size() + b->members.size());
    CHECK(ends && std::is_sorted(ends->members.begin(), ends->members.end()));
}

CASE(a_face_the_mesh_does_not_have_is_refused)
{
    QString error;
    deckWith([](QJsonObject &o) {
        QJsonObject g = o["groups"].toObject();
        g["Back"] = QJsonObject{{"faces", QJsonArray{9}}};
        o["groups"] = g;
    }, &error);
    CHECK(error == "group \"Back\": face 9; the geometry has 6");
}

CASE(a_face_that_is_no_longer_what_its_group_was_made_on_is_said_never_guessed)
{
    // Face 1 of the box is the side x = 0: a plane of 600 mm2 at (0, 10, 15).
    auto signedAs = [](const char *kind, double area, double x) {
        return [=](QJsonObject &o) {
            QJsonObject g = o["groups"].toObject();
            g["Back"] = QJsonObject{
                {"faces", QJsonArray{1}},
                {"signatures", QJsonObject{{"1", QJsonObject{{"kind", kind}, {"area", area},
                                                              {"centre", QJsonArray{x, 10, 15}}}}}}};
            o["groups"] = g;
        };
    };
    QString error;
    CHECK(!deckWith(signedAs("plane", 600, 0), &error).isEmpty() && error.isEmpty());
    // Rounded as a STEP written again rounds: still the face.
    CHECK(!deckWith(signedAs("plane", 600 * (1 + 1e-9), 1e-9), &error).isEmpty() && error.isEmpty());
    // Not the face it was: said, with what it was and what it is now.
    CHECK(deckWith(signedAs("cylinder", 600, 0), &error).isEmpty());
    CHECK(error == "group \"Back\": face 1 is not the face the group was made on: it was a cylinder of 600 mm2 at "
                   "(0, 10, 15), and is now a plane of 600 mm2 at (0, 10, 15); pick the group's faces again, or keep "
                   "them as they are now");
    CHECK(deckWith(signedAs("plane", 606, 0), &error).isEmpty());
    CHECK(error.startsWith("group \"Back\": face 1 is not the face the group was made on: it was a plane of 606 mm2"));
    CHECK(deckWith(signedAs("plane", 600, 0.01), &error).isEmpty());
    CHECK(error.contains("it was a plane of 600 mm2 at (0.01, 10, 15)"));
}

CASE(a_face_that_is_the_same_face_numbered_anew_is_found_where_it_is)
{
    // The box's groups, signed on the box, on the box with a hole
    // (boxhole.step): x = 10 (face 2) and y = 0 (face 3) are the same
    // faces there, numbered 6 and 2; x = 0 stays face 1; z = 0 (face 5) is
    // pierced, not the face it was, and no face of the new geometry is.
    const ResultsSeries box = mesh("box.step"), holed = mesh("boxhole.step");
    auto signedOn = [&](const QString &name, std::vector<int> faces) {
        gf::core::Group g{name, faces, {}, {}};
        for (int f : faces)
            g.signatures[f] = *gf::mesh::faceSignature(box, f);
        return g;
    };
    using gf::mesh::followFaces;
    const auto back = followFaces(signedOn("Back", {1}), holed);
    CHECK(back.moved.empty() && back.lost.empty());
    const auto pulled = followFaces(signedOn("Pulled", {2, 3}), holed);
    CHECK(pulled.moved == (std::map<int, int>{{2, 6}, {3, 2}}) && pulled.lost.empty());
    const auto bottom = followFaces(signedOn("Bottom", {5, 2}), holed);
    CHECK(bottom.moved == (std::map<int, int>{{2, 6}}) && bottom.lost == std::vector<int>({5}));
    // A face whose signature two faces of the new geometry match is not
    // followed: said, never guessed. (The box's z = 0 and z = 30 are the
    // same plane of 200 mm2 but for their centres; here, one signed with
    // its centre between them matches neither.)
    gf::core::Group between{"Between", {5}, {}, {}};
    between.signatures[5] = *gf::mesh::faceSignature(box, 5);
    between.signatures[5].centre[2] = 15;
    const auto nowhere = followFaces(between, box);
    CHECK(nowhere.moved.empty() && nowhere.lost == std::vector<int>({5}));
    // Two faces of the geometry that are the same face but for their
    // solids: the two boxes meshed apart, faces 2 and 7 at x = 10. Face 3
    // signed as face 2 was matches both: not followed.
    gf::mesh::Recipe apart{5, 2};
    apart.apart = true;
    QString error;
    const ResultsSeries blocks = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/twoboxes.step", apart, &error);
    gf::core::Group twice{"Twice", {3}, {}, {}};
    twice.signatures[3] = *gf::mesh::faceSignature(blocks, 2);
    CHECK(gf::core::sameFace(twice.signatures[3], *gf::mesh::faceSignature(blocks, 7)));
    const auto ambiguous = followFaces(twice, blocks);
    CHECK(ambiguous.moved.empty() && ambiguous.lost == std::vector<int>({3}));
    // A group without signatures has nothing to follow.
    const auto bare = followFaces(gf::core::Group{"Bare", {2}, {}, {}}, holed);
    CHECK(bare.moved.empty() && bare.lost.empty());
}

CASE(the_specs_example_gives_the_hand_written_deck)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &) {}, &error);
    CHECK(error.isEmpty());
    const QStringList expected = {
        "*INCLUDE, INPUT=mesh.inp",
        "*MATERIAL, NAME=Steel",
        "*ELASTIC",
        "210000, 0.3",
        "*SOLID SECTION, ELSET=Steel_part, MATERIAL=Steel",
        "*BOUNDARY",
        "Back, 1, 1, 0",
        "Side, 2, 2, 0",
        "Bottom, 3, 3, 0",
        "*STEP",
        "*STATIC",
        "*BOUNDARY",
        "Pulled, 1, 1, 0.01",
        "*NODE FILE",
        "U, RF",
        "*EL FILE",
        "S, E",
        "*END STEP",
    };
    CHECK(body(deck) == expected);
    if (body(deck) != expected)
        std::printf("%s\n", qPrintable(deck));
    const QStringList l = deck.split('\n');
    CHECK(l.value(0).startsWith("** written by GridForge "));
    CHECK(l.contains("** units: mm-N-s (lengths mm, forces N, stresses MPa)"));
    CHECK(l.contains("** material Steel: YoungsModulus 210000 (entered in the study), PoissonRatio 0.3 "
                     "(entered in the study)"));
    CHECK(l.contains("** step Pull"));
}

CASE(fixed_and_given_movements_are_written_by_direction)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        o["supports"] = QJsonDocument::fromJson(R"([{"group": "Back", "fixed": true},
            {"group": "Side", "displacement": {"y": 0, "z": -0.5}}])").array();
    }, &error);
    CHECK(error.isEmpty());
    const QStringList b = body(deck);
    CHECK(b.contains("Back, 1, 3, 0"));
    CHECK(b.contains("Side, 2, 2, 0") && b.contains("Side, 3, 3, -0.5"));
}

CASE(symmetry_on_a_face_not_normal_to_an_axis_is_refused)
{
    // The dogbone's face 2 is one of its R30 transitions, curved.
    QString error;
    deckWith([](QJsonObject &o) {
        QJsonObject g = o["groups"].toObject();
        g["Back"] = QJsonObject{{"faces", QJsonArray{2}}};
        o["groups"] = g;
    }, &error, "dogbone.step");
    CHECK(error == "supports[0]: group \"Back\" is not a plane normal to x, y or z; symmetry needs one "
                   "in version 1");
}

CASE(a_solid_with_no_material_is_refused)
{
    QString error;
    deckWith([](QJsonObject &) {}, &error, "twoboxes.step");
    CHECK(error == "solid 2 has no material");
}

CASE(a_material_without_an_elastic_value_is_refused)
{
    QString error;
    deckWith([](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"values": {"YoungsModulus": 210000}}})").object();
    }, &error);
    CHECK(error == "material Steel: no PoissonRatio given in the study, and it has no card");
    deckWith([](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"card": "materials/tensense-ro.FCMat"}})").object();
    }, &error);
    CHECK(error == "material Steel: no PoissonRatio, neither in the study nor in its card");
}

CASE(a_material_from_its_card_says_where_each_value_came_from)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"card": "materials/Steel-Generic.FCMat",
            "values": {"YoungsModulus": 210000}}})").object();
    }, &error);
    CHECK(error.isEmpty());
    const QStringList b = body(deck), l = deck.split('\n');
    const int at = b.indexOf("*ELASTIC");
    CHECK(at > 0 && b.value(at + 1) == "210000, 0.3" && b.value(at + 2) == "*DENSITY"
          && b.value(at + 3) == "7.9e-09");
    CHECK(l.contains("** material Steel: YoungsModulus 210000 (entered in the study), PoissonRatio 0.3 "
                     "(0.3 in Steel-Generic.FCMat), Density 7.9e-09 (7900 kg/m^3 in Steel-Generic.FCMat)"));
}

CASE(an_output_not_known_is_refused)
{
    QString error;
    deckWith([](QJsonObject &o) {
        QJsonArray steps = o["steps"].toArray();
        QJsonObject st = steps[0].toObject();
        st["output"] = QJsonArray{"displacement", "vorticity"};
        steps[0] = st;
        o["steps"] = steps;
    }, &error);
    CHECK(error == "step Pull: output \"vorticity\" is not one of displacement, reaction, stress, strain, "
                   "plastic strain, velocity, stress error, stress in material axes, contact, temperature, heat flux, heat flow");
}

// "stress error": ccx's estimate of the stress error at each node
// (*EL FILE ERR; its results hold ERROR, "STR(%)"), which a later mesh
// step can be sized by (mesh/ResultsSizes). ccx 2.23 writes it beside the
// stresses (checked 2026-12-10 on the box-setup deck).
// Review 2026-12-23: ccx reads a set name of digits as a node's number.
CASE(a_group_named_by_a_number_is_not_taken_for_a_node)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        QJsonObject groups = o["groups"].toObject();
        groups["7"] = groups.take("Pulled");
        groups["-12"] = groups.take("Back");
        o["groups"] = groups;
        QJsonArray supports = o["supports"].toArray();
        supports[0] = QJsonObject{{"group", "-12"}, {"symmetry", true}};
        o["supports"] = supports;
        QJsonArray steps = o["steps"].toArray();
        QJsonObject st = steps[0].toObject();
        st["loads"] = QJsonArray{QJsonObject{{"group", "7"}, {"displacement", QJsonObject{{"x", 0.01}}}}};
        steps[0] = st;
        o["steps"] = steps;
    }, &error);
    CHECK(error.isEmpty());
    CHECK(deck.contains("\nSET_7, 1, 1, 0.01\n"));
    CHECK(deck.contains("\nSET_-12, 1, 1\n") || deck.contains("\nSET_-12, 1, 1, 0\n"));
    CHECK(!deck.contains("\n7, ") && !deck.contains("\n-12, "));
}

// Review 2026-12-23: *CLOAD on a node in a later step replaces what an
// earlier step put there, so two groups sharing an edge lost force. What
// ccx holds at the end is worked out here by its rule (forcadd.f, 2.23):
// added in one step, replaced over steps.
CASE(a_later_steps_force_leaves_the_earlier_ones_whole)
{
    auto held = [&](const QJsonArray &steps, int axis) {
        QString error;
        const QString deck = deckWith([&](QJsonObject &o) { o["steps"] = steps; }, &error);
        CHECK(error.isEmpty());
        std::map<int, double> total, inStep;
        bool cload = false;
        for (const QString &line : deck.split('\n')) {
            if (line.startsWith("**"))
                continue;
            if (line.startsWith("*")) {
                cload = line.startsWith("*CLOAD");
                if (line.startsWith("*STEP"))
                    inStep.clear();
                continue;
            }
            const QStringList f = line.split(',');
            if (!cload || f.size() != 3 || f[1].toInt() != axis)
                continue;
            inStep[f[0].toInt()] += f[2].toDouble();
            total[f[0].toInt()] = inStep[f[0].toInt()];
        }
        double sum = 0;
        for (const auto &[n, v] : total)
            sum += v;
        return sum;
    };
    auto step = [](const char *name, const char *group, double x) {
        return QJsonObject{{"name", name}, {"kind", "static"},
                           {"loads", QJsonArray{QJsonObject{{"group", group}, {"force", QJsonObject{{"x", x}}}}}}};
    };
    const QJsonObject one = step("One", "Pulled", 1000), two = step("Two", "Side", 500);
    CHECK(std::abs(held({one, two}, 1) - 1500) < 1e-9);
    // The same group again: its new force in place of the old.
    CHECK(std::abs(held({one, two, step("Three", "Pulled", 200)}, 1) - 700) < 1e-9);
    // Taken off by 0.
    CHECK(std::abs(held({one, two, step("Three", "Pulled", 0)}, 1) - 500) < 1e-9);
    // Replacing: what came before is gone.
    QJsonObject alone = step("Three", "Side", 300);
    alone["replace"] = true;
    CHECK(std::abs(held({one, two, alone, step("Four", "Pulled", 50)}, 1) - 350) < 1e-9);
}

CASE(a_step_can_ask_for_the_stress_error)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        QJsonArray steps = o["steps"].toArray();
        QJsonObject st = steps[0].toObject();
        st["output"] = QJsonArray{"displacement", "stress", "stress error"};
        steps[0] = st;
        o["steps"] = steps;
    }, &error);
    CHECK(error.isEmpty());
    CHECK(deck.contains("*NODE FILE\nU\n*EL FILE\nS, ERR\n"));
}

// The box is of bricks or tetrahedra: no film, so there are no layers to tell of.
CASE(stress_by_layer_is_for_a_film_alone)
{
    QString error;
    deckWith([](QJsonObject &o) {
        QJsonArray steps = o["steps"].toArray();
        QJsonObject st = steps[0].toObject();
        st["output"] = QJsonArray{"displacement", "stress by layer"};
        steps[0] = st;
        o["steps"] = steps;
    }, &error);
    CHECK(error.contains("stress by layer") && error.contains("this mesh is not"));
}

CASE(a_plastic_material_is_included_and_turns_on_large_displacements)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"plastic": "inputs/S355-plastic.inp",
            "values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}})").object();
    }, &error);
    CHECK(error.isEmpty());
    const QStringList b = body(deck), l = deck.split('\n');
    CHECK(b.contains("*INCLUDE, INPUT=inputs/S355-plastic.inp"));
    CHECK(b.contains("*STEP, NLGEOM"));
    CHECK(l.contains("** step Pull: large displacements (NLGEOM), turned on by itself: Steel is plastic"));
}

CASE(a_buckling_step_is_written_as_ccxs_buckle_with_its_modes)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        o["steps"] = QJsonDocument::fromJson(R"([{"name": "Buckle", "kind": "buckle", "modes": 3,
            "loads": [{"group": "Pulled", "force": {"x": -1}}], "output": ["displacement"]}])").array();
    }, &error);
    CHECK(error.isEmpty());
    const QStringList b = body(deck), l = deck.split('\n');
    const int at = b.indexOf("*STEP");
    CHECK(at > 0 && b.value(at + 1) == "*BUCKLE" && b.value(at + 2) == "3" && b.value(at + 3) == "*CLOAD");
    CHECK(!deck.contains("NLGEOM") && !deck.contains("*STATIC"));
    CHECK(l.contains("** step Buckle: buckling, 3 modes: the factors its own loads are multiplied by to buckle; "
                     "the supports hold, earlier loads are no part of it"));
    // A plastic material or a hyperfoam: ccx's buckling is linear, and
    // what it makes of them is not checked yet.
    deckWith([](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"plastic": "inputs/S355-plastic.inp",
            "values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}})").object();
        o["steps"] = QJsonDocument::fromJson(R"([{"name": "Buckle", "kind": "buckle",
            "loads": [{"group": "Pulled", "force": {"x": -1}}]}])").array();
    }, &error);
    CHECK(error == "step Buckle: buckling with Steel, which is plastic, is not checked yet; ccx's buckling is linear");
    // Preloaded: ccx's PERTURBATION, the earlier steps' loads its preload.
    const QString pre = deckWith([](QJsonObject &o) {
        o["steps"] = QJsonDocument::fromJson(R"([{"name": "Press", "kind": "static",
            "loads": [{"group": "Pulled", "force": {"x": -5000}}]},
            {"name": "Buckle", "kind": "buckle", "preload": true,
            "loads": [{"group": "Pulled", "force": {"x": -1}}]}])").array();
    }, &error);
    CHECK(error.isEmpty() && body(pre).contains("*STEP, PERTURBATION") && body(pre).contains("*BUCKLE"));
    CHECK(pre.split('\n').contains("** step Buckle: buckling, 1 mode: the factors its own loads are multiplied by to "
                                   "buckle, on top of the loads before it as a preload; the supports hold"));
    deckWith([](QJsonObject &o) {
        o["steps"] = QJsonDocument::fromJson(R"([{"name": "Buckle", "kind": "buckle"}])").array();
    }, &error);
    CHECK(error == "step Buckle: a buckling step needs a load, the one it finds the factors of");
}

CASE(a_frequency_step_is_written_as_ccxs_frequency_with_its_modes)
{
    auto steel = [](QJsonObject &o, const char *values) {
        o["materials"] = QJsonDocument::fromJson(QByteArray(R"({"Steel": )") + values + "}").object();
        o["steps"] = QJsonDocument::fromJson(R"([{"name": "Ring", "kind": "frequency", "modes": 6,
            "output": ["displacement"]}])").array();
    };
    QString error;
    const QString deck = deckWith([&](QJsonObject &o) {
        steel(o, R"({"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3, "Density": 7.85e-9}})");
    }, &error);
    CHECK(error.isEmpty());
    const QStringList b = body(deck), l = deck.split('\n');
    const int at = b.indexOf("*STEP");
    CHECK(at > 0 && b.value(at + 1) == "*FREQUENCY" && b.value(at + 2) == "6" && b.value(at + 3) == "*NODE FILE");
    CHECK(b.contains("*DENSITY") && !deck.contains("*STATIC") && !deck.contains("NLGEOM"));
    CHECK(l.contains("** step Ring: natural frequencies, the 6 lowest modes; the supports hold, loads are no part of it"));
    // The mass is half of a frequency: ccx stops without a density
    // ("no density was assigned"), so it is said before it runs.
    deckWith([&](QJsonObject &o) {
        steel(o, R"({"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}})");
    }, &error);
    CHECK(error == "step Ring: natural frequencies need the mass, but material Steel has no Density");
    deckWith([&](QJsonObject &o) {
        steel(o, R"({"plastic": "inputs/S355-plastic.inp",
                     "values": {"YoungsModulus": 210000, "PoissonRatio": 0.3, "Density": 7.85e-9}})");
    }, &error);
    CHECK(error == "step Ring: natural frequencies with Steel, which is plastic, are not checked yet; ccx's are linear");
    deckWith([&](QJsonObject &o) {
        steel(o, R"({"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3, "Density": 7.85e-9}})");
        o["contact"] = QJsonDocument::fromJson(R"([{"between": ["Back", "Pulled"], "stiffness": 1e6}])").array();
    }, &error);
    CHECK(error.startsWith("step Ring: natural frequencies with contact need its preload"));
}

// Heat, steady (study spec 4.11), as ccx 2.23 reads it: tried by hand on
// the 10 x 10 x 200 mm column, 2026-12-23.
CASE(a_heat_and_a_thermal_stress_step_are_written_for_ccx)
{
    auto with = [](const char *values, const char *step) {
        return [=](QJsonObject &o) {
            o["materials"] = QJsonDocument::fromJson(QByteArray(R"({"Steel": {"values": )") + values + "}}").object();
            o["steps"] = QJsonDocument::fromJson(QByteArray("[") + step + "]").array();
        };
    };
    const char *all = R"({"YoungsModulus": 210000, "PoissonRatio": 0.3, "ThermalConductivity": 50,
                          "ThermalExpansionCoefficient": 1.2e-5})";
    QString error;
    // Temperatures alone: no stiffness needed or written, no supports.
    QStringList b = body(deckWith(with(R"({"ThermalConductivity": 50})", R"({"name": "H", "kind": "heat", "loads": [
        {"group": "Back", "temperature": 393.15}, {"group": "Pulled", "film": {"coefficient": 1, "temperature": 293.15}},
        {"group": "Side", "heat flux": 5}, {"heat source": 0.1}], "output": ["temperature", "heat flux", "heat flow"]})"), &error));
    CHECK(error.isEmpty());
    CHECK(b.value(b.indexOf("*CONDUCTIVITY") + 1) == "50" && !b.contains("*ELASTIC"));
    CHECK(b.value(b.indexOf("*INITIAL CONDITIONS, TYPE=TEMPERATURE") + 1) == "NALL, 293.15");
    int at = b.indexOf("*STEP");
    CHECK(b.value(at + 1) == "*HEAT TRANSFER, STEADY STATE" && b.value(at + 2) == "*BOUNDARY"
          && b.value(at + 3) == "Back, 11, 11, 393.15");
    CHECK(b.indexOf("*BOUNDARY") > at);  // the supports left out
    CHECK(QRegularExpression("^[0-9]+, F[1-4], 293.15, 1$").match(b.value(b.indexOf("*FILM") + 1)).hasMatch());
    CHECK(QRegularExpression("^[0-9]+, S[1-4], 5$").match(b.value(b.indexOf("*DFLUX") + 1)).hasMatch()
          && b.contains("EALL, BF, 0.1"));
    CHECK(b.value(b.indexOf("*NODE FILE") + 1) == "NT, RFL" && b.value(b.indexOf("*EL FILE") + 1) == "HFL");
    // A power is spread over its solids' volume (the box's, 6000 mm3).
    b = body(deckWith(with(R"({"ThermalConductivity": 50})", R"({"name": "H", "kind": "heat", "loads": [
        {"group": "Back", "temperature": 393.15}, {"group": "Steel part", "heat source": {"power": 3000}}]})"), &error));
    const QStringList made = b.value(b.indexOf("*DFLUX") + 1).split(", ");
    CHECK(error.isEmpty() && made.size() == 3 && made[1] == "BF" && std::abs(made[2].toDouble() - 0.5) < 1e-9);
    // With the stress: expansion from the start temperature, supports held.
    b = body(deckWith(with(all, R"({"name": "T", "kind": "thermal stress", "start temperature": 300, "loads": [
        {"group": "Back", "temperature": 393.15}, {"group": "Pulled", "force": {"x": 10}}],
        "output": ["displacement", "stress", "temperature"]})"), &error));
    CHECK(error.isEmpty());
    at = b.indexOf("*STEP");
    CHECK(b.value(at + 1) == "*UNCOUPLED TEMPERATURE-DISPLACEMENT, STEADY STATE" && b.indexOf("*BOUNDARY") < at);
    CHECK(b.value(b.indexOf("*EXPANSION, ZERO=300") + 1) == "1.2e-05" && b.contains("*ELASTIC") && b.contains("*CLOAD"));
    // Over time: what warms is weighed, the first step a tenth of the longest,
    // the times kept met exactly.
    const char *warms = R"({"ThermalConductivity": 50, "Density": 7.85e-9, "SpecificHeat": 4.6e8})";
    const char *rising = R"({"name": "H", "kind": "heat", "over time": {"duration": 100, "time step": 2, "keep every": 50},
        "loads": [{"group": "Back", "heat flux": 5}], "output": ["temperature", "heat flux"]})";
    b = body(deckWith(with(warms, rising), &error));
    CHECK(error.isEmpty());  // no face held at a temperature: over time none is needed
    CHECK(b.value(b.indexOf("*DENSITY") + 1) == "7.85e-09" && b.value(b.indexOf("*SPECIFIC HEAT") + 1) == "4.6e+08");
    at = b.indexOf("*TIME POINTS, NAME=KEPT");
    CHECK(at > 0 && b.value(at + 1) == "50" && b.value(at + 2) == "100" && b.value(at + 3).startsWith("*"));
    at = b.indexOf("*STEP, INC=1000000");
    CHECK(at > 0 && b.value(at + 1) == "*HEAT TRANSFER" && b.value(at + 2) == "0.2, 100, 0.001, 2");
    CHECK(b.contains("*NODE FILE, TIME POINTS=KEPT") && b.contains("*EL FILE, TIME POINTS=KEPT"));
    // What changes by a table: an amplitude of the values themselves on a load
    // of 1, on a card of its own; the others on theirs.
    b = body(deckWith(with(warms, R"({"name": "H", "kind": "heat", "over time": {"duration": 100, "time step": 2, "keep every": 50}, "loads": [
        {"group": "Side", "heat flux": 5},
        {"group": "Back", "temperature": [[0, 300], [30, 400], [60, 300]], "repeats": true},
        {"group": "Pulled", "film": {"coefficient": [[0, 1], [50, 0]], "temperature": [[0, 300], [9, 310]]}},
        {"group": "Steel part", "heat source": {"power": [[0, 0], [100, 3000]]}}]})"), &error));
    CHECK(error.isEmpty());
    at = b.indexOf("*AMPLITUDE, NAME=T2");
    CHECK(at > 0 && b.mid(at + 1, 6) == QStringList({"0, 300", "30, 400", "60, 300", "90, 400", "120, 300", "*AMPLITUDE, NAME=T3"}));
    CHECK(b.value(b.indexOf("*BOUNDARY, AMPLITUDE=T2") + 1) == "Back, 11, 11, 1");
    CHECK(QRegularExpression("^[0-9]+, F[1-4], 1, 1$").match(b.value(b.indexOf("*FILM, AMPLITUDE=T3, FILM AMPLITUDE=H3") + 1)).hasMatch());
    const QStringList power = b.value(b.indexOf("*DFLUX, AMPLITUDE=H4") + 1).split(", ");
    CHECK(power.size() == 3 && power[1] == "BF" && std::abs(power[2].toDouble() * 6000 - 1) < 1e-9);
    CHECK(QRegularExpression("^[0-9]+, S[1-4], 5$").match(b.value(b.indexOf("*DFLUX") + 1)).hasMatch());
    // Values by temperature: a line to each, the temperature last; expansion's
    // counted from 20 degrees C whatever the part starts at.
    const char *tables = R"({"YoungsModulus": [[293.15, 210000], [693.15, 150000]], "PoissonRatio": 0.3,
        "ThermalConductivity": [[300, 60], [1000, 25]], "ThermalExpansionCoefficient": [[293.15, 1.2e-5], [693.15, 1.6e-5]],
        "Density": 7.85e-9, "SpecificHeat": [[293.15, 4.6e8], [393.15, 6.6e8]]})";
    const QString byTable = deckWith(with(tables, R"({"name": "T", "kind": "thermal stress", "start temperature": 273.15,
        "over time": {"duration": 100, "time step": 2}, "loads": [{"group": "Back", "temperature": 393.15}]})"), &error);
    CHECK(error.isEmpty() && byTable.contains("*ELASTIC\n210000, 0.3, 293.15\n150000, 0.3, 693.15\n*CONDUCTIVITY\n60, 300\n25, 1000\n"));
    CHECK(byTable.contains("*EXPANSION, ZERO=293.15\n1.2e-05, 293.15\n1.6e-05, 693.15\n"));
    CHECK(byTable.contains("*SPECIFIC HEAT\n4.6e+08, 293.15\n6.6e+08, 393.15\n"));
    CHECK(byTable.contains("ThermalConductivity 60 at 300 K to 25 at 1000 K, by a table (entered in the study)"));
    // A step without temperatures takes the one at 20 degrees C, and says so.
    const QString cold = deckWith([&](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(QByteArray(R"({"Steel": {"values": )") + tables + "}}").object();
    }, &error);
    CHECK(error.isEmpty() && cold.contains("*ELASTIC\n210000, 0.3\n") && cold.contains("YoungsModulus 210000, its table's at 293.15 K"));
    // Radiation: its constant, its faces, what is around it by a table; and only
    // a heat step's steady state is searched for from where it would balance.
    const QString hotMaterial = R"({"YoungsModulus": 210000, "PoissonRatio": 0.3, "ThermalConductivity": 50,
        "ThermalExpansionCoefficient": 1.2e-5, "Density": 7.85e-9, "SpecificHeat": 4.6e8})";
    const QString radiating = R"("loads": [{"group": "Pulled", "radiation": {"emissivity": 0.8, "temperature": 300}},
        {"heat source": 1}]})";
    b = body(deckWith(with(hotMaterial.toUtf8(), (R"({"name": "R", "kind": "heat", )" + radiating).toUtf8()), &error));
    CHECK(error.isEmpty() && b.contains("*PHYSICAL CONSTANTS, ABSOLUTE ZERO=0, STEFAN BOLTZMANN=5.670374419e-11"));
    CHECK(b.value(b.indexOf("*RADIATE") + 1).endsWith(", 300, 0.8"));
    CHECK(b.filter(QRegularExpression("^NALL, ")).value(0).mid(6).toDouble() > 400);
    b = body(deckWith(with(hotMaterial.toUtf8(), (R"({"name": "R", "kind": "thermal stress", )" + radiating).toUtf8()), &error));
    CHECK(error.isEmpty() && b.contains("NALL, 293.15"));
    b = body(deckWith(with(hotMaterial.toUtf8(), R"({"name": "R", "kind": "heat", "over time": {"duration": 100, "time step": 2},
        "loads": [{"group": "Pulled", "radiation": {"emissivity": 0.8, "temperature": [[0, 300], [50, 400]]}}]})"), &error));
    CHECK(error.isEmpty() && b.contains("NALL, 293.15") && b.value(b.indexOf("*RADIATE, AMPLITUDE=T1") + 1).endsWith(", 1, 0.8"));
    // In a cavity: ccx's own number for it, what the faces see read from a file.
    b = body(deckWith(with(hotMaterial.toUtf8(), R"({"name": "R", "kind": "heat", "loads": [
        {"group": "Back", "temperature": 300}, {"group": "Pulled", "radiation": {"emissivity": 0.8, "cavity": "Oven"}},
        {"group": "Side", "radiation": {"emissivity": 0.5, "temperature": 310}}]})"), &error));
    CHECK(error.isEmpty() && b.contains("*VIEWFACTOR, READ") && b.indexOf("*VIEWFACTOR, READ") < b.indexOf("*RADIATE, CAVITY=1"));
    CHECK(b.value(b.indexOf("*RADIATE, CAVITY=1") + 1).contains(QRegularExpression("^\\d+, R\\dCR, 293.15, 0.8$")));
    CHECK(b.value(b.indexOf("*RADIATE") + 1).contains(QRegularExpression("^\\d+, R\\d, 310, 0.5$")));
    // From a steady state: that first, keeping nothing; then supports and forces
    // stand, and heat's loads are given anew.
    b = body(deckWith(with(R"({"YoungsModulus": 210000, "PoissonRatio": 0.3, "ThermalConductivity": 50,
        "ThermalExpansionCoefficient": 1.2e-5, "Density": 7.85e-9, "SpecificHeat": 4.6e8})", R"({"name": "T", "kind": "thermal stress",
        "over time": {"duration": 100, "time step": 2, "keep every": 50, "starts from": "steady heat"}, "loads": [
        {"group": "Pulled", "force": {"x": 10}}, {"group": "Back", "temperature": 393.15},
        {"group": "Side", "heat flux": [[0, 5], [9, 0]]}], "output": ["stress"]})"), &error));
    CHECK(error.isEmpty() && b.filter(QRegularExpression("^\\*STEP")).size() == 2);
    at = b.indexOf("*UNCOUPLED TEMPERATURE-DISPLACEMENT, STEADY STATE");
    const int then = b.indexOf("*UNCOUPLED TEMPERATURE-DISPLACEMENT");
    CHECK(at > 0 && then > at && b.value(at + 1) == "100, 100" && b.value(then + 1) == "0.2, 100, 0.001, 2");
    CHECK(b.mid(at, then - at).contains("ELSE") && !b.mid(then).contains("ELSE"));
    CHECK(b.mid(at, then - at).contains("*CLOAD") && !b.mid(then).contains("*CLOAD"));
    CHECK(b.mid(at, then - at).contains("*DFLUX") && b.mid(then).contains("*DFLUX, OP=NEW, AMPLITUDE=H3"));
    CHECK(!b.mid(at, then - at).contains("*EL FILE") && b.mid(then).contains("*EL FILE, TIME POINTS=KEPT"));
    deckWith(with(R"({"ThermalConductivity": 50, "Density": 7.85e-9})", rising), &error);
    CHECK(error == "material Steel: no SpecificHeat given in the study, and it has no card");
    // What ccx would stop on, or climb to 6e11 degrees with, said first.
    const char *held = R"({"name": "H", "kind": "heat", "loads": [{"group": "Back", "temperature": 393.15}]})";
    deckWith(with(R"({"YoungsModulus": 210000, "PoissonRatio": 0.3})", held), &error);
    CHECK(error == "material Steel: no ThermalConductivity given in the study, and it has no card");
    deckWith(with(R"({"YoungsModulus": 210000, "PoissonRatio": 0.3, "ThermalConductivity": 50})",
                  R"({"name": "T", "kind": "thermal stress", "loads": [{"group": "Back", "temperature": 393.15}]})"), &error);
    CHECK(error == "material Steel: no ThermalExpansionCoefficient given in the study, and it has no card");
    deckWith(with(all, R"({"name": "H", "kind": "heat", "loads": [{"group": "Back", "heat flux": 5}]})"), &error);
    CHECK(error == "step H: nothing sets the temperature; it needs a face held at one, a film or radiation");
    deckWith(with(all, R"({"name": "H", "kind": "heat", "loads": [{"group": "Back", "temperature": 393.15}],
                          "output": ["stress"]})"), &error);
    CHECK(error == "step H: output \"stress\"; a heat step gives temperature, heat flux and heat flow");
}

// A flow is not CalculiX's to solve (study spec 4.10): refused by name,
// not written as a structural deck without loads (added 2026-12-13).
CASE(a_flow_is_refused_not_written_as_a_structural_deck)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        o.remove("supports");
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"values": {"Density": 9.98e-10,
            "KinematicViscosity": 1.005}}})").object();
        o["steps"] = QJsonDocument::fromJson(R"([{"name": "Flow", "kind": "flow",
            "inlets": [{"group": "Back", "speed": 1}], "outlets": [{"group": "Pulled"}]}])").array();
    }, &error);
    CHECK(deck.isEmpty());
    CHECK(error == "step Flow: a flow, which CalculiX's structural solver does not solve; OpenFOAM's toolkit does");
}

CASE(a_foam_of_one_term_is_written_as_two_the_second_zero)
{
    // ccx 2.23 gives *HYPERFOAM, N=1 no stiffness (rubber.f computes the
    // foam's stress only for kode < -15, and N=1 is -15): it stops with
    // exit 255 and no message. N=2 with a second term of mu 0 is the same
    // foam, and solves to the hand answer (fixture box-foam).
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"hyperfoam": [{"mu": 0.164, "alpha": 8.88, "nu": 0.1}]}})").object();
    }, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    const QStringList b = body(deck), l = deck.split('\n');
    const int at = b.indexOf("*HYPERFOAM, N=2");
    CHECK(at > 0 && b.value(at - 1) == "*MATERIAL, NAME=Steel" && b.value(at + 1) == "0.164, 8.88, 0, 1, 0.1, 0"
          && b.value(at + 2).startsWith("*SOLID SECTION"));
    CHECK(!b.contains("*ELASTIC"));
    CHECK(l.contains("** material Steel: a hyperfoam of 1 term, written as N=2 with a second term of mu 0: "
                     "ccx 2.23 gives N=1 no stiffness"));
    // ccx turns large displacements on for a foam itself; the deck says so.
    CHECK(b.contains("*STEP, NLGEOM"));
    CHECK(l.contains("** step Pull: large displacements (NLGEOM), turned on by itself: Steel is a hyperfoam"));
}

CASE(a_foam_of_three_terms_is_written_on_ccxs_two_lines)
{
    // mu1, alpha1, mu2, alpha2, mu3, alpha3, nu1, nu2, then nu3: as
    // hyperfoams.f reads them, and as ccx 2.23 solved a block to its hand
    // answer with three different nu (2026-11-27, test notes in box-foam).
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"hyperfoam": [
            {"mu": 0.164, "alpha": 8.88, "nu": 0.1}, {"mu": 0.02, "alpha": -2.5, "nu": 0.25},
            {"mu": 0.05, "alpha": 4, "nu": 0}]}})").object();
    }, &error);
    CHECK(error.isEmpty());
    const QStringList b = body(deck);
    const int at = b.indexOf("*HYPERFOAM, N=3");
    CHECK(at > 0 && b.value(at + 1) == "0.164, 8.88, 0.02, -2.5, 0.05, 4, 0.1, 0.25" && b.value(at + 2) == "0");
}

CASE(a_foam_with_density_has_it_written)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"hyperfoam": [{"mu": 0.164, "alpha": 8.88, "nu": 0.1}],
            "values": {"Density": 3e-11}}})").object();
    }, &error);
    CHECK(error.isEmpty());
    const QStringList b = body(deck);
    const int at = b.indexOf("*DENSITY");
    CHECK(at > 0 && b.value(at + 1) == "3e-11");
}

CASE(a_foam_in_a_step_with_large_displacements_off_is_refused)
{
    // ccx turns them on for a hyperfoam whatever the step says
    // (hyperfoams.f), so a step saying off would not be what ran.
    QString error;
    deckWith([](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"hyperfoam": [{"mu": 0.164, "alpha": 8.88, "nu": 0.1}]}})").object();
        QJsonArray steps = o["steps"].toArray();
        QJsonObject st = steps[0].toObject();
        st["nonlinear geometry"] = false;
        steps[0] = st;
        o["steps"] = steps;
    }, &error);
    CHECK(error == "step Pull: large displacements turned off, but Steel is a hyperfoam, which ccx always "
                   "solves with them on");
}

CASE(a_step_may_keep_large_displacements_off)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        o["materials"] = QJsonDocument::fromJson(R"({"Steel": {"plastic": "inputs/S355-plastic.inp",
            "values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}})").object();
        QJsonArray steps = o["steps"].toArray();
        QJsonObject st = steps[0].toObject();
        st["nonlinear geometry"] = false;
        steps[0] = st;
        o["steps"] = steps;
    }, &error);
    CHECK(body(deck).contains("*STEP") && !body(deck).contains("*STEP, NLGEOM"));
}

CASE(raw_lines_are_written_into_their_step_and_marked)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        QJsonArray steps = o["steps"].toArray();
        QJsonObject st = steps[0].toObject();
        st["raw"] = QJsonArray{"*CONTROLS, PARAMETERS=TIME INCREMENTATION", "4, 8, 9, 200, 10, 4, 0, 10"};
        steps[0] = st;
        o["steps"] = steps;
    }, &error);
    const QStringList l = deck.split('\n');
    const int at = l.indexOf("** given by hand in the study:");
    CHECK(at > 0 && l.value(at + 1) == "*CONTROLS, PARAMETERS=TIME INCREMENTATION"
          && l.value(at + 2) == "4, 8, 9, 200, 10, 4, 0, 10" && l.value(at + 3) == "*END STEP");
}

// The example's displacement load replaced by `load` (JSON).
QString deckWithLoad(const char *load, QString *error, const char *density = nullptr)
{
    return deckWith([&](QJsonObject &o) {
        QJsonArray steps = o["steps"].toArray();
        QJsonObject st = steps[0].toObject();
        st["loads"] = QJsonArray{QJsonDocument::fromJson(QByteArray("[") + load + "]").array().at(0)};
        steps[0] = st;
        o["steps"] = steps;
        if (density) {
            QJsonObject materials = o["materials"].toObject(), steel = materials["Steel"].toObject();
            QJsonObject values = steel["values"].toObject();
            values["Density"] = QString(density).toDouble();
            steel["values"] = values;
            materials["Steel"] = steel;
            o["materials"] = materials;
        }
    }, error);
}

// The lines between `keyword` and the next keyword.
QStringList block(const QString &deck, const QString &keyword)
{
    const QStringList b = body(deck);
    QStringList out;
    for (int i = b.indexOf(keyword) + 1; i > 0 && i < b.size() && !b[i].startsWith("*"); ++i)
        out << b[i];
    return out;
}

CASE(a_force_is_spread_over_the_faces_nodes_and_sums_to_the_total)
{
    QString error;
    const QString deck = deckWithLoad(R"({"group": "Pulled", "force": {"x": 126000}})", &error);
    CHECK(error.isEmpty());
    const QStringList lines = block(deck, "*CLOAD");
    CHECK(!lines.isEmpty());
    // Every line on dof 1; their sum the total. Quadratic faces put it all
    // on the middle nodes (a third of each face's area to each), none on
    // the corners.
    ResultsSeries m = mesh("box.step");
    QString e;
    gf::mesh::addGroupSets(m, setup(json(example)), &e);
    const NamedSet *pulled = setOf(m, "Pulled", true);
    std::set<long long> corners;
    vtkUnstructuredGrid *g = m.points.front().grid;
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        for (int k = 0; k < 4; ++k)
            corners.insert(g->GetCell(c)->GetPointId(k) + 1);  // gf_mesh numbers nodes from 1 in order
    double sum = 0;
    bool onDof1 = true, onPulled = true, noCorner = true;
    for (const QString &line : lines) {
        const QStringList f = line.split(", ");
        onDof1 = onDof1 && f.value(1) == "1";
        const long long id = f.value(0).toLongLong();
        onPulled = onPulled && pulled
                   && std::find(pulled->members.begin(), pulled->members.end(), id - 1) != pulled->members.end();
        noCorner = noCorner && !corners.count(id);
        sum += f.value(2).toDouble();
    }
    CHECK(onDof1 && onPulled && noCorner);
    CHECK(std::abs(sum - 126000) < 1e-9 * 126000);
}

CASE(a_pressure_is_written_on_each_element_face_of_the_group)
{
    QString error;
    const QString deck = deckWithLoad(R"({"group": "Pulled", "pressure": -210})", &error);
    CHECK(error.isEmpty());
    const QStringList lines = block(deck, "*DLOAD");
    CHECK(!lines.isEmpty());
    bool shaped = true;
    for (const QString &line : lines) {
        const QStringList f = line.split(", ");
        shaped = shaped && f.size() == 3 && QRegularExpression("^P[1-4]$").match(f[1]).hasMatch()
                 && f[2] == "-210";
    }
    CHECK(shaped);
}

// A face group's sides are those the mesh says are on its faces, not
// every outside side whose corners lie in its nodes: a side of an end cap
// with its corners all on the rim of a curved face took the curved face's
// pressure too (review 2026-11-28). One tetrahedron, made by hand: all
// four corners on both faces' edges, sides {0,1,3} and {1,2,3} on face 1
// (ccx's S2 and S3), {0,2,1} and {0,3,2} on face 2 (S1 and S4).
namespace {
ResultsSeries oneTetrahedron(bool sayingSides)
{
    auto points = vtkSmartPointer<vtkPoints>::New();
    points->InsertNextPoint(0, 0, 0);
    points->InsertNextPoint(1, 0, 0);
    points->InsertNextPoint(0, 1, 0);
    points->InsertNextPoint(0, 0, 1);
    auto grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    grid->SetPoints(points);
    const vtkIdType corners[4] = {0, 1, 2, 3};
    grid->InsertNextCell(VTK_TETRA, 4, corners);
    if (sayingSides)
        gf::core::setSideFaces(grid, {{gf::core::sideKey({0, 1, 3}), 1},
                                      {gf::core::sideKey({1, 2, 3}), 1},
                                      {gf::core::sideKey({0, 2, 1}), 2},
                                      {gf::core::sideKey({0, 3, 2}), 2}});
    ResultsSeries m;
    m.points.push_back({0.0, grid, {}});
    m.sets = {{"Solid1", true, {0, 1, 2, 3}}, {"Solid1", false, {0}},
              {"Face1", true, {0, 1, 2, 3}},  {"Face2", true, {0, 1, 2, 3}}};
    return m;
}

QString tetrahedronDeck(bool sayingSides, QString *error)
{
    const Setup s = setup(json(R"({
      "units": "mm-N-s",
      "groups": {"Part": {"solids": [1]}, "Curved": {"faces": [1]}, "Cap": {"faces": [2]}},
      "materials": {"Steel": {"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}},
      "assign": {"Part": "Steel"},
      "supports": [{"group": "Cap", "fixed": true}],
      "steps": [{"name": "Press", "kind": "static", "output": ["displacement"],
                 "loads": [{"group": "Curved", "pressure": 1}]}]
    })"));
    ResultsSeries m = oneTetrahedron(sayingSides);
    if (!gf::mesh::addGroupSets(m, s, error))
        return {};
    return analysisInp(s, m, "mesh.inp", error);
}
} // namespace

// GridForge's mesher says the face of every outside side, from Netgen's
// surface elements, straight and curved, linear and quadratic.
CASE(every_outside_side_of_gridforges_mesh_says_its_face)
{
    for (const char *file : {"box.step", "dogbone.step", "column.step"})
        for (int order : {1, 2}) {
            QString error;
            const ResultsSeries m = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/" + file, {5, order}, &error);
            CHECK(error.isEmpty() && !m.points.empty());
            if (m.points.empty())
                continue;
            int sides = 0;
            const int unsaid = gf::test::sidesUnsaid(m, &sides);
            if (unsaid != 0 || sides == 0)
                std::printf("  %s, order %d: %d of %d sides unsaid\n", file, order, unsaid, sides);
            CHECK(unsaid == 0 && sides > 0);
        }
}

CASE(a_pressure_acts_on_the_sides_the_mesh_says_are_on_its_face)
{
    QString error;
    const QString deck = tetrahedronDeck(true, &error);
    CHECK(error.isEmpty());
    CHECK(block(deck, "*DLOAD") == QStringList({"1, P2, 1", "1, P3, 1"}));
    CHECK(!deck.contains("taken from their nodes"));
    // A mesh that does not say: every side with its corners in the nodes,
    // as before, and the deck says so.
    const QString old = tetrahedronDeck(false, &error);
    CHECK(error.isEmpty());
    CHECK(block(old, "*DLOAD").size() == 4);
    CHECK(old.contains("** faces of groups taken from their nodes: the mesh does not say which face each "
                       "side is on"));
}

// A load on Gmsh's box (fixtures/gmsh), its physical groups already the
// sets: the set-up's groups named as they are, so no sets are made.
QString gmshDeckWithLoad(const char *mesh, const char *load, QString *error)
{
    QJsonObject o = json(R"({
      "units": "mm-N-s",
      "groups": {"Solid": {"solids": [1]}, "Fixed": {"faces": [1]}, "Pulled": {"faces": [2]}},
      "materials": {"Steel": {"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}},
      "assign": {"Solid": "Steel"},
      "supports": [{"group": "Fixed", "fixed": true}],
      "steps": [{"name": "Pull", "kind": "static", "output": ["displacement"]}]
    })");
    QJsonArray steps = o["steps"].toArray();
    QJsonObject st = steps[0].toObject();
    st["loads"] = QJsonArray{QJsonDocument::fromJson(QByteArray("[") + load + "]").array().at(0)};
    steps[0] = st;
    o["steps"] = steps;
    const Setup s = setup(o);
    const ResultsSeries m = gf::gmsh::toSeries(
        gf::gmsh::readMsh(QString(GF_FIXTURES) + "/gmsh/" + mesh + "/box.msh"), "box.msh", error);
    return m.points.empty() ? QString() : analysisInp(s, m, "mesh.inp", error);
}

CASE(a_pressure_on_hexahedra_and_wedges_is_written_on_their_faces)
{
    // Pulled (x = 10) is 3 x 4 quadrilaterals of the hexahedra, and 3 x 4
    // of the wedges' sides (fixtures/gmsh/README.md): one line each, on a
    // face ccx numbers 1 to 6 (hexahedra) or 3 to 5 (a wedge's sides).
    for (const char *mesh : {"box-hex8", "box-hex20", "box-prism6", "box-prism15"}) {
        QString error;
        const QStringList lines = block(gmshDeckWithLoad(mesh, R"({"group": "Pulled", "pressure": -210})", &error),
                                        "*DLOAD");
        CHECK(error.isEmpty());
        if (!error.isEmpty())
            std::printf("  (%s: %s)\n", mesh, qPrintable(error));
        CHECK(lines.size() == 12);
        const bool wedge = QString(mesh).startsWith("box-prism");
        bool shaped = true;
        for (const QString &line : lines) {
            const QStringList f = line.split(", ");
            shaped = shaped && f.size() == 3 && f[2] == "-210"
                     && QRegularExpression(wedge ? "^P[3-5]$" : "^P[1-6]$").match(f[1]).hasMatch();
        }
        CHECK(shaped);
    }
}

CASE(a_force_on_quadrilaterals_takes_each_nodes_share_of_its_face)
{
    // Pulled is 20 x 30 mm in 3 x 4 faces of 50 mm2: each face carries 50
    // of 600 of the 126000 N, 10500 N. A 4-node face puts a quarter of it
    // on each corner (2625); an 8-node one -1/12 on each corner (-875) and
    // 1/3 on each middle (3500), the consistent loads of its shape
    // functions under an even load. A node takes a share from each face
    // it is on: one, two or four.
    struct Expect {
        const char *mesh;
        std::set<long long> shares;
    };
    for (const Expect &x : {Expect{"box-hex8", {2625, 5250, 10500}}, Expect{"box-prism6", {2625, 5250, 10500}},
                            Expect{"box-hex20", {-875, -1750, -3500, 3500, 7000}},
                            Expect{"box-prism15", {-875, -1750, -3500, 3500, 7000}}}) {
        QString error;
        const QStringList lines = block(
            gmshDeckWithLoad(x.mesh, R"({"group": "Pulled", "force": {"x": 126000}})", &error), "*CLOAD");
        CHECK(error.isEmpty() && !lines.isEmpty());
        double sum = 0;
        bool known = true;
        for (const QString &line : lines) {
            const double f = line.split(", ").value(2).toDouble();
            sum += f;
            known = known && line.split(", ").value(1) == "1"
                    && std::any_of(x.shares.begin(), x.shares.end(),
                                   [&](long long v) { return std::abs(f - v) < 1e-9 * 126000; });
            if (!known) {
                std::printf("  (%s: %s)\n", x.mesh, qPrintable(line));
                break;
            }
        }
        CHECK(known);
        CHECK(std::abs(sum - 126000) < 1e-9 * 126000);
        // 4 x 5 corners on the face; an 8-node face adds 3 x 5 + 4 x 4 middles.
        CHECK(lines.size() == (QString(x.mesh).endsWith("20") || QString(x.mesh).endsWith("15") ? 51 : 20));
    }
}

CASE(a_contact_surface_of_hexahedra_names_their_faces)
{
    // Contact between the box's two end faces (meaningless, but the
    // surfaces are what is checked): each a surface of 12 element faces.
    QString error;
    QJsonObject o = json(R"({
      "units": "mm-N-s",
      "groups": {"Solid": {"solids": [1]}, "Fixed": {"faces": [1]}, "Pulled": {"faces": [2]}},
      "materials": {"Steel": {"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3}}},
      "assign": {"Solid": "Steel"},
      "contact": [{"between": ["Fixed", "Pulled"], "stiffness": 1e6}],
      "supports": [{"group": "Fixed", "fixed": true}],
      "steps": [{"name": "Pull", "kind": "static", "loads": [{"group": "Pulled", "pressure": 1}]}]
    })");
    const ResultsSeries m = gf::gmsh::toSeries(
        gf::gmsh::readMsh(QString(GF_FIXTURES) + "/gmsh/box-hex20/box.msh"), "box.msh", &error);
    const QString deck = analysisInp(setup(o), m, "mesh.inp", &error);
    CHECK(error.isEmpty());
    const QStringList fixed = block(deck, "*SURFACE, NAME=Fixed, TYPE=ELEMENT"),
                      pulled = block(deck, "*SURFACE, NAME=Pulled, TYPE=ELEMENT");
    CHECK(fixed.size() == 12 && pulled.size() == 12);
    for (const QString &line : fixed + pulled)
        CHECK(QRegularExpression("^\\d+, S[1-6]$").match(line).hasMatch());
}

CASE(gravity_is_written_with_its_size_and_direction)
{
    QString error;
    const QString deck = deckWithLoad(R"({"gravity": {"z": -9810}})", &error, "7.9e-9");
    CHECK(error.isEmpty());
    CHECK(block(deck, "*DLOAD") == QStringList({"EALL, GRAV, 9810, 0, 0, -1"}));
    const QString onGroup = deckWithLoad(R"({"group": "Steel part", "gravity": {"x": 3, "y": 4}})", &error, "7.9e-9");
    CHECK(block(onGroup, "*DLOAD") == QStringList({"Steel_part, GRAV, 5, 0.6, 0.8, 0"}));
}

CASE(gravity_on_a_material_without_density_is_refused)
{
    QString error;
    deckWithLoad(R"({"gravity": {"z": -9810}})", &error);
    CHECK(error == "step Pull: gravity, but material Steel has no Density");
    deckWithLoad(R"({"gravity": {"z": 0}})", &error, "7.9e-9");
    CHECK(error == "step Pull: gravity of size 0");
}

CASE(a_face_says_which_solids_it_bounds)
{
    // Two boxes joined at x = 10: that face bounds both, every other one.
    const ResultsSeries m = mesh("twoboxes.step");
    int shared = 0, alone = 0;
    for (int f = 1; setOf(m, QString("Face%1").arg(f), true); ++f) {
        const std::vector<int> of = gf::mesh::solidsOfFace(m, f);
        shared += of == std::vector<int>{1, 2} ? 1 : 0;
        alone += of.size() == 1 ? 1 : 0;
        for (int v : of) {
            const std::vector<int> faces = gf::mesh::facesOfSolid(m, v);
            CHECK(std::find(faces.begin(), faces.end(), f) != faces.end());
        }
    }
    CHECK(shared == 1 && alone == 10);
    CHECK(gf::mesh::facesOfSolid(m, 1).size() == 6 && gf::mesh::facesOfSolid(m, 2).size() == 6);
    CHECK(gf::mesh::solidsOfFace(m, 99).empty() && gf::mesh::facesOfSolid(m, 3).empty());
}

CASE(a_load_on_a_face_inside_the_mesh_is_refused)
{
    // The two boxes, joined, share their contact face (x = 10): it has no
    // outside for a pressure or a force to act on.
    ResultsSeries m = mesh("twoboxes.step");
    int contact = 0;
    for (int f = 1; contact == 0 && setOf(m, QString("Face%1").arg(f), true); ++f) {
        bool on = true;
        for (vtkIdType p : setOf(m, QString("Face%1").arg(f), true)->members) {
            double x[3];
            m.points.front().grid->GetPoint(p, x);
            on = on && std::abs(x[0] - 10) < 1e-9;
        }
        contact = on ? f : 0;
    }
    CHECK(contact > 0);
    QJsonObject o = json(example);
    o["groups"] = QJsonObject{{"Both", QJsonObject{{"solids", QJsonArray{1, 2}}}},
                              {"Contact", QJsonObject{{"faces", QJsonArray{contact}}}}};
    o["assign"] = QJsonObject{{"Both", "Steel"}};
    o["supports"] = QJsonArray{};
    for (const char *load : {R"({"group": "Contact", "pressure": 5})", R"({"group": "Contact", "force": {"x": 1}})"}) {
        QJsonObject step{{"name", "Push"}, {"kind", "static"},
                         {"loads", QJsonArray{QJsonDocument::fromJson(QByteArray("[") + load + "]").array().at(0)}}};
        o["steps"] = QJsonArray{step};
        const Setup s = setup(o);
        ResultsSeries mm = m;
        QString error;
        CHECK(gf::mesh::addGroupSets(mm, s, &error));
        analysisInp(s, mm, "mesh.inp", &error);
        CHECK(error == "step Push: group \"Contact\" has no face on the outside of the mesh for the load to act on");
    }
}

// The two boxes meshed apart (or joined): the faces at x = 10, the first
// solid's first.
ResultsSeries twoBoxes(bool apart, std::vector<int> *touching)
{
    gf::mesh::Recipe recipe{5, 2};
    recipe.apart = apart;
    QString error;
    ResultsSeries m = gf::mesh::meshStep(QString(GF_FIXTURES) + "/step/twoboxes.step", recipe, &error);
    for (int f = 1; setOf(m, QString("Face%1").arg(f), true); ++f) {
        bool on = true;
        for (vtkIdType p : setOf(m, QString("Face%1").arg(f), true)->members) {
            double x[3];
            m.points.front().grid->GetPoint(p, x);
            on = on && std::abs(x[0] - 10) < 1e-9;
        }
        if (on)
            touching->push_back(f);
    }
    return m;
}

QJsonObject twoBoxesInContact(const std::vector<int> &touching, const char *contact)
{
    QJsonObject o = json(example);
    o["groups"] = QJsonObject{{"Both", QJsonObject{{"solids", QJsonArray{1, 2}}}},
                              {"End", QJsonObject{{"faces", QJsonArray{1}}}},
                              {"Left face", QJsonObject{{"faces", QJsonArray{touching.front()}}}},
                              {"Right face", QJsonObject{{"faces", QJsonArray{touching.back()}}}}};
    o["assign"] = QJsonObject{{"Both", "Steel"}};
    o["supports"] = QJsonArray{QJsonObject{{"group", "End"}, {"fixed", true}}};  // held somewhere
    o["steps"] = QJsonArray{QJsonObject{{"name", "Push"}, {"kind", "static"}}};
    o["contact"] = QJsonDocument::fromJson(QByteArray("[") + contact + "]").array();
    return o;
}

CASE(a_contact_pair_is_written_face_to_face_between_the_groups_surfaces)
{
    std::vector<int> touching;
    ResultsSeries m = twoBoxes(true, &touching);
    CHECK(touching.size() == 2);
    if (touching.size() != 2)
        return;
    const Setup s = setup(twoBoxesInContact(
        touching, R"({"between": ["Left face", "Right face"], "stiffness": 1e6, "friction": 0.2, "stick slope": 1000})"));
    QString error;
    CHECK(gf::mesh::addGroupSets(m, s, &error));
    const QString deck = analysisInp(s, m, "mesh.inp", &error);
    CHECK(error.isEmpty());
    const QStringList b = body(deck);
    // Each surface the outer element faces of its group, by ccx's face
    // number; the interaction linear, its slope the stiffness; the pair
    // face to face, the dependent first; all before the first step.
    const QStringList left = block(deck, "*SURFACE, NAME=Left_face, TYPE=ELEMENT");
    const QStringList right = block(deck, "*SURFACE, NAME=Right_face, TYPE=ELEMENT");
    CHECK(!left.isEmpty() && !right.isEmpty());
    bool shaped = true;
    for (const QString &line : left + right)
        shaped = shaped && QRegularExpression("^\\d+, S[1-4]$").match(line).hasMatch();
    CHECK(shaped);
    // 10 x 10 mm faces, each element face on one side only.
    CHECK(left.size() == int(std::set<QString>(left.begin(), left.end()).size()));
    const int at = b.indexOf("*SURFACE INTERACTION, NAME=Contact1");
    CHECK(at > 0 && b.value(at + 1) == "*SURFACE BEHAVIOR, PRESSURE-OVERCLOSURE=LINEAR" && b.value(at + 2) == "1e+06"
          && b.value(at + 3) == "*FRICTION" && b.value(at + 4) == "0.2, 1000"
          && b.value(at + 5) == "*CONTACT PAIR, INTERACTION=Contact1, TYPE=SURFACE TO SURFACE"
          && b.value(at + 6) == "Left_face, Right_face");
    CHECK(at < b.indexOf("*STEP"));
    CHECK(deck.split('\n').contains("** contact 1: Left face (dependent) against Right face (independent), "
                                    "face to face: pressure 1e+06 per length of overclosure, friction 0.2, "
                                    "stick slope 1000"));
    // Friction with no stick slope: ccx 2.23's own written out, 2.24 has none.
    const Setup slides = setup(twoBoxesInContact(touching, R"({"between": ["Left face", "Right face"], "stiffness": 5e5, "friction": 0.2})"));
    const QStringList sb = body(analysisInp(slides, m, "mesh.inp", &error));
    CHECK(error.isEmpty() && sb.value(sb.indexOf("*FRICTION") + 1) == QString("0.2, %1").arg(slides.materials.front().values.at("YoungsModulus") / 2));
    // Frictionless: no *FRICTION card.
    const Setup plain = setup(twoBoxesInContact(touching, R"({"between": ["Left face", "Right face"], "stiffness": 5e5})"));
    const QStringList pb = body(analysisInp(plain, m, "mesh.inp", &error));
    const int pat = pb.indexOf("*SURFACE INTERACTION, NAME=Contact1");
    CHECK(error.isEmpty() && pat > 0 && pb.value(pat + 2) == "5e+05"
          && pb.value(pat + 3) == "*CONTACT PAIR, INTERACTION=Contact1, TYPE=SURFACE TO SURFACE"
          && !pb.contains("*FRICTION"));
}

CASE(parts_that_rub_have_an_empty_step_ahead_of_the_first)
{
    std::vector<int> touching;
    ResultsSeries m = twoBoxes(true, &touching);
    CHECK(touching.size() == 2);
    if (touching.size() != 2)
        return;
    QString error;
    auto deck = [&](const char *pair, bool moved) {
        QJsonObject o = twoBoxesInContact(touching, pair);
        if (moved) {
            QJsonArray supports = o["supports"].toArray();
            QJsonObject by = supports[0].toObject();
            o["supports"] = QJsonArray{QJsonObject{{"group", by["group"]}, {"displacement", QJsonObject{{"x", 0.01}, {"y", 0}}}}};
        }
        const Setup s = setup(o);
        ResultsSeries own = m;
        CHECK(gf::mesh::addGroupSets(own, s, &error));
        return body(analysisInp(s, own, "mesh.inp", &error));
    };
    const char *rubs = R"({"between": ["Left face", "Right face"], "stiffness": 1e6, "friction": 0.2, "stick slope": 1000})";
    const QStringList b = deck(rubs, false);
    CHECK(error.isEmpty() && b.count("*STEP") == 2 && b.count("*END STEP") == 2);
    const int at = b.indexOf("*STEP");
    CHECK(b.value(at + 1) == "*STATIC" && b.value(at + 2) == "1e-09, 1e-09" && b.value(at + 3) == "*END STEP");
    // A support that moves its part does so in the study's step, not at once in the empty one.
    const QStringList by = deck(rubs, true);
    const int from = by.indexOf("*STEP");
    const QString group = by.value(from + 4).section(',', 0, 0);
    CHECK(by.value(from + 3) == "*BOUNDARY" && by.value(from + 4) == group + ", 1, 1, 0" && by.value(from + 5) == group + ", 2, 2, 0"
          && by.value(from + 6) == "*END STEP");
    CHECK(by.mid(from + 7).contains(group + ", 1, 1, 0.01") && by.mid(from + 7).contains(group + ", 2, 2, 0"));
    // None where nothing rubs: smooth, or tied.
    CHECK(deck(R"({"between": ["Left face", "Right face"], "stiffness": 1e6})", false).count("*STEP") == 1);
    CHECK(deck(R"({"between": ["Left face", "Right face"], "stiffness": 1e6, "stick slope": 1000, "tied": true})", false).count("*STEP") == 1);
    CHECK(error.isEmpty());
}

CASE(buckling_of_parts_in_contact_is_refused)
{
    std::vector<int> touching;
    ResultsSeries m = twoBoxes(true, &touching);
    QJsonObject o = twoBoxesInContact(touching, R"({"between": ["Left face", "Right face"], "stiffness": 1e6})");
    QJsonArray steps = o["steps"].toArray();
    QJsonObject step = steps[0].toObject();
    step["kind"] = "buckle";
    step["loads"] = QJsonArray{QJsonObject{{"group", o["supports"].toArray()[0].toObject()["group"]}, {"force", QJsonObject{{"x", -1}}}}};
    o["steps"] = QJsonArray{step};
    const Setup s = setup(o);
    QString error;
    CHECK(gf::mesh::addGroupSets(m, s, &error));
    analysisInp(s, m, "mesh.inp", &error);
    CHECK(error.contains("buckling with contact cannot be: ccx leaves the contact out of it") && error.contains("Mesh the solids as one"));
}

CASE(contact_results_are_asked_for_as_ccxs_contact_file)
{
    // Output "contact": the gap and the pressure at the dependent side's
    // nodes (*CONTACT FILE: CDIS, CSTR); refused without contact.
    std::vector<int> touching;
    ResultsSeries m = twoBoxes(true, &touching);
    QJsonObject o = twoBoxesInContact(touching, R"({"between": ["Left face", "Right face"], "stiffness": 1e6})");
    o["steps"] = QJsonArray{QJsonObject{{"name", "Push"}, {"kind", "static"},
                                        {"output", QJsonArray{"displacement", "contact"}}}};
    Setup s = setup(o);
    QString error;
    CHECK(gf::mesh::addGroupSets(m, s, &error));
    const QStringList b = body(analysisInp(s, m, "mesh.inp", &error));
    CHECK(error.isEmpty());
    const int at = b.indexOf("*CONTACT FILE");
    CHECK(at > 0 && b.value(at + 1) == "CDIS, CSTR" && b.contains("*NODE FILE") && b.value(b.indexOf("*NODE FILE") + 1) == "U");
    o.remove("contact");
    s = setup(o);
    analysisInp(s, m, "mesh.inp", &error);
    CHECK(error == "step Push: output \"contact\" asks for contact results, and the set-up has no contact");
    o["steps"] = QJsonArray{QJsonObject{{"name", "Push"}, {"kind", "static"}, {"output", QJsonArray{"heat"}}}};
    s = setup(o);
    analysisInp(s, m, "mesh.inp", &error);
    CHECK(error == "step Push: output \"heat\" is not one of displacement, reaction, stress, strain, plastic strain, "
                   "velocity, stress error, stress in material axes, contact, temperature, heat flux, heat flow");
}

CASE(tied_contact_is_written_with_the_friction_card_ccx_needs)
{
    std::vector<int> touching;
    ResultsSeries m = twoBoxes(true, &touching);
    const Setup s = setup(twoBoxesInContact(
        touching, R"({"between": ["Left face", "Right face"], "stiffness": 1e6, "tied": true, "stick slope": 2e5})"));
    QString error;
    CHECK(gf::mesh::addGroupSets(m, s, &error));
    const QString deck = analysisInp(s, m, "mesh.inp", &error);
    CHECK(error.isEmpty());
    const QStringList b = body(deck);
    const int at = b.indexOf("*SURFACE INTERACTION, NAME=Contact1");
    CHECK(at > 0 && b.value(at + 1) == "*SURFACE BEHAVIOR, PRESSURE-OVERCLOSURE=TIED" && b.value(at + 2) == "1e+06"
          && b.value(at + 3) == "*FRICTION" && b.value(at + 4) == "1, 2e+05"
          && b.value(at + 5) == "*CONTACT PAIR, INTERACTION=Contact1, TYPE=SURFACE TO SURFACE");
    CHECK(deck.split('\n').contains("** contact 1: Left face (dependent) against Right face (independent), "
                                    "face to face, tied: pressure 1e+06 per length of overclosure or opening, "
                                    "stick slope 2e+05; the friction coefficient (1) means nothing when tied, "
                                    "but ccx's *FRICTION needs one"));
}

CASE(mortar_contact_is_hard_without_a_stiffness)
{
    std::vector<int> touching;
    ResultsSeries m = twoBoxes(true, &touching);
    QString error;
    const Setup hard = setup(twoBoxesInContact(touching, R"({"between": ["Left face", "Right face"], "method": "mortar"})"));
    CHECK(gf::mesh::addGroupSets(m, hard, &error));
    const QString deck = analysisInp(hard, m, "mesh.inp", &error);
    CHECK(error.isEmpty());
    const QStringList b = body(deck);
    const int at = b.indexOf("*SURFACE INTERACTION, NAME=Contact1");
    CHECK(at > 0 && b.value(at + 1) == "*CONTACT PAIR, INTERACTION=Contact1, TYPE=MORTAR"
          && b.value(at + 2) == "Left_face, Right_face");
    CHECK(deck.split('\n').contains("** contact 1: Left face (dependent) against Right face (independent), mortar, "
                                    "hard: no surface behavior, so none goes into the other (ccx then warns of no "
                                    "elastic constants for Contact1, an interaction it keeps among its materials)"));
    const Setup soft = setup(twoBoxesInContact(
        touching, R"({"between": ["Left face", "Right face"], "method": "mortar", "stiffness": 2e5})"));
    const QStringList sb = body(analysisInp(soft, m, "mesh.inp", &error));
    const int sat = sb.indexOf("*SURFACE INTERACTION, NAME=Contact1");
    CHECK(error.isEmpty() && sat > 0 && sb.value(sat + 1) == "*SURFACE BEHAVIOR, PRESSURE-OVERCLOSURE=LINEAR"
          && sb.value(sat + 2) == "2e+05" && sb.value(sat + 3) == "*CONTACT PAIR, INTERACTION=Contact1, TYPE=MORTAR");
}

// Among faces outside, the one inside was left out with no word: a force
// of 100 N went on the others (review 2026-12-26).
CASE(a_load_on_a_group_with_a_face_inside_the_mesh_names_that_face)
{
    std::vector<int> touching;
    ResultsSeries m = twoBoxes(false, &touching);
    CHECK(touching.size() == 1);
    if (touching.size() != 1)
        return;
    QJsonObject o = twoBoxesInContact(touching, "");
    o.remove("contact");
    QJsonObject groups = o["groups"].toObject();
    groups["Some"] = QJsonObject{{"faces", QJsonArray{touching.front() == 3 ? 4 : 3, touching.front()}}};
    o["groups"] = groups;
    o["steps"] = QJsonDocument::fromJson(
        R"([{"name": "Push", "kind": "static", "loads": [{"group": "Some", "force": {"x": 100}}]}])").array();
    const Setup s = setup(o);
    QString error;
    CHECK(gf::mesh::addGroupSets(m, s, &error));
    analysisInp(s, m, "mesh.inp", &error);
    CHECK(error == QString("step Push: group \"Some\": face %1 is inside the part, between two solids, where a load does "
                           "not act; take it out of the group").arg(touching.front()));
    if (error.isEmpty() || !error.contains("inside the part"))
        std::printf("  (%s)\n", qPrintable(error));
}

CASE(contact_on_solids_joined_where_they_touch_is_refused)
{
    // Joined, the boxes share one face at x = 10: inside the mesh, with no
    // surface to touch with.
    std::vector<int> touching;
    ResultsSeries m = twoBoxes(false, &touching);
    CHECK(touching.size() == 1);
    if (touching.empty())
        return;
    QJsonObject o = twoBoxesInContact(touching, R"({"between": ["Left face", "Right face"], "stiffness": 1e6})");
    o["groups"] = QJsonObject{{"Both", QJsonObject{{"solids", QJsonArray{1, 2}}}},
                              {"End", QJsonObject{{"faces", QJsonArray{1}}}},
                              {"Left face", QJsonObject{{"faces", QJsonArray{touching.front()}}}},
                              {"Right face", QJsonObject{{"faces", QJsonArray{1}}}}};
    const Setup s = setup(o);
    QString error;
    CHECK(gf::mesh::addGroupSets(m, s, &error));
    analysisInp(s, m, "mesh.inp", &error);
    CHECK(error == "contact 1: group \"Left face\" has no face on the outside of the mesh; where solids touch, "
                   "contact needs them meshed apart");
}

CASE(increments_are_written_on_the_static_line)
{
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        QJsonArray steps = o["steps"].toArray();
        QJsonObject st = steps[0].toObject();
        st["increments"] = QJsonObject{{"initial", 0.02}, {"period", 1}, {"min", 1e-5}, {"max", 0.05}};
        steps[0] = st;
        o["steps"] = steps;
    }, &error);
    const QStringList b = body(deck);
    // ccx stops a step at 100 increments unless told (INC); room for the
    // smallest increment over the whole period.
    CHECK(b.contains("*STEP, INC=100000") && b.contains("*STATIC"));
    const int at = b.indexOf("*STATIC");
    CHECK(at > 0 && b.value(at + 1) == "0.02, 1, 1e-05, 0.05");
    QString none;
    CHECK(!body(deckWith([](QJsonObject &) {}, &none)).join('\n').contains("INC="));
}

CASE(a_step_that_replaces_ends_what_came_before_but_the_starts_supports)
{
    // ccx 2.23: *BOUNDARY, OP=NEW drops every boundary a *BOUNDARY card
    // made, the start's too; *CLOAD, OP=NEW zeroes the forces; *DLOAD,
    // OP=NEW the pressures and gravity; each only on the step's first card
    // of its kind (boundarys.f, cloads.f, dloads.f). So a replacing step
    // writes all three, OP=NEW, and the start's supports again.
    QString error;
    const QString deck = deckWith([](QJsonObject &o) {
        QJsonArray steps = o["steps"].toArray();
        steps.append(QJsonDocument::fromJson(R"({"name": "Press", "kind": "static", "replace": true,
            "loads": [{"group": "Pulled", "pressure": -105}], "output": ["displacement"]})").object());
        o["steps"] = steps;
    }, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    const QStringList b = body(deck), l = deck.split('\n');
    const int press = l.indexOf("** step Press");
    CHECK(press > 0);
    const QStringList step = l.mid(press);
    CHECK(step.contains("** step Press replaces what came before: the earlier steps' loads and supports end here; "
                        "the supports from the start are written again, as OP=NEW drops them too"));
    const int bound = step.indexOf("*BOUNDARY, OP=NEW");
    CHECK(bound > 0 && step.value(bound + 1) == "Back, 1, 1, 0" && step.value(bound + 2) == "Side, 2, 2, 0"
          && step.value(bound + 3) == "Bottom, 3, 3, 0" && step.value(bound + 4) == "*CLOAD, OP=NEW"
          && step.value(bound + 5) == "*DLOAD, OP=NEW" && step.value(bound + 6).contains(", P"));
    // Once each, in that step only.
    CHECK(b.count("*BOUNDARY, OP=NEW") == 1 && b.count("*CLOAD, OP=NEW") == 1 && b.count("*DLOAD, OP=NEW") == 1);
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

// What a later step gives a group again replaces what it had, and another
// group's stays, for pressures and gravity as for forces (review 2026-12-26;
// each checked with ccx 2.23 too, the reactions by hand).
CASE(a_later_steps_load_replaces_its_own_groups_and_adds_to_the_others)
{
    auto steps = [](const char *loads1, const char *loads2, const char *more = "{}") {
        return [=](QJsonObject &o) {
            QJsonObject g = o["groups"].toObject();
            g["Both"] = json(R"({"faces": [2, 4]})");
            o["groups"] = g;
            QJsonObject two = json(more);
            two["name"] = "Two";
            two["loads"] = QJsonDocument::fromJson(loads2).array();
            o["steps"] = QJsonArray{QJsonObject{{"name", "One"}, {"loads", QJsonDocument::fromJson(loads1).array()}}, two};
        };
    };
    auto second = [](const QString &deck, const char *card) { return block(deck.section("** step Two", 1), card); };
    QString error;
    // Pressures: Pulled's 10 stays under Both's 3 on the sides they share.
    // ccx adds what one step gives a side twice.
    QString deck = deckWith(steps(R"([{"group": "Pulled", "pressure": 10}])", R"([{"group": "Both", "pressure": 3}])"), &error);
    std::map<QString, double> on;
    for (const QString &line : second(deck, "*DLOAD"))
        on[line.section(", ", 0, 1)] += line.section(", ", 2).toDouble();
    std::map<double, int> sides;
    for (const auto &[side, p] : on)
        ++sides[p];
    CHECK(error.isEmpty() && sides.size() == 2 && sides.count(13) && sides.count(3));
    // Its own pressure again: the new one alone.
    deck = deckWith(steps(R"([{"group": "Pulled", "pressure": 10}])", R"([{"group": "Pulled", "pressure": 3}])"), &error);
    bool alone = !second(deck, "*DLOAD").isEmpty();
    for (const QString &line : second(deck, "*DLOAD"))
        alone = alone && line.endsWith(", 3");
    CHECK(alone);
    // A force in another direction: the old one ends.
    deck = deckWith(steps(R"([{"group": "Pulled", "force": {"x": 1000}}])", R"([{"group": "Pulled", "force": {"y": 500}}])"), &error);
    int ended = 0;
    double along = 0;
    for (const QString &line : second(deck, "*CLOAD")) {
        ended += line.section(", ", 1, 1) == "1" && line.endsWith(", 0") ? 1 : 0;
        along += line.section(", ", 1, 1) == "2" ? line.section(", ", 2).toDouble() : 0;
    }
    CHECK(ended > 0 && std::abs(along - 500) < 1e-9);
    // Gravity the other way: ccx would add the two, and they would cancel.
    auto heavy = [&](const char *g1, const char *g2) {
        return [=](QJsonObject &o) {
            steps(g1, g2)(o);
            o["materials"] = json(R"({"Steel": {"values": {"YoungsModulus": 210000, "PoissonRatio": 0.3, "Density": 7.9e-9}}})");
        };
    };
    deck = deckWith(heavy(R"([{"gravity": {"z": -9810}}])", R"([{"gravity": {"z": 9810}}])"), &error);
    CHECK(second(deck, "*DLOAD") == QStringList({"EALL, GRAV, 0, 0, 0, -1", "EALL, GRAV, 9810, 0, 0, 1"}));
    // Large displacements off again: ccx keeps them on until told.
    deck = deckWith(
        [&](QJsonObject &o) {
            steps(R"([{"group": "Pulled", "pressure": 1}])", R"([{"group": "Pulled", "pressure": 2}])",
                  R"({"nonlinear geometry": false})")(o);
            QJsonArray s = o["steps"].toArray();
            QJsonObject one = s[0].toObject();
            one["nonlinear geometry"] = true;
            s[0] = one;
            o["steps"] = s;
        },
        &error);
    CHECK(deck.section("** step Two", 1).contains("*STEP, NLGEOM=NO\n"));
}

// ccx solves a part nothing holds, 3.4e11 mm away, and says no word of it.
CASE(a_part_that_can_still_move_is_not_solved)
{
    auto held = [](const char *supports) {
        QString error;
        const QString deck = deckWith(
            [&](QJsonObject &o) {
                o["supports"] = QJsonDocument::fromJson(supports).array();
                o["steps"] = QJsonDocument::fromJson(R"([{"name": "Push", "loads": [{"group": "Pulled", "pressure": 1}]}])").array();
            },
            &error);
        return deck.isEmpty() ? error : QString("held");
    };
    const QString after = ". Add a support, or a symmetry plane, that stops it";
    CHECK(held("[]") == "step Push: the part is not held: nothing holds it" + after);
    CHECK(held(R"([{"group": "Back", "symmetry": true}])")
          == "step Push: the part is not held: it can still move along y, move along z, turn about x" + after);
    CHECK(held(R"([{"group": "Back", "symmetry": true}, {"group": "Side", "symmetry": true}])")
          == "step Push: the part is not held: it can still move along z" + after);
    CHECK(held(R"([{"group": "Back", "symmetry": true}, {"group": "Side", "symmetry": true},
                   {"group": "Bottom", "symmetry": true}])") == "held");
    CHECK(held(R"([{"group": "Back", "fixed": true}])") == "held");
}
