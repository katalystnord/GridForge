// The hand-off to ParaView: .frd results as VTK grids, then as .vtu files
// with a .pvd time series. The grids must keep ccx's numbers and names,
// put every node where VTK's cell definition expects it, say what was
// derived, and carry their provenance into the files.

#include "calculix/FrdToVtk.h"
#include "calculix/InpSets.h"
#include "CellChecks.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>
#include <QXmlStreamReader>

#include <vtkCell.h>
#include <vtkCellData.h>
#include <vtkDoubleArray.h>
#include <vtkFloatArray.h>
#include <vtkPoints.h>
#include <vtkCellType.h>
#include <vtkDataArray.h>
#include <vtkFieldData.h>
#include <vtkIntArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkStringArray.h>
#include <vtkCompositeDataSet.h>
#include <vtkDataAssembly.h>
#include <vtkHDFReader.h>
#include <vtkInformation.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkStreamingDemandDrivenPipeline.h>
#include <vtkXMLUnstructuredGridReader.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <vector>

using namespace gf::calculix;
using namespace gf::test;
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

QString fixture(const char *rel) { return QString(GF_FIXTURES) + "/calculix/" + rel; }

ResultsSeries convert(const char *rel, QString *error = nullptr)
{
    QString e;
    const FrdFile f = readFrd(fixture(rel));
    ResultsSeries s = toSeries(f, QFileInfo(fixture(rel)).fileName(), &e);
    if (!e.isEmpty())
        std::printf("  (%s: %s)\n", rel, qPrintable(e));
    if (error)
        *error = e;
    return s;
}

const ResultsSeries &bar()
{
    static const ResultsSeries s = convert("bar-tension/bar.frd");
    return s;
}
const ResultsSeries &cantilever()
{
    static const ResultsSeries s = convert("cantilever-te10/cantilever.frd");
    return s;
}
const ResultsSeries &increments()
{
    static const ResultsSeries s = convert("bar-increments/bar.frd");
    return s;
}

vtkUnstructuredGrid *grid(const ResultsSeries &s, size_t i = 0)
{
    return i < s.points.size() ? s.points[i].grid.Get() : nullptr;
}

// The point holding ccx's node `id` (point data "node id").
vtkIdType pointOf(vtkUnstructuredGrid *g, int id)
{
    auto *ids = g ? vtkIntArray::SafeDownCast(g->GetPointData()->GetArray("node id")) : nullptr;
    for (vtkIdType p = 0; ids && p < ids->GetNumberOfTuples(); ++p)
        if (ids->GetValue(p) == id)
            return p;
    return -1;
}

double value(vtkUnstructuredGrid *g, const char *array, int node, int component)
{
    const vtkIdType p = pointOf(g, node);
    vtkDataArray *a = g ? g->GetPointData()->GetArray(array) : nullptr;
    if (p < 0 || !a || component >= a->GetNumberOfComponents())
        return NAN;
    return a->GetComponent(p, component);
}

bool near(double a, double b, double rel) { return std::abs(a - b) <= rel * std::abs(b); }

QStringList fieldStrings(vtkUnstructuredGrid *g, const char *name)
{
    QStringList out;
    auto *a = g ? vtkStringArray::SafeDownCast(g->GetFieldData()->GetAbstractArray(name)) : nullptr;
    for (vtkIdType i = 0; a && i < a->GetNumberOfValues(); ++i)
        out << QString::fromStdString(a->GetValue(i));
    return out;
}

} // namespace

CASE(the_bar_becomes_one_time_point_of_twenty_points_and_four_hexahedra)
{
    vtkUnstructuredGrid *g = grid(bar());
    CHECK(bar().points.size() == 1 && bar().points[0].time == 1.0);
    CHECK(g && g->GetNumberOfPoints() == 20 && g->GetNumberOfCells() == 4);
    for (vtkIdType c = 0; g && c < g->GetNumberOfCells(); ++c)
        CHECK(g->GetCellType(c) == VTK_HEXAHEDRON);
    auto *ids = g ? vtkIntArray::SafeDownCast(g->GetCellData()->GetArray("element id")) : nullptr;
    CHECK(ids && ids->GetValue(3) == 4);
}

CASE(every_cell_has_its_nodes_where_vtk_expects_them)
{
    vtkUnstructuredGrid *b = grid(bar());
    vtkUnstructuredGrid *c = grid(cantilever());
    CHECK(b && misplacedCells(b) == 0);
    CHECK(c && c->GetNumberOfCells() == 480 && misplacedCells(c) == 0);
    for (vtkIdType k = 0; c && k < c->GetNumberOfCells(); ++k)
        CHECK(c->GetCellType(k) == VTK_QUADRATIC_TETRA);
}

CASE(the_solvers_results_keep_their_names_and_numbers)
{
    vtkUnstructuredGrid *g = grid(bar());
    vtkDataArray *disp = g ? g->GetPointData()->GetArray("DISP") : nullptr;
    vtkDataArray *stress = g ? g->GetPointData()->GetArray("STRESS") : nullptr;
    CHECK(disp && disp->GetNumberOfComponents() == 3
          && QString(disp->GetComponentName(1)) == "D2");
    CHECK(stress && stress->GetNumberOfComponents() == 6
          && QString(stress->GetComponentName(5)) == "SZX");
    CHECK(value(g, "DISP", 20, 1) == -3.0e-3);
    CHECK(value(g, "DISP", 20, 2) == 1.0e-1);
    CHECK(value(g, "STRESS", 1, 2) == 2.09992e+02);
    CHECK(value(g, "TOSTRAIN", 20, 0) == -2.99988e-04);
    CHECK(value(g, "FORC", 17, 2) == 5.25e+03);
    CHECK(g && g->GetPointData()->GetArray("ERROR"));
}

