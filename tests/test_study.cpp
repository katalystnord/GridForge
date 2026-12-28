// A study read from study.json (study spec, sections 1 and 2): the dogbone
// example as written, then each fault refused, saying what and where.

#include "core/MaterialLibrary.h"
#include "core/Study.h"
#include "core/StudyEdit.h"
#include "core/StudyOutline.h"
#include "core/Sweep.h"

#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>
#include <functional>
#include <optional>
#include <vector>

using namespace gf::core;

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

const QString dogbone = QString(GF_FIXTURES) + "/studies/dogbone";

QJsonObject example()
{
    QFile f(dogbone + "/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    return QJsonDocument::fromJson(f.readAll()).object();
}

// The dogbone study with `change` made to it, written to a folder beside a
// copy of its geometry and materials, and read back: the error.
QString errorWith(const std::function<void(QJsonObject &)> &change)
{
    QTemporaryDir dir;
    QDir(dir.path()).mkpath("materials");
    for (const char *f : {"dogbone.step", "materials/tensense-ro.FCMat", "materials/tensense-ro-plastic.inp"})
        QFile::copy(dogbone + "/" + f, QDir(dir.path()).filePath(f));
    QJsonObject o = example();
    change(o);
    QFile out(QDir(dir.path()).filePath("study.json"));
    CHECK(out.open(QIODevice::WriteOnly));
    out.write(QJsonDocument(o).toJson());
    out.close();
    QString error;
    readStudy(dir.path(), &error);
    return error;
}

QJsonObject &stepAt(QJsonObject &o, int i, QJsonArray &steps)
{
    steps = o["steps"].toArray();
    static QJsonObject s;
    s = steps[i].toObject();
    return s;
}

void setStep(QJsonObject &o, int i, const QJsonObject &s)
{
    QJsonArray steps = o["steps"].toArray();
    steps[i] = s;
    o["steps"] = steps;
}

} // namespace

// study.json changed by hand, as an editor would.
bool changeStudy(const QString &folder, const std::function<QJsonObject(const QJsonObject &)> &change)
{
    QFile f(folder + "/study.json");
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject root = change(QJsonDocument::fromJson(f.readAll()).object());
    f.close();
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(QJsonDocument(root).toJson()) > 0;
}

CASE(the_dogbone_study_is_read_as_written)
{
    QString error;
    const Study s = readStudy(dogbone, &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    CHECK(s.folder == QDir(dogbone).absolutePath());
    CHECK(s.steps.size() == 3);
    const StudyStep *part = s.step("part"), *mesh = s.step("mesh"), *solve = s.step("solve");
    CHECK(part && part->kind == "input" && part->file == "dogbone.step");
    CHECK(mesh && mesh->kind == "mesh" && mesh->by == "gridforge");
    CHECK(mesh && mesh->inputs.at("geometry") == QStringList({"part.file"}));
    CHECK(mesh && mesh->parameters["maxSize"].toDouble() == 3 && mesh->parameters["order"].toInt() == 2);
    CHECK(solve && solve->by == "calculix" && solve->inputs.at("mesh") == QStringList({"mesh.mesh"}));
    CHECK(s.stepsOf("solve").size() == 1 && s.stepsOf("solve")[0] == solve);
    CHECK(s.setup.material("Measured steel") && s.setup.group("Pulled grip"));
    CHECK(s.setupJson["units"].toString() == "mm-N-s");
}

CASE(the_file_itself_may_be_named)
{
    QString error;
    const Study s = readStudy(dogbone + "/study.json", &error);
    CHECK(error.isEmpty() && s.steps.size() == 3 && s.folder == QDir(dogbone).absolutePath());
}

// Everything of a study lives in its folder (spec section 1): a step's id
// names its folder under steps/, and an input's file is the study's.
// "../../outside" as an id made its runs outside the study, and an
// absolute file was taken as an input (review 2026-11-28); an id with a
// "." could never be linked ("step.output").
CASE(nothing_of_a_study_lies_outside_its_folder)
{
    auto withId = [](const char *id) {
        return errorWith([id](QJsonObject &o) {
            QJsonArray st;
            QJsonObject s = stepAt(o, 2, st);
            s["id"] = id;
            setStep(o, 2, s);
        });
    };
    CHECK(withId("../../outside")
          == "steps[2]: the id \"../../outside\" is a name of letters, digits, - and _ (it names the step's folder)");
    CHECK(withId("a.b") == "steps[2]: the id \"a.b\" is a name of letters, digits, - and _ (it names the step's folder)");
    CHECK(withId("solve_2-b").startsWith("steps[2]: the id") == false);
    auto withFile = [](const QString &file) {
        return errorWith([file](QJsonObject &o) {
            QJsonArray st;
            QJsonObject s = stepAt(o, 0, st);
            s["file"] = file;
            setStep(o, 0, s);
        });
    };
    const QString outside = dogbone + "/dogbone.step";  // there, but not the study's
    CHECK(withFile(outside)
          == QString("steps[0].file: \"%1\" is outside the study's folder; a study's files live in it").arg(outside));
    CHECK(withFile("../dogbone.step")
          == "steps[0].file: \"../dogbone.step\" is outside the study's folder; a study's files live in it");
    CHECK(withFile("inputs/../dogbone.step").isEmpty());  // inside, however written
}

CASE(each_fault_is_refused_saying_what_and_where)
{
    CHECK(errorWith([](QJsonObject &o) { o["format"] = "something-else"; })
          == "study.json: not a GridForge study (its format is \"something-else\")");
    // A version this program does not read, or none, is refused (review
    // 2026-11-28: never read). 1.x is read, as a toolkit's manifest is.
    CHECK(errorWith([](QJsonObject &o) { o["version"] = "2.0"; })
          == "study.json: version 2.0 is not one this application reads (1.x)");
    CHECK(errorWith([](QJsonObject &o) { o.remove("version"); })
          == "study.json: version  is not one this application reads (1.x)");
    CHECK(errorWith([](QJsonObject &o) { o["version"] = "1.3"; }).isEmpty());
    CHECK(errorWith([](QJsonObject &o) {
              QJsonArray st;
              QJsonObject s = stepAt(o, 2, st);
              s["id"] = "mesh";
              setStep(o, 2, s);
          })
          == "steps[2]: the id \"mesh\" is used twice");
    CHECK(errorWith([](QJsonObject &o) {
              QJsonArray st;
              QJsonObject s = stepAt(o, 2, st);
              s["inputs"] = QJsonObject{{"mesh", "meshy.mesh"}};
              setStep(o, 2, s);
          })
          == "steps[2].inputs.mesh: no step \"meshy\"");
    CHECK(errorWith([](QJsonObject &o) {
              QJsonArray st;
              QJsonObject s = stepAt(o, 2, st);
              s["inputs"] = QJsonObject{{"mesh", "part.mesh"}};
              setStep(o, 2, s);
          })
          == "steps[2].inputs.mesh: step \"part\" has no output \"mesh\" (it gives: file)");
    CHECK(errorWith([](QJsonObject &o) {
              QJsonArray st;
              QJsonObject s = stepAt(o, 1, st);
              s["inputs"] = QJsonObject{{"geometry", "solve.results"}};
              setStep(o, 1, s);
          })
          == "steps[1].inputs.geometry: step \"solve\" comes after it; steps are listed in the "
             "order they can run");
    CHECK(errorWith([](QJsonObject &o) {
              QJsonArray st;
              QJsonObject s = stepAt(o, 0, st);
              s["file"] = "dogbone.stp";
              setStep(o, 0, s);
          })
          == "steps[0]: no file dogbone.stp in the study's folder");
    CHECK(errorWith([](QJsonObject &o) {
              QJsonArray st;
              QJsonObject s = stepAt(o, 1, st);
              s["kind"] = "bake";
              setStep(o, 1, s);
          })
          == "steps[1]: kind \"bake\" is not input, mesh, solve, derive or compare");
    CHECK(errorWith([](QJsonObject &o) {
              QJsonObject setup = o["setup"].toObject();
              setup["units"] = "in-lbf-s";
              o["setup"] = setup;
          })
          == "setup.units: \"in-lbf-s\" is not one of mm-N-s, m-N-s");
}

// A second mesh step sized by the solve's stress error (mesh/ResultsSizes):
// its input sizeFrom links one solve's results, its parameter targetError
// is the error in percent to bring each node under. The solve must ask for
// the error, at quadratic order (ccx gives none for linear tetrahedra);
// GridForge's mesher only. Said before anything runs (added 2026-12-10).
CASE(a_mesh_step_sized_by_a_solves_error_is_read_and_checked)
{
    auto remesh = [](const std::function<void(QJsonObject &step, QJsonObject &study)> &change) {
        return errorWith([&](QJsonObject &o) {
            QJsonObject setup = o["setup"].toObject();
            QJsonArray analysis = setup["steps"].toArray();
            QJsonObject pull = analysis[0].toObject();
            QJsonArray output = pull["output"].toArray();
            output.append("stress error");
            pull["output"] = output;
            analysis[0] = pull;
            setup["steps"] = analysis;
            o["setup"] = setup;
            QJsonObject step{{"id", "remesh"},
                             {"kind", "mesh"},
                             {"by", "gridforge"},
                             {"inputs", QJsonObject{{"geometry", "part.file"}, {"sizeFrom", "solve.results"}}},
                             {"parameters", QJsonObject{{"maxSize", 3}, {"order", 2}, {"targetError", 5}}}};
            change(step, o);
            QJsonArray steps = o["steps"].toArray();
            steps.append(step);
            o["steps"] = steps;
        });
    };
    CHECK(remesh([](QJsonObject &, QJsonObject &) {}).isEmpty());
    const QString at = "steps[3]";
    CHECK(remesh([](QJsonObject &s, QJsonObject &) {
              s["inputs"] = QJsonObject{{"geometry", "part.file"}, {"sizeFrom", "mesh.mesh"}};
          })
          == at + ".inputs.sizeFrom: a mesh is sized by a solve's results, and mesh is a mesh step");
    CHECK(remesh([](QJsonObject &s, QJsonObject &) {
              s["parameters"] = QJsonObject{{"maxSize", 3}, {"order", 2}};
          })
          == at + ".parameters.targetError: the stress error to bring each node under, in percent, above 0");
    CHECK(remesh([](QJsonObject &s, QJsonObject &) {
              s["inputs"] = QJsonObject{{"geometry", "part.file"}};
          })
          == at + ".parameters.targetError: only with inputs.sizeFrom, the solve whose error sizes the mesh");
    CHECK(remesh([](QJsonObject &s, QJsonObject &) { s["by"] = QJsonObject{{"toolkit", "gmsh"}}; })
          == at + ".inputs.sizeFrom: GridForge's mesher sizes by a solve's error; Gmsh is not given it");
    CHECK(remesh([](QJsonObject &, QJsonObject &o) {
              QJsonObject setup = o["setup"].toObject();
              QJsonArray analysis = setup["steps"].toArray();
              QJsonObject pull = analysis[0].toObject();
              pull["output"] = QJsonArray{"displacement", "stress"};
              analysis[0] = pull;
              setup["steps"] = analysis;
              o["setup"] = setup;
          })
          == at + ".inputs.sizeFrom: the set-up's steps ask no \"stress error\"; add it to a step's output");
    CHECK(remesh([](QJsonObject &, QJsonObject &o) {
              QJsonArray steps = o["steps"].toArray();
              QJsonObject mesh = steps[1].toObject();
              mesh["parameters"] = QJsonObject{{"maxSize", 3}, {"order", 1}};
              steps[1] = mesh;
              o["steps"] = steps;
          })
          == at + ".inputs.sizeFrom: solve is meshed by mesh at order 1, and ccx estimates no stress error for "
                  "linear tetrahedra; mesh it at order 2");
    // Linear hexahedra have eight integration points: estimated.
    CHECK(remesh([](QJsonObject &, QJsonObject &o) {
              QJsonArray steps = o["steps"].toArray();
              QJsonObject mesh = steps[1].toObject();
              mesh["by"] = QJsonObject{{"toolkit", "gmsh"}};
              mesh["parameters"] = QJsonObject{{"maxSize", 3}, {"order", 1}, {"elements", "hexahedra"}};
              steps[1] = mesh;
              o["steps"] = steps;
          })
              .isEmpty());
}

// The outline as indented lines, "title | detail".
QStringList lines(const std::vector<OutlineItem> &items, int depth = 0)
{
    QStringList out;
    for (const OutlineItem &i : items) {
        out << QString(depth * 2, ' ') + i.title + (i.detail.isEmpty() ? QString() : " | " + i.detail);
        out << lines(i.children, depth + 1);
    }
    return out;
}

CASE(the_study_tree_shows_the_dogbone_as_the_drawing_does)
{
    QString error;
    const Study s = readStudy(dogbone, &error);
    const QStringList got = lines(studyOutline(s));
    const QStringList expected = {
        "Geometry | dogbone.step",
        "Mesh | GridForge (Netgen), largest element 3 mm, quadratic",
        "Materials",
        "  Measured steel | card tensense-ro.FCMat, plastic",
        "Groups",
        "  Dogbone | solid 1",
        "  Fixed grip | face 12",
        "  Pulled grip | face 6",
        "Supports | in every step",
        "  Fixed: Fixed grip",
        "Steps",
        "  Pull | static, large displacements",
        "    Displacement: Pulled grip | x 1.5, y 0, z 0 mm",
        "Jobs",
        "  solve | CalculiX, not run",
        "Results | none yet",
    };
    CHECK(got == expected);
    if (got != expected)
        for (const QString &l : got)
            std::printf("  got: %s\n", qPrintable(l));
}

CASE(every_kind_of_load_and_support_reads_in_the_studys_units)
{
    QString error;
    Study s = readStudy(dogbone, &error);
    QJsonObject o = s.setupJson;
    o["units"] = "m-N-s";
    o["supports"] = QJsonDocument::fromJson(R"([{"group": "Fixed grip", "symmetry": true},
        {"group": "Pulled grip", "displacement": {"y": 0}}])").array();
    QJsonArray steps = o["steps"].toArray();
    QJsonObject st = steps[0].toObject();
    st["nonlinear geometry"] = false;
    st["loads"] = QJsonDocument::fromJson(R"([{"group": "Pulled grip", "force": {"x": 1000}},
        {"group": "Pulled grip", "pressure": -2e6}, {"gravity": {"z": -9.81}}])").array();
    steps[0] = st;
    o["steps"] = steps;
    s.setup = readSetup(o, &error);
    CHECK(error.isEmpty());
    const QStringList got = lines(studyOutline(s));
    CHECK(got.contains("  Symmetry: Fixed grip"));
    CHECK(got.contains("  Displacement: Pulled grip | y 0 m"));
    CHECK(got.contains("  Pull | static"));
    CHECK(got.contains("    Force: Pulled grip | x 1000 N"));
    CHECK(got.contains("    Pressure: Pulled grip | -2000000 Pa"));
    CHECK(got.contains("    Gravity: every solid | z -9.81 m/s2"));
}

CASE(the_steps_table_shows_each_load_in_each_step_and_what_is_kept)
{
    // Pull 1.5 mm, then Hold (nothing new: the pull is kept), then Push
    // back to 0.5 with a force added. Supports at the start hold in every
    // step.
    QString error;
    Study s = readStudy(dogbone, &error);
    QJsonObject o = s.setupJson;
    QJsonArray steps = o["steps"].toArray();
    QJsonObject hold = steps[0].toObject(), push = steps[0].toObject();
    hold["name"] = "Hold";
    hold["loads"] = QJsonArray();
    push["name"] = "Push";
    push["loads"] = QJsonDocument::fromJson(R"([{"group": "Pulled grip", "force": {"y": 50}},
        {"group": "Pulled grip", "displacement": {"x": 0.5}}])").array();
    steps.append(hold);
    steps.append(push);
    o["steps"] = steps;
    s.setup = readSetup(o, &error);
    CHECK(error.isEmpty());
    const StepTable t = stepTable(s);
    CHECK(t.steps == QStringList({"Pull", "Hold", "Push"}));
    auto row = [&](const QString &title) -> const StepTable::Row * {
        for (const StepTable::Row &r : t.rows)
            if (r.title == title)
                return &r;
        return nullptr;
    };
    // Supports first, then loads in the order first met.
    CHECK(t.rows.size() == 3 && t.rows[0].title == "Fixed: Fixed grip");
    const StepTable::Row *fixed = row("Fixed: Fixed grip");
    CHECK(fixed && fixed->cells.size() == 3);
    for (int i = 0; fixed && i < 3; ++i)
        CHECK(fixed->cells[i].text == "fixed" && fixed->cells[i].key == "support:0" && !fixed->cells[i].kept);
    const StepTable::Row *pull = row("Displacement: Pulled grip");
    CHECK(pull && pull->cells.size() == 3);
    if (pull && pull->cells.size() == 3) {
        CHECK(pull->cells[0].text == "x 1.5, y 0, z 0 mm" && pull->cells[0].key == "load:0:0" && !pull->cells[0].kept);
        CHECK(pull->cells[1].text == "x 1.5, y 0, z 0 mm" && pull->cells[1].key == "load:0:0" && pull->cells[1].kept);
        CHECK(pull->cells[2].text == "x 0.5 mm" && pull->cells[2].key == "load:2:1" && !pull->cells[2].kept);
    }
    const StepTable::Row *force = row("Force: Pulled grip");
    CHECK(force && force->cells.size() == 3);
    if (force && force->cells.size() == 3) {
        CHECK(force->cells[0].text.isEmpty() && force->cells[0].key.isEmpty());
        CHECK(force->cells[1].text.isEmpty());
        CHECK(force->cells[2].text == "y 50 N" && force->cells[2].key == "load:2:0");
    }
}

