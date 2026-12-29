#include "core/Mapped.h"

#include "core/Setup.h"

#include <QDir>
#include <QFileInfo>

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkDoubleArray.h>
#include <vtkGenericCell.h>
#include <vtkImageData.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkStaticCellLocator.h>
#include <vtkUnstructuredGrid.h>
#include <vtkXMLImageDataReader.h>
#include <vtkXMLUnstructuredGridReader.h>

#include <algorithm>
#include <cmath>

namespace gf::core {

const char *const kMappedX = "mapped X";
const char *const kMappedY = "mapped Y";
const char *const kMappedDensity = "mapped density";

double metresIn(const QString &unit)
{
    return unit == "m" ? 1 : unit == "mm" ? 1e-3 : unit == "um" ? 1e-6 : 0;
}

double kilogramsPerCubicMetreIn(const QString &unit)
{
    return unit == "kg/m^3" ? 1 : unit == "g/cm^3" ? 1e3 : unit == "t/mm^3" ? 1e12 : 0;
}

namespace {

using Vec = std::array<double, 3>;
using Shares = std::vector<std::pair<vtkIdType, double>>;  // tuples of the file's arrays, and how much of each

// Points spread evenly through a cell, by its own coordinates.
std::vector<Vec> spread(int cellType, int fineness)
{
    std::vector<Vec> out;
    const int n = fineness;  // n + 1 to an edge
    const bool tet = cellType == VTK_TETRA || cellType == VTK_QUADRATIC_TETRA;
    const bool wedge = cellType == VTK_WEDGE || cellType == VTK_QUADRATIC_WEDGE;
    for (int i = 0; i <= n; ++i)
        for (int j = 0; j <= n; ++j)
            for (int k = 0; k <= n; ++k) {
                if (tet && i + j + k > n)
                    continue;
                if (wedge && i + j > n)
                    continue;
                const double corner = tet ? 0.25 : 1 / 3.0, middle = 0.5;
                const bool slanted = tet || wedge;
                out.push_back({(i + (slanted ? corner : middle)) / (n + 1), (j + (slanted ? corner : middle)) / (n + 1), (k + (tet ? corner : middle)) / (n + 1)});
            }
    return out;
}

// The line most of the directions lie along, from the sum of each times itself; how much of them it has, 0 to 1.
Vec mainLine(const double sum[3][3], double *share)
{
    double a[3][3], vectors[3][3], values[3];
    double *rows[3] = {a[0], a[1], a[2]}, *out[3] = {vectors[0], vectors[1], vectors[2]};
    const double all = sum[0][0] + sum[1][1] + sum[2][2];
    for (int i : {0, 1, 2})
        for (int j : {0, 1, 2})
            a[i][j] = all > 0 ? sum[i][j] / all : 0;
    vtkMath::Jacobi(rows, values, out);  // the largest first
    *share = all > 0 ? values[0] : 0;
    return {vectors[0][0], vectors[1][0], vectors[2][0]};
}

// The file, asked at a point.
struct Source {
    vtkSmartPointer<vtkImageData> image;
    vtkSmartPointer<vtkUnstructuredGrid> cells;
    vtkNew<vtkStaticCellLocator> locator;
    vtkNew<vtkGenericCell> cell;
    double size = 0;  // of a voxel, its shortest side; or of a cell

    // The file read; null and *why where it cannot be. `name` is what to call it.
    vtkDataSet *open(const QString &path, const QString &name, QString *why)
    {
        const QByteArray file = path.toUtf8();
        if (!QFileInfo(path).isFile()) {
            *why = QString("no file %1").arg(name);
            return nullptr;
        }
        if (path.endsWith(".vti", Qt::CaseInsensitive)) {
            vtkNew<vtkXMLImageDataReader> reader;
            reader->SetFileName(file.constData());
            reader->Update();
            image = reader->GetOutput();
            if (!image || image->GetNumberOfCells() < 1 || image->GetDataDimension() != 3) {
                *why = QString("%1 holds no voxels in three directions").arg(name);
                return nullptr;
            }
            const double *s = image->GetSpacing();
            size = std::min({s[0], s[1], s[2]});
            return image;
        }
        if (path.endsWith(".vtu", Qt::CaseInsensitive)) {
            vtkNew<vtkXMLUnstructuredGridReader> reader;
            reader->SetFileName(file.constData());
            reader->Update();
            cells = reader->GetOutput();
            if (!cells || cells->GetNumberOfCells() < 1) {
                *why = QString("%1 holds no cells").arg(name);
                return nullptr;
            }
            locator->SetDataSet(cells);
            locator->BuildLocator();
            double b[6];
            cells->GetBounds(b);
            size = std::cbrt((b[1] - b[0]) * (b[3] - b[2]) * (b[5] - b[4]) / double(cells->GetNumberOfCells()));
            return cells;
        }
        *why = QString("%1: values place by place are read from .vti (voxels) or .vtu (cells)").arg(name);
        return nullptr;
    }