// Uniaxial: von Mises and the first principal stress are szz itself.
CASE(derived_stresses_are_computed_and_say_derived)
{
    vtkUnstructuredGrid *g = grid(bar());
    CHECK(near(value(g, "von Mises stress (derived)", 1, 0), 2.09992e+02, 1e-12));
    CHECK(near(value(g, "principal stresses (derived)", 1, 0), 2.09992e+02, 1e-12));
    CHECK(std::abs(value(g, "principal stresses (derived)", 1, 2)) < 1e-9);
    const QStringList p = bar().provenance;
    CHECK(p.contains("derived by GridForge: von Mises stress (derived), principal stresses "
                     "(derived), from STRESS"));
}

// The cantilever's stresses have shear, so a component taken from the
// wrong place shows: at every node the principal values must sum to the
// trace and multiply to the determinant of ccx's own tensor.
CASE(derived_stresses_keep_the_invariants_of_the_solvers_tensor)
{
    vtkUnstructuredGrid *g = grid(cantilever());
    vtkDataArray *s = g ? g->GetPointData()->GetArray("STRESS") : nullptr;
    vtkDataArray *p = g ? g->GetPointData()->GetArray("principal stresses (derived)") : nullptr;
    vtkDataArray *m = g ? g->GetPointData()->GetArray("von Mises stress (derived)") : nullptr;
    CHECK(s && p && m);
    int bad = 0;
    double largestShear = 0;
    for (vtkIdType i = 0; s && p && m && i < s->GetNumberOfTuples(); ++i) {
        double t[6], v[3];
        s->GetTuple(i, t);
        p->GetTuple(i, v);
        const double xx = t[0], yy = t[1], zz = t[2], xy = t[3], yz = t[4], zx = t[5];
        const double trace = xx + yy + zz;
        const double det = xx * (yy * zz - yz * yz) - xy * (xy * zz - yz * zx)
                           + zx * (xy * yz - yy * zx);
        const double scale = std::max({std::abs(v[0]), std::abs(v[2]), 1.0});
        const double mises = std::sqrt(((v[0] - v[1]) * (v[0] - v[1]) + (v[1] - v[2]) * (v[1] - v[2])
                                        + (v[2] - v[0]) * (v[2] - v[0])) / 2);
        largestShear = std::max({largestShear, std::abs(xy), std::abs(yz), std::abs(zx)});
        if (std::abs(v[0] + v[1] + v[2] - trace) > 1e-9 * scale
            || std::abs(v[0] * v[1] * v[2] - det) > 1e-9 * scale * scale * scale
            || std::abs(m->GetTuple1(i) - mises) > 1e-9 * scale || v[0] < v[1] || v[1] < v[2])
            ++bad;
    }
    CHECK(bad == 0);
    CHECK(largestShear > 1.0);  // the check means something only with shear
}

// Two time points of four nodes with a PE array: none below 0 at the
// first, two at the second (least -4.4e-4, as in the dogbone).
ResultsSeries withPe(std::vector<double> first, std::vector<double> second)
{
    ResultsSeries s;
    for (const auto &values : {first, second}) {
        auto g = vtkSmartPointer<vtkUnstructuredGrid>::New();
        vtkNew<vtkPoints> pts;
        for (int k = 0; k < 4; ++k)
            pts->InsertNextPoint(k, 0, 0);
        g->SetPoints(pts);
        vtkNew<vtkDoubleArray> pe;
        pe->SetName("PE");
        for (double v : values)
            pe->InsertNextValue(v);
        g->GetPointData()->AddArray(pe);
        s.points.push_back({double(s.points.size() + 1), g});
    }
    return s;
}

CASE(a_plastic_strain_below_zero_at_the_nodes_is_said_not_changed)
{
    // The least first, so it must be kept, not the last seen.
    const ResultsSeries s = withPe({0, 0, 0, 0}, {-4.4e-4, 0.01, -1e-4, 0.02});
    CHECK(extrapolationNotes(s) == QStringList({
        "PE below 0 at 2 node values in 1 of 2 time points (least -0.00044): ccx extrapolates it "
        "from the integration points to the nodes, where it overshoots; an equivalent plastic "
        "strain cannot be below 0"}));
    // The values themselves are left as ccx wrote them.
    CHECK(s.points[1].grid->GetPointData()->GetArray("PE")->GetTuple1(0) == -4.4e-4);
    CHECK(extrapolationNotes(withPe({0, 0, 0, 0}, {0, 0.01, 0.02, 0})).isEmpty());
    CHECK(extrapolationNotes(bar()).isEmpty());  // no PE at all
}

// Review 2026-12-26: a support's reactions summed to less than the load, and
// a node's stress was neither material's, with no word on either.
CASE(what_can_be_misread_is_said_and_only_where_it_is)
{
    auto with = [](std::vector<const char *> fields) {
        ResultsSeries s = withPe({0, 0, 0, 0}, {0, 0, 0, 0});
        for (const char *f : fields) {
            vtkNew<vtkDoubleArray> a;
            a->SetName(f);
            a->SetNumberOfTuples(4);
            s.points.back().grid->GetPointData()->AddArray(a);
        }
        return s;
    };
    gf::core::Setup setup;
    setup.assign = {{"One", "Steel"}, {"Other", "Brass"}};
    gf::core::Load load;
    load.kind = gf::core::Load::Kind::Pressure;
    gf::core::AnalysisStep step;
    step.loads = {load};
    setup.steps = {step};
    const QStringList both = readingNotes(with({"FORC", "STRESS"}), setup);
    CHECK(both.size() == 2 && both[0].startsWith("a reaction at a held node that a load acts on as well is less that load")
          && both[1].startsWith("where two materials meet, a node's stress is the average of both sides"));
    CHECK(readingNotes(with({"DISP"}), setup).isEmpty());  // neither asked for
    setup.assign = {{"One", "Steel"}, {"Other", "Steel"}};
    setup.steps[0].loads[0].kind = gf::core::Load::Kind::Displacement;
    CHECK(readingNotes(with({"FORC", "STRESS"}), setup).isEmpty());
}