CASE(each_run_of_a_step_gets_its_own_folder)
{
    // Every run's outputs are kept (David, 2026-11-17): runs/1, runs/2, ...
    QTemporaryDir dir;
    QFile::copy(dogbone + "/study.json", QDir(dir.path()).filePath("study.json"));
    Study s;
    s.folder = dir.path();
    const QString one = nextRunFolder(s, "solve"), two = nextRunFolder(s, "solve");
    CHECK(one == QDir(dir.path()).filePath("steps/solve/runs/1") && QDir(one).exists());
    CHECK(two == QDir(dir.path()).filePath("steps/solve/runs/2") && QDir(two).exists());
    QDir(dir.path()).mkpath("steps/solve/runs/9");
    CHECK(nextRunFolder(s, "solve").endsWith("runs/10"));
}

// A copy of the dogbone study in `dir`, its path.
QString copyDogbone(QTemporaryDir &dir)
{
    QDir(dir.path()).mkpath("materials");
    for (const char *f : {"study.json", "dogbone.step", "materials/tensense-ro.FCMat", "materials/tensense-ro-plastic.inp"})
        QFile::copy(dogbone + "/" + f, QDir(dir.path()).filePath(f));
    return dir.path();
}

CASE(a_new_study_is_made_from_a_geometry_file)
{
    // FreeCAD's box and the group file beside it (fixtures/freecad): the
    // geometry and the groups copied into inputs/, a study.json naming
    // them, its mesh size as given, one static step, the study's units mm.
    QTemporaryDir dir;
    const QString folder = dir.filePath("box study");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/freecad/box.brep", 2, &error) && error.isEmpty());
    CHECK(QFile::exists(folder + "/inputs/box.brep") && QFile::exists(folder + "/inputs/box.groups.json"));
    const Study s = readStudy(folder, &error);
    CHECK(error.isEmpty());
    const StudyStep *part = s.step("part"), *mesh = s.step("mesh"), *solve = s.step("solve");
    CHECK(part && part->kind == "input" && part->file == "inputs/box.brep");
    CHECK(mesh && mesh->by == "gridforge" && mesh->parameters["maxSize"].toDouble() == 2
          && mesh->parameters["order"].toInt() == 2);
    CHECK(solve && solve->by == "calculix");
    CHECK(s.setup.units == Units::MillimetreNewtonSecond && s.setup.steps.size() == 1
          && s.setup.steps[0].kind == "static" && s.setup.groups.empty());
    // Not over a study, nor without geometry.
    CHECK(!createStudy(folder, QString(GF_FIXTURES) + "/freecad/box.brep", 2, &error));
    CHECK(error == "there is a study in " + folder + " already");
    CHECK(!createStudy(dir.filePath("other"), dir.filePath("none.step"), 2, &error));
    CHECK(error == "no geometry at " + dir.filePath("none.step"));
}

CASE(a_group_of_faces_and_solids_is_added_with_its_signatures)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    Group g{"Grip and body", {6}, {1}, {{6, FaceSignature{"plane", 80, {150, 0, 2}}}}};
    CHECK(addGroup(folder, g, &error) && error.isEmpty());
    const Study s = readStudy(folder, &error);
    const Group *read = s.setup.group("Grip and body");
    CHECK(error.isEmpty() && read && read->faces == std::vector<int>{6} && read->solids == std::vector<int>{1});
    CHECK(read && read->signatures.count(6) && read->signatures.at(6).area == 80);
    CHECK(!addGroup(folder, g, &error) && error == "there is a group named Grip and body already");
    CHECK(!addGroup(folder, Group{"Empty", {}, {}, {}}, &error) && error == "a group needs faces or solids");
}

CASE(a_material_is_added_from_a_card_or_values_and_assigned)
{
    // A new study from the box (study spec 4.3 and 4.4): a material by
    // its values, one from a FreeCAD card (copied into inputs/), each
    // assigned to a group of solids.
    QTemporaryDir dir;
    const QString folder = dir.filePath("box");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/freecad/box.brep", 2, &error));
    CHECK(addGroup(folder, Group{"Part", {}, {1}, {}}, &error));
    CHECK(addMaterial(folder, "Steel", {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}}, {}, &error)
          && error.isEmpty());
    CHECK(addMaterial(folder, "Generic", {}, QString(GF_FIXTURES) + "/materials/Steel-Generic.FCMat", &error)
          && error.isEmpty());
    CHECK(QFile::exists(folder + "/inputs/Steel-Generic.FCMat"));
    CHECK(assignMaterial(folder, "Part", "Steel", &error) && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty());
    const Material *steel = s.setup.material("Steel"), *generic = s.setup.material("Generic");
    CHECK(steel && steel->values.count("YoungsModulus") && steel->values.at("YoungsModulus") == 210000
          && steel->values.count("PoissonRatio") && steel->values.at("PoissonRatio") == 0.3);
    CHECK(generic && generic->card == "inputs/Steel-Generic.FCMat");
    CHECK(s.setup.assign.count("Part") && s.setup.assign.at("Part") == "Steel");
    // Assigned again: the new one replaces the old.
    CHECK(assignMaterial(folder, "Part", "Generic", &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.assign.count("Part") && s.setup.assign.at("Part") == "Generic");
    // Refused, said, the file kept.
    CHECK(!addMaterial(folder, "Steel", {{"YoungsModulus", 1}}, {}, &error)
          && error == "there is a material named Steel already");
    CHECK(!addMaterial(folder, "Bare", {{"PoissonRatio", 0.3}}, {}, &error)
          && error == "a material needs a FreeCAD card, its Young's modulus, its thermal conductivity, its relative permittivity, its electrical conductivity, its speed of sound or its relative permeability");
    CHECK(!assignMaterial(folder, "Ghost", "Steel", &error) && error == "there is no group named Ghost");
    CHECK(!assignMaterial(folder, "Part", "Brass", &error) && error == "there is no material named Brass");
    CHECK(addFaceGroup(folder, "Top", {6}, &error));
    CHECK(!assignMaterial(folder, "Top", "Steel", &error) && error == "group Top holds no solids");
}

// The material window's choice made a material (docs/material-window.md,
// step 4): named after its card, numbered when the name is taken.
CASE(a_chosen_card_names_its_material_numbered_when_taken)
{
    Setup s;
    CHECK(freeMaterialName(s, "Steel-Generic") == "Steel-Generic");
    s.materials.push_back(Material{"Steel-Generic", {}, {}, {}, {}, {}});
    CHECK(freeMaterialName(s, "Steel-Generic") == "Steel-Generic 2");
    s.materials.push_back(Material{"Steel-Generic 2", {}, {}, {}, {}, {}});
    CHECK(freeMaterialName(s, "Steel-Generic") == "Steel-Generic 3");
}

// The first material goes on every solid (David, 2026-12-19, as COMSOL):
// on a group that holds every solid, if there is one.
CASE(the_group_of_every_solid_is_found_when_there_is_one)
{
    Setup s;
    s.groups.push_back(Group{"Top", {6}, {}, {}});
    s.groups.push_back(Group{"Lid", {}, {2}, {}});
    CHECK(groupOfEverySolid(s, 2).isEmpty());
    s.groups.push_back(Group{"Whole", {}, {2, 1}, {}});
    CHECK(groupOfEverySolid(s, 2) == "Whole");
    CHECK(groupOfEverySolid(s, 3).isEmpty());
}

// Every solid has exactly one material (David, 2026-12-19, as SolidWorks,
// Fusion, Inspire, Onshape): giving a group a material takes its solids
// from the material they had, saying so; a group given another material
// that holds solids outside this one is refused, as it cannot be split.
CASE(giving_a_group_a_material_moves_its_solids_and_says_from_where)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("box");
    QString error, note;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/freecad/box.brep", 2, &error));
    CHECK(addGroup(folder, Group{"Part", {}, {1}, {}}, &error));
    CHECK(addGroup(folder, Group{"Same", {}, {1}, {}}, &error));
    CHECK(addMaterial(folder, "Steel", {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}}, {}, &error));
    CHECK(addMaterial(folder, "Brass", {{"YoungsModulus", 100000}, {"PoissonRatio", 0.34}}, {}, &error));
    CHECK(giveMaterial(folder, "Part", "Steel", &note, &error) && note.isEmpty());
    CHECK(giveMaterial(folder, "Same", "Brass", &note, &error));
    CHECK(note == "moved from Steel (group Part)");
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.assign.size() == 1 && s.setup.assign.count("Same")
          && s.setup.assign.at("Same") == "Brass");
    CHECK(!giveMaterial(folder, "Ghost", "Brass", &note, &error) && error == "there is no group named Ghost");
}

CASE(a_material_given_part_of_a_group_leaves_the_rest_its_own)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("box");
    QString error, note;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/freecad/box.brep", 2, &error));
    // A group of two solids as a study of two parts would have it.
    QFile f(folder + "/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QJsonObject setup = root["setup"].toObject();
    QJsonObject groups = setup["groups"].toObject();
    groups["Both"] = QJsonObject{{"solids", QJsonArray{1, 2}}};
    groups["One"] = QJsonObject{{"solids", QJsonArray{1}}};
    setup["groups"] = groups;
    const QJsonObject values{{"values", QJsonObject{{"YoungsModulus", 210000}}}};
    setup["materials"] = QJsonObject{{"Steel", values}, {"Brass", values}};
    setup["assign"] = QJsonObject{{"Both", "Steel"}};
    root["setup"] = setup;
    CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(QJsonDocument(root).toJson());
    f.close();
    // The other solid of Both keeps what Both had, in a group of its own:
    // refused, two solids could not be given two materials in the window
    // (review 2026-12-26).
    CHECK(giveMaterial(folder, "One", "Brass", &note, &error) && error.isEmpty());
    {
        const Setup now = readStudy(folder, &error).setup;
        const std::map<QString, QString> given(now.assign.begin(), now.assign.end());
        CHECK(given == (std::map<QString, QString>{{"One", "Brass"}, {"Both without One", "Steel"}}));
        CHECK(now.group("Both without One") && now.group("Both without One")->solids == std::vector<int>{2});
    }
}

// Change card...: the new card in place of the old, copied into inputs/;
// values typed over the old card are dropped, as COMSOL and ANSYS replace
// a material whole, and said.
CASE(a_group_is_renamed_wherever_it_is_used)
{
    // Review 2026-12-23: wall layers and a flow's openings kept the old
    // name, and the study could no longer be read.
    QTemporaryDir dir;
    const QString folder = dir.filePath("tube");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/freecad/box.brep", 2, &error));
    CHECK(addFaceGroup(folder, "Skin", {1}, &error) && addFaceGroup(folder, "In", {2}, &error)
          && addFaceGroup(folder, "Out", {3}, &error) && addFaceGroup(folder, "Middle", {4}, &error));
    CHECK(changeStudy(folder, [](const QJsonObject &o) {
        QJsonObject root = o, setup = o["setup"].toObject();
        setup["steps"] = QJsonArray{QJsonObject{
            {"name", "Water"}, {"kind", "flow"},
            {"inlets", QJsonArray{QJsonObject{{"group", "In"}, {"speed", 1}}}},
            {"outlets", QJsonArray{QJsonObject{{"group", "Out"}}}},
            {"symmetry", QJsonArray{QJsonObject{{"group", "Middle"}}}}}};
        root["setup"] = setup;
        QJsonArray steps = root["steps"].toArray();
        for (int i = 0; i < steps.size(); ++i) {
            QJsonObject s = steps[i].toObject();
            if (s["kind"].toString() != "mesh")
                continue;
            QJsonObject p = s["parameters"].toObject();
            p["order"] = 1;
            p["layers"] = QJsonObject{{"on", QJsonArray{"Skin"}}, {"firstThickness", 0.1}};
            s["parameters"] = p;
            steps[i] = s;
        }
        root["steps"] = steps;
        return root;
    }));
    CHECK(error.isEmpty());
    for (const auto &[name, use] : std::map<QString, QString>{{"Skin", "the mesh's wall layers"}, {"In", "step Water's inlets"},
                                                              {"Out", "step Water's outlets"}, {"Middle", "step Water's symmetry"}}) {
        CHECK(!deleteGroup(folder, name, &error) && error == QString("%1 is used by %2; take that out first").arg(name, use));
        CHECK(renameGroup(folder, name, name + " new", &error) && error.isEmpty());
    }
    const Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.steps.size() == 1);
    CHECK(s.setup.steps[0].inlets[0].group == "In new" && s.setup.steps[0].outlets[0].group == "Out new");
    CHECK(s.setup.steps[0].symmetryPlanes == QStringList({"Middle new"}));
}

CASE(changing_a_materials_card_drops_the_values_typed_over_the_old_one)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("box");
    QString error;
    QStringList dropped;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/freecad/box.brep", 2, &error));
    CHECK(addMaterial(folder, "Generic", {{"YoungsModulus", 190000}},
                      QString(GF_FIXTURES) + "/materials/Steel-Generic.FCMat", &error));
    CHECK(setMaterialCard(folder, "Generic", QString(GF_FIXTURES) + "/materials/Steel-S235JR.FCMat", &dropped, &error)
          && error.isEmpty());
    CHECK(dropped == QStringList({"YoungsModulus"}));
    // The old card's plastic curve goes with it (review 2026-12-23).
    CHECK(changeStudy(folder, [](const QJsonObject &o) {
        QJsonObject root = o, setup = o["setup"].toObject(), all = setup["materials"].toObject(), m = all["Generic"].toObject();
        m["plastic"] = "inputs/old.inp";
        all["Generic"] = m;
        setup["materials"] = all;
        root["setup"] = setup;
        return root;
    }));
    CHECK(setMaterialCard(folder, "Generic", QString(GF_FIXTURES) + "/materials/Steel-S235JR.FCMat", &dropped, &error));
    CHECK(dropped == QStringList({"plastic curve"}));
    CHECK(readStudy(folder, &error).setup.material("Generic")->plastic.isEmpty());
    CHECK(QFile::exists(folder + "/inputs/Steel-S235JR.FCMat"));
    const Study s = readStudy(folder, &error);
    const Material *m = s.setup.material("Generic");
    CHECK(m && m->card == "inputs/Steel-S235JR.FCMat" && m->values.empty());
    CHECK(!setMaterialCard(folder, "Brass", QString(GF_FIXTURES) + "/materials/Steel-S235JR.FCMat", &dropped, &error)
          && error == "there is no material named Brass");
}

// A card chosen from a library keeps its link (study spec 4.3, David
// 2026-12-19): the library's key beside the study's copy. Update from the
// library puts the library's card in beside the old copy, which stays
// (tenet 10), the typed values kept; Unlink drops the link only.
CASE(a_materials_link_to_its_library_card_is_kept_updated_and_dropped)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("box");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/freecad/box.brep", 2, &error));
    const QString key = "gridforge:Standard/Metal/Steel/Steel-Generic.FCMat";
    CHECK(addMaterial(folder, "Generic", {{"PoissonRatio", 0.29}},
                      QString(GF_FIXTURES) + "/materials/Steel-Generic.FCMat", &error, key)
          && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.material("Generic") && s.setup.material("Generic")->library == key);
    // The library's card, changed since: in beside the old copy.
    QTemporaryDir lib;
    const QString newer = lib.filePath("Steel-Generic.FCMat");
    CHECK(QFile::copy(QString(GF_FIXTURES) + "/materials/Steel-S235JR.FCMat", newer));
    QString kept;
    CHECK(updateMaterialCard(folder, "Generic", newer, &kept, &error) && error.isEmpty());
    CHECK(kept == "inputs/Steel-Generic-2.FCMat");
    CHECK(QFile::exists(folder + "/inputs/Steel-Generic.FCMat") && QFile::exists(folder + "/inputs/Steel-Generic-2.FCMat"));
    s = readStudy(folder, &error);
    const Material *m = s.setup.material("Generic");
    CHECK(m && m->card == "inputs/Steel-Generic-2.FCMat" && m->library == key && m->values.count("PoissonRatio"));
    // Unlinked: the card stays, the link goes.
    CHECK(unlinkMaterial(folder, "Generic", &error) && error.isEmpty());
    s = readStudy(folder, &error);
    m = s.setup.material("Generic");
    CHECK(m && m->card == "inputs/Steel-Generic-2.FCMat" && m->library.isEmpty());
    // Changing the card sets the link to the new card's.
    QStringList dropped;
    CHECK(setMaterialCard(folder, "Generic", QString(GF_FIXTURES) + "/materials/Steel-S235JR.FCMat", &dropped, &error,
                          "gridforge:Standard/Metal/Steel/Steel-S235JR.FCMat"));
    s = readStudy(folder, &error);
    CHECK(s.setup.material("Generic")->library == "gridforge:Standard/Metal/Steel/Steel-S235JR.FCMat");
    CHECK(!unlinkMaterial(folder, "Brass", &error) && error == "there is no material named Brass");
}

// Two meshes in one study (the plate solved by two toolkits): each row
// named by its step, so they are told apart (docs/window-redesign.md,
// step 8). One mesh keeps the plain "Mesh".
// Selecting an item lights the faces it acts on (docs/window-redesign.md,
// step 9): a group's own, a support's or load's group's.
CASE(an_item_s_faces_are_those_of_its_group)
{
    QTemporaryDir dir;
    QString error;
    const Study s = readStudy(copyDogbone(dir), &error);
    const Setup &setup = s.setup;
    CHECK(facesOf(setup, "group:Fixed grip") == std::vector<int>{12});
    CHECK(facesOf(setup, "support:0") == std::vector<int>{12});    // Fixed: Fixed grip
    CHECK(facesOf(setup, "load:0:0") == std::vector<int>{6});      // Pull's displacement of Pulled grip
    CHECK(facesOf(setup, "group:Dogbone").empty());                 // solids, no faces
    CHECK(facesOf(setup, "support:7").empty() && facesOf(setup, "load:3:0").empty());
    CHECK(facesOf(setup, "material:Measured steel").empty() && facesOf(setup, "").empty());
}