    // What the value at x is made of, in the file's cells and in its points; false outside it.
    bool at(const Vec &x, vtkIdType *in, Shares *points)
    {
        points->clear();
        double here[3] = {x[0], x[1], x[2]}, own[3], weights[64];
        if (image) {
            int ijk[3];
            // In voxels: vtk's own counts a point on the far side as outside.
            double index[3];
            image->TransformPhysicalPointToContinuousIndex(here, index);
            const int *e = image->GetExtent();
            for (int d : {0, 1, 2}) {
                if (e[2 * d] == e[2 * d + 1] || !(index[d] >= e[2 * d] - 1e-9) || !(index[d] <= e[2 * d + 1] + 1e-9))
                    return false;
                ijk[d] = std::clamp(int(std::floor(index[d])), e[2 * d], e[2 * d + 1] - 1);
                own[d] = std::clamp(index[d] - ijk[d], 0.0, 1.0);
            }
            *in = image->ComputeCellId(ijk);
            for (int corner = 0; corner < 8; ++corner) {
                int p[3];
                double w = 1;
                for (int d : {0, 1, 2}) {
                    const int far = corner >> d & 1;
                    p[d] = ijk[d] + far;
                    w *= far ? own[d] : 1 - own[d];
                }
                if (w > 0)
                    points->push_back({image->ComputePointId(p), w});
            }
            return true;
        }
        *in = locator->FindCell(here, 0, cell, own, weights);
        if (*in < 0)
            return false;
        double sum = 0;
        for (vtkIdType k = 0; k < cell->GetNumberOfPoints(); ++k)
            sum += std::max(0.0, weights[k]);  // a curved cell's go below 0
        for (vtkIdType k = 0; k < cell->GetNumberOfPoints(); ++k)
            if (weights[k] > 0)
                points->push_back({cell->GetPointId(k), weights[k] / sum});
        return true;
    }
};

} // namespace

MappedFile lookAtMapped(const QString &path, QString *error)
{
    MappedFile out;
    Source source;
    QString why;
    vtkDataSet *data = source.open(path, QFileInfo(path).fileName(), &why);
    if (data) {
        double b[6];
        data->GetBounds(b);
        out.size = {b[1] - b[0], b[3] - b[2], b[5] - b[4]};
        out.places = data->GetNumberOfCells();
        for (vtkFieldData *f : {static_cast<vtkFieldData *>(data->GetCellData()), static_cast<vtkFieldData *>(data->GetPointData())})
            for (int k = 0; k < f->GetNumberOfArrays(); ++k) {
                vtkDataArray *a = f->GetArray(k);
                if (!a || !a->GetName() || (a->GetNumberOfComponents() != 1 && a->GetNumberOfComponents() != 3))
                    continue;
                const QString name = QString::fromUtf8(a->GetName());
                if (std::any_of(out.arrays.begin(), out.arrays.end(), [&](const MappedFile::Array &o) { return o.name == name; }))
                    continue;  // of the cells and of the points: the cells' is read
                double range[2] = {0, 0};
                a->GetFiniteRange(range, 0);
                out.arrays.push_back({name, a->GetNumberOfComponents(), range[0], range[1]});
            }
        if (out.arrays.empty())
            why = QString("%1 holds no density and no directions: nothing with one number or three to a place").arg(QFileInfo(path).fileName());
    }
    if (error)
        *error = why;
    return why.isEmpty() ? out : MappedFile{};
}

MappedValues readMapped(const QString &path, const Mapped &from, vtkUnstructuredGrid *mesh, const std::vector<vtkIdType> &elements,
                        double lengthInFile, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return MappedValues{};
    };
    Source source;
    QString unread;
    vtkDataSet *data = source.open(path, from.file, &unread);
    if (!data)
        return fail(unread);

