#include "gui/ResultsFile.h"
#include "core/Stress.h"
#include "core/ReducedModel.h"
#include "core/Hdf5.h"
#include "core/Temperature.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <vtk_hdf5.h>
#include <limits>
#include <cstring>
#include <vtkArrowSource.h>
#include <vtkCutter.h>
#include <vtkDataAssembly.h>
#include <vtkDataSetSurfaceFilter.h>
#include <vtkExtractEdges.h>
#include <vtkFeatureEdges.h>
#include <vtkGlyph3D.h>
#include <vtkPlane.h>
#include <vtkProbeFilter.h>
#include <vtkDoubleArray.h>
#include <vtkHDFReader.h>
#include <vtkInformation.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkStreamingDemandDrivenPipeline.h>
#include <vtkThreshold.h>
#include <vtkCellData.h>

#include <algorithm>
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
        m_trust = listed.value("trust").toString();
        m_quickLook = listed.value("quick look").toString();
        m_show = listed.value("show").toString();
        QJsonObject over = listed.value("flow").toObject().value("over time").toObject();
        if (over.isEmpty())
            over = listed.value("heat").toObject().value("over time").toObject();
        m_overTime = !over.isEmpty();
        m_swings = listed.value("response").toObject().contains("over time") || listed.contains("impact");
        m_overTime = m_overTime || m_swings;
        if (over.isEmpty())
            over = listed.value(listed.contains("impact") ? "impact" : "response").toObject();
        m_table = {};
        // Beside the results, whatever folder the run has been moved to.
        QFile table(QFileInfo(path).absoluteDir().filePath(QFileInfo(over.value("table").toString()).fileName()));
        if (over.contains("table") && table.open(QIODevice::ReadOnly)) {
            QString why;  // a table not read is no plot; the results are whole without it
            m_table = core::readTimeTable(QString::fromUtf8(table.readAll()), &why);
            // Kelvin in the files, degrees Celsius in the window.
            for (qsizetype c = 1; c < m_table.heads.size(); ++c)
                if (m_table.heads[c].endsWith(" K")) {
                    m_table.heads[c] = m_table.heads[c].chopped(1) + QString::fromUtf8("\u00b0C");
                    for (double &t : m_table.columns[size_t(c)])
                        t = core::toCelsius(t);
                }
        }
        m_prediction = listed.value("trust").toString() == "surrogate" ? core::predictionWords(listed) : QStringList();
        // Short in the view, over the part: its measured error is in the
        // Prediction dock; outside its range is said whole.
        if (m_prediction.size() == 3 && !m_prediction[2].startsWith("OUTSIDE"))
            m_prediction = {m_prediction[0], m_prediction[1]};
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
    vtkDataArray *torn = g->GetCellData()->GetArray("torn (derived)");
    m_torn = torn != nullptr;
    m_overall.clear();
    m_fields.clear();
    m_displacement.clear();
    m_velocity = false;
    vtkPointData *pd = g->GetPointData();
    // The displacements, by the names toolkits give them (CalculiX: DISP).
    // Shaken, at the moment it is furthest out: DISP alone is half of it.
    const bool shaken = pd->GetArray(core::kCycleShapeName) != nullptr;
    for (const char *name : {core::kCycleShapeName, "DISP", "U", "displacement"})
        if (vtkDataArray *d = pd->GetArray(name); d && d->GetNumberOfComponents() == 3 && m_displacement.isEmpty())
            m_displacement = name;
    if (vtkDataArray *v = pd->GetArray("velocity"))
        m_velocity = v->GetNumberOfComponents() == 3;
    for (int a = 0; a < pd->GetNumberOfArrays(); ++a) {
        vtkDataArray *d = pd->GetArray(a);
        if (!d || QString(d->GetName()) == "node id")
            continue;
        // The two halves of a cycle: neither is a state of the part, and
        // ParaView has them.
        if (const QString half = d->GetName(); shaken && (half == "DISP" || half == "DISPI" || half == "FORC" || half == "FORCI" || half == "ERROR" || half == "ERRORI"))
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
    if (m_fields.contains(m_show))
        return m_show;
    for (const char *f : {"PE", core::kVonMisesName, core::kRandomVonMisesName, core::kRandomDisplacementName, core::kCycleVonMisesName, core::kCycleDisplacementName, "speed", "NDTEMP"})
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
    // What has torn away by then is not drawn (study spec 4.15).
    vtkNew<vtkThreshold> whole;
    if (vtkDataArray *torn = g->GetCellData()->GetArray("torn (derived)"); torn && torn->GetRange(0)[1] > 0) {
        whole->SetInputData(g);
        whole->SetInputArrayToProcess(0, 0, 0, vtkDataObject::FIELD_ASSOCIATION_CELLS, "torn (derived)");
        whole->SetThresholdFunction(vtkThreshold::THRESHOLD_LOWER);
        whole->SetLowerThreshold(0.5);
        whole->Update();
        g = whole->GetOutput();
    }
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
            if (std::isnan(d[0]))  // its step gave none
                d[0] = d[1] = d[2] = 0;
            moved->SetPoint(i, x[0] + deform * d[0], x[1] + deform * d[1], x[2] + deform * d[2]);
        }
        out->SetPoints(moved);
    }
    const bool isMagnitude = field.endsWith(magnitude);
    const QString name = isMagnitude ? field.chopped(int(strlen(magnitude))) : field;
    vtkDataArray *d = out->GetPointData()->GetArray(name.toUtf8().constData());
    if (!d)
        return out;
    // Temperatures: kelvin in the file, degrees Celsius on the screen.
    const double zero = name == "NDTEMP" ? core::kZeroCelsius : 0;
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
            v = d->GetComponent(i, 0) - zero;
        }
        shown->SetValue(i, v);
    }
    out->GetPointData()->AddArray(shown);
    out->GetPointData()->SetActiveScalars("shown");
    return out;
}