// The tree as a checklist (docs/window-redesign.md, step 7): each set-up
// item done, or missing with why, as SimScale's tree marks its own.
CASE(the_tree_marks_what_the_set_up_still_lacks)
{
    QTemporaryDir dir;
    QString error;
    Study s = readStudy(copyDogbone(dir), &error);
    auto top = [](const std::vector<OutlineItem> &items, const QString &title) {
        for (const OutlineItem &i : items)
            if (i.title == title)
                return i;
        return OutlineItem{};
    };
    std::vector<OutlineItem> o = studyOutline(s);
    for (const char *t : {"Geometry", "Materials", "Supports", "Steps"})
        CHECK(top(o, t).status == "done");
    CHECK(top(o, "Groups").status.isEmpty());  // nothing to finish
    // No material assigned.
    Study bare = s;
    bare.setup.assign.clear();
    o = studyOutline(bare);
    CHECK(top(o, "Materials").status == "missing"
          && top(o, "Materials").statusNote == "No material is assigned to a solid yet");
    // Nothing holds the part: no support, no displacement given: the
    // Supports row is there to say so.
    bare = s;
    bare.setup.supports.clear();
    bare.setup.steps[0].loads[0].kind = Load::Kind::Force;
    o = studyOutline(bare);
    CHECK(top(o, "Supports").status == "missing"
          && top(o, "Supports").statusNote == "Nothing holds the part: add a support");
    // Shaken it may hang free: said, not asked for.
    bare.setup.steps.back().kind = gf::core::kFrequencyResponse;
    bare.setup.steps.back().response = ResponseRange{20, 1500, 0.02};
    o = studyOutline(bare);
    CHECK(top(o, "Supports").status == "done" && top(o, "Supports").detail == "none: it swings free");
    // Held by the given displacement alone: nothing missing.
    bare.setup.steps[0].loads[0].kind = Load::Kind::Displacement;
    CHECK(top(studyOutline(bare), "Supports").title.isEmpty());  // no row: none in every step
    // No load in any step.
    bare = s;
    bare.setup.steps[0].loads.clear();
    o = studyOutline(bare);
    CHECK(top(o, "Steps").status == "missing" && top(o, "Steps").statusNote == "No step has a load yet");
}

CASE(two_meshes_are_named_by_their_steps_in_the_tree)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QFile f(folder + "/study.json");
    f.open(QIODevice::ReadOnly);
    QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QJsonArray steps = o["steps"].toArray();
    QJsonObject second;
    for (const QJsonValue &v : steps)
        if (v.toObject()["kind"].toString() == "mesh")
            second = v.toObject();
    second["id"] = "mesh-linear";
    QJsonObject p = second["parameters"].toObject();
    p["order"] = 1;
    second["parameters"] = p;
    steps.append(second);
    o["steps"] = steps;
    f.open(QIODevice::WriteOnly | QIODevice::Truncate);
    f.write(QJsonDocument(o).toJson());
    f.close();
    QString error;
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty());
    const QStringList got = lines(studyOutline(s));
    CHECK(got.contains("Mesh: mesh | GridForge (Netgen), largest element 3 mm, quadratic"));
    CHECK(got.contains("Mesh: mesh-linear | GridForge (Netgen), largest element 3 mm, linear"));
    QTemporaryDir plain;
    CHECK(lines(studyOutline(readStudy(copyDogbone(plain), &error))).contains(
        "Mesh | GridForge (Netgen), largest element 3 mm, quadratic"));
}

