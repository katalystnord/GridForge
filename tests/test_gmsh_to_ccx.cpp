// Gmsh's meshes through CalculiX and back: the box of fixtures/gmsh,
// meshed by Gmsh 4.14.0 with hexahedra, prisms and tetrahedra of both
// orders, written to a deck by GridForge (its physical groups as the
// sets), solved by ccx 2.23 and read back. The deck around each mesh is
// written by hand (tension.inp): uniaxial tension, known by hand at every
// node whatever the elements, since the answer is linear in x, y and z
// (box-gmsh-hex8/README.md says how).
//
// A node order put wrongly into ccx's turns an element inside out (ccx
// stops on a negative Jacobian) or twists it (the answer is no longer
// uniaxial), so the hand answer is the check on each order.

#include "CellChecks.h"
#include "calculix/FrdToVtk.h"
#include "calculix/InpSets.h"
#include "calculix/DeckWriter.h"
#include "calculix/InpWriter.h"
#include "core/Job.h"
#include "core/MaterialCard.h"
#include "core/Setup.h"
#include "gmsh/GmshJob.h"
#include "mesh/Groups.h"
#include "gmsh/MshReader.h"
#include "gmsh/MshToVtk.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <vtkPointData.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <vector>

using namespace gf::calculix;
using gf::core::ResultsSeries;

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

struct Fixture {
    const char *dir;     // in fixtures/calculix, "box-gmsh-<mesh>"
    const char *mesh;    // in fixtures/gmsh, "box-<mesh>"
    const char *keyword; // the *ELEMENT type ccx is given
    int vtkCell;         // the cell the .frd reader makes of it
    int cells, nodes;    // as fixtures/gmsh/README.md counts them
};
const Fixture fixtures[] = {
    {"box-gmsh-hex8", "box-hex8", "C3D8", VTK_HEXAHEDRON, 24, 60},
    {"box-gmsh-hex20", "box-hex20", "C3D20", VTK_QUADRATIC_HEXAHEDRON, 24, 193},
    {"box-gmsh-prism6", "box-prism6", "C3D6", VTK_WEDGE, 48, 60},
    {"box-gmsh-prism15", "box-prism15", "C3D15", VTK_QUADRATIC_WEDGE, 48, 223},
    {"box-gmsh-tet10", "box-tet10", "C3D10", VTK_QUADRATIC_TETRA, 897, 1736},
};
const Fixture *now = &fixtures[0];

QString fixture(const char *file) { return QString(GF_FIXTURES) + "/calculix/" + now->dir + "/" + file; }

ResultsSeries gmshMesh(QString *error)
{
    const QString path = QString(GF_FIXTURES) + "/gmsh/" + now->mesh + "/box.msh";
    return gf::gmsh::toSeries(gf::gmsh::readMsh(path), "box.msh", error);
}

ResultsSeries results()
{
    QString e;
    ResultsSeries r = toSeries(readFrd(fixture("tension.frd")), "tension.frd", &e);
    if (!e.isEmpty())
        std::printf("  (%s/tension.frd: %s)\n", now->dir, qPrintable(e));
    return r;
}

QStringList fileLines(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).split('\n') : QStringList();
}

} // namespace

CASE(the_mesh_is_written_with_its_own_elements_and_groups)
{
    QString error;
    const ResultsSeries mesh = gmshMesh(&error);
    CHECK(error.isEmpty());
    const QString text = meshInp(mesh, &error);
    CHECK(error.isEmpty() && !text.isEmpty());
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    CHECK(text.contains(QString("*ELEMENT, TYPE=%1, ELSET=EALL\n").arg(now->keyword)));
    CHECK(text.count("*ELEMENT") == 1);
    // Every physical group as a node set; the box's as an element set too.
    for (const char *set : {"*NSET, NSET=Solid\n", "*ELSET, ELSET=Solid\n", "*NSET, NSET=Fixed\n",
                            "*NSET, NSET=Pulled\n", "*NSET, NSET=PhysicalSurface77\n", "*NSET, NSET=Edge\n",
                            "*NSET, NSET=Origin\n"})
        CHECK(text.contains(set));
}