    // One array, or a direction's x, y and z in three.
    struct Read {
        std::vector<vtkDataArray *> arrays;
        bool points = false;
        bool any() const { return !arrays.empty(); }
        void tuple(vtkIdType at, double *v) const
        {
            if (arrays.size() == 1)
                arrays[0]->GetTuple(at, v);
            else
                for (size_t k = 0; k < arrays.size(); ++k)
                    v[k] = arrays[k]->GetTuple1(at);
        }
    };
    QString missing;
    auto find = [&](const QStringList &wanted, int parts) {
        Read r;
        for (const QString &name : wanted) {
            vtkDataArray *a = nullptr;
            for (bool points : {false, true}) {
                if (a || (!r.arrays.empty() && points != r.points))
                    continue;  // a direction's three are all of the cells or all of the points
                a = (points ? static_cast<vtkFieldData *>(data->GetPointData()) : data->GetCellData())->GetArray(name.toUtf8().constData());
                if (a)
                    r.points = points;
            }
            const int each = wanted.size() == 1 ? parts : 1;
            if (!a) {
                QStringList has;
                for (vtkFieldData *f : {static_cast<vtkFieldData *>(data->GetCellData()), static_cast<vtkFieldData *>(data->GetPointData())})
                    for (int k = 0; k < f->GetNumberOfArrays(); ++k)
                        if (f->GetArray(k))
                            has << QString::fromUtf8(f->GetArray(k)->GetName());
                missing = QString("%1 has no \"%2\"; it has %3").arg(from.file, name, has.isEmpty() ? QString("nothing") : has.join(", "));
                return Read{};
            }
            if (a->GetNumberOfComponents() != each) {
                missing = QString("%1: \"%2\" has %3 numbers to a place, not %4").arg(from.file, name).arg(a->GetNumberOfComponents()).arg(each);
                return Read{};
            }
            r.arrays.push_back(a);
        }
        return r;
    };
    const Read alongX = find(from.x, 3), alongY = missing.isEmpty() ? find(from.y, 3) : Read{},
               density = missing.isEmpty() ? find(from.density.isEmpty() ? QStringList() : QStringList{from.density}, 1) : Read{};
    if (!missing.isEmpty())
        return fail(missing);