CASE(the_provenance_names_the_solver_and_the_source)
{
    const QStringList p = bar().provenance;
    CHECK(p.contains("solver: CalculiX Version 2.23"));
    CHECK(p.contains("source: bar.frd"));
    CHECK(std::any_of(p.begin(), p.end(),
                      [](const QString &l) { return l.startsWith("converted by: GridForge "); }));
    CHECK(fieldStrings(grid(bar()), "provenance") == p);
}

CASE(each_increment_becomes_a_time_point)
{
    const ResultsSeries &s = increments();
    const double tip[] = {0.025, 0.05, 0.075, 0.1};
    CHECK(s.points.size() == 4);
    for (size_t n = 0; n < s.points.size() && n < 4; ++n) {
        CHECK(s.points[n].time == 0.25 * double(n + 1));
        CHECK(value(grid(s, n), "DISP", 20, 2) == tip[n]);
        CHECK(grid(s, n) && grid(s, n)->GetPointData()->GetArray("FORC"));
    }
}

CASE(an_element_type_not_yet_proven_is_refused_by_name)
{
    FrdFile f = readFrd(fixture("bar-tension/bar.frd"));
    f.elements[0].type = static_cast<FrdElementType>(13);  // every type the reader knows is mapped
    QString error;
    const ResultsSeries s = toSeries(f, "bar.frd", &error);
    CHECK(s.points.empty());
    CHECK(error.contains("type 13") && error.contains("element 1"));
}

// A cube in uniform tension per element type (fixtures cube-*, written by
// cubes.py): each type lands on its VTK cell with every node in place, and
// the numbers are the hand answer (szz 210 MPa, uz = 1e-3 z, ux = -3e-4 x).
CASE(each_solid_element_type_lands_on_its_vtk_cell_in_place)
{
    const struct {
        const char *frd;
        int cell, count;
    } types[] = {{"cube-he20/cube.frd", VTK_QUADRATIC_HEXAHEDRON, 8},
                 {"cube-te4/cube.frd", VTK_TETRA, 48},
                 {"cube-pe6/cube.frd", VTK_WEDGE, 16},
                 {"cube-pe15/cube.frd", VTK_QUADRATIC_WEDGE, 16}};
    for (const auto &t : types) {
        std::printf("  %s\n", t.frd);
        const ResultsSeries s = convert(t.frd);
        vtkUnstructuredGrid *g = grid(s);
        CHECK(g && g->GetNumberOfCells() == t.count);
        for (vtkIdType c = 0; g && c < g->GetNumberOfCells(); ++c)
            CHECK(g->GetCellType(c) == t.cell);
        CHECK(g && misplacedCells(g) == 0);
        vtkDataArray *disp = g ? g->GetPointData()->GetArray("DISP") : nullptr;
        vtkDataArray *stress = g ? g->GetPointData()->GetArray("STRESS") : nullptr;
        CHECK(disp && stress);
        for (vtkIdType p = 0; disp && stress && p < g->GetNumberOfPoints(); ++p) {
            const auto x = point(g, p);
            CHECK(std::abs(disp->GetComponent(p, 2) - 1e-3 * x[2]) < 1e-9);
            CHECK(std::abs(disp->GetComponent(p, 0) + 3e-4 * x[0]) < 1e-9);
            CHECK(near(stress->GetComponent(p, 2), 210.0, 1e-4));
        }
    }
}

// Shells, plane elements and beams (fixtures shell-*, plane-cps4, beam-*,
// written by strips.py): with OUTPUT=2D ccx writes them on the deck's own
// nodes as surface and line cells; without it, shells as expanded solids.
// Each lands on its VTK cell in place, with the hand answer (sxx 210 MPa,
// ux = 1e-3 x), except ccx's own B32R: see beam-b32r/README.md.
CASE(each_shell_plane_and_beam_element_lands_on_its_vtk_cell_in_place)
{
    const struct {
        const char *frd;
        int cell, count;
        double sxx;
    } types[] = {{"shell-s3/strip.frd", VTK_TRIANGLE, 8, 210.0},
                 {"shell-s4/strip.frd", VTK_QUAD, 4, 210.0},
                 {"shell-s6/strip.frd", VTK_QUADRATIC_TRIANGLE, 8, 210.0},
                 {"shell-s8/strip.frd", VTK_QUADRATIC_QUAD, 4, 210.0},
                 {"shell-s8-3d/strip.frd", VTK_QUADRATIC_HEXAHEDRON, 4, 210.0},
                 {"plane-cps4/strip.frd", VTK_QUAD, 4, 210.0},
                 {"beam-b31/strip.frd", VTK_LINE, 4, 210.0},
                 {"beam-b32r/strip.frd", VTK_QUADRATIC_EDGE, 4, 202.279}};
    for (const auto &t : types) {
        std::printf("  %s\n", t.frd);
        const ResultsSeries s = convert(t.frd);
        vtkUnstructuredGrid *g = grid(s);
        CHECK(g && g->GetNumberOfCells() == t.count);
        for (vtkIdType c = 0; g && c < g->GetNumberOfCells(); ++c)
            CHECK(g->GetCellType(c) == t.cell);
        CHECK(g && misplacedCells(g) == 0);
        vtkDataArray *disp = g ? g->GetPointData()->GetArray("DISP") : nullptr;
        vtkDataArray *stress = g ? g->GetPointData()->GetArray("STRESS") : nullptr;
        CHECK(disp && stress);
        const bool exact = t.sxx == 210.0;
        for (vtkIdType p = 0; disp && stress && p < g->GetNumberOfPoints(); ++p) {
            const auto x = point(g, p);
            if (exact)
                CHECK(std::abs(disp->GetComponent(p, 0) - 1e-3 * x[0]) < 1e-9);
            CHECK(near(stress->GetComponent(p, 0), t.sxx, exact ? 1e-4 : 1e-6));
        }
    }
}