// Off Linux a written file may part from the kept one in a number's last
// digits only (gf::test::sameFileBody); on Linux, nowhere.
CASE(a_file_off_linux_may_differ_only_in_a_numbers_last_digits)
{
    const QStringList kept{"** built 1", "*NODE", "6, 1, -437.50000000000153"},
        digits{"** built 2", "*NODE", "6, 1, -437.50000000000097"},
        number{"** built 2", "*NODE", "6, 1, -437.5000001"}, text{"** built 2", "*NODES", "6, 1, -437.50000000000153"};
    CHECK(gf::test::sameFileBody(kept, kept, true) && gf::test::sameFileBody(digits, kept, false));
    CHECK(!gf::test::sameFileBody(digits, kept, true));
    CHECK(!gf::test::sameFileBody(number, kept, false) && !gf::test::sameFileBody(text, kept, false));
    CHECK(!gf::test::sameFileBody(QStringList(kept) << "", kept, false));
    // What is 0 but for rounding, beside a 20; not beside nothing, nor a small number that is one.
    const QStringList zero{"", "2, 2.22e-15, 20, 4"}, also{"", "2, 0, 20, 4"}, small{"", "2, 2.22e-12, 20, 4"}, alone{"", "2, 2.22e-15"}, none{"", "2, 0"};
    CHECK(gf::test::sameFileBody(zero, also, false) && !gf::test::sameFileBody(zero, also, true));
    CHECK(!gf::test::sameFileBody(small, also, false) && !gf::test::sameFileBody(alone, none, false));
    CHECK(!gf::test::sameFileBody({"", "3, 0, 20, 4"}, also, false));
}

CASE(the_committed_mesh_is_what_gridforge_writes_today)
{
    // mesh.inp is GridForge's output, kept because ccx solved it; line for
    // line, all but the first (the build that wrote it).
    QString error;
    const QStringList today = meshInp(gmshMesh(&error), &error).split('\n'), kept = fileLines(fixture("mesh.inp"));
    CHECK(gf::test::sameFileBody(today, kept));
    for (qsizetype i = 1; i < std::min(today.size(), kept.size()); ++i)
        if (today[i] != kept[i]) {
            std::printf("  line %lld differs:\n    today: %s\n    kept:  %s\n", static_cast<long long>(i + 1),
                        qPrintable(today[i]), qPrintable(kept[i]));
            break;
        }
}

CASE(ccx_took_every_element_as_written)
{
    const ResultsSeries s = results();
    CHECK(s.points.size() == 1);
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    CHECK(g->GetNumberOfCells() == now->cells && g->GetNumberOfPoints() == now->nodes);
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        CHECK(g->GetCellType(c) == now->vtkCell);
    // The .frd keeps six digits of each coordinate (12.3457 for
    // 12.345678): from 10 mm up, each end and the middle 5e-5 off at
    // worst, so the middle within 1e-4 of halfway.
    CHECK(gf::test::misplacedCells(g, 1e-4) == 0);
    CHECK(std::abs(gf::test::enclosedVolume(g) - 6000) < 1e-6);
    // And said nothing of a Jacobian or anything else amiss.
    for (const QString &line : fileLines(fixture("ccx.log")))
        CHECK(!line.contains("error", Qt::CaseInsensitive) && !line.contains("warning", Qt::CaseInsensitive));
}

CASE(every_node_moves_as_by_hand)
{
    const ResultsSeries s = results();
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    vtkDataArray *u = g->GetPointData()->GetArray("DISP");
    CHECK(u);
    if (!u)
        return;
    // ux = 0.001 x, uy = -0.0003 y, uz = -0.0003 z; the .frd keeps six
    // digits (largest value 0.01, so 5e-8 at worst).
    double worst = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const auto x = gf::test::point(g, p);
        worst = std::max({worst, std::abs(u->GetComponent(p, 0) - 0.001 * x[0]),
                          std::abs(u->GetComponent(p, 1) + 0.0003 * x[1]),
                          std::abs(u->GetComponent(p, 2) + 0.0003 * x[2])});
    }
    CHECK(worst < 5e-8);
    if (worst >= 5e-8)
        std::printf("  (%s: off by %.3g)\n", now->dir, worst);
}