    MappedValues out;
    if (alongX.any())
        out.x.assign(elements.size(), {NAN, NAN, NAN});
    if (alongY.any())
        out.y.assign(elements.size(), {NAN, NAN, NAN});
    if (density.any())
        out.density.assign(elements.size(), NAN);
    // Up to 4 or 816 points to an element: a grid of voxels is asked quickly, cells are searched for.
    const int finest = source.image ? 14 : 5;
    std::map<std::pair<int, int>, std::vector<Vec>> patterns;
    vtkNew<vtkGenericCell> cell;
    Shares shares;
    vtkIdType outside = 0, thin = 0, mixed = 0, light = 0, noX = 0, noY = 0;
    Vec firstOutside{};
    for (size_t k = 0; k < elements.size(); ++k) {
        mesh->GetCell(elements[k], cell);
        double b[6];
        cell->GetBounds(b);
        const double edge = std::max({b[1] - b[0], b[3] - b[2], b[5] - b[4]}) * lengthInFile;
        const int fineness = std::clamp(int(std::ceil(edge / source.size)) - 1, 1, finest);
        std::vector<Vec> &pattern = patterns[{cell->GetCellType(), fineness}];
        if (pattern.empty())
            pattern = spread(cell->GetCellType(), fineness);
        // Of each value, the places that have it, and what they add up to: the mean of a
        // direction is of the line it lies on.
        double sumX[3][3] = {}, sumY[3][3] = {}, mass = 0;
        int within = 0, ofX = 0, ofY = 0, ofDensity = 0;
        for (Vec own : pattern) {
            double x[3], weights[64];
            int sub = 0;
            cell->EvaluateLocation(sub, own.data(), x, weights);
            vtkIdType in = -1;
            if (!source.at({x[0] * lengthInFile, x[1] * lengthInFile, x[2] * lengthInFile}, &in, &shares))
                continue;
            ++within;
            auto add = [&](const Read &r, double to[3][3]) {
                double here[3][3] = {};
                auto one = [&](vtkIdType tuple, double w) {
                    double v[3];
                    r.tuple(tuple, v);
                    const double size = vtkMath::Norm(v);
                    if (!(size > 0) || !std::isfinite(size))
                        return false;
                    for (int i : {0, 1, 2})
                        for (int j : {0, 1, 2})
                            here[i][j] += w * v[i] * v[j] / (size * size);
                    return true;
                };
                if (!r.points) {
                    if (!one(in, 1))
                        return 0;
                } else {
                    for (const auto &[p, w] : shares)
                        if (!one(p, w))
                            return 0;
                }
                for (int i : {0, 1, 2})
                    for (int j : {0, 1, 2})
                        to[i][j] += here[i][j];
                return 1;
            };
            if (alongX.any())
                ofX += add(alongX, sumX);
            if (alongY.any())
                ofY += add(alongY, sumY);
            if (density.any()) {
                double rho = 0, v = 0;
                if (!density.points)
                    density.tuple(in, &rho);
                else
                    for (const auto &[p, w] : shares)
                        density.tuple(p, &v), rho += w * v;
                if (std::isfinite(rho))
                    mass += rho, ++ofDensity;
            }
        }
        if (!within) {
            if (!outside++)
                firstOutside = {0.5 * (b[0] + b[1]), 0.5 * (b[2] + b[3]), 0.5 * (b[4] + b[5])};
            continue;
        }
        const int all = int(pattern.size());
        thin += (alongX.any() && ofX && 2 * ofX < all) || (alongY.any() && ofY && 2 * ofY < all) || (density.any() && ofDensity && 2 * ofDensity < all);
        if (ofDensity) {
            out.density[k] = mass / ofDensity;
            light += !(out.density[k] > 0);
        }
        double share = 1;
        if (ofX) {
            out.x[k] = mainLine(sumX, &share);
            mixed += share < 0.75;  // they lie 30 degrees off it, or more
        }
        noX += alongX.any() && !ofX;
        noY += alongY.any() && !ofY;
        if (ofY && !ofX) {
            out.y[k] = mainLine(sumY, &share);
            mixed += share < 0.75;
        } else if (ofY) {
            // As much of it as is square to X.
            const Vec x = out.x[k];
            double square[3][3], flat[3][3] = {}, half[3][3] = {};
            for (int i : {0, 1, 2})
                for (int j : {0, 1, 2})
                    square[i][j] = (i == j) - x[size_t(i)] * x[size_t(j)];
            for (int i : {0, 1, 2})
                for (int j : {0, 1, 2})
                    for (int m : {0, 1, 2})
                        half[i][j] += square[i][m] * sumY[m][j];
            for (int i : {0, 1, 2})
                for (int j : {0, 1, 2})
                    for (int m : {0, 1, 2})
                        flat[i][j] += half[i][m] * square[m][j];
            if (flat[0][0] + flat[1][1] + flat[2][2] > 1e-6 * ofY)
                out.y[k] = mainLine(flat, &share);
            else
                ++noY;  // it says the same as X
        }
    }
    const QString file = from.file;
    const auto count = qlonglong(elements.size());
    if (outside)
        return fail(QString("%1 of %2 elements lie outside %3, the first near (%4, %5, %6). Are its lengths in %7, and does it lie where the part does?")
                        .arg(outside).arg(count).arg(file).arg(firstOutside[0], 0, 'g', 4).arg(firstOutside[1], 0, 'g', 4).arg(firstOutside[2], 0, 'g', 4).arg(from.length));
    if (light)
        return fail(QString("%1: \"%2\" is 0 or below in %3 elements; a density is above 0").arg(file, from.density).arg(light));
    if (thin)
        out.notes << QString("%1 has a value in under half of %2 of %3 elements, which take what it says of the rest").arg(file).arg(thin).arg(count);
    if (mixed)
        out.notes << QString("%1: in %2 of %3 elements its directions lie 30 degrees or more off their middle one, which the element takes; a finer mesh follows them better")
                         .arg(file).arg(mixed).arg(count);
    for (const auto &[none, name] : {std::pair{noX, 'X'}, std::pair{noY, 'Y'}})
        if (none)
            out.notes << QString("%1 has no %2 in %3 of %4 elements, which take the part's own").arg(file).arg(QChar(name)).arg(none).arg(count);
    if (const auto none = std::count_if(out.density.begin(), out.density.end(), [](double d) { return !std::isfinite(d); }))
        out.notes << QString("%1 has no density in %2 of %3 elements, which take the material's own").arg(file).arg(qlonglong(none)).arg(count);
    if (error)
        error->clear();
    return out;
}