// The deck's named sets (bar-sets/README.md lists them by hand) become
// subsets of the grids: a node set by its points, an element set by its
// cells.
ResultsSeries withSets(const char *frd, const char *inp)
{
    ResultsSeries s = convert(frd);
    const InpSets sets = readInpSets(fixture(inp));
    if (!sets.ok())
        std::printf("  (%s)\n", qPrintable(sets.error));
    addSets(s, sets, QFileInfo(fixture(inp)).fileName());
    return s;
}

QList<int> idsOf(const ResultsSeries &s, const char *name, bool nodes)
{
    QList<int> out;
    vtkUnstructuredGrid *g = grid(s);
    for (const gf::core::NamedSet &set : s.sets)
        if (g && set.name == name && set.nodes == nodes) {
            auto *ids = vtkIntArray::SafeDownCast(nodes ? g->GetPointData()->GetArray("node id")
                                                        : g->GetCellData()->GetArray("element id"));
            for (vtkIdType m : set.members)
                out << (ids ? ids->GetValue(m) : -1);
        }
    return out;
}

CASE(the_decks_named_sets_become_subsets_of_the_grids)
{
    const ResultsSeries s = withSets("bar-sets/bar.frd", "bar-sets/bar.inp");
    QStringList names;
    for (const gf::core::NamedSet &set : s.sets)
        names << set.name;
    CHECK(names == QStringList({"Nall", "Bar", "Odd", "Top", "Fixed", "Pulled", "Ends", "X0", "Y0"}));
    CHECK((idsOf(s, "Pulled", true) == QList<int>{17, 18, 19, 20}));
    CHECK((idsOf(s, "Odd", false) == QList<int>{1, 3}));
    CHECK(s.provenance.contains("sets: 9, from bar.inp"));
}

// Without OUTPUT=2D a shell's results sit on nodes ccx made: the deck's
// node sets find none of them, and the provenance says so.
CASE(an_expanded_shell_keeps_its_element_sets_and_says_its_node_sets_are_lost)
{
    const ResultsSeries s = withSets("shell-s8-3d/strip.frd", "shell-s8-3d/strip.inp");
    CHECK((idsOf(s, "EALL", false) == QList<int>{1, 2, 3, 4}));
    CHECK(idsOf(s, "X0", true).isEmpty());
    CHECK(s.provenance.contains("set X0: 3 of its 3 nodes are not in the results, left out"));
}

// A set may name nodes the results do not hold (ccx leaves out nodes no
// element uses): they are left out, and the provenance says so.
CASE(set_members_the_results_lack_are_left_out_and_said)
{
    ResultsSeries s = convert("bar-tension/bar.frd");
    InpSets sets;
    sets.sets.push_back({"Reference", true, {20, 99, 100}});
    addSets(s, sets, "deck.inp");
    CHECK((idsOf(s, "Reference", true) == QList<int>{20}));
    CHECK(s.provenance.contains("set Reference: 2 of its 3 nodes are not in the results, left out"));
}

// Sets name nodes and elements by id, not by place: the bar renumbered
// (ids times ten, as a mesher with gaps would) keeps its sets.
CASE(sets_follow_ids_however_the_mesh_is_numbered)
{
    FrdFile f = readFrd(fixture("bar-sets/bar.frd"));
    for (FrdNode &n : f.nodes)
        n.id *= 10;
    for (FrdElement &e : f.elements) {
        e.id *= 10;
        for (int &n : e.nodes)
            n *= 10;
    }
    for (FrdDataset &d : f.datasets)
        for (int &n : d.nodeIds)
            n *= 10;
    QString error;
    ResultsSeries s = toSeries(f, "bar.frd", &error);
    InpSets sets = readInpSets(fixture("bar-sets/bar.inp"));
    for (InpSet &set : sets.sets)
        for (int &id : set.ids)
            id *= 10;
    addSets(s, sets, "bar.inp");
    CHECK((idsOf(s, "Pulled", true) == QList<int>{170, 180, 190, 200}));
    CHECK((idsOf(s, "Odd", false) == QList<int>{10, 30}));
}

// Written and closed: nothing of the process holds the file or its .part
// once writeVtkHdf returns. Windows will not move or remove a file still
// open, so one left open fails there alone ("cannot write", the Windows
// ports run, 2026-12-13); Linux's own descriptors say so here.
CASE(a_written_vtkhdf_file_is_closed_when_the_writing_returns)
{
#ifndef __linux__
    std::printf("  (skipped: the open files are read from /proc, Linux's)\n");
#else
    const ResultsSeries s = withSets("bar-increments/bar.frd", "bar-increments/bar.inp");
    QTemporaryDir dir;
    QString error;
    const QString path = dir.filePath("bar.vtkhdf");
    CHECK(gf::core::writeVtkHdf(s, path, &error) && error.isEmpty());
    QStringList open;
    for (const QFileInfo &fd : QDir("/proc/self/fd").entryInfoList(QDir::System | QDir::Files | QDir::NoDotAndDotDot))
        if (const QString target = fd.symLinkTarget(); target.startsWith(dir.path()))
            open << target;
    CHECK(open.isEmpty());
    if (!open.isEmpty())
        std::printf("  (still open: %s)\n", qPrintable(open.join(", ")));
#endif
}

