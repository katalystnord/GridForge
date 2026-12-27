#include "opencfs/Tetrahedra.h"

#include "core/Hdf5.h"
#include "core/Setup.h"

#include <QFile>

#include <vtkCellType.h>
#include <vtkUnstructuredGrid.h>
#include <vtk_hdf5.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <numeric>

namespace gf::opencfs {

namespace {

// A quadratic tetrahedron's nodes in Gmsh's order: VTK's, the last two the
// other way about.
constexpr std::array<int, 10> kGmsh{0, 1, 2, 3, 4, 5, 6, 7, 9, 8};

} // namespace

QString digits(double x) { return QString::number(x, 'g', 17); }

V pointOf(vtkUnstructuredGrid *grid, vtkIdType p)
{
    V x;
    grid->GetPoint(p, x.data());
    return x;
}

QString place(const V &x) { return QString("(%1, %2, %3)").arg(x[0]).arg(x[1]).arg(x[2]); }

const gf::core::NamedSet *cellSet(const gf::core::ResultsSeries &mesh, const QString &name)
{
    for (const gf::core::NamedSet &s : mesh.sets)
        if (!s.nodes && s.name == name)
            return &s;
    return nullptr;
}

Shapes shapesAt(const std::vector<V> &x, const V &at)
{
    const std::array<double, 4> L{1 - at[0] - at[1] - at[2], at[0], at[1], at[2]};
    constexpr std::array<V, 4> dL{V{-1, -1, -1}, V{1, 0, 0}, V{0, 1, 0}, V{0, 0, 1}};
    Shapes s;
    std::array<V, 10> d{};
    const size_t n = x.size();
    if (n == 4) {
        for (size_t a = 0; a < 4; ++a) {
            s.value[a] = L[a];
            d[a] = dL[a];
        }
    } else {
        for (size_t a = 0; a < 4; ++a) {
            s.value[a] = L[a] * (2 * L[a] - 1);
            for (size_t j = 0; j < 3; ++j)
                d[a][j] = (4 * L[a] - 1) * dL[a][j];
        }
        for (size_t m = 0; m < 6; ++m) {
            const size_t a = size_t(kMiddles[m][0]), b = size_t(kMiddles[m][1]);
            s.value[4 + m] = 4 * L[a] * L[b];
            for (size_t j = 0; j < 3; ++j)
                d[4 + m][j] = 4 * (L[a] * dL[b][j] + L[b] * dL[a][j]);
        }
    }
    double J[3][3] = {};  // J[i][j]: x_j along the parent's i
    for (size_t a = 0; a < n; ++a)
        for (size_t i = 0; i < 3; ++i)
            for (size_t j = 0; j < 3; ++j)
                J[i][j] += d[a][i] * x[a][j];
    const double det = J[0][0] * (J[1][1] * J[2][2] - J[1][2] * J[2][1]) - J[0][1] * (J[1][0] * J[2][2] - J[1][2] * J[2][0])
                       + J[0][2] * (J[1][0] * J[2][1] - J[1][1] * J[2][0]);
    s.size = std::abs(det);
    if (det == 0)
        return s;
    double I[3][3];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            const int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, e = (i + 2) % 3;
            I[i][j] = (J[a][c] * J[b][e] - J[a][e] * J[b][c]) / det;
        }
    for (size_t a = 0; a < n; ++a)
        for (size_t j = 0; j < 3; ++j)
            for (size_t i = 0; i < 3; ++i)
                s.gradient[a][j] += I[j][i] * d[a][i];
    return s;
}

std::array<V, 4> gauss()
{
    const double a = (5 - std::sqrt(5.0)) / 20, b = 1 - 3 * a;
    return {V{a, a, a}, V{b, a, a}, V{a, b, a}, V{a, a, b}};
}

V parentOf(size_t node)
{
    constexpr std::array<V, 4> corner{V{0, 0, 0}, V{1, 0, 0}, V{0, 1, 0}, V{0, 0, 1}};
    if (node < 4)
        return corner[node];
    const V p = corner[size_t(kMiddles[node - 4][0])], q = corner[size_t(kMiddles[node - 4][1])];
    return {(p[0] + q[0]) / 2, (p[1] + q[1]) / 2, (p[2] + q[2]) / 2};
}

QString said(const QString &name) { return gf::core::oneLine(name).toHtmlEscaped().replace("-", "&#45;"); }

int otherThanTetrahedra(vtkUnstructuredGrid *grid)
{
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c)
        if (const int type = grid->GetCellType(c); type != VTK_TETRA && type != VTK_QUADRATIC_TETRA)
            return type;
    return 0;
}