int ResultsFile::firstShown() const
{
    // Natural frequencies, the last points of a run that asks for them.
    int modesFrom = timeCount();
    std::vector<double> frequencies;
    while (modesFrom > 0 && name(modesFrom - 1).startsWith("mode "))
        frequencies.insert(frequencies.begin(), time(--modesFrom));
    if (!frequencies.empty())
        return modesFrom + firstModeShown(frequencies);
    // Shaken: where it moves most.
    if ((m_swings || core::byFrequency(m_table)) && m_table.rows() == size_t(timeCount()))
        return std::max(0, core::largestRow(m_table, 1));
    // Buckling: the first mode, the one that matters, rather than the last.
    for (int k = 0; k < timeCount(); ++k)
        if (name(k).startsWith("buckling mode 1,"))
            return k;
    return timeCount() - 1;
}

int firstModeShown(const std::vector<double> &frequencies)
{
    // A free movement comes out of ccx near 0, not at it (0.003 Hz beside
    // 1317 Hz, the column unsupported); a mode that bends the part is never
    // ten thousand times slower than the highest of a few asked for.
    const double highest = frequencies.empty() ? 0 : frequencies.back();
    for (size_t k = 0; k < frequencies.size(); ++k)
        if (frequencies[k] > 1e-4 * highest)
            return int(k);
    return 0;
}

double sliceAt(const double bounds[6], int axis, double fraction)
{
    return bounds[2 * axis] + fraction * (bounds[2 * axis + 1] - bounds[2 * axis]);
}

double arrowSpacing(double a, double b)
{
    return std::min(std::sqrt(a * b / 400), std::min(a, b) / 5);
}