// One .vtkhdf file: every time point, the whole model as the block Model,
// each set as a block under NodeSets or ElementSets, the provenance in each.
CASE(a_series_is_written_as_one_vtkhdf_file_with_its_sets_as_blocks)
{
    const ResultsSeries s = withSets("bar-increments/bar.frd", "bar-increments/bar.inp");
    QTemporaryDir dir;
    QString error;
    const QString path = dir.filePath("bar.vtkhdf");
    CHECK(gf::core::writeVtkHdf(s, path, &error));
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));

    vtkNew<vtkHDFReader> reader;
    reader->SetFileName(qPrintable(path));
    reader->UpdateInformation();
    vtkInformation *info = reader->GetOutputInformation(0);
    const int steps = info->Length(vtkStreamingDemandDrivenPipeline::TIME_STEPS());
    const double *times = info->Get(vtkStreamingDemandDrivenPipeline::TIME_STEPS());
    CHECK(steps == 4);
    for (int k = 0; times && k < steps && k < 4; ++k)
        CHECK(times[k] == 0.25 * (k + 1));

    reader->UpdateTimeStep(0.75);
    auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
    vtkDataAssembly *a = c ? c->GetDataAssembly() : nullptr;
    CHECK(a);
    auto block = [&](const char *path) -> vtkUnstructuredGrid * {
        if (!a)
            return nullptr;
        const int node = a->GetFirstNodeByPath(
            (QString("/") + a->GetRootNodeName() + "/" + path).toUtf8().constData());
        const auto sets = node < 0 ? std::vector<unsigned int>{} : a->GetDataSetIndices(node, false);
        return sets.size() == 1 ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(sets[0], 0))
                                : nullptr;
    };
    vtkUnstructuredGrid *model = block("Model");
    vtkUnstructuredGrid *pulled = block("NodeSets/PULLED");
    vtkUnstructuredGrid *eall = block("ElementSets/EALL");
    CHECK(model && model->GetNumberOfPoints() == 20 && model->GetNumberOfCells() == 4);
    // Fields in single precision (David, 2026-11-17): ccx's .frd keeps six
    // digits, its binary form is single precision itself.
    CHECK(model && vtkFloatArray::SafeDownCast(model->GetPointData()->GetArray("DISP")));
    CHECK(model && vtkFloatArray::SafeDownCast(model->GetPointData()->GetArray("von Mises stress (derived)")));
    CHECK(model && !vtkFloatArray::SafeDownCast(model->GetPointData()->GetArray("node id")));
    CHECK(value(model, "DISP", 20, 2) == double(0.075f));
    CHECK(pulled && pulled->GetNumberOfPoints() == 4 && pulled->GetNumberOfCells() == 4);
    for (vtkIdType k = 0; pulled && k < pulled->GetNumberOfCells(); ++k)
        CHECK(pulled->GetCellType(k) == VTK_VERTEX);
    CHECK(value(pulled, "DISP", 17, 2) == double(0.075f));
    CHECK(pulled && vtkFloatArray::SafeDownCast(pulled->GetPointData()->GetArray("DISP")));
    CHECK(value(pulled, "von Mises stress (derived)", 17, 0) > 0);
    CHECK(eall && eall->GetNumberOfCells() == 4 && misplacedCells(eall) == 0);
    for (vtkUnstructuredGrid *g : {model, pulled, eall})
        CHECK(fieldStrings(g, "provenance") == s.provenance + QStringList{"stored: fields in single precision"});
}

// A part of one solid was in its file once for itself and again for its solid, its
// group, and ccx's NALL and EALL, every field at every time: a beam shaken at 37
// frequencies took 293 MB. Sets of the same members share a block, and a set of
// every element is the model's; each keeps its place, its name and its fields.
CASE(sets_of_the_same_members_are_stored_once_and_found_by_every_name)
{
    ResultsSeries s = withSets("bar-increments/bar.frd", "bar-increments/bar.inp");
    vtkUnstructuredGrid *grid = s.points.front().grid;
    gf::core::NamedSet nodes{QString::fromUtf8("The bar\xc3\xa5"), true, {}}, cells{QString::fromUtf8("The bar\xc3\xa5"), false, {}};
    for (vtkIdType p = grid->GetNumberOfPoints(); p-- > 0;)
        nodes.members.push_back(p);  // the same nodes, told in another order
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c)
        cells.members.push_back(c);
    gf::core::NamedSet some{"Two", false, {1, 2}};
    s.sets.push_back(nodes);
    s.sets.push_back(cells);
    s.sets.push_back(some);
    QTemporaryDir dir;
    QString error;
    const QString path = dir.filePath("bar.vtkhdf");
    CHECK(gf::core::writeVtkHdf(s, path, &error) && error.isEmpty());
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName(qPrintable(path));
    reader->UpdateInformation();
    reader->UpdateTimeStep(0.75);
    auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
    CHECK(c && gf::core::missingFrom(c, s).isEmpty());
    for (const char *name : {"NALL", "The bar\xc3\xa5"}) {
        vtkUnstructuredGrid *g = gf::core::setBlock(c, true, QString::fromUtf8(name));
        CHECK(g && g->GetNumberOfCells() == 20 && g->GetCellType(0) == VTK_VERTEX && value(g, "DISP", 20, 2) == double(0.075f));
    }
    for (const char *name : {"EALL", "The bar\xc3\xa5"}) {
        vtkUnstructuredGrid *g = gf::core::setBlock(c, false, QString::fromUtf8(name));
        CHECK(g && g->GetNumberOfCells() == 4 && misplacedCells(g) == 0 && value(g, "DISP", 20, 2) == double(0.075f));
    }
    vtkUnstructuredGrid *two = gf::core::setBlock(c, false, "Two");
    CHECK(two && two->GetNumberOfCells() == 2);
    CHECK(!gf::core::setBlock(c, true, "Two"));  // elements, not nodes
    // One block each: the model, the whole's nodes, and what is less.
    int whole = 0;
    for (unsigned k = 0; c && k < c->GetNumberOfPartitionedDataSets(); ++k)
        if (auto *g = vtkUnstructuredGrid::SafeDownCast(c->GetPartition(k, 0)); g && g->GetNumberOfPoints() == 20)
            ++whole;
    CHECK(whole == 2);
}