CASE(the_stress_is_210_in_x_and_nothing_else_everywhere)
{
    const ResultsSeries s = results();
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    vtkDataArray *stress = g->GetPointData()->GetArray("STRESS");
    CHECK(stress && stress->GetNumberOfComponents() == 6);
    if (!stress)
        return;
    double worstX = 0, worstOther = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        worstX = std::max(worstX, std::abs(stress->GetComponent(p, 0) - 210));
        for (int k = 1; k < 6; ++k)
            worstOther = std::max(worstOther, std::abs(stress->GetComponent(p, k)));
    }
    CHECK(worstX < 210e-4);
    CHECK(worstOther < 1e-3);
    if (worstX >= 210e-4 || worstOther >= 1e-3)
        std::printf("  (%s: sxx off by %.3g, others up to %.3g)\n", now->dir, worstX, worstOther);
}

CASE(the_reaction_on_the_pulled_face_is_the_hand_answer)
{
    // 210 MPa on 20 x 30 mm: 126000 N in x.
    const ResultsSeries s = results();
    const InpSets sets = readInpSets(fixture("mesh.inp"));
    const InpSet *pulled = sets.find("Pulled", true);
    CHECK(sets.ok() && pulled);
    if (s.points.empty() || !pulled)
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    vtkDataArray *force = g->GetPointData()->GetArray("FORC"), *ids = g->GetPointData()->GetArray("node id");
    CHECK(force && ids);
    if (!force || !ids)
        return;
    std::vector<bool> on(static_cast<size_t>(ids->GetRange()[1]) + 1, false);
    for (int id : pulled->ids)
        if (id >= 0 && static_cast<size_t>(id) < on.size())
            on[size_t(id)] = true;
    double fx = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p)
        if (on[static_cast<size_t>(ids->GetTuple1(p))])
            fx += force->GetComponent(p, 0);
    CHECK(std::abs(fx - 126000) < 1e-4 * 126000);
    if (std::abs(fx - 126000) >= 1e-4 * 126000)
        std::printf("  (%s: reaction %.9g)\n", now->dir, fx);
}

// --- Meshed by the Gmsh toolkit (gf-gmsh) from GridForge's geometry ----------
// The box's study set-ups (box-setup, box-pressure, box-force) solved on
// Gmsh's mesh of box.step: GridForge measured the geometry
// (geometry.json), Gmsh measured it too (measure.log) and meshed it from
// GridForge's script (mesh.geo, mesh.msh); the groups by gf_mesh's face
// numbers, the deck GridForge's. Each folder's README says how.

struct Toolkit {
    const char *dir, *job;
    int vtkCell, cells, nodes;
    const char *held;  // the face whose reaction balances the load
    double reaction;
};
const Toolkit toolkitFixtures[] = {
    {"box-gmsh-tet-tension", "tension", VTK_QUADRATIC_TETRA, 0, 0, "Pulled", 126000},
    {"box-gmsh-hex-pressure", "pressure", VTK_QUADRATIC_HEXAHEDRON, 48, 349, "Back", -126000},
    {"box-gmsh-hex-force", "force", VTK_QUADRATIC_HEXAHEDRON, 48, 349, "Back", -126000},
};
const Toolkit *kit = &toolkitFixtures[0];
std::vector<std::pair<const char *, std::function<void()>>> &kitCases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct KitRegister {
    KitRegister(const char *n, std::function<void()> f) { kitCases().push_back({n, std::move(f)}); }
};
#define KIT_CASE(name)                              \
    void name();                                    \
    static KitRegister kreg_##name(#name, name);    \
    void name()