Middles middlesOf(vtkUnstructuredGrid *grid)
{
    Middles middle;
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        if (grid->GetCellType(c) != VTK_QUADRATIC_TETRA)
            continue;
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        for (size_t m = 0; m < 6; ++m)
            middle[std::minmax(p[kMiddles[m][0]], p[kMiddles[m][1]])] = p[4 + m];
    }
    return middle;
}

std::vector<vtkIdType> sideNodes(const std::vector<vtkIdType> &corners, const Middles &middles)
{
    std::vector<vtkIdType> side = corners;
    for (size_t k = 0; !middles.empty() && k < 3; ++k)
        if (const auto m = middles.find(std::minmax(corners[k], corners[(k + 1) % 3])); m != middles.end())
            side.push_back(m->second);
    return side;
}

std::vector<vtkIdType> piecesOf(vtkUnstructuredGrid *grid)
{
    const size_t nodes = size_t(grid->GetNumberOfPoints());
    std::vector<vtkIdType> piece(nodes);
    std::iota(piece.begin(), piece.end(), vtkIdType(0));
    const auto root = [&](vtkIdType p) {
        while (piece[size_t(p)] != p)
            p = piece[size_t(p)] = piece[size_t(piece[size_t(p)])];
        return p;
    };
    std::vector<bool> used(nodes, false);
    for (vtkIdType c = 0; c < grid->GetNumberOfCells(); ++c) {
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        for (vtkIdType k = 0; k < n; ++k) {
            used[size_t(p[k])] = true;
            piece[size_t(root(p[k]))] = root(p[0]);
        }
    }
    std::vector<vtkIdType> out(nodes, -1);
    for (size_t p = 0; p < nodes; ++p)
        if (used[p])
            out[p] = root(vtkIdType(p));
    return out;
}

QString gmshText(vtkUnstructuredGrid *grid, const std::vector<int> &regionOf, int regions,
                 const std::vector<std::vector<vtkIdType>> &sides, const std::vector<size_t> &sideOf, size_t groups,
                 double toMeters)
{
    const vtkIdType nodes = grid->GetNumberOfPoints(), cells = grid->GetNumberOfCells();
    QString text = "$MeshFormat\n2.2 0 8\n$EndMeshFormat\n";
    text += QString("$PhysicalNames\n%1\n").arg(size_t(regions) + groups);
    for (size_t e = 0; e < groups; ++e)
        text += QString("2 %1 \"e%2\"\n").arg(size_t(regions) + e + 1).arg(e + 1);
    for (int r = 1; r <= regions; ++r)
        text += QString("3 %1 \"r%1\"\n").arg(r);
    text += QString("$EndPhysicalNames\n$Nodes\n%1\n").arg(nodes);
    for (vtkIdType p = 0; p < nodes; ++p) {
        const V x = pointOf(grid, p);
        text += QString::number(p + 1);
        for (double v : x)
            text += ' ' + digits(v * toMeters);
        text += '\n';
    }
    text += QString("$EndNodes\n$Elements\n%1\n").arg(size_t(cells) + sides.size());
    size_t number = 0;
    for (size_t k = 0; k < sides.size(); ++k) {
        const size_t tag = size_t(regions) + sideOf[k] + 1;
        text += QString("%1 %2 2 %3 %3").arg(++number).arg(sides[k].size() == 6 ? 9 : 2).arg(tag);
        for (vtkIdType p : sides[k])
            text += ' ' + QString::number(p + 1);
        text += '\n';
    }
    for (vtkIdType c = 0; c < cells; ++c) {
        vtkIdType n;
        const vtkIdType *p;
        grid->GetCellPoints(c, n, p);
        text += QString("%1 %2 2 %3 %3").arg(++number).arg(n == 10 ? 11 : 4).arg(regionOf[size_t(c)]);
        for (vtkIdType k = 0; k < n; ++k)
            text += ' ' + QString::number(p[kGmsh[size_t(k)]] + 1);
        text += '\n';
    }
    return text + "$EndElements\n";
}