// A run's times need not increase: column-preload's static step ends at
// time 1, then its buckling step's static solution is at 0 and each mode
// at its factor, and a square column's two first modes share one. Keyed
// by time, the writer stored the buckling static at 1 and lost the 5000 N
// press (review 2026-11-28). Every point is kept: keyed by its order where
// the times do not increase, its own time and name beside it, and said.
// The same results written twice, a second apart, are the same bytes
// (study spec 2.3: a repeatable step is checked byte for byte). HDF5 keeps
// a time in every object's header unless told not to, and VTK's writer
// does not tell it: two solves by ccx 2.23 of the same deck, the same
// numbers, gave files differing in 744 bytes, all of them those times
// (2026-12-10). The writer clears them.
// A pressure falling 1 Pa from 20 MPa: singles are 2 Pa apart there, and it
// was the same everywhere in the file (review 2026-12-26).
CASE(a_field_named_precise_keeps_its_small_differences)
{
    ResultsSeries s = withSets("bar-increments/bar.frd", "bar-increments/bar.inp");
    s.points.resize(1);
    vtkNew<vtkDoubleArray> p;
    p->SetName("pressure");
    for (vtkIdType k = 0; k < s.points[0].grid->GetNumberOfPoints(); ++k)
        p->InsertNextValue(2e7 + double(k) / 100);
    s.points[0].grid->GetPointData()->AddArray(p);
    QTemporaryDir dir;
    QString error;
    for (const bool precise : {false, true}) {
        s.precise = precise ? std::set<std::string>{"pressure"} : std::set<std::string>{};
        // A file each: Windows does not let the one just read be replaced.
        const QString path = dir.filePath(precise ? "precise.vtkhdf" : "p.vtkhdf");
        CHECK(gf::core::writeVtkHdf(s, path, &error));
        vtkNew<vtkHDFReader> reader;
        reader->SetFileName(qPrintable(path));
        reader->Update();
        auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
        auto *model = c ? vtkDataSet::SafeDownCast(c->GetPartitionAsDataObject(0, 0)) : nullptr;
        vtkDataArray *q = model ? model->GetPointData()->GetArray("pressure") : nullptr;
        CHECK(q && (std::abs(q->GetTuple1(5) - q->GetTuple1(0) - 0.05) < 1e-6) == precise);
    }
}

CASE(the_same_results_written_twice_are_the_same_bytes)
{
    const ResultsSeries s = withSets("bar-increments/bar.frd", "bar-increments/bar.inp");
    QTemporaryDir dir;
    QString error;
    const QString first = dir.filePath("first.vtkhdf"), second = dir.filePath("second.vtkhdf");
    CHECK(gf::core::writeVtkHdf(s, first, &error));
    QThread::msleep(1100);
    CHECK(gf::core::writeVtkHdf(s, second, &error));
    QFile a(first), b(second);
    CHECK(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly));
    const QByteArray x = a.readAll(), y = b.readAll();
    CHECK(!x.isEmpty() && x == y);
    // And still read as written.
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName(qPrintable(second));
    reader->UpdateInformation();
    CHECK(reader->GetOutputInformation(0)->Length(vtkStreamingDemandDrivenPipeline::TIME_STEPS()) == 4);
}

// Small sets cost what they hold: room is kept for a block of values at a
// time, and one of 25000 (VTK's own) for each field of each face made the
// plate with a hole 174 MB of results for ccx's 11.
CASE(small_sets_do_not_fill_the_file_with_room_they_do_not_use)
{
    ResultsSeries series;
    vtkNew<vtkUnstructuredGrid> grid;
    vtkNew<vtkPoints> points;
    const int n = 2000;
    for (int i = 0; i < n; ++i)
        points->InsertNextPoint(i, 0, 0);
    grid->SetPoints(points);
    for (vtkIdType i = 0; i + 1 < n; ++i) {
        const vtkIdType line[2] = {i, i + 1};
        grid->InsertNextCell(VTK_LINE, 2, line);
    }
    for (const char *name : {"DISP", "STRESS"}) {
        vtkNew<vtkDoubleArray> field;
        field->SetName(name);
        field->SetNumberOfComponents(6);
        field->SetNumberOfTuples(n);
        field->Fill(1.5);
        grid->GetPointData()->AddArray(field);
    }
    series.points.push_back({1.0, grid.GetPointer()});
    for (int k = 0; k < 20; ++k)
        series.sets.push_back({QString("Face%1").arg(k + 1), true, {5 * k, 5 * k + 1, 5 * k + 2}});
    QTemporaryDir dir;
    const QString path = QDir(dir.path()).filePath("results.vtkhdf");
    QString error;
    CHECK(gf::core::writeVtkHdf(series, path, &error));
    // 102 MB with blocks of 25000, 5.7 with 1000.
    const double mb = double(QFileInfo(path).size()) / 1e6;
    std::printf("  (%.1f MB)\n", mb);
    CHECK(mb < 10);
}

