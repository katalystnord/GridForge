#include "gui/ResultsFile.h"
#include "core/Hdf5.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <vtkDataAssembly.h>
#include <vtkDataSetSurfaceFilter.h>
#include <vtkExtractEdges.h>
#include <vtkFeatureEdges.h>
#include <vtkDoubleArray.h>
#include <vtkHDFReader.h>
#include <vtkInformation.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkStreamingDemandDrivenPipeline.h>

#include <cmath>

namespace gf::gui {

namespace {

const char *magnitude = " (magnitude)";

// The Model block of the file at the reader's current time (the writer
// puts it at /Results/Model; core::writeVtkHdf).
vtkUnstructuredGrid *modelBlock(vtkHDFReader *reader)
{
    auto *c = vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0));
    vtkDataAssembly *a = c ? c->GetDataAssembly() : nullptr;
    if (!a)
        return nullptr;
    const int node = a->GetFirstNodeByPath((QString("/") + a->GetRootNodeName() + "/Model").toUtf8().constData());
    const std::vector<unsigned int> sets = node < 0 ? std::vector<unsigned int>{} : a->GetDataSetIndices(node, false);
    return sets.size() == 1 ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(sets[0], 0)) : nullptr;
}

} // namespace

ResultsFile::ResultsFile() = default;

ResultsFile::~ResultsFile()
{
    // The reader closes its file as it goes: inside HDF5 (core/Hdf5.h);
    // what it leaves open, closed after it.
    const auto hdf5 = core::lockHdf5();
    m_reader = nullptr;
    if (!m_readerPath.isEmpty())
        core::closeLeftOpen(m_readerPath);
}

bool ResultsFile::open(const QString &path, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (!QFileInfo(path).isFile())
        return fail("cannot read " + path);
    const auto hdf5 = core::lockHdf5();
    // A file open before: its reader gone, and what it left open closed.
    if (m_reader) {
        m_reader = nullptr;
        core::closeLeftOpen(m_readerPath);
    }
    m_reader = vtkSmartPointer<vtkHDFReader>::New();
    m_readerPath = path;
    m_reader->SetFileName(path.toUtf8().constData());
    m_reader->UpdateInformation();
    vtkInformation *info = m_reader->GetOutputInformation(0);
    m_times.clear();
    if (info->Has(vtkStreamingDemandDrivenPipeline::TIME_STEPS())) {
        const int n = info->Length(vtkStreamingDemandDrivenPipeline::TIME_STEPS());
        const double *t = info->Get(vtkStreamingDemandDrivenPipeline::TIME_STEPS());
        m_times.assign(t, t + n);
    }
    if (m_times.empty()) {
        // VTK 9.5's reader reports no time step for a file of one (nor its
        // value, though the file holds it). results.json beside it lists the
        // time points (the toolkit writes them); else 0.
        QFile report(QFileInfo(path).absoluteDir().filePath("results.json"));
        const QJsonArray listed = report.open(QIODevice::ReadOnly)
                                      ? QJsonDocument::fromJson(report.readAll()).object()["time points"].toArray()
                                      : QJsonArray();
        m_times.push_back(listed.size() == 1 ? listed.at(0).toDouble() : 0.0);
    }
    // The keys pick a time point; its time is its own, from results.json
    // where that lists one per point: a file whose times do not increase
    // numbers its points 1 to N instead (core::writeVtkHdf).
    m_keys = m_times;
    m_names.clear();
    {
        QFile report(QFileInfo(path).absoluteDir().filePath("results.json"));
        const QJsonObject listed =
            report.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(report.readAll()).object() : QJsonObject();
        for (const QJsonValue &n : listed.value("time point names").toArray())
            m_names.push_back(n.toString());
        m_solver = listed.value("solver").toString();
        m_provenance.clear();
        for (const QJsonValue &line : listed.value("provenance").toArray())
            m_provenance << line.toString();
        if (m_names.size() != m_times.size())
            m_names.clear();  // not one per time point: not trusted
        const QJsonArray times = listed.value("time points").toArray();
        if (size_t(times.size()) == m_keys.size())
            for (size_t k = 0; k < m_keys.size(); ++k)
                m_times[k] = times.at(qsizetype(k)).toDouble();
    }
    m_reader->UpdateTimeStep(m_keys.front());
    vtkUnstructuredGrid *g = modelBlock(m_reader);
    if (!g)
        return fail(path + ": no Model block (not a GridForge results file)");
    m_fields.clear();
    m_displacement.clear();
    vtkPointData *pd = g->GetPointData();
    // The displacements, by the names toolkits give them (CalculiX: DISP).
    for (const char *name : {"DISP", "U", "displacement"})
        if (vtkDataArray *d = pd->GetArray(name); d && d->GetNumberOfComponents() == 3 && m_displacement.isEmpty())
            m_displacement = name;
    for (int a = 0; a < pd->GetNumberOfArrays(); ++a) {
        vtkDataArray *d = pd->GetArray(a);
        if (!d || QString(d->GetName()) == "node id")
            continue;
        if (d->GetNumberOfComponents() == 1)
            m_fields << d->GetName();
        else if (d->GetNumberOfComponents() == 3)
            m_fields << QString(d->GetName()) + magnitude;
    }
    m_path = path;
    if (error)
        error->clear();
    return true;
}

