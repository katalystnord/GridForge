#include "core/Scan.h"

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

const char *const kScanAlong = "scan along";
const char *const kScanAcross = "scan across";
const char *const kScanDensity = "scan density";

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
            *why = QString("no scan %1").arg(name);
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
        *why = QString("%1: a scan is read from .vti (voxels) or .vtu (cells)").arg(name);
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

ScanFile lookAtScan(const QString &path, QString *error)
{
    ScanFile out;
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
                if (std::any_of(out.arrays.begin(), out.arrays.end(), [&](const ScanFile::Array &o) { return o.name == name; }))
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
    return why.isEmpty() ? out : ScanFile{};
}

ScanValues readScan(const QString &path, const Scan &scan, vtkUnstructuredGrid *mesh, const std::vector<vtkIdType> &elements,
                    double lengthInFile, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return ScanValues{};
    };
    Source source;
    QString unread;
    vtkDataSet *data = source.open(path, scan.file, &unread);
    if (!data)
        return fail(unread);

    struct Read {
        vtkDataArray *array = nullptr;
        bool points = false;
    };
    QString missing;
    auto find = [&](const QString &wanted, int parts) {
        Read r;
        if (wanted.isEmpty() || !missing.isEmpty())
            return r;
        r.array = data->GetCellData()->GetArray(wanted.toUtf8().constData());
        if (!r.array) {
            r.array = data->GetPointData()->GetArray(wanted.toUtf8().constData());
            r.points = true;
        }
        if (!r.array) {
            QStringList has;
            for (vtkFieldData *f : {static_cast<vtkFieldData *>(data->GetCellData()), static_cast<vtkFieldData *>(data->GetPointData())})
                for (int k = 0; k < f->GetNumberOfArrays(); ++k)
                    if (f->GetArray(k))
                        has << QString::fromUtf8(f->GetArray(k)->GetName());
            missing = QString("%1 has no \"%2\"; it has %3").arg(scan.file, wanted, has.isEmpty() ? QString("nothing") : has.join(", "));
        } else if (r.array->GetNumberOfComponents() != parts) {
            missing = QString("%1: \"%2\" has %3 numbers to a place, not %4").arg(scan.file, wanted).arg(r.array->GetNumberOfComponents()).arg(parts);
        }
        return r;
    };
    const Read along = find(scan.along, 3), across = find(scan.across, 3), density = find(scan.density, 1);
    if (!missing.isEmpty())
        return fail(missing);

    ScanValues out;
    if (along.array) {
        out.along.assign(elements.size(), {NAN, NAN, NAN});
        out.across = out.along;
    }
    if (density.array)
        out.density.assign(elements.size(), NAN);
    // Up to 4 or 816 points to an element: a grid of voxels is asked quickly, cells are searched for.
    const int finest = source.image ? 14 : 5;
    std::map<std::pair<int, int>, std::vector<Vec>> patterns;
    vtkNew<vtkGenericCell> cell;
    Shares shares;
    vtkIdType without = 0, thin = 0, mixed = 0, light = 0;
    Vec firstWithout{};
    for (size_t k = 0; k < elements.size(); ++k) {
        mesh->GetCell(elements[k], cell);
        double b[6];
        cell->GetBounds(b);
        const double edge = std::max({b[1] - b[0], b[3] - b[2], b[5] - b[4]}) * lengthInFile;
        const int fineness = std::clamp(int(std::ceil(edge / source.size)) - 1, 1, finest);
        std::vector<Vec> &pattern = patterns[{cell->GetCellType(), fineness}];
        if (pattern.empty())
            pattern = spread(cell->GetCellType(), fineness);
        double lines[3][3] = {}, crossing[3][3] = {}, mass = 0;
        int found = 0;
        std::vector<Vec> ways;
        for (Vec own : pattern) {
            double x[3], weights[64];
            int sub = 0;
            cell->EvaluateLocation(sub, own.data(), x, weights);
            vtkIdType in = -1;
            if (!source.at({x[0] * lengthInFile, x[1] * lengthInFile, x[2] * lengthInFile}, &in, &shares))
                continue;
            bool whole = true;
            double a[3][3] = {}, c[3][3] = {}, rho = 0;
            auto add = [&](const Read &r, double to[3][3]) {
                auto one = [&](vtkIdType tuple, double w) {
                    double v[3];
                    r.array->GetTuple(tuple, v);
                    const double size = vtkMath::Norm(v);
                    if (!(size > 0) || !std::isfinite(size)) {
                        whole = false;
                        return;
                    }
                    for (int i : {0, 1, 2})
                        for (int j : {0, 1, 2})
                            to[i][j] += w * v[i] * v[j] / (size * size);
                };
                if (!r.points)
                    one(in, 1);
                else
                    for (const auto &[p, w] : shares)
                        one(p, w);
            };
            if (along.array)
                add(along, a), add(across, c);
            if (density.array) {
                if (!density.points)
                    rho = density.array->GetTuple1(in);
                else
                    for (const auto &[p, w] : shares)
                        rho += w * density.array->GetTuple1(p);
                whole = whole && std::isfinite(rho);
            }
            if (!whole)
                continue;
            ++found;
            mass += rho;
            for (int i : {0, 1, 2})
                for (int j : {0, 1, 2})
                    lines[i][j] += a[i][j], crossing[i][j] += c[i][j];
        }
        if (!found) {
            if (!without++) {
                double middle[3] = {0.5 * (b[0] + b[1]), 0.5 * (b[2] + b[3]), 0.5 * (b[4] + b[5])};
                firstWithout = {middle[0], middle[1], middle[2]};
            }
            continue;
        }
        thin += 2 * found < int(pattern.size());
        if (density.array) {
            out.density[k] = mass / found;
            light += !(out.density[k] > 0);
        }
        if (along.array) {
            double share = 0;
            const Vec x = mainLine(lines, &share);
            mixed += share < 0.75;  // they lie 30 degrees off it, or more
            // Across, as much of it as is square to the grain.
            double square[3][3], flat[3][3] = {}, half[3][3] = {};
            for (int i : {0, 1, 2})
                for (int j : {0, 1, 2})
                    square[i][j] = (i == j) - x[size_t(i)] * x[size_t(j)];
            for (int i : {0, 1, 2})
                for (int j : {0, 1, 2})
                    for (int m : {0, 1, 2})
                        half[i][j] += square[i][m] * crossing[m][j];
            for (int i : {0, 1, 2})
                for (int j : {0, 1, 2})
                    for (int m : {0, 1, 2})
                        flat[i][j] += half[i][m] * square[m][j];
            double left = 0;
            const double size = flat[0][0] + flat[1][1] + flat[2][2];
            Vec y = mainLine(flat, &left);
            if (!(size > 1e-6 * found)) {  // it says the same as along: any way square to it
                const int least = std::abs(x[0]) <= std::abs(x[1]) && std::abs(x[0]) <= std::abs(x[2]) ? 0 : std::abs(x[1]) <= std::abs(x[2]) ? 1 : 2;
                y = {square[0][least], square[1][least], square[2][least]};
            }
            const double off = y[0] * x[0] + y[1] * x[1] + y[2] * x[2];
            double length = 0;
            for (size_t d : {size_t(0), size_t(1), size_t(2)})
                y[d] -= off * x[d], length += y[d] * y[d];
            for (double &d : y)
                d /= std::sqrt(length);
            out.along[k] = x;
            out.across[k] = y;
        }
    }
    if (without)
        return fail(QString("%1 says nothing of %2 of %3 elements, the first near (%4, %5, %6): they lie outside it, or where it has no value. Are its lengths in %7, and does it lie where "
                            "the part does?")
                        .arg(scan.file).arg(without).arg(elements.size()).arg(firstWithout[0], 0, 'g', 4).arg(firstWithout[1], 0, 'g', 4).arg(firstWithout[2], 0, 'g', 4).arg(scan.length));
    if (light)
        return fail(QString("%1: \"%2\" is 0 or below in %3 elements; a density is above 0").arg(scan.file, scan.density).arg(light));
    if (thin)
        out.notes << QString("%1 says nothing of over half of %2 of %3 elements, which take what it says of the rest").arg(scan.file).arg(thin).arg(elements.size());
    if (mixed)
        out.notes << QString("%1: in %2 of %3 elements the grain runs many ways, 30 degrees or more off its middle one, which they take; a finer mesh follows it better")
                         .arg(scan.file).arg(mixed).arg(elements.size());
    if (error)
        error->clear();
    return out;
}