CASE(every_time_point_is_kept_when_the_times_do_not_increase)
{
    const ResultsSeries s = convert("column-preload/preload.frd");
    CHECK(s.points.size() == 5);
    bool increasing = true;
    for (size_t k = 1; k < s.points.size(); ++k)
        increasing = increasing && s.points[k].time > s.points[k - 1].time;
    CHECK(!increasing);  // the fixture is the case
    QTemporaryDir dir;
    QString error;
    const QString path = dir.filePath("preload.vtkhdf");
    CHECK(gf::core::writeVtkHdf(s, path, &error));

    vtkNew<vtkHDFReader> reader;
    reader->SetFileName(qPrintable(path));
    reader->UpdateInformation();
    vtkInformation *info = reader->GetOutputInformation(0);
    const int steps = info->Length(vtkStreamingDemandDrivenPipeline::TIME_STEPS());
    const double *keys = info->Get(vtkStreamingDemandDrivenPipeline::TIME_STEPS());
    CHECK(steps == int(s.points.size()));
    for (int k = 0; keys && k < steps; ++k)
        CHECK(keys[k] == k + 1);
    // Each point read back as its own: its largest movement, and its own
    // time and name in its field data.
    auto largest = [](vtkUnstructuredGrid *g) {
        vtkDataArray *u = g ? g->GetPointData()->GetArray("DISP") : nullptr;
        double m = 0;
        for (vtkIdType p = 0; u && p < u->GetNumberOfTuples(); ++p)
            m = std::max(m, std::abs(u->GetComponent(p, 2)));
        return m;
    };
    for (int k = 0; keys && k < steps && k < int(s.points.size()); ++k) {
        reader->UpdateTimeStep(keys[k]);
        auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
        auto *model = c ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(0, 0)) : nullptr;
        CHECK(model && largest(model) == double(float(largest(grid(s, size_t(k))))));
        vtkDataArray *time = model ? model->GetFieldData()->GetArray("time") : nullptr;
        CHECK(time && time->GetTuple1(0) == s.points[size_t(k)].time);
        const QStringList name = fieldStrings(model, "time point");
        CHECK(name == QStringList{s.points[size_t(k)].name});
        if (k == 0)
            CHECK(fieldStrings(model, "provenance").contains(
                "stored: the times do not increase (1, 0, 5812.24, ...), so the time points are numbered 1 to 5 "
                "in order, each with its own time and name in its field data"));
    }
}

// Times that increase are the keys themselves, as ParaView shows them.
CASE(increasing_times_are_kept_as_the_keys)
{
    QTemporaryDir dir;
    QString error;
    const QString path = dir.filePath("bar.vtkhdf");
    CHECK(gf::core::writeVtkHdf(increments(), path, &error));
    vtkNew<vtkHDFReader> reader;
    reader->SetFileName(qPrintable(path));
    reader->UpdateInformation();
    vtkInformation *info = reader->GetOutputInformation(0);
    const double *keys = info->Get(vtkStreamingDemandDrivenPipeline::TIME_STEPS());
    CHECK(keys && keys[3] == 1);
    reader->UpdateTimeStep(1);
    auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
    auto *model = c ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(0, 0)) : nullptr;
    CHECK(model && model->GetFieldData()->GetArray("time") && model->GetFieldData()->GetArray("time")->GetTuple1(0) == 1);
    for (const QString &line : fieldStrings(model, "provenance"))
        CHECK(!line.contains("do not increase"));
}

CASE(a_vtkhdf_file_that_cannot_be_written_is_refused_by_name)
{
    QString error;
    CHECK(!gf::core::writeVtkHdf(increments(), "/proc/no-such-dir/bar.vtkhdf", &error));
    CHECK(error.contains("/proc/no-such-dir/bar.vtkhdf"));
}

