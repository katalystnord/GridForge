#include "gui/MappedLook.h"

#include "core/Mapped.h"
#include "core/MaterialCard.h"
#include "core/MaterialChoice.h"
#include "gui/ResultsView.h"

#include <QCoreApplication>

#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkCutter.h>
#include <vtkDataSetSurfaceFilter.h>
#include <vtkDoubleArray.h>
#include <vtkExtractEdges.h>
#include <vtkFeatureEdges.h>
#include <vtkIdList.h>
#include <vtkIdTypeArray.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkPlane.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkTubeFilter.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace gf::gui {

namespace {

using Vec = std::array<double, 3>;

vtkIdTypeArray *elementsOf(vtkPolyData *p) { return vtkIdTypeArray::SafeDownCast(p->GetCellData()->GetArray("element")); }

// Each side with points of its own, in its element's one color: nothing mixed from its neighbors'.
vtkSmartPointer<vtkPolyData> inItsColor(vtkPolyData *from, const std::vector<double> &values)
{
    auto out = vtkSmartPointer<vtkPolyData>::New();
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    vtkNew<vtkCellArray> sides;
    vtkNew<vtkDoubleArray> shown;
    shown->SetName("shown");
    vtkIdTypeArray *element = elementsOf(from);
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; element && c < from->GetNumberOfCells(); ++c) {
        from->GetCellPoints(c, ids);
        if (ids->GetNumberOfIds() < 3)
            continue;
        sides->InsertNextCell(ids->GetNumberOfIds());
        for (vtkIdType k = 0; k < ids->GetNumberOfIds(); ++k) {
            sides->InsertCellPoint(points->InsertNextPoint(from->GetPoint(ids->GetId(k))));
            shown->InsertNextValue(values[size_t(element->GetValue(c))]);
        }
    }
    out->SetPoints(points);
    out->SetPolys(sides);
    out->GetPointData()->AddArray(shown);
    return out;
}

// A stick along each direction, one to a square of a grid that puts about 400 on what is seen.
vtkSmartPointer<vtkPolyData> sticksOn(vtkPolyData *seen, const std::vector<Vec> &ways)
{
    vtkIdTypeArray *element = elementsOf(seen);
    struct Place {
        Vec at;
        vtkIdType element;
    };
    std::vector<Place> places;
    double area = 0;
    vtkNew<vtkIdList> ids;
    for (vtkIdType c = 0; element && c < seen->GetNumberOfCells(); ++c) {
        seen->GetCellPoints(c, ids);
        const vtkIdType n = ids->GetNumberOfIds();
        if (n < 3)
            continue;
        Vec middle{};
        std::vector<Vec> x(static_cast<size_t>(n));
        for (vtkIdType k = 0; k < n; ++k) {
            seen->GetPoint(ids->GetId(k), x[size_t(k)].data());
            for (size_t d = 0; d < 3; ++d)
                middle[d] += x[size_t(k)][d] / double(n);
        }
        for (size_t k = 1; k + 1 < x.size(); ++k) {
            double a[3], b[3], cross[3];
            for (size_t d = 0; d < 3; ++d)
                a[d] = x[k][d] - x[0][d], b[d] = x[k + 1][d] - x[0][d];
            vtkMath::Cross(a, b, cross);
            area += vtkMath::Norm(cross) / 2;
        }
        places.push_back({middle, element->GetValue(c)});
    }
    const double apart = std::sqrt(area / 400);
    auto out = vtkSmartPointer<vtkPolyData>::New();
    if (!(apart > 0))
        return out;
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    vtkNew<vtkCellArray> lines;
    std::set<std::array<long long, 3>> taken;
    for (const Place &p : places) {
        const Vec &w = ways[size_t(p.element)];
        if (!std::isfinite(w[0]) || !taken.insert({llround(std::floor(p.at[0] / apart)), llround(std::floor(p.at[1] / apart)), llround(std::floor(p.at[2] / apart))}).second)
            continue;
        lines->InsertNextCell(2);
        for (double side : {-0.45, 0.45})
            lines->InsertCellPoint(points->InsertNextPoint(p.at[0] + side * apart * w[0], p.at[1] + side * apart * w[1], p.at[2] + side * apart * w[2]));
    }
    vtkNew<vtkPolyData> thin;
    thin->SetPoints(points);
    thin->SetLines(lines);
    vtkNew<vtkTubeFilter> tube;
    tube->SetInputData(thin);
    tube->SetRadius(0.05 * apart);
    tube->SetNumberOfSides(6);
    tube->CappingOn();
    tube->Update();
    out->ShallowCopy(tube->GetOutput());
    return out;
}