CASE(the_mesh_step_may_be_given_to_gmsh_and_its_hexahedra)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    // Gmsh: the step by the Gmsh toolkit, its parameters kept.
    CHECK(editStudy(folder, "mesh:mesh", {{"mesher", 1.0}}, &error) && error.isEmpty());
    Study s = readStudy(folder, &error);
    const StudyStep *mesh = s.stepsOf("mesh").front();
    CHECK(mesh->by == "gmsh" && mesh->parameters["maxSize"].toDouble() == 3);
    CHECK(lines(studyOutline(s)).contains("Mesh | Gmsh, largest element 3 mm, quadratic"));
    CHECK(editableFields(s, "mesh:mesh").size() == 17 && editableFields(s, "mesh:mesh")[0].value == 1.0);
    // Its hexahedra, said in the tree.
    CHECK(editStudy(folder, "mesh:mesh", {{"elements", 1.0}}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.stepsOf("mesh").front()->parameters["elements"].toString() == "hexahedra");
    CHECK(lines(studyOutline(s)).contains("Mesh | Gmsh, largest element 3 mm, quadratic, hexahedra"));
    // Back to GridForge's mesher with hexahedra asked: refused, by name.
    CHECK(!editStudy(folder, "mesh:mesh", {{"mesher", 0.0}}, &error)
          && error == "GridForge's mesher makes tetrahedra; hexahedra are Gmsh's");
    // Tetrahedra again (none: the default), then GridForge's.
    CHECK(editStudy(folder, "mesh:mesh", {{"elements", std::nullopt}}, &error));
    CHECK(editStudy(folder, "mesh:mesh", {{"mesher", 0.0}}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.stepsOf("mesh").front()->by == "gridforge" && !s.stepsOf("mesh").front()->parameters.contains("elements"));
    CHECK(!editStudy(folder, "mesh:mesh", {{"mesher", 2.0}}, &error) && error == "the mesher is 0 (GridForge) or 1 (Gmsh)");
}

// Wall layers from Properties (study spec 2.1, "layers"): the group of
// faces they go on, chosen among the study's groups of faces; how many,
// the first one's thickness and their growth. Said in the tree; refused
// by name where they cannot be.
CASE(a_mesh_steps_wall_layers_are_set_from_properties)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    Study s = readStudy(folder, &error);
    auto fields = editableFields(s, "mesh:mesh");
    CHECK(fields.size() == 17 && fields[6].name == "layersOn" && fields[6].label == "Wall layers on"
          && fields[6].choices == QStringList({"none", "Fixed grip", "Pulled grip"}) && !fields[6].value
          && fields[6].hint == "none");
    CHECK(fields.size() == 17 && fields[7].name == "layerCount" && fields[7].label == "Wall layers"
          && !fields[7].value && fields[7].hint == "3");
    CHECK(fields.size() == 17 && fields[8].name == "firstLayer" && fields[8].label == "First layer"
          && fields[8].unit == "mm" && !fields[8].value);
    CHECK(fields.size() == 17 && fields[9].name == "layerGrowth" && fields[9].label == "Layer growth"
          && !fields[9].value && fields[9].hint == "1.2");
    // The dogbone is meshed quadratic: layers need straight edges.
    CHECK(!editStudy(folder, "mesh:mesh", {{"layersOn", 2.0}, {"firstLayer", 0.2}}, &error)
          && error == "wall layers go on straight-edged tetrahedra: set the order to 1 first");
    CHECK(editStudy(folder, "mesh:mesh", {{"order", 1.0}}, &error));
    // Walls without a thickness, or a thickness without walls: refused.
    CHECK(!editStudy(folder, "mesh:mesh", {{"layersOn", 2.0}}, &error)
          && error == "wall layers need the first layer's thickness");
    CHECK(!editStudy(folder, "mesh:mesh", {{"layerCount", 4.0}}, &error)
          && error == "choose the walls first (Wall layers on)");
    CHECK(editStudy(folder, "mesh:mesh", {{"layersOn", 2.0}, {"firstLayer", 0.2}}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.step("mesh")->parameters["layers"].toObject()
          == (QJsonObject{{"on", QJsonArray{"Pulled grip"}}, {"firstThickness", 0.2}}));
    CHECK(lines(studyOutline(s)).contains("Mesh | GridForge (Netgen), largest element 3 mm, linear, "
                                          "wall layers on Pulled grip"));
    fields = editableFields(s, "mesh:mesh");
    CHECK(fields[6].value == 2.0 && fields[8].value == 0.2 && !fields[7].value);
    CHECK(editStudy(folder, "mesh:mesh", {{"layerCount", 4.0}, {"layerGrowth", 1.5}}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.step("mesh")->parameters["layers"].toObject()
          == (QJsonObject{{"on", QJsonArray{"Pulled grip"}}, {"firstThickness", 0.2}, {"count", 4}, {"growth", 1.5}}));
    // Faults by name.
    CHECK(!editStudy(folder, "mesh:mesh", {{"layerCount", 2.5}}, &error)
          && error == "the wall layers are a whole number, 1 or more");
    CHECK(!editStudy(folder, "mesh:mesh", {{"firstLayer", 0.0}}, &error)
          && error == "the first layer's thickness must be above 0");
    CHECK(!editStudy(folder, "mesh:mesh", {{"layerGrowth", -1.0}}, &error)
          && error == "the layers' growth must be above 0");
    CHECK(!editStudy(folder, "mesh:mesh", {{"layersOn", 3.0}}, &error)
          && error == "the walls are 0 (none) or one of the 2 groups of faces");
    CHECK(!editStudy(folder, "mesh:mesh", {{"order", 2.0}}, &error)
          && error == "wall layers go on straight-edged tetrahedra: set the order to 1 first");
    // None: the layers gone, all their values with them.
    CHECK(editStudy(folder, "mesh:mesh", {{"layersOn", 0.0}}, &error) && error.isEmpty());
    CHECK(!readStudy(folder, &error).step("mesh")->parameters.contains("layers"));
}

// The mesh step's finite-volume case (study spec, "finiteVolume"), chosen
// in Properties: none, the polyhedral dual or the mesh's own cells.
CASE(a_mesh_steps_finite_volume_case_is_chosen_from_properties)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    Study s = readStudy(folder, &error);
    auto fields = editableFields(s, "mesh:mesh");
    CHECK(fields.size() == 17 && fields[10].name == "finiteVolume" && fields[10].label == "Finite-volume case"
          && fields[10].choices == QStringList({"none", "polyhedral dual", "own cells"}) && !fields[10].value
          && fields[10].hint == "none");
    // The dogbone is meshed quadratic: a finite-volume mesh needs straight edges.
    CHECK(!editStudy(folder, "mesh:mesh", {{"finiteVolume", 1.0}}, &error)
          && error == "a finite-volume case is of straight-edged cells: set the order to 1 first");
    CHECK(editStudy(folder, "mesh:mesh", {{"order", 1.0}, {"finiteVolume", 1.0}}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.step("mesh")->parameters["finiteVolume"] == QJsonValue("dual"));
    CHECK(editableFields(s, "mesh:mesh")[10].value == 1.0);
    CHECK(lines(studyOutline(s)).contains("Mesh | GridForge (Netgen), largest element 3 mm, linear, "
                                          "its polyhedral dual as a finite-volume case"));
    CHECK(editStudy(folder, "mesh:mesh", {{"finiteVolume", 2.0}}, &error) && error.isEmpty());
    CHECK(readStudy(folder, &error).step("mesh")->parameters["finiteVolume"] == QJsonValue("cells"));
    CHECK(!editStudy(folder, "mesh:mesh", {{"order", 2.0}}, &error)
          && error == "a finite-volume case is of straight-edged cells: set the order to 1 first");
    CHECK(!editStudy(folder, "mesh:mesh", {{"finiteVolume", 3.0}}, &error)
          && error == "the finite-volume case is 0 (none), 1 (the polyhedral dual) or 2 (the mesh's own cells)");
    CHECK(editStudy(folder, "mesh:mesh", {{"finiteVolume", 0.0}}, &error) && error.isEmpty());
    CHECK(!readStudy(folder, &error).step("mesh")->parameters.contains("finiteVolume"));
}

// The fluid inside the part (study spec 2.1, "inside"), and the part again.
// Their faces are numbered apart, so groups of faces are not carried over.
CASE(the_fluid_inside_a_part_is_set_and_taken_back)
{
    QTemporaryDir dir;
    const QString folder = QDir(dir.path()).filePath("flange");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/step/flange.step", 2, &error));
    CHECK(setFluidInside(folder, 12, {10, 3}, &error) && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(s.step("mesh")->parameters["inside"]
          == QJsonValue(QJsonObject{{"wet", 12}, {"openings", QJsonArray{10, 3}}}));
    CHECK(lines(studyOutline(s)).join("\n").contains("the fluid inside it, from face 12, closed at faces 10, 3"));
    CHECK(setFluidInside(folder, 0, {}, &error));
    CHECK(!readStudy(folder, &error).step("mesh")->parameters.contains("inside"));
    CHECK(!setFluidInside(folder, 12, {}, &error)
          && error == "the fluid inside needs a face it touches and the flat faces around its openings");
    CHECK(addFaceGroup(folder, "Ring", {3}, &error));
    CHECK(!setFluidInside(folder, 12, {10, 3}, &error)
          && error == "the fluid's faces are numbered apart from the part's, and group Ring would come to lie on other "
                      "faces: delete it first, and make it again after");
    CHECK(!readStudy(folder, &error).step("mesh")->parameters.contains("inside"));
}

// The fluid around the part (study spec 2.1, "around"), set in Properties
// as the box's two corners, six numbers given together or none.
CASE(the_fluid_around_a_part_is_set_from_properties_as_a_box)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    Study s = readStudy(folder, &error);
    auto fields = editableFields(s, "mesh:mesh");
    const char *names[6] = {"around:x0", "around:y0", "around:z0", "around:x1", "around:y1", "around:z1"};
    const char *labels[6] = {"Fluid around, from x", "from y", "from z", "to x", "to y", "to z"};
    CHECK(fields.size() == 17);
    for (int i = 0; i < 6 && fields.size() == 17; ++i)
        CHECK(fields[11 + i].name == names[i] && fields[11 + i].label == labels[i] && fields[11 + i].unit == "mm"
              && !fields[11 + i].value && fields[11 + i].hint == (i == 0 ? "none: the part itself" : ""));
    const Edit box{{"around:x0", -10.0}, {"around:y0", -20.0}, {"around:z0", -5.0},
                   {"around:x1", 110.0}, {"around:y1", 40.0},  {"around:z1", 8.0}};
    CHECK(editStudy(folder, "mesh:mesh", box, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.step("mesh")->parameters["around"] == QJsonValue(QJsonArray{-10, -20, -5, 110, 40, 8}));
    fields = editableFields(s, "mesh:mesh");
    CHECK(fields.size() == 17 && fields[11].value == -10.0 && fields[16].value == 8.0);
    CHECK(lines(studyOutline(s)).join("\n").contains("the fluid around it, in the box -10, -20, -5 to 110, 40, 8 mm"));
    // One corner's number changed alone; the rest kept.
    CHECK(editStudy(folder, "mesh:mesh", {{"around:z1", 9.0}}, &error) && error.isEmpty());
    CHECK(readStudy(folder, &error).step("mesh")->parameters["around"]
          == QJsonValue(QJsonArray{-10, -20, -5, 110, 40, 9}));
    // Faults, refused saying what.
    CHECK(!editStudy(folder, "mesh:mesh", {{"around:x1", -20.0}}, &error)
          && error == "the fluid's box: a box is 6 numbers, its corners x0, y0, z0 and x1, y1, z1, each first below "
                      "its second");
    CHECK(!editStudy(folder, "mesh:mesh", {{"around:y0", std::nullopt}}, &error)
          && error == "the fluid's box: all six numbers, or none for the part itself");
    CHECK(!editStudy(folder, "mesh:mesh", {{"apart", 1.0}}, &error)
          && error == "the fluid around the part takes its solids joined, not kept apart");
    CHECK(!editStudy(folder, "mesh:mesh", {{"mesher", 1.0}}, &error)
          && error == "the fluid around the part is GridForge's mesher's; Gmsh does not make it");
    // All six cleared: the part itself again.
    Edit none;
    for (const char *n : names)
        none[n] = std::nullopt;
    CHECK(editStudy(folder, "mesh:mesh", none, &error) && error.isEmpty());
    CHECK(!readStudy(folder, &error).step("mesh")->parameters.contains("around"));
}

CASE(what_can_be_edited_is_offered_with_its_value_and_unit)
{
    QString error;
    const Study s = readStudy(dogbone, &error);
    auto fields = editableFields(s, "mesh:mesh");
    // Who meshes first: it says what the rest mean.
    CHECK(fields.size() == 17 && fields[0].name == "mesher" && fields[0].label == "Mesher"
          && fields[0].choices == QStringList({"GridForge (Netgen)", "Gmsh"}) && fields[0].value == 0.0);
    CHECK(fields.size() == 17 && fields[1].name == "maxSize" && fields[1].label == "Largest element"
          && fields[1].unit == "mm" && fields[1].value == 3.0);
    CHECK(fields.size() == 17 && fields[2].name == "order" && fields[2].value == 2.0);
    CHECK(fields.size() == 17 && fields[3].name == "elements" && fields[3].label == "Elements"
          && fields[3].choices == QStringList({"tetrahedra", "hexahedra"}) && !fields[3].value
          && fields[3].hint == "tetrahedra");
    // Not given in the study: blank, saying the default.
    CHECK(fields.size() == 17 && fields[4].name == "throughWall" && fields[4].label == "Elements through a wall"
          && !fields[4].value && fields[4].hint == "2");
    CHECK(fields.size() == 17 && fields[5].name == "apart" && !fields[5].value && fields[5].hint == "automatic: joined");
    fields = editableFields(s, "load:0:0");  // Displacement: Pulled grip, x 1.5, y 0, z 0
    CHECK(fields.size() == 3 && fields[0].name == "x" && fields[0].value == 1.5 && fields[0].unit == "mm");
    CHECK(fields.size() == 3 && fields[2].name == "z" && fields[2].value == 0.0);
    fields = editableFields(s, "material:Measured steel");
    CHECK(fields.size() == 3 && fields[0].name == "YoungsModulus" && !fields[0].value
          && fields[0].hint == "199900 MPa in tensense-ro.FCMat" && fields[0].unit == "MPa");
    CHECK(fields.size() == 3 && fields[1].name == "PoissonRatio" && fields[1].value == 0.3);
    // The card's value where it would be typed over, or that it has none
    // (docs/material-window.md, fault 1 of the old form).
    CHECK(fields.size() == 3 && fields[2].name == "Density" && fields[2].hint == "not in tensense-ro.FCMat");
    CHECK(editableFields(s, "group:Dogbone").empty());  // not editable here (yet)
}

CASE(an_edit_is_written_to_the_study_and_read_back)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    CHECK(editStudy(folder, "load:0:0", {{"x", 2.0}, {"y", std::nullopt}}, &error) && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.steps[0].loads[0].displacement.x == 2.0);
    CHECK(!s.setup.steps[0].loads[0].displacement.y);  // removed: free
    CHECK(s.setup.steps[0].loads[0].displacement.z == 0.0);
    CHECK(editStudy(folder, "mesh:mesh", {{"maxSize", 2.5}}, &error));
    CHECK(readStudy(folder, &error).step("mesh")->parameters["maxSize"].toDouble() == 2.5);
    CHECK(editStudy(folder, "mesh:mesh", {{"throughWall", 3.0}}, &error));
    CHECK(readStudy(folder, &error).step("mesh")->parameters["throughWall"].toInt() == 3);
    CHECK(editStudy(folder, "material:Measured steel", {{"YoungsModulus", 205000.0}}, &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.material("Measured steel")->values.at("YoungsModulus") == 205000);
}

CASE(a_step_is_added_and_its_increments_and_choices_edited)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    // Added after the last, static, with the last one's outputs.
    CHECK(addStep(folder, "Release", &error) && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.steps.size() == 2);
    if (s.setup.steps.size() != 2)
        return;
    CHECK(s.setup.steps[1].name == "Release" && s.setup.steps[1].kind == "static"
          && s.setup.steps[1].output == s.setup.steps[0].output && s.setup.steps[1].loads.empty()
          && !s.setup.steps[1].replace);
    CHECK(!addStep(folder, "Pull", &error) && error == "there is a step named Pull already");
    CHECK(!addStep(folder, " ", &error) && error == "a step needs a name");

    // Its increments, blank for the solver's own; whether it replaces;
    // large displacements, automatic (on here: the steel is plastic).
    auto fields = editableFields(s, "step:1");
    QStringList names;
    for (const EditableField &f : fields)
        names << f.name;
    CHECK(names == QStringList({"initial", "period", "min", "max", "replace", "nonlinear geometry"}));
    if (fields.size() != 6)
        return;
    CHECK(fields[0].label == "First increment" && !fields[0].value && fields[0].hint == "the solver's own"
          && fields[0].unit == "s" && fields[0].choices.isEmpty());
    CHECK(fields[1].label == "Step time" && fields[1].hint == "1");
    CHECK(fields[4].label == "Replaces what came before" && fields[4].choices == QStringList({"no", "yes"})
          && fields[4].value == 0.0);
    CHECK(fields[5].label == "Large displacements" && fields[5].choices == QStringList({"off", "on"})
          && !fields[5].value && fields[5].hint == "automatic: on, Measured steel is plastic");

    CHECK(editStudy(folder, "step:1", {{"initial", 0.1}, {"max", 0.2}, {"replace", 1.0}, {"nonlinear geometry", 1.0}},
                    &error)
          && error.isEmpty());
    s = readStudy(folder, &error);
    const AnalysisStep &st = s.setup.steps[1];
    CHECK(st.replace && st.nonlinearGeometry == true && st.increments.initial == 0.1 && st.increments.max == 0.2
          && !st.increments.period);
    CHECK(lines(studyOutline(s)).contains("  Release | static, large displacements, replaces what came before"));
    // Back: no longer replacing (the key goes), automatic again, the solver's increments.
    CHECK(editStudy(folder, "step:1",
                    {{"replace", 0.0}, {"nonlinear geometry", std::nullopt}, {"initial", std::nullopt}, {"max", std::nullopt}},
                    &error));
    s = readStudy(folder, &error);
    CHECK(!s.setup.steps[1].replace && !s.setup.steps[1].nonlinearGeometry && !s.setup.steps[1].increments.initial);
    QFile f(folder + "/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    const QJsonObject release = QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject()["steps"].toArray()[1].toObject();
    f.close();  // Windows replaces no file that is open (the buckling step below was refused there)
    CHECK(!release.contains("replace") && !release.contains("nonlinear geometry") && !release.contains("increments"));
    // A buckling step: added last, offering its modes alone.
    CHECK(addStep(folder, "Buckle", &error, "buckle") && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.setup.steps.size() == 3 && s.setup.steps[2].kind == "buckle" && s.setup.steps[2].modes == 1);
    const auto buckleFields = editableFields(s, "step:2");
    CHECK(buckleFields.size() == 2 && buckleFields[0].name == "modes" && buckleFields[0].label == "Modes"
          && buckleFields[0].value == 1.0 && buckleFields[0].unit.isEmpty());
    CHECK(editStudy(folder, "step:2", {{"modes", 3.0}}, &error) && error.isEmpty());
    CHECK(readStudy(folder, &error).setup.steps[2].modes == 3);
    CHECK(!editStudy(folder, "step:2", {{"modes", 0.0}}, &error) && error.startsWith("setup.steps[2].modes: 0;"));
    CHECK(!editStudy(folder, "step:2", {{"initial", 0.1}}, &error) && error == "step:2 has no initial to edit");
    CHECK(!addStep(folder, "After", &error) && error.startsWith("setup.steps[2]: a buckling step is the last step"));
    CHECK(!addStep(folder, "Other", &error, "modal") && error == "a step is static, buckle, frequency, frequency response, response over time, impact, flow, heat, electric field, electric current, magnetic field, acoustic resonance, piezoelectric, piezoelectric resonance or thermal stress, not modal");
    CHECK(deleteStep(folder, 2, &error));
    // A frequency step: ten modes to start with, its shapes the one
    // output, and its modes the one thing to edit.
    CHECK(addStep(folder, "Ring", &error, "frequency") && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.setup.steps.size() == 3 && s.setup.steps[2].kind == "frequency" && s.setup.steps[2].modes == 10
          && s.setup.steps[2].output == QStringList{"displacement"});
    const auto ringFields = editableFields(s, "step:2");
    CHECK(ringFields.size() == 4 && ringFields[3].name == "preload" && ringFields[3].value == 0.0 && ringFields[1].name == "from" && !ringFields[1].value && ringFields[0].name == "modes" && ringFields[0].value == 10.0);
    CHECK(editStudy(folder, "step:2", {{"modes", 4.0}}, &error) && readStudy(folder, &error).setup.steps[2].modes == 4);
    CHECK(editStudy(folder, "step:2", {{"preload", 1.0}}, &error) && readStudy(folder, &error).setup.steps[2].preload);
    CHECK(!editStudy(folder, "step:2", {{"initial", 1.0}}, &error) && error == "step:2 has no initial to edit");
    // Both ends of its range at once, and one taken away again.
    CHECK(editStudy(folder, "step:2", {{"from", 100.0}, {"to", 500.0}}, &error));
    CHECK(editableFields(readStudy(folder, &error), "step:2")[2].value == 500.0);
    CHECK(editStudy(folder, "step:2", {{"from", std::nullopt}}, &error));
    s = readStudy(folder, &error);
    CHECK(!s.setup.steps[2].lowestFrequency && s.setup.steps[2].highestFrequency == 500.0);
    CHECK(!editStudy(folder, "step:1", {{"from", 1.0}}, &error) && error == "step:1 has no from to edit");
    CHECK(deleteStep(folder, 2, &error));
    // Refused as the study is read; a step not there.
    CHECK(!editStudy(folder, "step:1", {{"initial", -1.0}}, &error) && error.startsWith("setup.steps[1].increments"));
    CHECK(!editStudy(folder, "step:7", {{"initial", 1.0}}, &error) && error == "nothing to edit at step:7");
    CHECK(!editStudy(folder, "step:1", {{"replace", 2.0}}, &error) && error == "replace is one of 0 (no), 1 (yes)");
}

CASE(a_step_is_renamed_moved_and_deleted_with_its_loads)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    CHECK(addStep(folder, "Hold", &error) && addStep(folder, "Release", &error));
    auto names = [&] {
        QStringList out;
        for (const AnalysisStep &st : readStudy(folder, &error).setup.steps)
            out << st.name;
        return out;
    };
    CHECK(names() == QStringList({"Pull", "Hold", "Release"}));
    const size_t pullLoads = readStudy(folder, &error).setup.steps[0].loads.size();
    CHECK(pullLoads > 0);

    // Renamed, less spaces at either end; not to nothing or a name taken.
    CHECK(renameStep(folder, 1, " Dwell ", &error) && error.isEmpty());
    CHECK(names() == QStringList({"Pull", "Dwell", "Release"}));
    CHECK(!renameStep(folder, 1, "Pull", &error) && error == "there is a step named Pull already");
    CHECK(!renameStep(folder, 1, "  ", &error) && error == "a step needs a name");
    CHECK(renameStep(folder, 1, "Dwell", &error));  // its own name: nothing to change
    CHECK(!renameStep(folder, 3, "Late", &error) && error == "nothing at step:3");

    // Moved, its loads with it.
    CHECK(moveStep(folder, 0, 2, &error) && error.isEmpty());
    CHECK(names() == QStringList({"Dwell", "Release", "Pull"}));
    CHECK(readStudy(folder, &error).setup.steps[2].loads.size() == pullLoads);
    CHECK(moveStep(folder, 2, 1, &error));
    CHECK(names() == QStringList({"Dwell", "Pull", "Release"}));
    CHECK(!moveStep(folder, 1, 3, &error) && error == "step:1 cannot move to 3: the steps are 0 to 2");
    CHECK(!moveStep(folder, -1, 0, &error) && error == "nothing at step:-1");

    // Deleted, its loads with it; never the last one left.
    CHECK(deleteStep(folder, 1, &error) && error.isEmpty());
    CHECK(names() == QStringList({"Dwell", "Release"}));
    const Study s = readStudy(folder, &error);
    CHECK(s.setup.steps[0].loads.empty() && s.setup.steps[1].loads.empty());
    CHECK(deleteStep(folder, 0, &error));
    CHECK(!deleteStep(folder, 0, &error) && error == "a study needs at least one step");
    CHECK(names() == QStringList({"Release"}));
    CHECK(!deleteStep(folder, 4, &error) && error == "nothing at step:4");
}

CASE(a_contact_pair_is_added_edited_followed_by_its_groups_and_removed)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    // Added between two groups of faces, frictionless; shown after the
    // supports; the mesh then keeps touching solids apart by itself.
    CHECK(addFaceGroup(folder, "Tip", {3}, &error));
    Contact c{"Tip", "Fixed grip", 210000, {}, {}};
    CHECK(addContact(folder, c, &error) && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.contacts.size() == 1);
    QStringList got = lines(studyOutline(s));
    CHECK(got.contains("Contact"));
    CHECK(got.contains("  Tip against Fixed grip | face to face, 210000 MPa/mm, frictionless"));
    CHECK(got.indexOf("Contact") > got.indexOf("Supports | in every step") && got.indexOf("Contact") < got.indexOf("Steps"));
    CHECK(got.contains("Mesh | GridForge (Netgen), largest element 3 mm, quadratic, solids kept apart for contact"));
    // Every step now asks for the contact results.
    CHECK(s.setup.steps[0].output.contains("contact"));
    // Refused as the study is read.
    CHECK(!addContact(folder, Contact{"Pulled grip", "Dogbone", 1, {}, {}}, &error)
          && error == "setup.contact[1].between: contact is between faces; group \"Dogbone\" has none");
    CHECK(!addContact(folder, Contact{"Pulled grip", "Fixed grip", 0, {}, {}}, &error)
          && error.startsWith("setup.contact[1].stiffness: none;"));

    // Its stiffness, friction and stick slope in Properties.
    const auto fields = editableFields(s, "contact:0");
    QStringList names;
    for (const EditableField &f : fields)
        names << f.name;
    CHECK(names == QStringList({"stiffness", "friction", "stick slope", "tied", "conductance"}));
    if (fields.size() == 5) {
        CHECK(fields[4].unit == "mW/(mm^2 K)" && !fields[4].value && fields[4].hint == "none: a heat step needs it");
        CHECK(fields[0].label == "Stiffness" && fields[0].unit == "MPa/mm" && fields[0].value == 210000.0);
        CHECK(fields[1].label == "Friction coefficient" && !fields[1].value && fields[1].hint == "frictionless");
        CHECK(fields[2].label == "Stick slope" && fields[2].unit == "MPa/mm" && fields[2].hint == "ccx's own");
        CHECK(fields[3].label == "Tied" && fields[3].value == 0.0 && fields[3].choices == QStringList({"no", "yes"}));
    }
    CHECK(editStudy(folder, "contact:0", {{"friction", 0.2}, {"stiffness", 1e5}}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.setup.contacts[0].friction == 0.2 && s.setup.contacts[0].stiffness == 1e5);
    CHECK(lines(studyOutline(s)).contains("  Tip against Fixed grip | face to face, 100000 MPa/mm, friction 0.2"));
    CHECK(!editStudy(folder, "contact:0", {{"friction", std::nullopt}, {"stick slope", 5.0}}, &error)
          && error == "setup.contact[0].stick slope: given without friction");
    CHECK(!editStudy(folder, "contact:3", {{"friction", 0.1}}, &error) && error == "nothing to edit at contact:3");

    // Tied: said in the tree, offered as a choice; tied needs the stick
    // slope and takes no friction, as the study is read.
    CHECK(!editStudy(folder, "contact:0", {{"tied", 1.0}}, &error)
          && error == "setup.contact[0].friction: tied faces do not slide; a friction coefficient means nothing to them");
    CHECK(editStudy(folder, "contact:0", {{"tied", 1.0}, {"friction", std::nullopt}, {"stick slope", 1e5}}, &error)
          && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.setup.contacts[0].tied && s.setup.contacts[0].stickSlope == 1e5);
    CHECK(lines(studyOutline(s)).contains("  Tip against Fixed grip | face to face, tied, 100000 MPa/mm"));
    const auto tiedFields = editableFields(s, "contact:0");
    CHECK(tiedFields.size() == 5 && tiedFields[3].name == "tied" && tiedFields[3].label == "Tied"
          && tiedFields[3].choices == QStringList({"no", "yes"}) && tiedFields[3].value == 1.0);
    CHECK(!editStudy(folder, "contact:0", {{"tied", 2.0}}, &error) && error == "tied is one of 0 (no), 1 (yes)");
    CHECK(editStudy(folder, "contact:0", {{"tied", 0.0}, {"friction", 0.2}}, &error) && error.isEmpty());
    {
        QFile f(folder + "/study.json");
        CHECK(f.open(QIODevice::ReadOnly));
        const QJsonObject pair = QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject()["contact"].toArray()[0].toObject();
        CHECK(!pair.contains("tied"));  // untied is the default, not written
    }
    CHECK(addContact(folder, Contact{"Tip", "Fixed grip", 1e5, {}, 1e4, true}, &error) && error.isEmpty());
    CHECK(readStudy(folder, &error).setup.contacts.at(1).tied);
    CHECK(removeContact(folder, 1, &error));

    // Mortar: hard without a stiffness, offering the stiffness alone.
    {
        QTemporaryDir other;
        const QString f2 = copyDogbone(other);
        CHECK(addFaceGroup(f2, "Tip", {3}, &error));
        Contact m{"Tip", "Fixed grip", 0, {}, {}, false, true};
        CHECK(addContact(f2, m, &error) && error.isEmpty());
        const Study ms = readStudy(f2, &error);
        CHECK(ms.setup.contacts.size() == 1 && ms.setup.contacts[0].mortar && ms.setup.contacts[0].stiffness == 0);
        CHECK(lines(studyOutline(ms)).contains("  Tip against Fixed grip | mortar, hard"));
        const auto mf = editableFields(ms, "contact:0");
        CHECK(mf.size() == 2 && mf[1].name == "conductance" && mf[0].name == "stiffness" && !mf[0].value && mf[0].hint == "hard");
        CHECK(editStudy(f2, "contact:0", {{"stiffness", 2e5}}, &error) && error.isEmpty());
        CHECK(lines(studyOutline(readStudy(f2, &error))).contains("  Tip against Fixed grip | mortar, 200000 MPa/mm"));
        CHECK(!editStudy(f2, "contact:0", {{"friction", 0.2}}, &error) && error == "contact:0 has no friction to edit");
    }

    // A group renamed is renamed in the pair; one in use is not deleted.
    CHECK(renameGroup(folder, "Fixed grip", "Held grip", &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.contacts[0].independent == "Held grip");
    CHECK(!deleteGroup(folder, "Tip", &error) && error == "Tip is used by contact 1; take that out first");

    // Joined by hand: said so in the tree, and left to the deck to refuse.
    CHECK(editStudy(folder, "mesh:mesh", {{"apart", 0.0}}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(lines(studyOutline(s)).contains("Mesh | GridForge (Netgen), largest element 3 mm, quadratic, solids joined"));
    const auto mesh = editableFields(s, "mesh:mesh");
    CHECK(mesh.size() == 17 && mesh[5].name == "apart" && mesh[5].label == "Solids that touch"
          && mesh[5].choices == QStringList({"joined", "kept apart"}) && mesh[5].value == 0.0
          && mesh[5].hint == "automatic: kept apart, for contact");
    CHECK(editStudy(folder, "mesh:mesh", {{"apart", std::nullopt}}, &error));

    // Taken out: the section goes with the last pair.
    CHECK(removeContact(folder, 0, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.setup.contacts.empty() && !lines(studyOutline(s)).contains("Contact"));
    CHECK(!s.setup.steps[0].output.contains("contact"));  // nothing to ask for
    CHECK(lines(studyOutline(s)).contains("Mesh | GridForge (Netgen), largest element 3 mm, quadratic"));
    CHECK(!removeContact(folder, 0, &error) && error == "nothing at contact:0");
    QFile f(folder + "/study.json");
    CHECK(f.open(QIODevice::ReadOnly) && !QJsonDocument::fromJson(f.readAll()).object()["setup"].toObject().contains("contact"));
}

// Heat (study spec 4.11): the study's one step, kelvin in the file and
// degrees Celsius for people; never in place of loads already set.
CASE(a_heat_step_is_added_edited_and_read_in_degrees_celsius)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    CHECK(!addStep(folder, "Hot", &error, "heat")
          && error.startsWith("heat is its study's only step, and step Pull has loads or supports"));
    auto rewrite = [&](const std::function<void(QJsonObject &)> &change) {
        QFile f(folder + "/study.json");
        CHECK(f.open(QIODevice::ReadOnly));
        QJsonObject root = QJsonDocument::fromJson(f.readAll()).object(), setup = root["setup"].toObject();
        f.close();
        QJsonObject step = setup["steps"].toArray()[0].toObject();
        change(step);
        setup["steps"] = QJsonArray{step};
        root["setup"] = setup;
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QJsonDocument(root).toJson());
        f.close();
    };
    rewrite([](QJsonObject &step) { step.remove("loads"); });
    CHECK(addStep(folder, "Hot", &error, "thermal stress") && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(s.setup.steps.size() == 1 && s.setup.steps[0].kind == "thermal stress"
          && s.setup.steps[0].output.contains("temperature") && s.setup.steps[0].output.contains("stress"));
    CHECK(!addStep(folder, "After", &error) && error == "a thermal stress step is the only step of its study");
    const QString deg = QString::fromUtf8("\u00b0C");
    CHECK(lines(studyOutline(s)).contains("  Hot | thermal stress, steady, from 20 " + deg));
    CHECK(editStudy(folder, "step:0", {{"start temperature", 25.0}}, &error));
    CHECK(std::abs(readStudy(folder, &error).setup.steps[0].startTemperature - 298.15) < 1e-12);
    CHECK(!editStudy(folder, "step:0", {{"modes", 2.0}}, &error) && error == "step:0 has no modes to edit");
    // Over time and back.
    CHECK(!editStudy(folder, "step:0", {{"duration", 5.0}}, &error) && error == "step:0 is steady; it has no duration to edit");
    CHECK(editStudy(folder, "step:0", {{"over time", 1.0}}, &error));
    CHECK(editStudy(folder, "step:0", {{"duration", 60.0}, {"time step", 0.5}, {"keep every", 12.0}}, &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.steps[0].overTime && s.setup.steps[0].overTime->duration == 60 && s.setup.steps[0].overTime->keepEvery == 12);
    CHECK(lines(studyOutline(s)).contains("  Hot | thermal stress, over 60 s, from 25 " + deg));
    CHECK(editableFields(s, "step:0").size() == 6);
    // By a table: its span told, no one number to edit, and steady again its
    // largest in size.
    CHECK(!addItem(folder, "step:0", QJsonDocument::fromJson(R"({"group": "Fixed grip", "film": {"coefficient":
        [[0, 2], [30, 0]], "temperature": [[0, 293.15], [60, 353.15]]}})").object(), &error).isEmpty());
    s = readStudy(folder, &error);
    CHECK(error.isEmpty());
    CHECK(lines(studyOutline(s)).contains("    Film: Fixed grip | 0 to 2 over time, mW/(mm^2 K) to 20 to 80 over time, " + deg));
    CHECK(editableFields(s, "load:0:0").empty());
    CHECK(editStudy(folder, "step:0", {{"over time", 0.0}}, &error));
    CHECK(readStudy(folder, &error).setup.steps[0].loads[0].heat == 2 && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(!s.setup.steps[0].overTime && editableFields(s, "step:0").size() == 2);
    rewrite([](QJsonObject &step) {
        step["loads"] = QJsonDocument::fromJson(R"([{"group": "Pulled grip", "temperature": 393.15},
            {"group": "Fixed grip", "film": {"coefficient": 1, "temperature": 293.15}},
            {"group": "Fixed grip", "heat flux": 5}, {"heat source": 0.1}])").array();
    });
    s = readStudy(folder, &error);
    CHECK(error.isEmpty());
    const QStringList out = lines(studyOutline(s));
    CHECK(out.contains("    Temperature: Pulled grip | 120 " + deg));
    CHECK(out.contains("    Film: Fixed grip | 1 mW/(mm^2 K) to 20 " + deg));
    CHECK(out.contains("    Heat flux: Fixed grip | 5 mW/mm^2 in"));
    CHECK(out.contains("    Heat source: every solid | 0.1 mW/mm^3"));
    const auto held = editableFields(s, "load:0:0"), film = editableFields(s, "load:0:1");
    CHECK(held.size() == 1 && held[0].value == 120.0 && held[0].unit == deg);
    CHECK(film.size() == 2 && film[0].value == 1.0 && film[1].value == 20.0);
    CHECK(editStudy(folder, "load:0:0", {{"temperature", 80.0}}, &error)
          && editStudy(folder, "load:0:1", {{"coefficient", 2.0}}, &error)
          && editStudy(folder, "load:0:1", {{"temperature", 30.0}}, &error)
          && editStudy(folder, "load:0:2", {{"heat flux", -3.0}}, &error)
          && editStudy(folder, "load:0:3", {{"heat source", 0.2}}, &error));
    s = readStudy(folder, &error);
    const auto &l = s.setup.steps[0].loads;
    CHECK(l.size() == 4 && l[0].temperature == toKelvin(80) && l[1].heat == 2 && l[1].temperature == toKelvin(30)
          && l[2].heat == -3 && l[3].heat == 0.2);
    rewrite([](QJsonObject &step) {
        QJsonArray loads = step["loads"].toArray();
        loads[3] = QJsonObject{{"heat source", QJsonObject{{"power", 5000}}}};
        step["loads"] = loads;
    });
    CHECK(lines(studyOutline(readStudy(folder, &error))).contains("    Heat source: every solid | 5000 mW in all"));
    CHECK(editStudy(folder, "load:0:3", {{"power", 6000.0}}, &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.steps[0].loads[3].total && s.setup.steps[0].loads[3].heat == 6000);
    // Radiation, and a material's specific heat, which was shown and refused.
    rewrite([](QJsonObject &step) {
        step["loads"] = QJsonArray{QJsonObject{{"group", "Pulled grip"}, {"temperature", toKelvin(80)}},
                                   QJsonObject{{"group", "Fixed grip"},
                                               {"radiation", QJsonObject{{"emissivity", 0.8}, {"temperature", 293.15}}}}};
    });
    s = readStudy(folder, &error);
    CHECK(lines(studyOutline(s)).contains("    Radiation: Fixed grip | emissivity 0.8, to 20 " + deg));
    CHECK(editableFields(s, "load:0:1").size() == 2);
    CHECK(editStudy(folder, "load:0:1", {{"emissivity", 0.5}, {"temperature", 30.0}}, &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.steps[0].loads[1].heat == 0.5 && s.setup.steps[0].loads[1].temperature == toKelvin(30));
    CHECK(!editStudy(folder, "load:0:1", {{"emissivity", 2.0}}, &error) && error.contains("above 0, up to 1"));
    const QString material = s.setup.materials.front().name;
    CHECK(editStudy(folder, "material:" + material, {{"SpecificHeat", 4.6e8}}, &error));
    CHECK(readStudy(folder, &error).setup.materials.front().values["SpecificHeat"] == 4.6e8);
    // By temperature: typed in degrees C, no longer one number to edit, and one
    // again, the table's at 20 degrees C.
    CHECK(setValueByTemperature(folder, material, "SpecificHeat", {{0, 4.4e8}, {100, 5.4e8}}, &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.materials.front().byTemperature["SpecificHeat"]
          == (std::vector<std::array<double, 2>>{{273.15, 4.4e8}, {373.15, 5.4e8}}));
    for (const EditableField &f : editableFields(s, "material:" + material))
        CHECK(f.name != "SpecificHeat");
    CHECK(!setValueByTemperature(folder, material, "SpecificHeat", {{100, 1}, {0, 2}}, &error)
          && error.contains("each above the one before"));
    CHECK(!setValueByTemperature(folder, material, "Density", {{0, 1}, {100, 2}}, &error) && error.contains("by temperature go"));
    CHECK(setValueByTemperature(folder, material, "SpecificHeat", {}, &error));
    CHECK(std::abs(readStudy(folder, &error).setup.materials.front().values["SpecificHeat"] - 4.6e8) < 1);
    // Nothing given, nothing changed: 273.15 was added again (review
    // 2026-12-23).
    CHECK(editStudy(folder, "load:0:0", {}, &error)
          && readStudy(folder, &error).setup.steps[0].loads[0].temperature == toKelvin(80));
    CHECK(!editStudy(folder, "load:0:0", {{"temperature", -300.0}}, &error)
          && error.contains("a temperature in kelvin, above 0"));
}

CASE(a_frequency_step_reads_as_such_and_needs_no_load)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    CHECK(addStep(folder, "Ring", &error, "frequency"));
    Study s = readStudy(folder, &error);
    CHECK(lines(studyOutline(s)).contains("  Ring | natural frequencies, 10 modes"));
    // The supports hold in it; Pull's displacement is no part of it.
    bool supportHolds = false, pullGone = false;
    for (const StepTable::Row &r : stepTable(s).rows) {
        if (r.title == "Fixed: Fixed grip")
            supportHolds = r.cells.size() == 2 && !r.cells[1].text.isEmpty();
        if (r.title == "Displacement: Pulled grip")
            pullGone = r.cells.size() == 2 && !r.cells[0].text.isEmpty() && r.cells[1].text.isEmpty();
    }
    CHECK(supportHolds && pullGone);
    // Alone, it is complete: no load is asked for.
    CHECK(deleteStep(folder, 0, &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.steps.size() == 1 && loadsSet(s.setup));
    for (const OutlineItem &i : studyOutline(s))
        if (i.title == "Steps")
            CHECK(i.status == "done");
}

CASE(a_buckling_step_reads_as_such_and_keeps_no_earlier_load)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QFile f(folder + "/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QJsonObject setup = root["setup"].toObject();
    QJsonArray steps = setup["steps"].toArray();
    steps.append(QJsonDocument::fromJson(R"({"name": "Buckle", "kind": "buckle", "modes": 3,
        "loads": [{"group": "Pulled grip", "force": {"x": -1}}]})").object());
    setup["steps"] = steps;
    root["setup"] = setup;
    CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(QJsonDocument(root).toJson());
    f.close();
    QString error;
    const Study s = readStudy(folder, &error);
    CHECK(error.isEmpty());
    // Said as what it is, never with large displacements.
    CHECK(lines(studyOutline(s)).contains("  Buckle | buckling, 3 modes"));
    // The supports hold in it; Pull's displacement is no part of it
    // (ccx's *BUCKLE takes its own loads only).
    const StepTable t = stepTable(s);
    CHECK(t.steps == QStringList({"Pull", "Buckle"}));
    bool supportHolds = false, pullGone = false, ownForce = false;
    for (const StepTable::Row &r : t.rows) {
        if (r.title == "Fixed: Fixed grip")
            supportHolds = r.cells.size() == 2 && !r.cells[1].text.isEmpty();
        if (r.title == "Displacement: Pulled grip")
            pullGone = r.cells.size() == 2 && !r.cells[0].text.isEmpty() && r.cells[1].text.isEmpty();
        if (r.title == "Force: Pulled grip")
            ownForce = r.cells.size() == 2 && r.cells[0].text.isEmpty() && !r.cells[1].text.isEmpty()
                       && !r.cells[1].kept;
    }
    CHECK(supportHolds && pullGone && ownForce);

    // Two forces on one group in one step add up, so both are shown, not
    // the last alone; given anew in the next step, one stands for them
    // (review 2026-12-23).
    {
        QTemporaryDir other;
        const QString twice = copyDogbone(other);
        CHECK(changeStudy(twice, [](const QJsonObject &o) {
            QJsonObject root = o, setup = o["setup"].toObject();
            auto force = [](double x) {
                return QJsonObject{{"group", "Pulled grip"}, {"force", QJsonObject{{"x", x}}}};
            };
            setup["steps"] = QJsonArray{
                QJsonObject{{"name", "A"}, {"kind", "static"}, {"loads", QJsonArray{force(10), force(20)}}},
                QJsonObject{{"name", "B"}, {"kind", "static"}, {"loads", QJsonArray{force(5)}}}};
            root["setup"] = setup;
            return root;
        }));
        const StepTable both = stepTable(readStudy(twice, &error));
        QStringList shown;
        for (const StepTable::Row &r : both.rows)
            if (r.title.startsWith("Force: "))
                shown << r.title + "|" + r.cells[0].text + "|" + r.cells[1].text;
        CHECK(shown == QStringList({"Force: Pulled grip|x 10 N|x 5 N", "Force: Pulled grip (2)|x 20 N|"}));
        if (shown.size() != 2 || shown[0] != "Force: Pulled grip|x 10 N|x 5 N")
            std::printf("  (%s)\n", qPrintable(shown.join(" ; ")));
    }

    // Preloaded: Pull's displacement stands in it, as its preload.
    const auto fields = editableFields(s, "step:1");
    CHECK(fields.size() == 2 && fields[1].name == "preload" && fields[1].label == "Preload: the loads before it"
          && fields[1].choices == QStringList({"no", "yes"}) && fields[1].value == 0.0);
    CHECK(editStudy(folder, "step:1", {{"preload", 1.0}}, &error) && error.isEmpty());
    const Study p = readStudy(folder, &error);
    CHECK(p.setup.steps[1].preload);
    CHECK(lines(studyOutline(p)).contains("  Buckle | buckling, 3 modes, preloaded by the steps before"));
    bool preloadKept = false;
    for (const StepTable::Row &r : stepTable(p).rows)
        if (r.title == "Displacement: Pulled grip")
            preloadKept = r.cells.size() == 2 && !r.cells[1].text.isEmpty() && r.cells[1].kept;
    CHECK(preloadKept);
    CHECK(editStudy(folder, "step:1", {{"preload", 0.0}}, &error));
    QFile g(folder + "/study.json");
    CHECK(g.open(QIODevice::ReadOnly)
          && !QJsonDocument::fromJson(g.readAll()).object()["setup"].toObject()["steps"].toArray()[1].toObject().contains("preload"));
}

CASE(a_groups_faces_follow_to_their_new_numbers_signatures_and_all)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    const FaceSignature a{"plane", 600, {10, 10, 15}}, b{"plane", 300, {5, 0, 15}};
    CHECK(addFaceGroup(folder, "Pulled", {2, 3}, &error, {{2, a}, {3, b}}));
    // The same faces, numbered 6 and 2 now (a new geometry, study spec 4.2).
    CHECK(moveGroupFaces(folder, "Pulled", {{2, 6}, {3, 2}}, &error) && error.isEmpty());
    const Study s = readStudy(folder, &error);
    const Group *g = s.setup.group("Pulled");
    CHECK(g && g->faces == std::vector<int>({2, 6}));
    CHECK(g && g->signatures.size() == 2 && g->signatures.count(6) && g->signatures.at(6).area == 600
          && g->signatures.count(2) && g->signatures.at(2).area == 300);
    CHECK(!moveGroupFaces(folder, "Pulled", {{9, 1}}, &error) && error == "group Pulled has no face 9");
    // One face found at the number of another not found: that one would be
    // lost from the group (review 2026-12-23).
    CHECK(!moveGroupFaces(folder, "Pulled", {{2, 6}}, &error)
          && error == "face 2 is face 6 now, and face 6 of the group is not found on this geometry: pick the group's faces anew");
    CHECK(!moveGroupFaces(folder, "Nobody", {{2, 1}}, &error) && error == "there is no group named Nobody");
}

CASE(a_new_geometry_takes_the_place_of_the_old_which_is_kept)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    const QString fixtures = QString(GF_FIXTURES) + "/step/";
    QString error;
    // The mesh's geometry input now names the new file, copied into
    // inputs/; the old one stays where it was (tenet 10).
    CHECK(replaceGeometry(folder, fixtures + "boxhole.step", &error) && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(s.step("part") && s.step("part")->file == "inputs/boxhole.step");
    CHECK(QFile::exists(folder + "/inputs/boxhole.step") && QFile::exists(folder + "/dogbone.step"));
    // Again, the same file: taken as it is, no copy beside it.
    CHECK(replaceGeometry(folder, fixtures + "boxhole.step", &error));
    CHECK(readStudy(folder, &error).step("part")->file == "inputs/boxhole.step");
    CHECK(!QFile::exists(folder + "/inputs/boxhole-2.step"));
    // Another file of the same name: beside it, never over it.
    QTemporaryDir other;
    CHECK(QFile::copy(fixtures + "box.step", other.filePath("boxhole.step")));
    CHECK(replaceGeometry(folder, other.filePath("boxhole.step"), &error));
    CHECK(readStudy(folder, &error).step("part")->file == "inputs/boxhole-2.step");
    QFile kept(folder + "/inputs/boxhole.step"), fresh(fixtures + "boxhole.step");
    CHECK(kept.open(QIODevice::ReadOnly) && fresh.open(QIODevice::ReadOnly) && kept.readAll() == fresh.readAll());
    // Refused: no such file; not a geometry.
    CHECK(!replaceGeometry(folder, fixtures + "none.step", &error) && error.startsWith("cannot read"));
    CHECK(!replaceGeometry(folder, fixtures + "README.md", &error)
          && error == "README.md is not a geometry GridForge meshes (STEP or a FreeCAD .brep)");
}

CASE(a_foam_is_added_by_its_terms)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("box");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/freecad/box.brep", 2, &error));
    CHECK(addFoamMaterial(folder, "Foam", {{0.164, 8.88, 0.1}, {0.02, -2.5, 0}}, &error) && error.isEmpty());
    const Study s = readStudy(folder, &error);
    const Material *m = s.setup.material("Foam");
    CHECK(error.isEmpty() && m && m->hyperfoam.size() == 2 && m->card.isEmpty() && m->values.empty());
    CHECK(m && m->hyperfoam.size() == 2 && m->hyperfoam[0].mu == 0.164 && m->hyperfoam[1].alpha == -2.5);
    // Refused as the study would be, the file kept; a name taken.
    QFile f(folder + "/study.json");
    CHECK(f.open(QIODevice::ReadOnly));
    const QByteArray before = f.readAll();
    f.close();
    CHECK(!addFoamMaterial(folder, "Soft", {{0.164, 0, 0.1}}, &error)
          && error == "setup.materials.Soft.hyperfoam[0].alpha: 0, and alpha divides the energy; it cannot be 0");
    CHECK(!addFoamMaterial(folder, "Soft", {}, &error) && error == "setup.materials.Soft.hyperfoam: 1 to 3 terms, not 0");
    CHECK(!addFoamMaterial(folder, "Foam", {{1, 2, 0}}, &error) && error == "there is a material named Foam already");
    CHECK(!addFoamMaterial(folder, " ", {{1, 2, 0}}, &error) && error == "a material needs a name");
    CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == before);
}

CASE(a_foams_terms_are_offered_and_edited)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QFile f(QDir(folder).filePath("study.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QJsonObject setup = root["setup"].toObject(), materials = setup["materials"].toObject();
    materials["Measured steel"] = QJsonDocument::fromJson(R"({"hyperfoam": [{"mu": 0.164, "alpha": 8.88, "nu": 0.1},
        {"mu": 0.02, "alpha": -2.5, "nu": 0}]})").object();
    setup["materials"] = materials;
    root["setup"] = setup;
    CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(QJsonDocument(root).toJson()) > 0);
    f.close();

    QString error;
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty());
    // In the tree: the foam, and its steps with large displacements (ccx
    // solves a foam with them on).
    const QStringList tree = lines(studyOutline(s));
    CHECK(tree.contains("  Measured steel | values in the study, hyperfoam of 2 terms"));
    CHECK(tree.contains("  Pull | static, large displacements"));
    // Each term's mu, alpha and nu, then the density; no Young's modulus.
    const auto fields = editableFields(s, "material:Measured steel");
    QStringList names;
    for (const EditableField &e : fields)
        names << e.name;
    CHECK(names == QStringList({"mu1", "alpha1", "nu1", "mu2", "alpha2", "nu2", "Density"}));
    CHECK(fields.size() == 7 && fields[0].label == "mu, term 1" && fields[0].unit == "MPa" && fields[0].value == 0.164);
    CHECK(fields.size() == 7 && fields[4].label == "alpha, term 2" && fields[4].unit.isEmpty()
          && fields[4].value == -2.5);
    CHECK(fields.size() == 7 && fields[5].label == "nu, term 2" && fields[5].value == 0.0);

    CHECK(editStudy(folder, "material:Measured steel", {{"alpha2", -3.0}, {"Density", 3e-11}}, &error));
    s = readStudy(folder, &error);
    const Material *m = s.setup.material("Measured steel");
    CHECK(error.isEmpty() && m && m->hyperfoam.size() == 2 && m->hyperfoam[1].alpha == -3
          && m->hyperfoam[0].mu == 0.164 && m->values.at("Density") == 3e-11);
    // Not a term it has, nor an elastic value; checked as the study is.
    CHECK(!editStudy(folder, "material:Measured steel", {{"mu3", 1.0}}, &error)
          && error == "material:Measured steel has no mu3 to edit");
    CHECK(!editStudy(folder, "material:Measured steel", {{"YoungsModulus", 1.0}}, &error)
          && error == "material:Measured steel has no YoungsModulus to edit");
    CHECK(!editStudy(folder, "material:Measured steel", {{"nu1", 0.5}}, &error)
          && error == "setup.materials.Measured steel.hyperfoam[0].nu: 0.5; a Poisson's ratio lies above -1 and below 0.5");
}

// A card that inherits takes its parent into the study with it: its density
// and Poisson's ratio were lost, and the solve stopped (review 2026-12-23).
CASE(a_card_that_inherits_brings_its_parent_into_the_study)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir), root = QString(GF_FIXTURES) + "/material-library";
    const std::vector<LibraryFolder> folders{{"Built-in", root + "/builtin"}, {"Mine", root + "/user"}};
    const QString child = root + "/user/Mine/My-S235.FCMat";
    // Only the parent that gives values: S235JR's own gives colors.
    const QStringList parents = parentCards(folders, child);
    CHECK(parents.size() == 1 && parents.value(0).endsWith("/Steel-S235JR.FCMat"));
    CHECK(parentCards(folders, parents.value(0)).isEmpty());
    QString error;
    CHECK(addMaterial(folder, "Mine", {}, child, &error, {}, parents) && error.isEmpty());
    Study s = readStudy(folder, &error);
    const Material *m = s.setup.material("Mine");
    CHECK(m && m->parents == QStringList{"inputs/Steel-S235JR.FCMat"});
    CHECK(fillFromCards(s.setup, folder, &error) && error.isEmpty());
    m = s.setup.material("Mine");
    CHECK(m && m->values.count("Density") && std::abs(m->values.at("Density") - 7.8e-9) < 1e-20);
    CHECK(m && m->values.count("YoungsModulus") && m->values.at("YoungsModulus") == 205000);  // its own
    CHECK(m && m->source.count("Density")
          && m->source.at("Density") == "7800 kg/m^3 in Steel-S235JR.FCMat, which My-S235.FCMat inherits");
    // Another card in its place leaves no parent behind; and back again.
    QStringList dropped;
    CHECK(setMaterialCard(folder, "Mine", parents.value(0), &dropped, &error)
          && readStudy(folder, &error).setup.material("Mine")->parents.isEmpty());
    CHECK(setMaterialCard(folder, "Mine", child, &dropped, &error, {}, parents)
          && readStudy(folder, &error).setup.material("Mine")->parents.size() == 1);
}

CASE(an_edit_the_study_cannot_take_is_refused_and_the_file_kept)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QFile f(QDir(folder).filePath("study.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QByteArray before = f.readAll();
    f.close();
    QString error;
    CHECK(!editStudy(folder, "mesh:mesh", {{"maxSize", -1.0}}, &error));
    CHECK(error == "the largest element must be above 0");
    CHECK(!editStudy(folder, "mesh:mesh", {{"order", 3.0}}, &error));
    CHECK(!editStudy(folder, "mesh:mesh", {{"order", 1.5}}, &error));  // taken, and refused by the mesher only
    CHECK(error == "the order is 1 or 2");
    CHECK(!editStudy(folder, "mesh:mesh", {{"throughWall", -1.0}}, &error));
    CHECK(error == "the elements through a wall are a whole number, 0 or more (0: none added)");
    CHECK(!editStudy(folder, "mesh:mesh", {{"throughWall", 1.5}}, &error));
    CHECK(error == "the elements through a wall are a whole number, 0 or more (0: none added)");
    CHECK(!editStudy(folder, "load:0:9", {{"x", 1.0}}, &error));
    CHECK(error == "nothing to edit at load:0:9");
    CHECK(!editStudy(folder, "load:0:0", {{"w", 1.0}}, &error));
    CHECK(error == "load:0:0 has no w to edit");
    CHECK(f.open(QIODevice::ReadOnly));
    CHECK(f.readAll() == before);
}

CASE(picked_faces_become_a_named_group_in_the_study)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    // Picked in any order, a face twice: kept once each, in order.
    CHECK(addFaceGroup(folder, "  Grip faces ", {7, 3, 7}, &error) && error.isEmpty());
    const Study s = readStudy(folder, &error);
    const Group *g = s.setup.group("Grip faces");
    CHECK(error.isEmpty() && g && g->faces == std::vector<int>({3, 7}) && g->solids.empty());
    CHECK(s.setup.group("Fixed grip") && s.setup.group("Fixed grip")->faces == std::vector<int>({12}));
    CHECK(g && g->signatures.empty());  // none given: none written
    // With the faces' signatures, as the window measures them: kept for
    // the group's faces only.
    const FaceSignature seven{"cylinder", 70.28, {37.5, 7.3, 2}}, three{"plane", 80, {0, 0, 2}};
    CHECK(addFaceGroup(folder, "Signed", {7, 3}, &error, {{7, seven}, {3, three}, {9, three}}) && error.isEmpty());
    const Study t = readStudy(folder, &error);
    const Group *h = t.setup.group("Signed");
    CHECK(error.isEmpty() && h && h->signatures.size() == 2);
    if (h && h->signatures.size() == 2) {
        CHECK(h->signatures.at(7).kind == "cylinder" && h->signatures.at(7).area == 70.28
              && h->signatures.at(7).centre == seven.centre);
        CHECK(h->signatures.at(3).kind == "plane" && h->signatures.at(3).centre == three.centre);
    }
}

CASE(a_groups_faces_are_signed_again_as_they_are_now)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    const FaceSignature was{"plane", 80, {150, 0, 2}}, now{"plane", 80.5, {150.1, 0, 2}};
    CHECK(addFaceGroup(folder, "Grip", {6}, &error, {{6, was}}) && error.isEmpty());
    // Kept as they are now: the new signature replaces the old; one for a
    // face not in the group is not kept.
    CHECK(signGroup(folder, "Grip", {{6, now}, {9, was}}, &error) && error.isEmpty());
    const Study s = readStudy(folder, &error);
    const Group *g = s.setup.group("Grip");
    CHECK(error.isEmpty() && g && g->signatures.size() == 1 && g->signatures.count(6));
    if (g && g->signatures.count(6))
        CHECK(g->signatures.at(6).area == 80.5 && g->signatures.at(6).centre == now.centre);
    CHECK(!signGroup(folder, "Ghost", {{6, now}}, &error));
    CHECK(error == "there is no group named Ghost");
}