QString ResultsFile::preferredField() const
{
    for (const char *f : {"PE", "von Mises stress (derived)", "speed"})
        if (m_fields.contains(f))
            return f;
    return m_fields.value(0);
}

double ResultsFile::largestDisplacement(int k)
{
    return canDeform() ? range(k, m_displacement + magnitude).second : 0;
}

std::array<double, 3> ResultsFile::largestDisplacementVector(int k)
{
    std::array<double, 3> most{0, 0, 0};
    vtkSmartPointer<vtkUnstructuredGrid> g = canDeform() ? model(k, {}) : nullptr;
    vtkDataArray *u = g ? g->GetPointData()->GetArray(m_displacement.toUtf8().constData()) : nullptr;
    double largest = -1;
    for (vtkIdType i = 0; u && i < u->GetNumberOfTuples(); ++i) {
        double d[3];
        u->GetTuple(i, d);
        const double n = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        if (n > largest) {
            largest = n;
            most = {d[0], d[1], d[2]};
        }
    }
    return most;
}

vtkSmartPointer<vtkUnstructuredGrid> ResultsFile::model(int k, const QString &field, double deform)
{
    if (!m_reader || k < 0 || k >= timeCount())
        return nullptr;
    const auto hdf5 = core::lockHdf5();
    m_reader->UpdateTimeStep(m_keys[size_t(k)]);
    vtkUnstructuredGrid *g = modelBlock(m_reader);
    if (!g)
        return nullptr;
    auto out = vtkSmartPointer<vtkUnstructuredGrid>::New();
    out->ShallowCopy(g);
    if (vtkDataArray *u = deform != 0 && canDeform() ? g->GetPointData()->GetArray(m_displacement.toUtf8().constData())
                                                     : nullptr) {
        // New points: the reader's own are shared, and stay as read.
        vtkNew<vtkPoints> moved;
        moved->SetDataTypeToDouble();
        moved->SetNumberOfPoints(g->GetNumberOfPoints());
        for (vtkIdType i = 0; i < g->GetNumberOfPoints(); ++i) {
            double x[3], d[3];
            g->GetPoint(i, x);
            u->GetTuple(i, d);
            moved->SetPoint(i, x[0] + deform * d[0], x[1] + deform * d[1], x[2] + deform * d[2]);
        }
        out->SetPoints(moved);
    }
    const bool isMagnitude = field.endsWith(magnitude);
    const QString name = isMagnitude ? field.chopped(int(strlen(magnitude))) : field;
    vtkDataArray *d = out->GetPointData()->GetArray(name.toUtf8().constData());
    if (!d)
        return out;
    vtkNew<vtkDoubleArray> shown;
    shown->SetName("shown");
    shown->SetNumberOfValues(d->GetNumberOfTuples());
    for (vtkIdType i = 0; i < d->GetNumberOfTuples(); ++i) {
        double v = 0;
        if (isMagnitude) {
            for (int c = 0; c < d->GetNumberOfComponents(); ++c)
                v += d->GetComponent(i, c) * d->GetComponent(i, c);
            v = std::sqrt(v);
        } else {
            v = d->GetComponent(i, 0);
        }
        shown->SetValue(i, v);
    }
    out->GetPointData()->AddArray(shown);
    out->GetPointData()->SetActiveScalars("shown");
    return out;
}