// A direction's elements by how far each lies off the line they lie along the most.
MappedLook::Shown directions(const char *key, vtkDataArray *of, const std::vector<vtkIdType> &elements)
{
    MappedLook::Shown out;
    out.key = key;
    double sum[3][3] = {};
    for (vtkIdType c : elements) {
        Vec w;
        of->GetTuple(c, w.data());
        out.ways.push_back(w);
        for (size_t i = 0; i < 3 && std::isfinite(w[0]); ++i)
            for (size_t j = 0; j < 3; ++j)
                sum[i][j] += w[i] * w[j];
    }
    double share = 0;
    out.middle = core::mainLine(sum, &share);
    // Its largest number above 0: a line has no front.
    if (*std::max_element(out.middle.begin(), out.middle.end(), [](double a, double b) { return std::abs(a) < std::abs(b); }) < 0)
        for (double &x : out.middle)
            x = -x;
    for (const Vec &w : out.ways) {
        double cross[3];
        vtkMath::Cross(w.data(), out.middle.data(), cross);
        out.values.push_back(vtkMath::DegreesFromRadians(std::atan2(vtkMath::Norm(cross), std::abs(vtkMath::Dot(w.data(), out.middle.data())))));
    }
    return out;
}

} // namespace

const MappedLook::Shown *MappedLook::find(const QString &key) const
{
    const auto at = std::find_if(shown.begin(), shown.end(), [&](const Shown &s) { return s.key == key; });
    return at == shown.end() ? nullptr : &*at;
}

MappedLook lookAtPart(const core::ResultsSeries &mesh, const core::Setup &setup, const QString &group, const QString &studyDir)
{
    MappedLook look;
    look.group = group;
    const auto from = setup.mapped.find(group);
    const auto set = std::find_if(mesh.sets.begin(), mesh.sets.end(), [&](const core::NamedSet &s) { return !s.nodes && s.name == group; });
    if (from == setup.mapped.end() || mesh.points.empty() || set == mesh.sets.end() || set->members.empty()) {
        look.error = QString("the mesh has no elements of %1").arg(group);
        return look;
    }
    // As the solve reads it, this part alone and whatever its steps are.
    core::Setup one = setup;
    one.steps.clear();
    one.mapped = {*from};
    if (!core::fillFromCards(one, studyDir, &look.error))
        return look;
    std::map<QString, QStringList> notes;
    const auto grid = core::withMapped(mesh, one, studyDir, &notes, &look.error);
    if (!grid)
        return look;
    look.notes = notes[group];

    const std::vector<vtkIdType> &elements = set->members;
    if (vtkDataArray *density = grid->GetCellData()->GetArray(core::kMappedDensity)) {
        MappedLook::Shown rho;
        rho.key = "Density";
        for (vtkIdType c : elements)
            rho.values.push_back(density->GetTuple1(c));
        look.shown.push_back(rho);
        const auto given = one.assign.find(group);
        if (const core::Material *m = given == one.assign.end() ? nullptr : one.material(given->second)) {
            const auto own = m->values.find("Density");
            for (const auto &[key, table] : m->byDensity) {
                MappedLook::Shown v;
                v.key = key;
                for (double r : rho.values) {
                    const double at = std::isfinite(r) ? r : own != m->values.end() ? own->second : NAN;
                    v.values.push_back(std::isfinite(at) ? core::valueAtDensity(*m, key, at) : NAN);
                }
                look.shown.push_back(v);
            }
        }
    }
    for (const auto &[key, name] : {std::pair{"X", core::kMappedX}, std::pair{"Y", core::kMappedY}})
        if (vtkDataArray *ways = grid->GetCellData()->GetArray(name); ways && !(key[0] == 'X' ? from->second.x : from->second.y).isEmpty())
            look.shown.push_back(directions(key, ways, elements));

    // Its elements alone, on points of their own.
    look.part = vtkSmartPointer<vtkUnstructuredGrid>::New();
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    vtkNew<vtkIdTypeArray> number;
    number->SetName("element");
    std::vector<vtkIdType> here(size_t(grid->GetNumberOfPoints()), -1);
    vtkNew<vtkIdList> ids;
    look.part->Allocate(vtkIdType(elements.size()));
    for (size_t k = 0; k < elements.size(); ++k) {
        grid->GetCellPoints(elements[k], ids);
        for (vtkIdType i = 0; i < ids->GetNumberOfIds(); ++i) {
            vtkIdType &p = here[size_t(ids->GetId(i))];
            if (p < 0)
                p = points->InsertNextPoint(grid->GetPoint(ids->GetId(i)));
            ids->SetId(i, p);
        }
        look.part->InsertNextCell(grid->GetCellType(elements[k]), ids);
        number->InsertNextValue(vtkIdType(k));
    }
    look.part->SetPoints(points);
    look.part->GetCellData()->AddArray(number);

    auto kept = [](vtkPolyData *p) {
        auto out = vtkSmartPointer<vtkPolyData>::New();
        out->ShallowCopy(p);
        return out;
    };
    vtkNew<vtkDataSetSurfaceFilter> outside, corners;
    outside->SetInputData(look.part);
    outside->Update();
    look.outside = kept(outside->GetOutput());
    corners->SetInputData(look.part);
    corners->SetNonlinearSubdivisionLevel(0);
    vtkNew<vtkExtractEdges> edges;
    edges->SetInputConnection(corners->GetOutputPort());
    edges->Update();
    look.edges = kept(edges->GetOutput());
    vtkNew<vtkFeatureEdges> outline;
    outline->SetInputConnection(corners->GetOutputPort());
    outline->NonManifoldEdgesOff();
    outline->ColoringOff();
    outline->Update();
    look.outline = kept(outline->GetOutput());
    return look;
}