CASE(a_group_without_a_name_faces_or_a_name_of_its_own_is_refused)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QFile f(QDir(folder).filePath("study.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QByteArray before = f.readAll();
    f.close();
    QString error;
    CHECK(!addFaceGroup(folder, " ", {1}, &error));
    CHECK(error == "a group needs a name");
    CHECK(!addFaceGroup(folder, "Fixed grip", {1}, &error));
    CHECK(error == "there is a group named Fixed grip already");
    CHECK(!addFaceGroup(folder, "New", {}, &error));
    CHECK(error == "no faces picked");
    CHECK(!addFaceGroup(folder, "New", {0}, &error));
    CHECK(error == "faces are numbered from 1");
    CHECK(f.open(QIODevice::ReadOnly));
    CHECK(f.readAll() == before);
}

CASE(a_renamed_group_is_renamed_wherever_the_study_uses_it)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    CHECK(renameGroup(folder, "Pulled grip", " Moving grip ", &error) && error.isEmpty());
    const Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && !s.setup.group("Pulled grip") && s.setup.group("Moving grip"));
    CHECK(s.setup.group("Moving grip") && s.setup.group("Moving grip")->faces == std::vector<int>({6}));
    CHECK(!s.setup.steps.empty() && s.setup.steps[0].loads.size() == 1
          && s.setup.steps[0].loads[0].group == "Moving grip");
    CHECK(renameGroup(folder, "Fixed grip", "Held grip", &error));
    const Study t = readStudy(folder, &error);
    CHECK(t.setup.supports.size() == 1 && t.setup.supports[0].group == "Held grip");
    // The material assignment names groups too.
    CHECK(renameGroup(folder, "Dogbone", "Specimen", &error) && error.isEmpty());
    const Study u = readStudy(folder, &error);
    CHECK(error.isEmpty() && u.setup.assign.count("Specimen") && u.setup.assign.at("Specimen") == "Measured steel");
    CHECK(!u.setup.assign.count("Dogbone"));
}