namespace {

// The slice and its arrows into f (docs/flow-quick-look.md): the cut
// through g across the axis asked; the arrows on an even grid over it,
// each standing in the middle of its square, its velocity probed from g.
void addSlice(ResultsFrame &f, vtkUnstructuredGrid *g, const SliceAsk &ask)
{
    double b[6], centre[3];
    g->GetBounds(b);
    g->GetCenter(centre);
    const int axis = std::clamp(ask.axis, 0, 2);
    f.sliceAxis = axis;
    f.slicedAt = sliceAt(b, axis, std::clamp(ask.fraction, 0.0, 1.0));
    vtkNew<vtkPlane> plane;
    double origin[3] = {centre[0], centre[1], centre[2]}, normal[3] = {0, 0, 0};
    origin[axis] = f.slicedAt;
    normal[axis] = 1;
    plane->SetOrigin(origin);
    plane->SetNormal(normal);
    vtkNew<vtkCutter> cut;
    cut->SetInputData(g);
    cut->SetCutFunction(plane);
    cut->Update();
    f.slice = vtkSmartPointer<vtkPolyData>::New();
    f.slice->DeepCopy(cut->GetOutput());
    if (f.slice->GetNumberOfPoints() == 0) {
        f.slice = nullptr;
        return;
    }
    if (vtkDataArray *v = f.slice->GetPointData()->GetArray("velocity"))
        for (vtkIdType i = 0; i < v->GetNumberOfTuples(); ++i) {
            double u[3];
            v->GetTuple(i, u);
            f.longestSpeed = std::max(f.longestSpeed, std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]));
        }
    if (!ask.arrows || !(f.longestSpeed > 0))
        return;
    double sb[6];
    f.slice->GetBounds(sb);
    const int a1 = (axis + 1) % 3, a2 = (axis + 2) % 3;
    const double e1 = sb[2 * a1 + 1] - sb[2 * a1], e2 = sb[2 * a2 + 1] - sb[2 * a2];
    if (!(e1 > 0) || !(e2 > 0))
        return;
    f.arrowSpacing = arrowSpacing(e1, e2);
    vtkNew<vtkPoints> grid;
    grid->SetDataTypeToDouble();
    for (int i = 0; sb[2 * a1] + f.arrowSpacing * (i + 0.5) < sb[2 * a1 + 1]; ++i)
        for (int j = 0; sb[2 * a2] + f.arrowSpacing * (j + 0.5) < sb[2 * a2 + 1]; ++j) {
            double x[3];
            x[axis] = f.slicedAt;
            x[a1] = sb[2 * a1] + f.arrowSpacing * (i + 0.5);
            x[a2] = sb[2 * a2] + f.arrowSpacing * (j + 0.5);
            grid->InsertNextPoint(x);
        }
    vtkNew<vtkPolyData> candidates;
    candidates->SetPoints(grid);
    vtkNew<vtkProbeFilter> probe;
    probe->SetInputData(candidates);
    probe->SetSourceData(g);
    probe->Update();
    vtkDataSet *probed = probe->GetOutput();
    vtkDataArray *valid = probed->GetPointData()->GetArray(probe->GetValidPointMaskArrayName());
    vtkDataArray *velocity = probed->GetPointData()->GetArray("velocity");
    if (!valid || !velocity)
        return;
    // Only the points inside the fluid: a slice across a pipe is a disc,
    // its square's corners outside.
    vtkNew<vtkPoints> kept;
    kept->SetDataTypeToDouble();
    vtkNew<vtkDoubleArray> keptVelocity;
    keptVelocity->SetName("velocity");
    keptVelocity->SetNumberOfComponents(3);
    for (vtkIdType i = 0; i < probed->GetNumberOfPoints(); ++i)
        if (valid->GetTuple1(i) != 0) {
            kept->InsertNextPoint(grid->GetPoint(i));  // the probe's own points are single precision
            keptVelocity->InsertNextTuple(velocity->GetTuple(i));
        }
    f.arrowBases = vtkSmartPointer<vtkPolyData>::New();
    f.arrowBases->SetPoints(kept);
    f.arrowBases->GetPointData()->AddArray(keptVelocity);
    f.arrowBases->GetPointData()->SetActiveVectors("velocity");
    vtkNew<vtkArrowSource> arrow;
    arrow->SetTipResolution(8);
    arrow->SetShaftResolution(6);
    // Bolder than VTK's, as the loads' arrows, to read at a glance.
    arrow->SetShaftRadius(0.05);
    arrow->SetTipRadius(0.13);
    arrow->SetTipLength(0.3);
    vtkNew<vtkGlyph3D> glyphs;
    glyphs->SetInputData(f.arrowBases);
    glyphs->SetSourceConnection(arrow->GetOutputPort());
    glyphs->SetVectorModeToUseVector();
    glyphs->SetScaleModeToScaleByVector();
    glyphs->OrientOn();
    glyphs->SetScaleFactor(f.arrowSpacing / f.longestSpeed);
    glyphs->Update();
    f.arrows = vtkSmartPointer<vtkPolyData>::New();
    f.arrows->DeepCopy(glyphs->GetOutput());
}

} // namespace

ResultsFrame ResultsFile::frame(int k, const QString &field, double deform, const SliceAsk &slice)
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
        f.held = r[0] <= r[1];  // the other way round over NaN alone
        if (f.held)
            f.range = {r[0], r[1]};
        f.overall = timeCount() == 1 || name(k).contains("mode") ? f.range : overall(field);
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
    f.moves = largest >= 0;  // not over NaN alone
    if (!f.moves) {
        u = nullptr;
        f.deform = 0;
    }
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
    const bool sliced = slice.shown && m_velocity;
    if ((u && f.deform != 0) || sliced) {
        // The part's outline where it was: its sharp and open edges
        // (also round a sliced flow's faint part).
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
        if (u && f.deform != 0) {
            move(f.surface);
            move(f.edges);
        }
    }
    if (sliced)
        addSlice(f, g, slice);
    return f;
}