vtkSmartPointer<vtkUnstructuredGrid> withMapped(const ResultsSeries &mesh, const Setup &setup, const QString &studyDir, std::map<QString, QStringList> *notes, QString *error)
{
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    auto out = vtkSmartPointer<vtkUnstructuredGrid>::New();
    out->ShallowCopy(grid);
    if (error)
        error->clear();
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return nullptr;
    };
    const double study = setup.units == Units::MillimetreNewtonSecond ? 1e-3 : 1;
    const double perStudyDensity = setup.units == Units::MillimetreNewtonSecond ? 1e12 : 1;
    std::map<QString, vtkSmartPointer<vtkDoubleArray>> arrays;
    auto array = [&](const char *name, int parts) {
        vtkSmartPointer<vtkDoubleArray> &a = arrays[name];
        if (!a) {
            a = vtkSmartPointer<vtkDoubleArray>::New();
            a->SetName(name);
            a->SetNumberOfComponents(parts);
            a->SetNumberOfTuples(grid->GetNumberOfCells());
            a->Fill(NAN);
            out->GetCellData()->AddArray(a);
        }
        return a.Get();
    };
    for (const auto &[group, from] : setup.mapped) {
        for (const AnalysisStep &step : setup.steps)
            if (step.kind != "static" && step.kind != "buckle" && step.kind != "frequency" && !ofModes(step))
                return fail(QString("step %1: a %2 step with values place by place in %3 is not checked yet").arg(step.name, step.kind, group));
        const auto set = std::find_if(mesh.sets.begin(), mesh.sets.end(), [&](const NamedSet &s) { return !s.nodes && s.name == group; });
        if (set == mesh.sets.end())
            return fail(QString("mapped.%1: the mesh has no elements of it").arg(group));
        QString why;
        MappedValues v = readMapped(QDir(studyDir).filePath(from.file), from, grid, set->members, study / metresIn(from.length), &why);
        if (!why.isEmpty())
            return fail(QString("mapped.%1: %2").arg(group, why));
        // What the file leaves out of the three axes is the part's own, made square to what it gives.
        const Orientation own = setup.orientationOf(group);
        const bool turned = !v.x.empty() || !v.y.empty();
        for (size_t k = 0; k < set->members.size(); ++k) {
            const vtkIdType c = set->members[k];
            if (turned) {
                double b[6];
                grid->GetCellBounds(c, b);
                const Vec middle{0.5 * (b[0] + b[1]), 0.5 * (b[2] + b[3]), 0.5 * (b[4] + b[5])};
                const bool hasX = !v.x.empty() && std::isfinite(v.x[k][0]), hasY = !v.y.empty() && std::isfinite(v.y[k][0]);
                std::optional<std::array<Vec, 3>> axes;
                if (hasX && hasY) {
                    axes = orientationAxes({v.x[k], v.y[k], {}}, middle);
                } else if (hasX) {
                    axes = orientationAxes({v.x[k], own.y, own.center}, middle);
                    if (!axes)
                        axes = orientationAxes({v.x[k], mostSquare(v.x[k]), {}}, middle);
                } else if (hasY) {
                    // Y kept, and X made square to it: the axes of X about Y, read back.
                    auto about = orientationAxes({v.y[k], own.x, {}}, middle);
                    if (!about)
                        about = orientationAxes({v.y[k], mostSquare(v.y[k]), {}}, middle);
                    axes = std::array<Vec, 3>{(*about)[1], (*about)[0], {}};
                } else {
                    axes = orientationAxes(own, middle);
                }
                if (!axes)
                    return fail(QString("mapped.%1: element %2 lies on the line its Y points out from, and has none").arg(group).arg(c + 1));
                array(kMappedX, 3)->SetTuple(c, (*axes)[0].data());
                array(kMappedY, 3)->SetTuple(c, (*axes)[1].data());
            }
            if (!v.density.empty())
                array(kMappedDensity, 1)->SetValue(c, v.density[k] * kilogramsPerCubicMetreIn(from.densityUnit) / perStudyDensity);
        }
        // Said, and never refused, where the material does not go by what the file gives.
        if (const auto given = setup.assign.find(group); given != setup.assign.end())
            if (const Material *m = setup.material(given->second)) {
                if (turned && !byDirection(*m))
                    v.notes << QString("%1 is the same in all directions, so the directions in %2 change nothing").arg(m->name, from.file);
                if (!v.density.empty() && m->byDensity.empty())
                    v.notes << QString("the density in %1 is each element's own; the stiffness of %2 has no table against density, and is the same throughout").arg(from.file, m->name);
            }
        if (notes)
            (*notes)[group] = v.notes;
    }
    return out;
}

} // namespace gf::core
