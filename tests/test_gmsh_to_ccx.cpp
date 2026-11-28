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
#include "calculix/InpWriter.h"
#include "gmsh/MshReader.h"
#include "gmsh/MshToVtk.h"

#include <QFile>

#include <vtkPointData.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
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

CASE(the_committed_mesh_is_what_gridforge_writes_today)
{
    // mesh.inp is GridForge's output, kept because ccx solved it; line for
    // line, all but the first (the build that wrote it).
    QString error;
    const QStringList today = meshInp(gmshMesh(&error), &error).split('\n'), kept = fileLines(fixture("mesh.inp"));
    CHECK(today.size() == kept.size() && today.mid(1) == kept.mid(1));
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
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
