#include "calculix/FrdToVtk.h"
#include "calculix/FrequencyResponse.h"

#include "core/ApplicationInfo.h"
#include "core/Stress.h"

#include <vtkCellData.h>
#include <vtkCellType.h>
#include <vtkDoubleArray.h>
#include <vtkFieldData.h>
#include <vtkIntArray.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkStringArray.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>
#include <vector>

namespace gf::calculix {

using gf::core::ResultsSeries;
using gf::core::TimePoint;

namespace {

// The VTK cell for each .frd element type a fixture has proven, and where
// each of VTK's nodes sits in the file's list. ccx writes C3D8, C3D10 and
// C3D4 in VTK's order. C3D20 and C3D15 come with the vertical edges' middle
// nodes before the top edges', where VTK has them after. C3D6 is mirrored:
// VTK's linear wedge wants its face (0, 1, 2) to face out, while its
// quadratic wedge, like ccx, wants (0, 2, 1) to (vtkWedge::GetFaceArray
// against vtkQuadraticWedge's, VTK 9.5). Shells, plane elements and beams
// written with OUTPUT=2D (tr3, tr6, qu4, qu8, be2, be3) are in VTK's order
// as written, be3 included (end, end, middle). (Fixtures shell-*, beam-*,
// bar-tension, cantilever-te10, cube-*; test
// each_solid_element_type_lands_on_its_vtk_cell_in_place).
struct CellMap {
    int cell = -1;
    std::vector<int> order;  // VTK node k is the file's node order[k]
};

std::vector<int> identity(int n)
{
    std::vector<int> v(size_t(n), 0);
    for (int k = 0; k < n; ++k)
        v[size_t(k)] = k;
    return v;
}

const CellMap &cellFor(FrdElementType t)
{
    static const CellMap none;
    static const CellMap he8{VTK_HEXAHEDRON, identity(8)};
    static const CellMap te4{VTK_TETRA, identity(4)};
    static const CellMap pe6{VTK_WEDGE, {0, 2, 1, 3, 5, 4}};
    static const CellMap te10{VTK_QUADRATIC_TETRA, identity(10)};
    static const CellMap he20{VTK_QUADRATIC_HEXAHEDRON,
                              {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 16, 17, 18, 19, 12, 13, 14, 15}};
    static const CellMap pe15{VTK_QUADRATIC_WEDGE,
                              {0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 13, 14, 9, 10, 11}};
    static const CellMap tr3{VTK_TRIANGLE, identity(3)};
    static const CellMap tr6{VTK_QUADRATIC_TRIANGLE, identity(6)};
    static const CellMap qu4{VTK_QUAD, identity(4)};
    static const CellMap qu8{VTK_QUADRATIC_QUAD, identity(8)};
    static const CellMap be2{VTK_LINE, identity(2)};
    static const CellMap be3{VTK_QUADRATIC_EDGE, identity(3)};
    switch (t) {
    case FrdElementType::He8: return he8;
    case FrdElementType::Tr3: return tr3;
    case FrdElementType::Tr6: return tr6;
    case FrdElementType::Qu4: return qu4;
    case FrdElementType::Qu8: return qu8;
    case FrdElementType::Be2: return be2;
    case FrdElementType::Be3: return be3;
    case FrdElementType::Te4: return te4;
    case FrdElementType::Pe6: return pe6;
    case FrdElementType::Te10: return te10;
    case FrdElementType::He20: return he20;
    case FrdElementType::Pe15: return pe15;
    default: return none;
    }
}

QString typeName(FrdElementType t)
{
    switch (t) {
    case FrdElementType::He8: return "he8";
    case FrdElementType::Pe6: return "pe6";
    case FrdElementType::Te4: return "te4";
    case FrdElementType::He20: return "he20";
    case FrdElementType::Pe15: return "pe15";
    case FrdElementType::Te10: return "te10";
    case FrdElementType::Tr3: return "tr3";
    case FrdElementType::Tr6: return "tr6";
    case FrdElementType::Qu4: return "qu4";
    case FrdElementType::Qu8: return "qu8";
    case FrdElementType::Be2: return "be2";
    case FrdElementType::Be3: return "be3";
    }
    return QString("type %1").arg(int(t));
}

const char *const kVonMises = gf::core::kVonMisesName;
const char *const kPrincipal = gf::core::kPrincipalName;

// One solver dataset as a point array: its name, its supplied components
// with their names; NaN at any point the dataset leaves out.
vtkSmartPointer<vtkDoubleArray> pointArray(const FrdDataset &d, vtkIdType points,
                                           const std::unordered_map<int, vtkIdType> &index)
{
    auto a = vtkSmartPointer<vtkDoubleArray>::New();
    a->SetName(d.name.toUtf8().constData());
    const int per = d.suppliedCount();
    a->SetNumberOfComponents(per);
    a->SetNumberOfTuples(points);
    a->Fill(NAN);
    int k = 0;
    for (const FrdComponent &c : d.components)
        if (c.supplied)
            a->SetComponentName(k++, c.name.toUtf8().constData());
    for (size_t i = 0; i < d.nodeIds.size(); ++i) {
        const auto it = index.find(d.nodeIds[i]);
        if (it == index.end())
            continue;
        for (int c = 0; c < per; ++c)
            a->SetComponent(it->second, c, d.values[i * size_t(per) + size_t(c)]);
    }
    return a;
}


// ccx's contact results (*CONTACT FILE: CDIS, CSTR) come as one block of
// six, CONTACT: COPEN, CSLIP1, CSLIP2, CPRESS, CSHEAR1, CSHEAR2. The two a
// person looks at first, the pressure and the gap, each on its own under
// ccx's name, to colour by (the window takes one or three components).
bool addContactParts(vtkUnstructuredGrid *g, vtkDataArray *contact)
{
    if (contact->GetNumberOfComponents() != 6)
        return false;
    for (const auto &[name, c] : {std::pair{"COPEN", 0}, std::pair{"CPRESS", 3}}) {
        vtkNew<vtkDoubleArray> part;
        part->SetName(name);
        part->SetNumberOfTuples(contact->GetNumberOfTuples());
        for (vtkIdType p = 0; p < contact->GetNumberOfTuples(); ++p)
            part->SetValue(p, contact->GetComponent(p, c));
        g->GetPointData()->AddArray(part);
    }
    return true;
}

} // namespace

ResultsSeries toSeries(const FrdFile &frd, const QString &source, QString *error)
{
    error->clear();
    if (!frd.ok()) {
        *error = frd.error;
        return {};
    }

    // The mesh, shared by every time point.
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    vtkNew<vtkIntArray> nodeIds;
    nodeIds->SetName("node id");
    std::unordered_map<int, vtkIdType> index;
    for (const FrdNode &n : frd.nodes) {
        index[n.id] = points->InsertNextPoint(n.x, n.y, n.z);
        nodeIds->InsertNextValue(n.id);
    }
    auto mesh = vtkSmartPointer<vtkUnstructuredGrid>::New();
    mesh->SetPoints(points);
    mesh->Allocate(vtkIdType(frd.elements.size()));
    vtkNew<vtkIntArray> elementIds, materials;
    elementIds->SetName("element id");
    materials->SetName("material");
    for (const FrdElement &e : frd.elements) {
        const CellMap &map = cellFor(e.type);
        if (map.cell < 0) {
            *error = QString("element %1 is a %2, which is not mapped to a ParaView cell yet "
                             "(no fixture has proven its node order)")
                         .arg(e.id).arg(typeName(e.type));
            return {};
        }
        std::vector<vtkIdType> ids;
        for (int k : map.order) {
            const int id = e.nodes[size_t(k)];
            const auto it = index.find(id);
            if (it == index.end()) {
                *error = QString("element %1 uses node %2, which the file does not hold")
                             .arg(e.id).arg(id);
                return {};
            }
            ids.push_back(it->second);
        }
        mesh->InsertNextCell(map.cell, vtkIdType(ids.size()), ids.data());
        elementIds->InsertNextValue(e.id);
        materials->InsertNextValue(e.material);
    }
    mesh->GetPointData()->AddArray(nodeIds);
    mesh->GetCellData()->AddArray(elementIds);
    mesh->GetCellData()->AddArray(materials);

    ResultsSeries series;
    QString solver = "unknown (the file does not say)";
    for (const QString &line : frd.userHeader)
        if (line.startsWith("VERSION"))
            solver = "CalculiX " + line.mid(7).trimmed();
    series.provenance << "solver: " + solver << "source: " + source
                      << QString("converted by: %1 %2 (build %3)")
                             .arg(gf::core::applicationName(), gf::core::applicationVersion(),
                                  gf::core::applicationBuild());

    // One time point per output increment, in the order the file holds them.
    bool derived = false, contactParts = false;
    // At one frequency of a frequency response ccx gives two parts, the second
    // named with an I: neither is a state of the part (FrequencyResponse.h).
    const bool cyclic = std::any_of(frd.datasets.begin(), frd.datasets.end(),
                                    [](const FrdDataset &d) { return d.name == "DISPI" || d.name == "STRESSI"; });
    int modes = 0;
    for (const FrdDataset &d : frd.datasets) {
        if (series.points.empty() || series.points.back().grid->GetFieldData()
                                             ->GetArray("frd step")->GetTuple1(0) != d.step) {
            TimePoint t;
            t.time = d.value;
            t.grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
            t.grid->ShallowCopy(mesh);
            // Each time point owns its point data; the mesh arrays are shared.
            vtkNew<vtkPointData> pd;
            pd->ShallowCopy(mesh->GetPointData());
            t.grid->GetPointData()->ShallowCopy(pd);
            vtkNew<vtkFieldData> fd;
            vtkNew<vtkIntArray> step;
            step->SetName("frd step");
            step->InsertNextValue(d.step);
            fd->AddArray(step);
            t.grid->SetFieldData(fd);
            // ccx's buckling (ICTYPE 4, frdheader.c): the static solution
            // under the step's load (value 0), then each mode, its value
            // the buckling factor.
            if (d.analysisType == 4)
                t.name = d.value == 0 ? QString("static, under the buckling load")
                                      : QString(d.value < 0 ? "buckling mode %1, no buckling found (factor %2)" : "buckling mode %1, factor %2").arg(++modes).arg(d.value, 0, 'g', 7);
            // ccx's natural frequencies (ICTYPE 2): each mode, its value the
            // frequency in cycles per time, the time a second in both of the
            // study's unit systems.
            if (d.analysisType == 2)
                t.name = QString("mode %1, %2 Hz").arg(++modes).arg(d.value, 0, 'g', 7);
            if (cyclic && d.analysisType != 2)
                t.name = QString("%1 Hz").arg(d.value, 0, 'g', 6);
            series.points.push_back(t);
        }
        vtkUnstructuredGrid *g = series.points.back().grid;
        auto a = pointArray(d, mesh->GetNumberOfPoints(), index);
        g->GetPointData()->AddArray(a);
        if (d.name == "STRESS" && a->GetNumberOfComponents() == 6 && !cyclic) {
            gf::core::addDerivedStresses(g, a);
            derived = true;
        }
        if (d.name == "CONTACT")
            contactParts = addContactParts(g, a) || contactParts;
    }
    if (cyclic) {
        for (const TimePoint &t : series.points)
            addCycle(t.grid);
        vtkPointData *pd = series.points.back().grid->GetPointData();
        if (pd->GetArray(gf::core::kCycleDisplacementName))
            series.provenance << QString("derived by GridForge: %1, %2, from DISP and DISPI, a quarter of a cycle apart")
                                     .arg(gf::core::kCycleDisplacementName, gf::core::kCycleShapeName);
        if (pd->GetArray(gf::core::kCycleVonMisesName))
            series.provenance << QString("derived by GridForge: %1, from STRESS and STRESSI, a quarter of a cycle apart")
                                     .arg(gf::core::kCycleVonMisesName);
    }
    if (derived)
        series.provenance << QString("derived by GridForge: %1, %2, from STRESS")
                                 .arg(kVonMises, kPrincipal);
    if (contactParts)
        series.provenance << "copied by GridForge: COPEN and CPRESS, each on its own, from CONTACT";

    vtkNew<vtkStringArray> provenance;
    provenance->SetName("provenance");
    for (const QString &line : series.provenance)
        provenance->InsertNextValue(line.toStdString());
    for (TimePoint &t : series.points)
        t.grid->GetFieldData()->AddArray(provenance);
    return series;
}

void addSets(ResultsSeries &series, const InpSets &sets, const QString &deck)
{
    if (series.points.empty())
        return;
    vtkUnstructuredGrid *g = series.points.front().grid;
    std::unordered_map<int, vtkIdType> point, cell;
    if (auto *ids = vtkIntArray::SafeDownCast(g->GetPointData()->GetArray("node id")))
        for (vtkIdType p = 0; p < ids->GetNumberOfTuples(); ++p)
            point[ids->GetValue(p)] = p;
    if (auto *ids = vtkIntArray::SafeDownCast(g->GetCellData()->GetArray("element id")))
        for (vtkIdType c = 0; c < ids->GetNumberOfTuples(); ++c)
            cell[ids->GetValue(c)] = c;

    QStringList notes;
    for (const InpSet &in : sets.sets) {
        const auto &index = in.nodes ? point : cell;
        gf::core::NamedSet out{in.name, in.nodes, {}};
        for (int id : in.ids) {
            const auto it = index.find(id);
            if (it != index.end())
                out.members.push_back(it->second);
        }
        const size_t missing = in.ids.size() - out.members.size();
        if (missing > 0)
            notes << QString("set %1: %2 of its %3 %4 are not in the results, left out")
                         .arg(in.name)
                         .arg(missing)
                         .arg(in.ids.size())
                         .arg(in.nodes ? "nodes" : "elements");
        series.sets.push_back(std::move(out));
    }
    series.provenance << QString("sets: %1, from %2").arg(sets.sets.size()).arg(deck) << notes;

    // The grids carry the provenance too; they share one array, so replace it.
    vtkNew<vtkStringArray> provenance;
    provenance->SetName("provenance");
    for (const QString &line : series.provenance)
        provenance->InsertNextValue(line.toStdString());
    for (gf::core::TimePoint &t : series.points)
        t.grid->GetFieldData()->AddArray(provenance);
}

QStringList extrapolationNotes(const gf::core::ResultsSeries &series)
{
    long long below = 0;
    int timePoints = 0;
    double least = 0;
    for (const gf::core::TimePoint &t : series.points) {
        vtkDataArray *pe = t.grid ? t.grid->GetPointData()->GetArray("PE") : nullptr;
        if (!pe)
            continue;
        bool here = false;
        for (vtkIdType i = 0; i < pe->GetNumberOfTuples(); ++i)
            if (const double v = pe->GetTuple1(i); v < 0) {
                ++below;
                here = true;
                least = std::min(least, v);
            }
        timePoints += here ? 1 : 0;
    }
    if (below == 0)
        return {};
    return {QString("PE below 0 at %1 node value%2 in %3 of %4 time points (least %5): ccx extrapolates it "
                    "from the integration points to the nodes, where it overshoots; an equivalent plastic "
                    "strain cannot be below 0")
                .arg(below)
                .arg(below == 1 ? "" : "s")
                .arg(timePoints)
                .arg(series.points.size())
                .arg(least, 0, 'g', 2)};
}

QStringList readingNotes(const gf::core::ResultsSeries &series, const gf::core::Setup &setup)
{
    auto has = [&](const char *name) {
        return std::any_of(series.points.begin(), series.points.end(), [&](const gf::core::TimePoint &t) {
            return t.grid && t.grid->GetPointData()->GetArray(name);
        });
    };
    using Kind = gf::core::Load::Kind;
    QStringList notes;
    // A swing's own notes say what its reactions leave out.
    const bool loaded = !setup.steps.empty() && !gf::core::ofModes(setup.steps.back()) && std::any_of(setup.steps.begin(), setup.steps.end(), [](const gf::core::AnalysisStep &s) {
        return std::any_of(s.loads.begin(), s.loads.end(), [](const gf::core::Load &l) {
            return l.kind == Kind::Force || l.kind == Kind::Pressure || l.kind == Kind::Gravity;
        });
    });
    if (loaded && has("FORC"))
        notes << "a reaction at a held node that a load acts on as well is less that load: ccx gives what is left "
                 "there, so the sum over a support can fall short of the loads";
    std::set<QString> materials;
    for (const auto &[group, material] : setup.assign)
        materials.insert(material);
    if (materials.size() > 1 && has("STRESS"))
        notes << "where two materials meet, a node's stress is the average of both sides; each side's own is higher "
                 "or lower";
    return notes;
}

} // namespace gf::calculix