// An edit leaves a study that opens, whatever uses what (review
// 2026-11-28: a rename or delete of a comparison's force group, and a
// comparison taken out with a test another step still links in a list,
// each wrote a study readStudy then refused). A comparison's force group
// follows its rename; its delete is refused while a comparison uses it.
CASE(an_edit_never_leaves_a_study_that_will_not_open)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error, id;
    CHECK(addFaceGroup(folder, "Gauge face", {6}, &error));
    CHECK(addComparison(folder, QString(GF_FIXTURES) + "/tensense/Zx3.vtp", "Gauge face", {{45, 0, 2}}, {{105, 0, 2}}, 1,
                        &id, &error));
    CHECK(renameGroup(folder, "Gauge face", "Force face", &error) && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.step(id) && s.step(id)->parameters["forceOn"].toString() == "Force face");
    CHECK(!deleteGroup(folder, "Force face", &error));
    CHECK(error == QString("Force face is used by comparison %1; take that out first").arg(id));
    s = readStudy(folder, &error);
    CHECK(error.isEmpty());

    // A second step taking the test's curve, linked in a list (spec 2.1):
    // the test's input step stays when the first comparison goes.
    QFile f(QDir(folder).filePath("study.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QJsonArray steps = root["steps"].toArray();
    QJsonObject second;
    for (const QJsonValue &v : steps)
        if (v.toObject()["id"].toString() == id)
            second = v.toObject();
    second["id"] = "again";
    QJsonObject inputs = second["inputs"].toObject();
    inputs["measured"] = QJsonArray{"test.file"};
    second["inputs"] = inputs;
    steps.append(second);
    root["steps"] = steps;
    CHECK(f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(root).toJson()) > 0);
    f.close();
    CHECK(readStudy(folder, &error).step("again") && error.isEmpty());
    CHECK(removeComparison(folder, id, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.step("test") && s.step("again") && !s.step(id));
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
}

// An edit writes what it changes and nothing else (tenet 10): reading a
// key through QJsonObject's operator[] adds it, null, and study.json then
// gained "supports": [] in steps that had none, "name": null in unnamed
// ones (review 2026-11-28). The dogbone's material group renamed: only its
// name changes, in groups and in assign.
CASE(an_edit_writes_only_what_it_changes)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    auto json = [&] {
        QFile f(QDir(folder).filePath("study.json"));
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    };
    QJsonObject expected = json();
    {
        QJsonObject setup = expected["setup"].toObject();
        QJsonObject groups = setup["groups"].toObject();
        groups["Specimen"] = groups.take("Dogbone");
        setup["groups"] = groups;
        QJsonObject assign = setup["assign"].toObject();
        assign["Specimen"] = assign.take("Dogbone");
        setup["assign"] = assign;
        expected["setup"] = setup;
    }
    QString error;
    CHECK(renameGroup(folder, "Dogbone", "Specimen", &error) && error.isEmpty());
    const QJsonObject after = json();
    CHECK(after == expected);
    if (after != expected)
        std::printf("  (after the rename:\n%s)\n",
                    QJsonDocument(after["setup"].toObject()["steps"].toArray()).toJson().constData());
}

// A finer mesh on a group's faces (study spec 2.1, the mesh's "refine"):
// set, changed, taken out again; carried along by a rename; a delete
// refused while the mesh uses the group.
CASE(a_group_s_finer_mesh_is_set_on_the_mesh_step)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    auto refine = [&] {
        const Study s = readStudy(folder, &error);
        const std::vector<const StudyStep *> m = s.stepsOf("mesh");
        return m.empty() ? QJsonObject() : m.front()->parameters["refine"].toObject();
    };
    CHECK(addFaceGroup(folder, "Fillet", {3}, &error));
    CHECK(setFinerMesh(folder, "Fillet", 0.5, &error) && error.isEmpty());
    CHECK(refine() == QJsonObject({{"Fillet", 0.5}}));
    CHECK(setFinerMesh(folder, "Fillet", 0.8, &error));
    CHECK(refine() == QJsonObject({{"Fillet", 0.8}}));
    CHECK(renameGroup(folder, "Fillet", "Arc", &error));
    CHECK(refine() == QJsonObject({{"Arc", 0.8}}));
    CHECK(!deleteGroup(folder, "Arc", &error));
    CHECK(error == "Arc is used by the mesh's finer size; take that out first");
    // 0 takes it out, and an empty refine with it; then it can go.
    CHECK(setFinerMesh(folder, "Arc", 0, &error));
    const Study s = readStudy(folder, &error);
    CHECK(!s.stepsOf("mesh").empty() && !s.stepsOf("mesh").front()->parameters.contains("refine"));
    CHECK(deleteGroup(folder, "Arc", &error));
    // Refused: a group of solids, one not there, a size below 0.
    CHECK(!setFinerMesh(folder, "Dogbone", 0.5, &error) && error == "Dogbone is solids; a finer mesh is set on faces");
    CHECK(!setFinerMesh(folder, "Nothing", 0.5, &error) && error == "there is no group named Nothing");
    CHECK(!setFinerMesh(folder, "Fixed grip", -1, &error) && error == "a size is above 0 (0 takes it out)");
}

CASE(the_study_tree_says_which_groups_are_meshed_finer)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    CHECK(setFinerMesh(folder, "Pulled grip", 0.5, &error));
    const QStringList got = lines(studyOutline(readStudy(folder, &error)));
    CHECK(got.contains("Mesh | GridForge (Netgen), largest element 3 mm, quadratic, finer on Pulled grip"));
    CHECK(got.contains("  Pulled grip | face 6, meshed finer: 0.5 mm"));
}