// Straight from the file: a field's numbers lie there as one piece, time
// point after time point (VTKHDF, PointData of the Model's one block).
// False where the file is laid out otherwise.
bool ResultsFile::scan(const QString &field, double *lo, double *hi) const
{
    const bool isMagnitude = field.endsWith(magnitude);
    const QString name = isMagnitude ? field.chopped(int(strlen(magnitude))) : field;
    const auto held = core::lockHdf5();
    H5E_auto2_t told = nullptr;
    void *with = nullptr;
    H5Eget_auto2(H5E_DEFAULT, &told, &with);
    H5Eset_auto2(H5E_DEFAULT, nullptr, nullptr);  // a file laid out otherwise is no error to print
    std::vector<std::pair<hid_t, herr_t (*)(hid_t)>> open;
    auto keep = [&](hid_t id, herr_t (*close)(hid_t)) {
        if (id >= 0)
            open.push_back({id, close});
        return id;
    };
    const bool ok = [&] {
        const hid_t file = keep(H5Fopen(QFile::encodeName(m_path).constData(), H5F_ACC_RDONLY, H5P_DEFAULT), H5Fclose);
        const hid_t model = file < 0 ? -1 : keep(H5Gopen2(file, "/VTKHDF/Assembly/Model", H5P_DEFAULT), H5Gclose);
        H5G_info_t info;
        if (model < 0 || H5Gget_info(model, &info) < 0 || info.nlinks != 1)
            return false;
        char block[64];
        if (H5Lget_name_by_idx(model, ".", H5_INDEX_NAME, H5_ITER_INC, 0, block, sizeof block, H5P_DEFAULT) <= 0)
            return false;
        const hid_t fields = keep(H5Gopen2(model, (QByteArray(block) + "/PointData").constData(), H5P_DEFAULT), H5Gclose);
        const hid_t set = fields < 0 ? -1 : keep(H5Dopen2(fields, name.toUtf8().constData(), H5P_DEFAULT), H5Dclose);
        const hid_t space = set < 0 ? -1 : keep(H5Dget_space(set), H5Sclose);
        const int dims = space < 0 ? 0 : H5Sget_simple_extent_ndims(space);
        hsize_t size[2] = {0, 1};
        if (dims < 1 || dims > 2 || H5Sget_simple_extent_dims(space, size, nullptr) < 0 || (!isMagnitude && size[1] != 1))
            return false;
        const hsize_t atOnce = 1 << 20;
        std::vector<double> values;
        for (hsize_t from = 0; from < size[0]; from += atOnce) {
            const hsize_t start[2] = {from, 0}, count[2] = {std::min(atOnce, size[0] - from), size[1]};
            values.resize(count[0] * count[1]);
            const hid_t part = H5Screate_simple(dims, count, nullptr);
            const bool read = H5Sselect_hyperslab(space, H5S_SELECT_SET, start, nullptr, count, nullptr) >= 0
                              && H5Dread(set, H5T_NATIVE_DOUBLE, part, space, H5P_DEFAULT, values.data()) >= 0;
            H5Sclose(part);
            if (!read)
                return false;
            for (hsize_t i = 0; i < count[0]; ++i) {
                double v = values[i * count[1]];
                if (isMagnitude) {
                    v = 0;
                    for (hsize_t c = 0; c < count[1]; ++c)
                        v += values[i * count[1] + c] * values[i * count[1] + c];
                    v = std::sqrt(v);
                }
                if (v < *lo)  // never for NaN: its step gave none
                    *lo = v;
                if (v > *hi)
                    *hi = v;
            }
        }
        return true;
    }();
    for (auto it = open.rbegin(); it != open.rend(); ++it)
        it->second(it->first);
    H5Eset_auto2(H5E_DEFAULT, told, with);
    if (name == "NDTEMP")  // as model() shows it
        *lo -= core::kZeroCelsius, *hi -= core::kZeroCelsius;
    return ok;
}

std::pair<double, double> ResultsFile::overall(const QString &field)
{
    if (const auto it = m_overall.find(field); it != m_overall.end())
        return it->second;
    double lo = std::numeric_limits<double>::infinity(), hi = -lo;
    const bool modes = std::any_of(m_names.begin(), m_names.end(), [](const QString &n) { return n.contains("mode"); });
    if (modes || m_torn || !scan(field, &lo, &hi)) {
        lo = std::numeric_limits<double>::infinity(), hi = -lo;
        for (int k = 0; k < timeCount(); ++k) {
            if (name(k).contains("mode"))
                continue;
            vtkSmartPointer<vtkUnstructuredGrid> g = model(k, field);
            vtkDataArray *shown = g ? g->GetPointData()->GetArray("shown") : nullptr;
            double r[2] = {1, 0};
            if (shown)
                shown->GetRange(r);
            if (r[0] <= r[1])
                lo = std::min(lo, r[0]), hi = std::max(hi, r[1]);
        }
    }
    return m_overall[field] = lo <= hi ? std::pair{lo, hi} : std::pair{0.0, 0.0};
}

std::pair<double, double> ResultsFile::range(int k, const QString &field)
{
    vtkSmartPointer<vtkUnstructuredGrid> g = model(k, field);
    vtkDataArray *shown = g ? g->GetPointData()->GetArray("shown") : nullptr;
    if (!shown)
        return {0, 0};
    double r[2];
    shown->GetRange(r);
    return r[0] <= r[1] ? std::pair{r[0], r[1]} : std::pair{0.0, 0.0};
}

} // namespace gf::gui