// What ParaView is given matches what cgx shows, node by node: the solver's
// displacements and stresses, and the derived von Mises and principal
// stresses against cgx's own (fixtures */cgx-reference.txt, written by
// cgx-reference.py with cgx 2.21; six decimals, as cgx prints them).
CASE(the_numbers_match_what_cgx_shows)
{
    const char *fixtures[] = {"bar-tension/bar.frd",     "bar-binary/bar.frd",
                              "bar-increments/bar.frd",  "cantilever-te10/cantilever.frd",
                              "cube-he20/cube.frd",      "cube-te4/cube.frd",
                              "cube-pe6/cube.frd",       "cube-pe15/cube.frd",
                              "shell-s3/strip.frd",      "shell-s4/strip.frd",
                              "shell-s6/strip.frd",      "shell-s8/strip.frd",
                              "shell-s8-3d/strip.frd",   "plane-cps4/strip.frd",
                              "beam-b31/strip.frd",      "beam-b32r/strip.frd"};
    // GridForge's array and component for each of cgx's columns.
    const std::map<QString, std::pair<const char *, int>> column = {
        {"D1", {"DISP", 0}},    {"D2", {"DISP", 1}},    {"D3", {"DISP", 2}},
        {"SXX", {"STRESS", 0}}, {"SYY", {"STRESS", 1}}, {"SZZ", {"STRESS", 2}},
        {"SXY", {"STRESS", 3}}, {"SYZ", {"STRESS", 4}}, {"SZX", {"STRESS", 5}},
        {"Mises", {"von Mises stress (derived)", 0}},
        {"PS1", {"principal stresses (derived)", 0}},
        {"PS2", {"principal stresses (derived)", 1}},
        {"PS3", {"principal stresses (derived)", 2}}};
    for (const char *frd : fixtures) {
        const ResultsSeries s = convert(frd);
        vtkUnstructuredGrid *g = s.points.empty() ? nullptr : s.points.back().grid.Get();
        QFile ref(QFileInfo(fixture(frd)).dir().filePath("cgx-reference.txt"));
        CHECK(g && ref.open(QIODevice::ReadOnly | QIODevice::Text));
        QStringList header;
        int rows = 0, off = 0;
        double worst = 0;
        while (g && !ref.atEnd()) {
            const QStringList f = QString(ref.readLine()).split(' ', Qt::SkipEmptyParts);
            if (f.isEmpty() || f[0].startsWith('#'))
                continue;
            if (header.isEmpty()) {
                header = f;
                for (QString &h : header)
                    h = h.trimmed();
                continue;
            }
            ++rows;
            // cgx derives in single precision, so an eigenvalue it shows is
            // off by a few float epsilons of the tensor's size, not of its
            // own (uniaxial: PS2 = 0 shown as 0.000001 at 210 MPa).
            double size = 0;
            for (qsizetype c = 1; c < f.size() && c < header.size(); ++c)
                if (header[c] == "Mises" || header[c].startsWith("PS"))
                    size = std::max(size, std::abs(f[c].toDouble()));
            for (qsizetype c = 1; c < f.size() && c < header.size(); ++c) {
                const auto it = column.find(header[c]);
                const double want = f[c].toDouble();
                const double got = it == column.end()
                                       ? NAN
                                       : value(g, it->second.first, f[0].toInt(), it->second.second);
                const bool derived = header[c] == "Mises" || header[c].startsWith("PS");
                // Six decimals as printed; derived values within 4 float
                // epsilons of the tensor's size.
                const double tolerance = 5.1e-7 + (derived ? 4.8e-7 * size : 1e-6 * std::abs(want));
                const double diff = std::abs(got - want);
                worst = std::max(worst, diff / tolerance);
                if (!(diff <= tolerance)) {
                    if (off < 6)
                        std::printf("    node %s %s: cgx %s, GridForge %.9g\n", qPrintable(f[0]),
                                    qPrintable(header[c]), qPrintable(f[c].trimmed()), got);
                    ++off;
                }
            }
        }
        std::printf("  %s: %d nodes, %d values off, worst at %.2g of the tolerance\n", frd, rows, off, worst);
        CHECK(rows == g->GetNumberOfPoints() && header.size() == 14 && off == 0);
    }
}

CASE(a_series_is_written_as_vtu_files_and_a_pvd_that_lists_them)
{
    QTemporaryDir dir;
    QString error;
    const QStringList written = gf::core::writeVtuSeries(increments(), dir.path(), "bar", &error);
    CHECK(error.isEmpty());
    if (!error.isEmpty())
        std::printf("  (%s)\n", qPrintable(error));
    const QStringList names = {"bar.pvd", "bar_0001.vtu", "bar_0002.vtu", "bar_0003.vtu",
                               "bar_0004.vtu"};
    for (const QString &n : names)
        CHECK(written.contains(dir.filePath(n)) && QFile::exists(dir.filePath(n)));

    QFile pvd(dir.filePath("bar.pvd"));
    QStringList files, times;
    if (pvd.open(QIODevice::ReadOnly)) {
        QXmlStreamReader xml(&pvd);
        while (!xml.atEnd())
            if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == u"DataSet") {
                files << xml.attributes().value("file").toString();
                times << xml.attributes().value("timestep").toString();
            }
        CHECK(!xml.hasError());
    }
    CHECK(files == names.mid(1));
    CHECK((times == QStringList{"0.25", "0.5", "0.75", "1"}));

    vtkNew<vtkXMLUnstructuredGridReader> reader;
    reader->SetFileName(qPrintable(dir.filePath("bar_0003.vtu")));
    reader->Update();
    vtkUnstructuredGrid *g = reader->GetOutput();
    CHECK(g->GetNumberOfPoints() == 20 && g->GetNumberOfCells() == 4);
    CHECK(value(g, "DISP", 20, 2) == 0.075);
    CHECK(fieldStrings(g, "provenance") == increments().provenance);
}

// The writer puts the provenance in every file itself, whatever the back
// end left on the grid.
CASE(the_writer_puts_the_provenance_in_every_file)
{
    vtkUnstructuredGrid *source = grid(bar());
    ResultsSeries s;
    for (double time : {1.0, 2.0}) {
        gf::core::TimePoint t;
        t.time = time;
        t.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
        t.grid->CopyStructure(source);
        s.points.push_back(t);
    }
    s.provenance = QStringList{"solver: none", "source: made in a test"};
    QTemporaryDir dir;
    QString error;
    gf::core::writeVtuSeries(s, dir.path(), "plain", &error);
    CHECK(error.isEmpty());
    for (const char *name : {"plain_0001.vtu", "plain_0002.vtu"}) {
        vtkNew<vtkXMLUnstructuredGridReader> reader;
        reader->SetFileName(qPrintable(dir.filePath(name)));
        reader->Update();
        CHECK(fieldStrings(reader->GetOutput(), "provenance") == s.provenance);
    }
}

CASE(a_folder_that_cannot_be_written_is_refused_by_name)
{
    // A folder inside a file: no platform makes it (/proc, before, was
    // Linux's alone).
    QTemporaryDir dir;
    QFile file(dir.filePath("a-file"));
    CHECK(file.open(QIODevice::WriteOnly));
    file.close();
    const QString folder = dir.filePath("a-file/cannot-write-here");
    QString error;
    const QStringList written = gf::core::writeVtuSeries(bar(), folder, "bar", &error);
    CHECK(written.isEmpty());
    CHECK(error.contains(folder));
}

int main()
{
    for (const auto &[name, f] : cases()) {
        const int before = failures;
        f();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%zu cases, %d checks failed\n", cases().size(), failures);
    return failures == 0 ? 0 : 1;
}