// A comparison with a test (study spec 2.1, kind "compare"): the test's
// curve brought into inputs/, an input step for it, and a compare step
// linking the solve's results and the curve, with its force group, gauge
// and the model's share. Kept, so it runs again with every solve.
CASE(a_comparison_with_a_test_is_kept_in_the_study)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error, id;
    CHECK(addComparison(folder, QString(GF_FIXTURES) + "/tensense/Zx3.vtp", "Pulled grip", {{45, 0, 2}}, {{105, 0, 2}}, 1,
                        &id, &error));
    CHECK(error.isEmpty() && id == "compare");
    CHECK(QFileInfo::exists(QDir(folder).filePath("inputs/Zx3.vtp")));
    const Study s = readStudy(folder, &error);
    CHECK(error.isEmpty());
    const StudyStep *c = s.step("compare"), *test = s.step("test");
    CHECK(test && test->kind == "input" && test->file == "inputs/Zx3.vtp");
    CHECK(c && c->kind == "compare" && c->by == "gridforge");
    if (c) {
        CHECK(c->inputs.at("results") == QStringList({"solve.results"}));
        CHECK(c->inputs.at("measured") == QStringList({"test.file"}));
        CHECK(c->parameters["forceOn"].toString() == "Pulled grip");
        CHECK(c->parameters["gauge"].toArray() == QJsonArray({QJsonArray{45, 0, 2}, QJsonArray{105, 0, 2}}));
        CHECK(c->parameters["modelShare"].toInt() == 1);
    }
    // In the tree, under Results.
    CHECK(lines(studyOutline(s)).contains("  Measured against predicted: Zx3.vtp | force on Pulled grip, "
                                          "extensometer 60 mm"));
    // A second: its own ids; changed in place; taken out with its input.
    CHECK(addComparison(folder, QString(GF_FIXTURES) + "/tensense/Zx3.vtp", "Fixed grip", {{45, 0, 2}}, {{105, 0, 2}}, 4,
                        &id, &error));
    const Study two = readStudy(folder, &error);
    CHECK(id == "compare-2" && two.step("test-2"));
    CHECK(setComparison(folder, "compare-2", "Pulled grip", {{50, 0, 2}}, {{100, 0, 2}}, 2, &error));
    const Study after = readStudy(folder, &error);
    const StudyStep *changed = after.step("compare-2");
    CHECK(changed && changed->parameters["modelShare"].toInt() == 2
          && changed->parameters["forceOn"].toString() == "Pulled grip");
    CHECK(removeComparison(folder, "compare-2", &error));
    const Study gone = readStudy(folder, &error);
    CHECK(!gone.step("compare-2") && !gone.step("test-2"));
    // Refused: a group of solids, a group not there, a share below 1.
    CHECK(!addComparison(folder, QString(GF_FIXTURES) + "/tensense/Zx3.vtp", "Dogbone", {{45, 0, 2}}, {{105, 0, 2}}, 1, &id,
                         &error)
          && error == "the force acts on a group of faces; Dogbone is solids");
    CHECK(!addComparison(folder, QString(GF_FIXTURES) + "/tensense/Zx3.vtp", "Nothing", {{45, 0, 2}}, {{105, 0, 2}}, 1, &id,
                         &error)
          && error == "there is no group named Nothing");
    CHECK(!setComparison(folder, "compare", "Pulled grip", {{45, 0, 2}}, {{105, 0, 2}}, 0, &error)
          && error == "the model's share is 1 or more (a quarter by symmetry: 4)");
}

// What readStudy refuses in a compare step, said with where.
// A study made a flow from the window (study spec 4.10, added
// 2026-12-13): its one step the flow, its mesh straight-edged, its solve
// OpenFOAM's; its inlets, outlets and planes of symmetry added, edited and
// taken out as a step's items; the tree saying what it still needs.
CASE(a_study_is_made_a_flow_and_its_inlets_and_outlets_kept_in_its_step)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("pipe");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/step/pipe.step", 1, &error) && error.isEmpty());
    CHECK(addFaceGroup(folder, "Inlet", {3}, &error) && addFaceGroup(folder, "Outlet", {2}, &error)
          && addFaceGroup(folder, "Wall", {1}, &error));
    CHECK(addStep(folder, "Flow", &error, "flow") && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.steps.size() == 1 && s.setup.steps[0].kind == "flow"
          && s.setup.steps[0].name == "Flow");
    const StudyStep *solve = s.step("solve");
    const StudyStep *mesh = s.step("mesh");
    CHECK(solve && solve->by == "openfoam" && solve->parameters["kind"] == "fluid.incompressible.steady");
    CHECK(mesh && mesh->parameters["order"].toInt() == 1);
    // Nothing asked to hold it; the flow wants its inlet first.
    auto top = [&](const char *title) -> std::optional<OutlineItem> {
        for (const OutlineItem &i : studyOutline(s))
            if (i.title == title)
                return i;
        return std::nullopt;
    };
    CHECK(!top("Supports"));
    std::optional<OutlineItem> steps = top("Steps");
    CHECK(steps && steps->status == "missing" && steps->statusNote == "The flow has no inlet yet");

    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Inlet"}, {"speed", 10}}, &error) == "inlet:0:0");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Outlet"}, {"pressure", 0}}, &error) == "outlet:0:0");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Wall"}}, &error) == "symmetry:0:0");
    s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.steps[0].inlets.size() == 1 && s.setup.steps[0].inlets[0].speed == 10
          && s.setup.steps[0].outlets.size() == 1 && s.setup.steps[0].symmetryPlanes == QStringList{"Wall"});
    CHECK(lines(studyOutline(s)).join('\n').contains("  Flow | steady flow, laminar\n"
                                                    "    Inlet: Inlet | 10 mm/s in\n"
                                                    "    Outlet: Outlet | out at 0 MPa\n"
                                                    "    Symmetry: Wall | the fluid slides along it\n"
                                                    "    Walls | every other face: the fluid still on it"));
    steps = top("Steps");
    CHECK(steps && steps->status == "done");
    CHECK(itemEntry(s.setupJson, "inlet:0:0") == (QJsonObject{{"group", "Inlet"}, {"speed", 10}}));

    // Edited and taken out as any item.
    CHECK(replaceItem(folder, "inlet:0:0", QJsonObject{{"group", "Inlet"}, {"speed", 20}}, &error) == "inlet:0:0");
    CHECK(removeItem(folder, "symmetry:0:0", &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.steps.size() == 1 && s.setup.steps[0].inlets.size() == 1);
    if (s.setup.steps.size() != 1 || s.setup.steps[0].inlets.empty())
        return;
    CHECK(s.setup.steps[0].inlets[0].speed == 20 && s.setup.steps[0].symmetryPlanes.isEmpty());
    // An outlet made an inlet moves to the inlets.
    CHECK(replaceItem(folder, "outlet:0:0", QJsonObject{{"group", "Outlet"}, {"speed", 5}}, &error) == "inlet:0:1");

    // Made turbulent, and laminar again, from its own settings: a step in
    // time has no place in a steady flow (it offered "First increment").
    s = readStudy(folder, &error);
    QStringList offered;
    for (const EditableField &f : editableFields(s, "step:0"))
        offered << f.name;
    CHECK(offered == (QStringList{"over time", "turbulence", "iterations"}));
    // Over time and back, the solve asking for the kind that is.
    CHECK(editStudy(folder, "step:0", {{"iterations", 300.0}}, &error));
    CHECK(editStudy(folder, "step:0", {{"over time", 1.0}}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.steps[0].overTime && s.setup.steps[0].overTime->duration == 1);
    CHECK(s.step("solve")->parameters["kind"] == "fluid.incompressible.transient");
    offered.clear();
    for (const EditableField &f : editableFields(s, "step:0"))
        offered << f.name;
    CHECK(offered == (QStringList{"over time", "duration", "starts from", "time step", "largest Courant number", "keep every", "turbulence"}));
    CHECK(editStudy(folder, "step:0", {{"over time", 1.0}, {"duration", 10.0}, {"time step", 0.05}, {"keep every", 2.5}}, &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.steps[0].overTime->duration == 10 && s.setup.steps[0].overTime->keepEvery == 2.5);
    CHECK(lines(studyOutline(s)).join('\n').contains("  Flow | flow over 10 s, laminar\n"));
    CHECK(!editStudy(folder, "step:0", {{"keep every", 3.0}}, &error) && error.contains("would not be kept"));
    // Turbulent over time, and back.
    CHECK(editStudy(folder, "step:0", {{"turbulence", 1.0}}, &error) && error.isEmpty());
    CHECK(lines(studyOutline(readStudy(folder, &error))).join('\n').contains("  Flow | flow over 10 s, turbulent"));
    CHECK(editStudy(folder, "step:0", {{"turbulence", 0.0}}, &error) && error.isEmpty());
    // An inlet's own table goes with the time when the flow is made steady.
    CHECK(replaceItem(folder, "inlet:0:0", QJsonObject{{"group", "Inlet"}, {"speed", 20}, {"repeats", true},
                                                       {"over time", QJsonArray{QJsonArray{0, 1}, QJsonArray{0.3, 0.5}, QJsonArray{0.8, 1}}}}, &error)
          == "inlet:0:0");
    CHECK(lines(studyOutline(readStudy(folder, &error))).join('\n').contains("Inlet: Inlet | 20 mm/s in, times a share that repeats every 0.8 s"));
    CHECK(editStudy(folder, "step:0", {{"over time", 0.0}}, &error));
    CHECK(itemEntry(readStudy(folder, &error).setupJson, "inlet:0:0") == (QJsonObject{{"group", "Inlet"}, {"speed", 20}}));
    CHECK(!editStudy(folder, "step:0", {{"duration", 3.0}}, &error) && error.contains("is steady"));
    s = readStudy(folder, &error);
    CHECK(error.isEmpty() && !s.setup.steps[0].overTime && s.setup.steps[0].iterations == 2000);
    CHECK(s.step("solve")->parameters["kind"] == "fluid.incompressible.steady");
    // What drives it can be varied: its inlets' speeds, its outlets'
    // pressures; the turbulence an inlet brings once there is any.
    auto varied = [&](const QString &item) {
        QStringList names;
        for (const Variable &v : studyVariables(s))
            if (v.item == item)
                names << QString("%1 %2 %3").arg(v.field).arg(v.value).arg(v.unit).trimmed();
        return names;
    };
    CHECK(varied("inlet:0:0") == QStringList{"speed 20 mm/s"});
    CHECK(varied("inlet:0:1") == QStringList{"speed 5 mm/s"});
    // And the fluid, from its card, which says so.
    const Study water = readStudy(QString(GF_EXAMPLES) + "/pipe-flow", &error);
    bool found = false;
    for (const Variable &v : studyVariables(water))
        found = found || (v.item == "material:Water" && v.field == "KinematicViscosity" && std::abs(v.value - 1.005) < 1e-9
                          && v.unit == "mm2/s" && v.fromCard);
    CHECK(found);
    CHECK(editStudy(folder, "inlet:0:1", {{"speed", 7.5}}, &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.steps[0].inlets[1].speed == 7.5 && s.setup.steps[0].inlets[1].group == "Outlet");
    CHECK(!editStudy(folder, "inlet:0:1", {{"speed", -1.0}}, &error) && error.contains("above 0"));
    CHECK(!editStudy(folder, "inlet:0:7", {{"speed", 1.0}}, &error));
    CHECK(!editStudy(folder, "inlet:0:1", {{"pressure", 1.0}}, &error));
    CHECK(editStudy(folder, "inlet:0:1", {{"speed", 5.0}}, &error));
    CHECK(editStudy(folder, "step:0", {{"turbulence", 1.0}, {"iterations", 500.0}}, &error));
    CHECK(replaceItem(folder, "inlet:0:0", QJsonObject{{"group", "Inlet"}, {"speed", 20}, {"turbulence intensity", 0.1}}, &error)
          == "inlet:0:0");
    s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.steps[0].turbulence == kOmegaSst && s.setup.steps[0].iterations == 500
          && s.setup.steps[0].inlets[0].turbulenceIntensity == 0.1);
    CHECK(lines(studyOutline(s)).join('\n').contains("  Flow | steady flow, turbulent, k-omega SST\n"
                                                    "    Inlet: Inlet | 20 mm/s in, turbulence 10 %\n"));
    CHECK(!editStudy(folder, "step:0", {{"period", 1.0}}, &error) && error == "step:0 has no period to edit");
    CHECK(!editStudy(folder, "step:0", {{"turbulence", 2.0}}, &error)
          && error == "turbulence is one of 0 (laminar), 1 (k-omega SST)");
    CHECK(editStudy(folder, "step:0", {{"turbulence", 0.0}, {"iterations", std::nullopt}}, &error));
    s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.steps[0].turbulence.isEmpty() && s.setup.steps[0].iterations == 2000
          && itemEntry(s.setupJson, "inlet:0:0") == (QJsonObject{{"group", "Inlet"}, {"speed", 20}}));

    // What a flow does not take.
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Wall"}, {"fixed", true}}, &error).isEmpty()
          && error == "a flow step takes inlets, outlets and planes of symmetry, not supports or loads");
    CHECK(!addStep(folder, "More", &error) && error == "a flow is the only step of its study");
    CHECK(!addStep(folder, "Again", &error, "flow") && error == "the study is a flow already");
    QTemporaryDir other;
    const QString dogbone = copyDogbone(other);
    CHECK(!addStep(dogbone, "Flow", &error, "flow") && error == "a flow takes no supports or contact; delete them first");
}

// A study made an electric field (study spec 4.16): its one step that, its
// solve openCFS's, its mesh as it was; its potentials added, edited, varied
// and taken out as a step's items.
CASE(a_study_is_made_an_electric_field_and_its_potentials_kept_in_its_step)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("gap");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/step/pipe.step", 1, &error) && error.isEmpty());
    CHECK(addFaceGroup(folder, "Inner", {3}, &error) && addFaceGroup(folder, "Outer", {2}, &error));
    const QJsonObject meshed = readStudy(folder, &error).step("mesh")->parameters;
    CHECK(addStep(folder, "Charged", &error, "electric field") && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.steps.size() == 1 && s.setup.steps[0].kind == kElectricField && s.setup.steps[0].name == "Charged");
    if (s.setup.steps.size() != 1)
        return;
    CHECK(s.step("solve")->by == "opencfs" && s.step("solve")->parameters["kind"] == "electric.static");
    CHECK(s.step("mesh")->parameters == meshed);
    auto top = [&](const char *title) -> std::optional<OutlineItem> {
        for (const OutlineItem &i : studyOutline(s))
            if (i.title == title)
                return i;
        return std::nullopt;
    };
    CHECK(!top("Supports"));
    CHECK(top("Steps") && top("Steps")->status == "missing" && top("Steps")->statusNote == "Nothing is held at a potential yet");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Inner"}, {"potential", 1000}}, &error) == "potential:0:0");
    s = readStudy(folder, &error);
    CHECK(top("Steps")->status == "missing" && top("Steps")->statusNote == "One potential alone makes no field: hold other faces at another");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Outer"}, {"potential", 0}}, &error) == "potential:0:1");
    s = readStudy(folder, &error);
    CHECK(top("Steps")->status == "done");
    CHECK(lines(studyOutline(s)).join('\n').contains("  Charged | electric field\n"
                                                    "    Potential: Inner | 1000 V\n"
                                                    "    Potential: Outer | 0 V, ground\n"
                                                    "    Other faces | no charge on them: the field runs along them"));
    CHECK(facesOf(s.setup, "potential:0:0") == std::vector<int>{3});
    CHECK(itemEntry(s.setupJson, "potential:0:0") == (QJsonObject{{"group", "Inner"}, {"potential", 1000}}));
    const std::vector<EditableField> fields = editableFields(s, "potential:0:0");
    CHECK(fields.size() == 1 && fields[0].name == "potential" && fields[0].unit == "V" && fields[0].value == 1000);
    CHECK(editableFields(s, "step:0").empty());
    CHECK(editStudy(folder, "potential:0:0", {{"potential", 250.0}}, &error) && error.isEmpty());
    CHECK(readStudy(folder, &error).setup.steps[0].potentials[0].volts == 250);
    // What fills it, by its relative permittivity alone.
    CHECK(addMaterial(folder, "Oil", {{"RelativePermittivity", 2.2}}, {}, &error) && error.isEmpty());
    bool offered = false;
    s = readStudy(folder, &error);
    for (const EditableField &f : editableFields(s, "material:Oil"))
        offered = offered || (f.name == "RelativePermittivity" && f.label == "Relative permittivity" && f.value == 2.2);
    CHECK(offered);
    CHECK(editStudy(folder, "material:Oil", {{"RelativePermittivity", 4.0}}, &error) && error.isEmpty());
    // A group renamed or taken away is known here too.
    CHECK(!deleteGroup(folder, "Inner", &error));
    CHECK(removeItem(folder, "potential:0:1", &error));
    CHECK(readStudy(folder, &error).setup.steps[0].potentials.size() == 1);
    // What it does not take.
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Outer"}, {"fixed", true}}, &error).isEmpty()
          && error == "an electric field step takes potentials, not supports or loads");
    CHECK(!addStep(folder, "More", &error) && error == "an electric field is the only step of its study");
    CHECK(!addStep(folder, "Again", &error, "electric field") && error == "the study is an electric field already");
    QTemporaryDir other;
    const QString dogbone = copyDogbone(other);
    CHECK(!addStep(dogbone, "Field", &error, "electric field")
          && error == "an electric field takes no supports or contact; delete them first");
}