QString kitFile(const QString &file) { return QString(GF_FIXTURES) + "/calculix/" + kit->dir + "/" + file; }
QJsonObject kitJson(const QString &file)
{
    QFile f(kitFile(file));
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}
QString kitText(const QString &file)
{
    QFile f(kitFile(file));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

KIT_CASE(gmsh_finds_every_face_edge_and_solid_where_gridforge_numbers_it)
{
    QString error;
    const gf::gmsh::Measured m = gf::gmsh::parseMeasured(kitText("measure.log"), &error);
    CHECK(error.isEmpty());
    const gf::gmsh::Matching match = gf::gmsh::match(m, kitJson("geometry.json"), &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  (%s: %s)\n", kit->dir, qPrintable(error));
    // The box: one solid, six faces, twelve edges, each found once.
    CHECK(match.solidOfVolume.size() == 1 && match.faceOfSurface.size() == 6 && match.edgeOfCurve.size() == 12);
    // By hand, from box.geo: face 1 is x = 0, 2 x = 10, 3 y = 0, 4 y = 20,
    // 5 z = 0, 6 z = 30 (fixtures/step/README.md); each Gmsh surface found
    // as the face with the centre Gmsh measured.
    const std::array<double, 3> centres[6] = {{0, 10, 15}, {10, 10, 15}, {5, 0, 15}, {5, 20, 15}, {5, 10, 0}, {5, 10, 30}};
    for (const gf::gmsh::MeasuredEntity &s : m.surfaces) {
        const auto &c = centres[match.faceOfSurface.at(s.tag) - 1];
        CHECK(std::abs(s.centre[0] - c[0]) < 1e-9 && std::abs(s.centre[1] - c[1]) < 1e-9
              && std::abs(s.centre[2] - c[2]) < 1e-9);
    }
}

KIT_CASE(the_scripts_gridforge_gave_gmsh_are_what_it_writes_today)
{
    QString error, settings;
    const gf::gmsh::Measured m = gf::gmsh::parseMeasured(kitText("measure.log"), &error);
    const QJsonObject geometry = kitJson("geometry.json");
    const gf::gmsh::Matching match = gf::gmsh::match(m, geometry, &error);
    const QString today = gf::gmsh::meshScript("../geometry/part.brep", match, geometry,
                                               kitJson("job.json")["parameters"].toObject(), &settings, &error);
    CHECK(error.isEmpty() && today == kitText("mesh.geo"));
    if (today != kitText("mesh.geo"))
        std::printf("  (%s: mesh.geo differs)\n", kit->dir);
}

// Gmsh's mesh named as gf_mesh's, the set-up's groups added: the mesh and
// the deck GridForge wrote of them, line for line but the first.
KIT_CASE(the_mesh_and_deck_are_what_gridforge_writes_today_of_gmshs_mesh)
{
    QString error;
    gf::core::ResultsSeries mesh = gf::gmsh::namedMesh(gf::gmsh::readMsh(kitFile("mesh.msh")),
                                                       kitJson("geometry.json"), {"(test)"}, &error);
    CHECK(error.isEmpty());
    gf::core::Setup setup = gf::core::readSetup(kitJson(QString(kit->job) + ".json")["setup"].toObject(), &error);
    CHECK(error.isEmpty() && gf::mesh::addGroupSets(mesh, setup, &error));
    if (!error.isEmpty()) {
        std::printf("  (%s: %s)\n", kit->dir, qPrintable(error));
        return;
    }
    // The mesh's own provenance lines differ (the build, the run); the
    // nodes, elements and sets may not.
    auto body = [](const QString &text) {
        QStringList out;
        for (const QString &l : text.split('\n'))
            if (!l.startsWith("**"))
                out << l;
        return out;
    };
    // Through the solve's job folder, as gf-study solve hands it to the
    // CalculiX toolkit (mesh/mesh.vtu, the sets as arrays).
    QTemporaryDir job;
    CHECK(gf::core::fillFromCards(setup, kitFile(""), &error)
          && gf::core::writeSolveJob(job.path(), "structural.static", setup,
                                     kitJson(QString(kit->job) + ".json")["setup"].toObject(), kitFile(""), mesh, &error));
    const gf::core::SolveJob solve = gf::core::readSolveJob(job.path(), &error);
    CHECK(error.isEmpty());
    CHECK(body(meshInp(solve.mesh, &error)) == body(kitText("mesh.inp")));
    // Every outside side says its face, as the Face<n> surfaces have them,
    // through the job's mesh.vtu (the deck loads a group's sides by it).
    int sides = 0;
    CHECK(gf::test::sidesUnsaid(solve.mesh, &sides) == 0 && sides > 0);
    const QStringList deck = analysisInp(setup, solve.mesh, "mesh.inp", &error).split('\n'),
                      kept = kitText(QString(kit->job) + ".inp").split('\n');
    CHECK(gf::test::sameFileBody(deck, kept));
    // Where they part, so a machine that writes it differently says how.
    for (qsizetype i = 1; i < std::min(deck.size(), kept.size()); ++i)
        if (deck[i] != kept[i]) {
            std::printf("  line %lld differs:\n    today: %s\n    kept:  %s\n", static_cast<long long>(i + 1),
                        qPrintable(deck[i]), qPrintable(kept[i]));
            break;
        }
}

KIT_CASE(the_box_meshed_by_gmsh_is_pulled_as_by_hand)
{
    QString e;
    const ResultsSeries s = toSeries(readFrd(kitFile(QString(kit->job) + ".frd")), "frd", &e);
    CHECK(e.isEmpty() && s.points.size() == 1);
    if (s.points.empty())
        return;
    vtkUnstructuredGrid *g = s.points.front().grid;
    if (kit->cells > 0)
        CHECK(g->GetNumberOfCells() == kit->cells && g->GetNumberOfPoints() == kit->nodes);
    for (vtkIdType c = 0; c < g->GetNumberOfCells(); ++c)
        CHECK(g->GetCellType(c) == kit->vtkCell);
    CHECK(std::abs(gf::test::enclosedVolume(g) - 6000) < 1e-6 * 6000);
    vtkDataArray *u = g->GetPointData()->GetArray("DISP"), *stress = g->GetPointData()->GetArray("STRESS");
    CHECK(u && stress);
    if (!u || !stress)
        return;
    // Uniaxial, 210 MPa: ux = 0.001 x, uy = -0.0003 y, uz = -0.0003 z
    // (the .frd's six digits); sxx 210 to 1e-4 of it.
    double worstU = 0, worstX = 0, others = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p) {
        const auto x = gf::test::point(g, p);
        worstU = std::max({worstU, std::abs(u->GetComponent(p, 0) - 0.001 * x[0]),
                           std::abs(u->GetComponent(p, 1) + 0.0003 * x[1]),
                           std::abs(u->GetComponent(p, 2) + 0.0003 * x[2])});
        worstX = std::max(worstX, std::abs(stress->GetComponent(p, 0) - 210));
        for (int k = 1; k < 6; ++k)
            others = std::max(others, std::abs(stress->GetComponent(p, k)));
    }
    CHECK(worstU < 5e-8 && worstX < 210e-4 && others < 1e-3);
    if (!(worstU < 5e-8 && worstX < 210e-4 && others < 1e-3))
        std::printf("  (%s: u off by %.3g, sxx by %.3g, others %.3g)\n", kit->dir, worstU, worstX, others);
    // The reaction on the face held, or pulled, balances the load.
    const InpSets sets = readInpSets(kitFile("mesh.inp"));
    const InpSet *held = sets.find(kit->held, true);
    vtkDataArray *force = g->GetPointData()->GetArray("FORC"), *ids = g->GetPointData()->GetArray("node id");
    CHECK(held && force && ids);
    if (!held || !force || !ids)
        return;
    std::set<int> on(held->ids.begin(), held->ids.end());
    double fx = 0;
    for (vtkIdType p = 0; p < g->GetNumberOfPoints(); ++p)
        if (on.count(int(ids->GetTuple1(p))))
            fx += force->GetComponent(p, 0);
    CHECK(std::abs(fx - kit->reaction) < 1e-4 * 126000);
    if (std::abs(fx - kit->reaction) >= 1e-4 * 126000)
        std::printf("  (%s: reaction %.9g)\n", kit->dir, fx);
}

int main()
{
    for (const Fixture &f : fixtures) {
        now = &f;
        for (auto &[name, run] : cases()) {
            const int before = failures;
            run();
            std::printf("%s %s: %s\n", failures == before ? "PASS" : "FAIL", f.dir, name);
        }
    }
    for (const Toolkit &t : toolkitFixtures) {
        kit = &t;
        for (auto &[name, run] : kitCases()) {
            const int before = failures;
            run();
            std::printf("%s %s: %s\n", failures == before ? "PASS" : "FAIL", t.dir, name);
        }
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