namespace {

// openCFS's file, open while this lives; what is wrong with it is said by
// whoever reads, not by HDF5 on standard error.
class CfsFile
{
public:
    explicit CfsFile(const QString &path) : m_lock(gf::core::lockHdf5())
    {
        H5Eget_auto2(H5E_DEFAULT, &m_report, &m_with);
        H5Eset_auto2(H5E_DEFAULT, nullptr, nullptr);
        m_file = H5Fopen(QFile::encodeName(path).constData(), H5F_ACC_RDONLY, H5P_DEFAULT);
    }
    ~CfsFile()
    {
        if (m_file >= 0)
            H5Fclose(m_file);
        H5Eset_auto2(H5E_DEFAULT, m_report, m_with);
    }
    CfsFile(const CfsFile &) = delete;
    CfsFile &operator=(const CfsFile &) = delete;
    bool ok() const { return m_file >= 0; }
    // A whole dataset, `width` numbers to a row; empty where there is none.
    std::vector<double> numbers(const QByteArray &name, hsize_t width) const
    {
        std::vector<double> out;
        const hid_t set = H5Dopen2(m_file, name.constData(), H5P_DEFAULT);
        if (set < 0)
            return out;
        const hid_t space = H5Dget_space(set);
        hsize_t size[2] = {0, 1};
        if (const int rank = H5Sget_simple_extent_ndims(space); rank == 1 || rank == 2) {
            H5Sget_simple_extent_dims(space, size, nullptr);
            if (size[1] == width) {
                out.resize(size[0] * width);
                if (H5Dread(set, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT, out.data()) < 0)
                    out.clear();
            }
        }
        H5Sclose(space);
        H5Dclose(set);
        return out;
    }

private:
    std::unique_lock<std::recursive_mutex> m_lock;
    H5E_auto2_t m_report = nullptr;
    void *m_with = nullptr;
    hid_t m_file = -1;
};

} // namespace

std::vector<double> readNodes(const QString &path, const gf::core::ResultsSeries &mesh, double toMeters,
                              const QByteArray &result, int step, QString *error)
{
    error->clear();
    auto fail = [&](const QString &why) {
        *error = path + ": " + why;
        return std::vector<double>{};
    };
    const CfsFile file(path);
    if (!file.ok())
        return fail("not an HDF5 file, or none");
    vtkUnstructuredGrid *grid = mesh.points.front().grid;
    const size_t nodes = size_t(grid->GetNumberOfPoints());
    const std::vector<double> x = file.numbers("/Mesh/Nodes/Coordinates", 3);
    if (x.size() != 3 * nodes)
        return fail(QString("%1 nodes where the mesh has %2").arg(x.size() / 3).arg(nodes));
    double bounds[6];
    grid->GetBounds(bounds);
    const double size = std::max({bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4]}) * toMeters;
    for (size_t p = 0; p < nodes; ++p) {
        const V at = pointOf(grid, vtkIdType(p));
        for (size_t d = 0; d < 3; ++d)
            if (!(std::abs(x[3 * p + d] - at[d] * toMeters) <= 1e-9 * size))
                return fail(QString("node %1 lies elsewhere than the mesh's").arg(p + 1));
    }
    const QByteArray results = "/Results/Mesh/MultiStep_1/Step_" + QByteArray::number(step) + "/" + result;
    std::vector<double> out(nodes, std::numeric_limits<double>::quiet_NaN());
    for (int r = 1;; ++r) {
        const QByteArray name = "r" + QByteArray::number(r);
        const std::vector<double> values = file.numbers(results + "/" + name + "/Nodes/Real", 1);
        if (values.empty())
            break;
        const std::vector<double> which = file.numbers("/Mesh/Regions/" + name + "/Nodes", 1);
        if (which.size() != values.size())
            return fail(QString("region %1 has %2 nodes and %3 values of %4").arg(QString(name)).arg(which.size()).arg(values.size()).arg(QString(result)));
        for (size_t k = 0; k < which.size(); ++k) {
            if (!(which[k] >= 1 && which[k] <= double(nodes)))
                return fail(QString("region %1 names a node there is not").arg(QString(name)));
            out[size_t(which[k]) - 1] = values[k];
        }
    }
    for (size_t p = 0; p < nodes; ++p)
        if (!std::isfinite(out[p]))
            return fail(QString("no %2 at node %1").arg(p + 1).arg(QString(result)));
    return out;
}

std::vector<double> readStepValues(const QString &path, const QByteArray &result, QString *error)
{
    error->clear();
    const CfsFile file(path);
    std::vector<double> out;
    if (file.ok())
        out = file.numbers("/Results/Mesh/MultiStep_1/ResultDescription/" + result + "/StepValues", 1);
    if (out.empty())
        *error = path + (file.ok() ? QString(": no steps of %1").arg(QString(result)) : QString(": not an HDF5 file, or none"));
    return out;
}

} // namespace gf::opencfs