// The same for a current (study spec 4.17), its amperes added and edited.
CASE(a_study_is_made_an_electric_current_and_its_amperes_kept_in_its_step)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("bar");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/step/pipe.step", 1, &error) && error.isEmpty());
    CHECK(addFaceGroup(folder, "In", {3}, &error) && addFaceGroup(folder, "Out", {2}, &error));
    CHECK(addStep(folder, "Carrying", &error, "electric current") && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(s.step("solve")->by == "opencfs" && s.step("solve")->parameters["kind"] == "electric.current");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "In"}, {"current", 100}}, &error) == "potential:0:0");
    auto note = [&] {
        s = readStudy(folder, &error);
        for (const OutlineItem &i : studyOutline(s))
            if (i.title == "Steps")
                return i.status + ": " + i.statusNote;
        return QString();
    };
    CHECK(note() == "missing: The current has nowhere to go: hold other faces at a potential, 0 V for ground");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Out"}, {"potential", 0}}, &error) == "potential:0:1");
    CHECK(note().startsWith("done"));
    CHECK(lines(studyOutline(s)).join('\n').contains("  Carrying | electric current\n"
                                                    "    Current: In | 100 A into the part\n"
                                                    "    Potential: Out | 0 V, ground\n"
                                                    "    Other faces | insulated: no current through them"));
    const std::vector<EditableField> fields = editableFields(s, "potential:0:0");
    CHECK(fields.size() == 1 && fields[0].name == "current" && fields[0].unit == "A" && fields[0].value == 100);
    CHECK(editStudy(folder, "potential:0:0", {{"current", -20.0}}, &error) && error.isEmpty());
    CHECK(readStudy(folder, &error).setup.steps[0].potentials[0].amps == -20.0);
    CHECK(addMaterial(folder, "Copper", {{"ElectricalConductivity", 5.959e7}}, {}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    bool offered = false;
    for (const EditableField &f : editableFields(s, "material:Copper"))
        offered = offered || (f.name == "ElectricalConductivity" && f.unit == "S/m" && f.value == 5.959e7);
    CHECK(offered);
    CHECK(!addStep(folder, "Field", &error, "electric field") && error == "an electric current is the only step of its study");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Out"}, {"fixed", true}}, &error).isEmpty()
          && error == "an electric current step takes potentials and a current, not supports or loads");
}

// A magnetic field (study spec 4.19): a current's step, each material asked
// its permeability and offered a conductivity.
CASE(a_study_is_made_a_magnetic_field_and_its_current_kept_in_its_step)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("wire");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/step/pipe.step", 1, &error) && error.isEmpty());
    CHECK(addFaceGroup(folder, "In", {3}, &error) && addFaceGroup(folder, "Out", {2}, &error));
    CHECK(addStep(folder, "Around", &error, "magnetic field") && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(s.step("solve")->by == "opencfs" && s.step("solve")->parameters["kind"] == "magnetic.static");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "In"}, {"current", 100}}, &error) == "potential:0:0");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Out"}, {"potential", 0}}, &error) == "potential:0:1");
    CHECK(addMaterial(folder, "Air", {{"RelativePermeability", 1}}, {}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(lines(studyOutline(s)).join('\n').contains("  Around | magnetic field\n"
                                                    "    Current: In | 100 A into the part\n"
                                                    "    Potential: Out | 0 V, ground\n"
                                                    "    Other faces | no current and no field through them"));
    QStringList offered;
    for (const EditableField &f : editableFields(s, "material:Air"))
        offered << f.name;
    CHECK(offered.contains("RelativePermeability") && offered.contains("ElectricalConductivity") && !offered.contains("SpeedOfSound"));
    CHECK(editStudy(folder, "material:Air", {{"RelativePermeability", 1.5}, {"ElectricalConductivity", 5.0}}, &error) && error.isEmpty());
    CHECK(readStudy(folder, &error).setup.material("Air")->values.at("RelativePermeability") == 1.5);
    CHECK(!addStep(folder, "Field", &error, "electric field") && error == "a magnetic field is the only step of its study");
    CHECK(!addStep(folder, "Again", &error, "magnetic field") && error == "the study is a magnetic field already");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Out"}, {"fixed", true}}, &error).isEmpty()
          && error == "a magnetic field step takes potentials and a current, not supports or loads");
}

CASE(a_study_is_made_an_acoustic_resonance_and_its_openings_kept_in_its_step)
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("pipe");
    QString error;
    CHECK(createStudy(folder, QString(GF_FIXTURES) + "/step/pipe.step", 1, &error) && error.isEmpty());
    CHECK(addFaceGroup(folder, "Mouth", {3}, &error));
    CHECK(addStep(folder, "Ringing", &error, "acoustic resonance") && error.isEmpty());
    Study s = readStudy(folder, &error);
    CHECK(s.step("solve")->by == "opencfs" && s.step("solve")->parameters["kind"] == "acoustic.modes");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Mouth"}}, &error) == "opening:0:0");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Mouth"}, {"fixed", true}}, &error).isEmpty()
          && error == "an acoustic resonance step takes openings, not supports or loads");
    CHECK(editStudy(folder, "step:0", {{"modes", 4.0}}, &error) && error.isEmpty());
    s = readStudy(folder, &error);
    CHECK(s.setup.steps[0].modes == 4 && s.setup.steps[0].open == QStringList{"Mouth"});
    CHECK(facesOf(s.setup, "opening:0:0") == std::vector<int>{3});
    CHECK(lines(studyOutline(s)).join('\n').contains("  Ringing | acoustic resonance, the 4 lowest\n"
                                                    "    Opening: Mouth | open to the air: no sound pressure there\n"
                                                    "    Walls | every other face: rigid, all sound thrown back"));
    const std::vector<EditableField> fields = editableFields(s, "step:0");
    CHECK(fields.size() == 1 && fields[0].name == "modes" && fields[0].value == 4);
    CHECK(!editStudy(folder, "step:0", {{"preload", 1.0}}, &error));
    CHECK(addMaterial(folder, "Air", {{"SpeedOfSound", 343.0}}, {}, &error) && error.isEmpty());
    // A group renamed keeps its opening.
    CHECK(renameGroup(folder, "Mouth", "Open end", &error) && readStudy(folder, &error).setup.steps[0].open == QStringList{"Open end"});
    CHECK(!addStep(folder, "More", &error) && error == "an acoustic resonance is the only step of its study");
    CHECK(removeItem(folder, "opening:0:0", &error) && readStudy(folder, &error).setup.steps[0].open.isEmpty());
}

// What moves as an impact starts goes by its group's name too.
CASE(a_moving_part_follows_its_group)
{
    QTemporaryDir dir;
    const QString from = QString(GF_FIXTURES) + "/../../examples/colliding-bars/";
    for (const char *f : {"study.json", "bars.step", "bars.geo"})
        CHECK(QFile::copy(from + f, dir.filePath(f)));
    QFile::setPermissions(dir.filePath("study.json"), QFile::ReadOwner | QFile::WriteOwner);
    QString error;
    CHECK(!deleteGroup(dir.path(), "Hammer", &error));
    CHECK(renameGroup(dir.path(), "Hammer", "Striker", &error) && error.isEmpty());
    const Study s = readStudy(dir.path(), &error);
    CHECK(error.isEmpty() && s.setup.steps.size() == 1 && s.setup.steps[0].moving.size() == 1
          && s.setup.steps[0].moving[0].group == "Striker" && s.setup.steps[0].moving[0].velocity[0] == 1000);
    // Without its material it is the speed that holds the group.
    CHECK(deleteMaterial(dir.path(), "Steel", &error) && !deleteGroup(dir.path(), "Striker", &error)
          && error == "Striker is used by step Hit's moving parts; take that out first");
}

CASE(a_compare_step_the_study_cannot_take_is_refused)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error, id;
    CHECK(addComparison(folder, QString(GF_FIXTURES) + "/tensense/Zx3.vtp", "Pulled grip", {{45, 0, 2}}, {{105, 0, 2}}, 1,
                        &id, &error));
    auto broken = [&](const std::function<void(QJsonObject &)> &change) {
        QFile f(QDir(folder).filePath("study.json"));
        if (!f.open(QIODevice::ReadOnly))
            return QString("(unread)");
        QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        QJsonArray steps = root["steps"].toArray();
        QJsonObject c = steps.last().toObject();
        change(c);
        steps[steps.size() - 1] = c;
        root["steps"] = steps;
        QTemporaryDir other;
        QFile::copy(QDir(folder).filePath("dogbone.step"), other.filePath("dogbone.step"));
        QDir(other.path()).mkpath("inputs");
        QDir(other.path()).mkpath("materials");
        QFile::copy(QDir(folder).filePath("inputs/Zx3.vtp"), other.filePath("inputs/Zx3.vtp"));
        for (const char *m : {"materials/tensense-ro.FCMat", "materials/tensense-ro-plastic.inp"})
            QFile::copy(QDir(folder).filePath(m), other.filePath(m));
        QFile g(other.filePath("study.json"));
        if (!g.open(QIODevice::WriteOnly))
            return QString("(unwritten)");
        g.write(QJsonDocument(root).toJson());
        g.close();
        QString e;
        readStudy(other.path(), &e);
        return e;
    };
    const QString at = "steps[4]";
    CHECK(broken([](QJsonObject &c) { c["inputs"] = QJsonObject{{"results", "mesh.mesh"}, {"measured", "test.file"}}; })
          == at + ".inputs.results: a comparison takes a solve's results, and mesh is a mesh step");
    CHECK(broken([](QJsonObject &c) { c["inputs"] = QJsonObject{{"results", "solve.results"}, {"measured", "part.file"}}; })
          == at + ".inputs.measured: a comparison takes a test's curve (.vtp) or a field a camera measured (.vtu), and part's file is dogbone.step");
    CHECK(broken([](QJsonObject &c) {
              QJsonObject p = c["parameters"].toObject();
              p["forceOn"] = "Dogbone";
              c["parameters"] = p;
          })
          == at + ".parameters.forceOn: the force acts on a group of faces; Dogbone is solids");
    CHECK(broken([](QJsonObject &c) {
              QJsonObject p = c["parameters"].toObject();
              p["gauge"] = QJsonArray() << QJsonArray{1, 2, 3};
              c["parameters"] = p;
          })
          == at + ".parameters.gauge: the extensometer's two points, each [x, y, z]");
}

CASE(a_rename_or_delete_the_study_cannot_take_is_refused_and_the_file_kept)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QFile f(QDir(folder).filePath("study.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QByteArray before = f.readAll();
    f.close();
    QString error;
    CHECK(!renameGroup(folder, "Pulled grip", " ", &error));
    CHECK(error == "a group needs a name");
    CHECK(!renameGroup(folder, "Pulled grip", "Fixed grip", &error));
    CHECK(error == "there is a group named Fixed grip already");
    CHECK(!renameGroup(folder, "Nothing", "New", &error));
    CHECK(error == "there is no group named Nothing");
    // In use: said where, and kept.
    CHECK(!deleteGroup(folder, "Pulled grip", &error));
    CHECK(error == "Pulled grip is used by step Pull's displacement; take that out first");
    CHECK(!deleteGroup(folder, "Fixed grip", &error));
    CHECK(error == "Fixed grip is used by the supports; take that out first");
    CHECK(!deleteGroup(folder, "Dogbone", &error));
    CHECK(error == "Dogbone is used by the material assignment; take that out first");
    CHECK(f.open(QIODevice::ReadOnly));
    CHECK(f.readAll() == before);
}

CASE(a_group_nothing_uses_is_deleted)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    CHECK(addFaceGroup(folder, "Spare", {3}, &error));
    CHECK(deleteGroup(folder, "Spare", &error) && error.isEmpty());
    CHECK(!readStudy(folder, &error).setup.group("Spare"));
}

CASE(a_folder_without_a_study_is_said)
{
    QTemporaryDir dir;
    QString error;
    readStudy(dir.path(), &error);
    CHECK(error == "no study.json in " + dir.path());
}

CASE(a_support_or_load_from_the_form_is_added_replaced_and_removed)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    // Bending: a move along z in the step Pull, a support from the start.
    const QJsonObject bend{{"group", "Pulled grip"}, {"displacement", QJsonObject{{"z", 2}}}, {"direction", "+z"}};
    CHECK(addItem(folder, "step:0", bend, &error) == "load:0:1" && error.isEmpty());
    CHECK(addItem(folder, "supports", QJsonObject{{"group", "Fixed grip"}, {"symmetry", true}}, &error) == "support:1");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Fixed grip"}, {"fixed", true}}, &error) == "support:0:0");
    Study s = readStudy(folder, &error);
    CHECK(error.isEmpty() && s.setup.steps[0].loads.size() == 2 && s.setup.supports.size() == 2);
    if (s.setup.steps[0].loads.size() != 2 || s.setup.steps[0].supports.size() != 1)
        return;
    CHECK(s.setup.steps[0].loads[1].displacement.z == 2.0 && s.setup.steps[0].loads[1].direction);
    CHECK(s.setup.steps[0].supports.size() == 1 && s.setup.steps[0].supports[0].fixed);
    CHECK(itemEntry(s.setupJson, "load:0:1") == bend);

    // Replaced by a force: the same place.
    const QJsonObject push{{"group", "Pulled grip"}, {"force", QJsonObject{{"z", 50}}}, {"direction", "+z"}};
    CHECK(replaceItem(folder, "load:0:1", push, &error) == "load:0:1");
    s = readStudy(folder, &error);
    CHECK(s.setup.steps[0].loads.size() == 2);
    if (s.setup.steps[0].loads.size() != 2)
        return;
    CHECK(s.setup.steps[0].loads[1].kind == Load::Kind::Force && s.setup.steps[0].loads[1].vector.z == 50.0);
    // A step's displacement replaced by a fixed support moves to the step's supports.
    CHECK(replaceItem(folder, "load:0:1", QJsonObject{{"group", "Pulled grip"}, {"fixed", true}}, &error)
          == "support:0:1");
    CHECK(removeItem(folder, "support:0:1", &error) && removeItem(folder, "support:0:0", &error));
    CHECK(removeItem(folder, "support:1", &error));
    s = readStudy(folder, &error);
    CHECK(s.setup.steps[0].loads.size() == 1 && s.setup.steps[0].supports.empty() && s.setup.supports.size() == 1);

    // Refused, the file kept.
    QFile f(QDir(folder).filePath("study.json"));
    CHECK(f.open(QIODevice::ReadOnly));
    const QByteArray before = f.readAll();
    f.close();
    CHECK(addItem(folder, "supports", push, &error).isEmpty());
    CHECK(error == "a force is given in a step, not among the supports");
    CHECK(addItem(folder, "step:3", bend, &error).isEmpty() && error == "there is no step 4");
    CHECK(addItem(folder, "step:0", QJsonObject{{"group", "Ghost"}, {"fixed", true}}, &error).isEmpty());
    CHECK(error == "setup.steps[0].supports[0]: no group \"Ghost\"");
    CHECK(!removeItem(folder, "load:0:5", &error) && error == "nothing at load:0:5");
    CHECK(f.open(QIODevice::ReadOnly));
    CHECK(f.readAll() == before);
}

CASE(an_edited_number_keeps_the_direction_only_while_it_still_holds)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    const QJsonObject push{{"group", "Pulled grip"}, {"force", QJsonObject{{"z", 50}}}, {"direction", "+z"}};
    CHECK(addItem(folder, "step:0", push, &error) == "load:0:1");
    auto entry = [&] { return itemEntry(readStudy(folder, &error).setupJson, "load:0:1"); };
    // A larger force, the same way: still +z.
    CHECK(editStudy(folder, "load:0:1", {{"z", 80.0}}, &error) && entry()["direction"] == "+z");
    // Turned round: -z.
    CHECK(editStudy(folder, "load:0:1", {{"z", -80.0}}, &error) && entry()["direction"] == "-z");
    // Given a second component: no longer along an axis, so given by components.
    CHECK(editStudy(folder, "load:0:1", {{"x", 10.0}}, &error) && !entry().contains("direction"));
    // A movement along +z whose z is taken out (freed) is no longer along z.
    const QJsonObject bend{{"group", "Pulled grip"}, {"displacement", QJsonObject{{"x", 0}, {"z", 2}}}, {"direction", "+z"}};
    CHECK(replaceItem(folder, "load:0:1", bend, &error) == "load:0:1");
    CHECK(editStudy(folder, "load:0:1", {{"z", std::nullopt}}, &error) && !entry().contains("direction"));
    // A face's normal survives a change of size, not of direction.
    const QJsonObject normal{{"group", "Pulled grip"}, {"force", QJsonObject{{"x", 3}, {"z", 4}}},
                             {"direction", "outward normal of face 6"}};
    CHECK(replaceItem(folder, "load:0:1", normal, &error) == "load:0:1");
    CHECK(editStudy(folder, "load:0:1", {{"x", -6.0}, {"z", -8.0}}, &error));
    CHECK(entry()["direction"] == "inward normal of face 6");
    CHECK(editStudy(folder, "load:0:1", {{"x", 1.0}}, &error) && !entry().contains("direction"));
}

CASE(a_load_given_in_a_direction_reads_in_words)
{
    QTemporaryDir dir;
    const QString folder = copyDogbone(dir);
    QString error;
    for (const QJsonObject &e :
         {QJsonObject{{"group", "Pulled grip"}, {"displacement", QJsonObject{{"z", 2}}}, {"direction", "+z"}},
          QJsonObject{{"group", "Pulled grip"}, {"displacement", QJsonObject{{"x", 0}, {"y", 0}, {"z", -2}}}, {"direction", "-z"}},
          QJsonObject{{"group", "Pulled grip"}, {"force", QJsonObject{{"x", 30}, {"z", 40}}}, {"direction", "inward normal of face 6"}},
          QJsonObject{{"group", "Fixed grip"}, {"force", QJsonObject{{"y", 50}}}, {"direction", "along edge 14"}}})
        CHECK(!addItem(folder, "step:0", e, &error).isEmpty());
    const Study s = readStudy(folder, &error);
    const std::vector<OutlineItem> tree = studyOutline(s);
    const OutlineItem *pull = nullptr;
    for (const OutlineItem &i : tree)
        if (i.kind == "steps" && !i.children.empty())
            pull = &i.children[0];
    CHECK(pull && pull->children.size() == 5);
    if (!pull || pull->children.size() != 5)
        return;
    CHECK(pull->children[0].detail == "x 1.5, y 0, z 0 mm");  // as typed: components
    CHECK(pull->children[1].detail == "2 mm along +z, others free");
    CHECK(pull->children[2].detail == "2 mm along -z, others held");
    CHECK(pull->children[3].detail == "50 N, inward normal of face 6");
    CHECK(pull->children[4].detail == "50 N along edge 14");
    // The steps table says the same.
    const StepTable t = stepTable(s);
    bool found = false;
    for (const StepTable::Row &r : t.rows)
        found = found || (r.title == "Force: Fixed grip" && r.cells[0].text == "50 N along edge 14");
    CHECK(found);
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