int ResultsFile::firstShown() const
{
    // Buckling: the first mode, the one that matters, rather than the last.
    for (int k = 0; k < timeCount(); ++k)
        if (name(k).startsWith("buckling mode 1,"))
            return k;
    return timeCount() - 1;
}

ResultsFrame ResultsFile::frame(int k, const QString &field, double deform)
{
    ResultsFrame f;
    f.k = k;
    f.field = field;
    f.deform = canDeform() ? deform : 0;
    vtkSmartPointer<vtkUnstructuredGrid> g = model(k, field);  // read once, undeformed
    if (!g)
        return f;
    f.length = g->GetLength();
    if (vtkDataArray *shown = g->GetPointData()->GetArray("shown")) {
        double r[2];
        shown->GetRange(r);
        f.range = {r[0], r[1]};
    }
    vtkDataArray *u = canDeform() ? g->GetPointData()->GetArray(m_displacement.toUtf8().constData()) : nullptr;
    double largest = -1;
    for (vtkIdType i = 0; u && i < u->GetNumberOfTuples(); ++i) {
        double d[3];
        u->GetTuple(i, d);
        const double n = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        if (n > largest) {
            largest = n;
            f.largestDisplacementVector = {d[0], d[1], d[2]};
        }
    }
    f.largestDisplacement = largest > 0 ? std::sqrt(largest) : 0;
    // The outside, undeformed; its point data (the field, the
    // displacements) comes with it.
    vtkNew<vtkDataSetSurfaceFilter> surface;
    surface->SetInputData(g);
    surface->Update();
    f.surface = vtkSmartPointer<vtkPolyData>::New();
    f.surface->DeepCopy(surface->GetOutput());  // its points are moved below
    // The elements' faces through their corners only: their edges are the
    // mesh's (a quadratic face is drawn as four triangles, whose edges
    // would make the mesh look four times finer than it is).
    vtkNew<vtkDataSetSurfaceFilter> corners;
    corners->SetInputData(g);
    corners->SetNonlinearSubdivisionLevel(0);
    corners->Update();
    vtkNew<vtkExtractEdges> edges;
    edges->SetInputConnection(corners->GetOutputPort());
    edges->Update();
    f.edges = vtkSmartPointer<vtkPolyData>::New();
    f.edges->DeepCopy(edges->GetOutput());  // its points are moved below
    const QByteArray displacement = m_displacement.toUtf8();
    // A surface's points moved by its displacements times the factor.
    auto move = [&](vtkPolyData *p) {
        vtkDataArray *d = p->GetPointData()->GetArray(displacement.constData());
        if (!d)
            return;
        vtkNew<vtkPoints> moved;
        moved->SetDataTypeToDouble();
        moved->SetNumberOfPoints(p->GetNumberOfPoints());
        for (vtkIdType i = 0; i < p->GetNumberOfPoints(); ++i) {
            double x[3], v[3];
            p->GetPoint(i, x);
            d->GetTuple(i, v);
            moved->SetPoint(i, x[0] + f.deform * v[0], x[1] + f.deform * v[1], x[2] + f.deform * v[2]);
        }
        p->SetPoints(moved);
    };
    if (u && f.deform != 0) {
        // The part's outline where it was: its sharp and open edges.
        vtkNew<vtkFeatureEdges> outline;
        outline->SetInputConnection(corners->GetOutputPort());
        outline->BoundaryEdgesOn();
        outline->FeatureEdgesOn();
        outline->SetFeatureAngle(30);
        outline->NonManifoldEdgesOff();
        outline->ManifoldEdgesOff();
        outline->ColoringOff();
        outline->Update();
        f.outline = vtkSmartPointer<vtkPolyData>::New();
        f.outline->ShallowCopy(outline->GetOutput());
        move(f.surface);
        move(f.edges);
    }
    return f;
}

std::pair<double, double> ResultsFile::range(int k, const QString &field)
{
    vtkSmartPointer<vtkUnstructuredGrid> g = model(k, field);
    vtkDataArray *shown = g ? g->GetPointData()->GetArray("shown") : nullptr;
    if (!shown)
        return {0, 0};
    double r[2];
    shown->GetRange(r);
    return {r[0], r[1]};
}

} // namespace gf::gui