vtkSmartPointer<vtkUnstructuredGrid> withScans(const ResultsSeries &mesh, const Setup &setup, const QString &studyDir, std::map<QString, QStringList> *notes, QString *error)
{
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    auto out = vtkSmartPointer<vtkUnstructuredGrid>::New();
    out->ShallowCopy(grid);
    if (error)
        error->clear();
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
    for (const auto &[group, scan] : setup.scans) {
        for (const AnalysisStep &step : setup.steps)
            if (step.kind != "static" && step.kind != "buckle" && step.kind != "frequency" && !ofModes(step)) {
                if (error)
                    *error = QString("step %1: a %2 step with a scan of %3's inside is not checked yet").arg(step.name, step.kind, group);
                return nullptr;
            }
        const auto set = std::find_if(mesh.sets.begin(), mesh.sets.end(), [&](const NamedSet &s) { return !s.nodes && s.name == group; });
        if (set == mesh.sets.end()) {
            if (error)
                *error = QString("scans.%1: the mesh has no elements of it").arg(group);
            return nullptr;
        }
        QString why;
        const ScanValues v = readScan(QDir(studyDir).filePath(scan.file), scan, grid, set->members, study / metresIn(scan.length), &why);
        if (!why.isEmpty()) {
            if (error)
                *error = QString("scans.%1: %2").arg(group, why);
            return nullptr;
        }
        for (size_t k = 0; k < set->members.size(); ++k) {
            if (!v.along.empty()) {
                array(kScanAlong, 3)->SetTuple(set->members[k], v.along[k].data());
                array(kScanAcross, 3)->SetTuple(set->members[k], v.across[k].data());
            }
            if (!v.density.empty())
                array(kScanDensity, 1)->SetValue(set->members[k], v.density[k] * kilogramsPerCubicMetreIn(scan.densityUnit) / perStudyDensity);
        }
        if (notes)
            (*notes)[group] = v.notes;
    }
    return out;
}

} // namespace gf::core