ResultsFrame mappedFrame(const MappedLook &look, const QString &key, const SliceAsk &cut)
{
    ResultsFrame f;
    const MappedLook::Shown *shown = look.find(key);
    if (!shown || !look.outside)
        return f;
    f.k = 0;
    f.field = key;
    f.length = look.part->GetLength();
    f.surface = inItsColor(look.outside, shown->values);
    f.edges = look.edges;
    f.outline = look.outline;
    double lo = INFINITY, hi = -INFINITY;
    for (double v : shown->values)
        if (std::isfinite(v))
            lo = std::min(lo, v), hi = std::max(hi, v);
    f.held = lo <= hi;
    if (!shown->ways.empty())
        lo = 0, hi = std::max(hi, 1.0);  // degrees: none is none, and a hair is not the whole bar
    f.range = f.overall = f.held ? std::pair{lo, hi} : std::pair{0.0, 0.0};
    vtkPolyData *seen = look.outside;
    vtkNew<vtkCutter> across;
    if (cut.shown) {
        double b[6];
        look.part->GetBounds(b);
        f.sliceAxis = std::clamp(cut.axis, 0, 2);
        // Just inside its ends: at them a flat side is met by no element, or by two.
        f.slicedAt = sliceAt(b, f.sliceAxis, std::clamp(cut.fraction, 1e-4, 1 - 1e-4));
        double at[3] = {0, 0, 0}, way[3] = {0, 0, 0};
        at[f.sliceAxis] = f.slicedAt;
        way[f.sliceAxis] = 1;
        vtkNew<vtkPlane> plane;
        plane->SetOrigin(at);
        plane->SetNormal(way);
        across->SetInputData(look.part);
        across->SetCutFunction(plane);
        across->Update();
        seen = across->GetOutput();
        f.slice = inItsColor(seen, shown->values);
    }
    if (!shown->ways.empty())
        f.arrows = sticksOn(seen, shown->ways);
    return f;
}

MappedWords mappedWords(const MappedLook &look, const core::Setup &setup, const ResultsFrame &frame)
{
    auto tr = [](const char *s) { return QCoreApplication::translate("gf::gui::MainWindow", s); };
    MappedWords w;
    const MappedLook::Shown *shown = look.find(frame.field);
    const auto from = setup.mapped.find(look.group);
    if (!shown || from == setup.mapped.end())
        return w;
    const bool way = !shown->ways.empty();
    const QString unit = way ? tr("degrees") : core::valueUnit(shown->key, setup.units);
    w.title = way ? tr("%1, off its middle").arg(shown->key) : core::valueLabel(shown->key);
    if (!unit.isEmpty())
        w.title += '\n' + unit;
    w.caption = tr("%1, not solved: what each of its %2 elements takes from %3").arg(look.group).arg(qlonglong(shown->values.size())).arg(from->second.file);
    if (way) {
        QStringList along;
        for (double x : shown->middle)
            along << QString::number(std::abs(x) < 5e-4 ? 0 : x, 'g', 3);
        w.caption += '\n' + tr("the middle one lies along (%1); sticks: the material's %2").arg(along.join(", "), shown->key);
    } else if (shown->key != "Density") {
        w.caption += '\n' + tr("by the material's table against density");
    }
    if (std::any_of(shown->values.begin(), shown->values.end(), [](double v) { return !std::isfinite(v); }))
        w.caption += '\n' + tr("gray: the file has none there, and the material's own is taken");
    if (const QString cut = sliceWords(frame, setup.units); !cut.isEmpty())
        w.caption += '\n' + cut;
    return w;
}

} // namespace gf::gui
