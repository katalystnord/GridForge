#include "core/ResultsSeries.h"
#include "core/Hdf5.h"
#include "core/FileWrite.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <QDir>
#include <QSaveFile>

#include <QFile>
#include <QFileInfo>

#include <vtkCallbackCommand.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkCommand.h>
#include <vtkDataArray.h>
#include <vtkDataAssembly.h>
#include <vtkFieldData.h>
#include <vtkFloatArray.h>
#include <vtkDoubleArray.h>
#include <vtkHDFReader.h>
#include <vtkHDFWriter.h>
#include <vtkInformation.h>
#include <vtkInformationVector.h>
#include <vtkNew.h>
#include <vtkObjectFactory.h>
#include <vtkPartitionedDataSetCollection.h>
#include <vtkPartitionedDataSetCollectionAlgorithm.h>
#include <vtkDataSetAttributes.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkStreamingDemandDrivenPipeline.h>
#include <vtkStringArray.h>
#include <vtkUnsignedCharArray.h>
#include <vtkXMLUnstructuredGridWriter.h>

#include <algorithm>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <unordered_map>

namespace gf::core {

QStringList writeVtuSeries(const ResultsSeries &series, const QString &dir, const QString &base,
                           QString *error)
{
    error->clear();
    if (!QDir().mkpath(dir)) {
        *error = QString("cannot make the folder %1").arg(dir);
        return {};
    }
    QStringList written;
    QString pvd = "<?xml version=\"1.0\"?>\n"
                  "<VTKFile type=\"Collection\" version=\"0.1\" byte_order=\"LittleEndian\">\n"
                  "  <Collection>\n";
    for (size_t i = 0; i < series.points.size(); ++i) {
        const TimePoint &t = series.points[i];
        const QString name = QString("%1_%2.vtu").arg(base).arg(i + 1, 4, 10, QChar('0'));
        const QString path = QDir(dir).filePath(name);

        // The provenance travels in every file, not only in the series.
        vtkNew<vtkStringArray> provenance;
        provenance->SetName("provenance");
        for (const QString &line : series.provenance)
            provenance->InsertNextValue(line.toStdString());
        vtkNew<vtkUnstructuredGrid> grid;
        grid->ShallowCopy(t.grid);
        vtkNew<vtkFieldData> fields;
        fields->DeepCopy(t.grid->GetFieldData());
        fields->AddArray(provenance);
        grid->SetFieldData(fields);

        vtkNew<vtkXMLUnstructuredGridWriter> writer;
        writer->SetFileName(path.toLocal8Bit().constData());
        writer->SetInputData(grid);
        writer->SetDataModeToAppended();
        writer->SetCompressorTypeToZLib();
        if (writer->Write() != 1) {
            *error = QString("cannot write %1").arg(path);
            return {};
        }
        written << path;
        pvd += QString("    <DataSet timestep=\"%1\" group=\"\" part=\"0\" file=\"%2\"/>\n")
                   .arg(QString::number(t.time, 'g', 17), name.toHtmlEscaped());
    }
    pvd += "  </Collection>\n</VTKFile>\n";

    const QString path = QDir(dir).filePath(base + ".pvd");
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !gf::core::writeAll(file, pvd.toUtf8()) || !file.commit()) {
        *error = QString("cannot write %1: %2").arg(path, file.errorString());
        return {};
    }
    written.prepend(path);
    return written;
}

namespace {

// The series as a pipeline source: it reports every time point and hands
// the writer the collection for the one it asks for.
class SeriesSource : public vtkPartitionedDataSetCollectionAlgorithm {
public:
    static SeriesSource *New();
    vtkTypeMacro(SeriesSource, vtkPartitionedDataSetCollectionAlgorithm);

    std::vector<double> times;
    std::vector<vtkSmartPointer<vtkPartitionedDataSetCollection>> collections;

protected:
    SeriesSource() { SetNumberOfInputPorts(0); }

    int RequestInformation(vtkInformation *, vtkInformationVector **,
                           vtkInformationVector *out) override
    {
        vtkInformation *info = out->GetInformationObject(0);
        info->Set(vtkStreamingDemandDrivenPipeline::TIME_STEPS(), times.data(), int(times.size()));
        const double range[2] = {times.front(), times.back()};
        info->Set(vtkStreamingDemandDrivenPipeline::TIME_RANGE(), range, 2);
        return 1;
    }

    int RequestData(vtkInformation *, vtkInformationVector **, vtkInformationVector *out) override
    {
        vtkInformation *info = out->GetInformationObject(0);
        size_t k = 0;
        if (info->Has(vtkStreamingDemandDrivenPipeline::UPDATE_TIME_STEP())) {
            const double t = info->Get(vtkStreamingDemandDrivenPipeline::UPDATE_TIME_STEP());
            for (size_t j = 0; j < times.size(); ++j)
                if (times[j] <= t)
                    k = j;
        }
        auto *c = vtkPartitionedDataSetCollection::GetData(out);
        c->ShallowCopy(collections[k]);
        c->GetInformation()->Set(vtkDataObject::DATA_TIME_STEP(), times[k]);
        return 1;
    }
};
vtkStandardNewMacro(SeriesSource);

// A set's own mesh, built once and shared by every time point, so the
// writer sees one unchanged mesh and stores it once.
struct SetMesh {
    std::vector<vtkIdType> points;  // the full grid's point behind each of the set's points
    std::vector<vtkIdType> cells;   // the full grid's cell behind each (element sets)
    vtkSmartPointer<vtkPoints> coords;
    vtkSmartPointer<vtkUnsignedCharArray> types;
    vtkSmartPointer<vtkCellArray> connectivity;
};

SetMesh meshOf(const NamedSet &set, vtkUnstructuredGrid *g)
{
    SetMesh m;
    m.coords = vtkSmartPointer<vtkPoints>::New();
    m.coords->SetDataTypeToDouble();
    m.types = vtkSmartPointer<vtkUnsignedCharArray>::New();
    m.connectivity = vtkSmartPointer<vtkCellArray>::New();
    if (set.nodes) {
        // A node set as one vertex at each of its points.
        for (vtkIdType p : set.members) {
            const vtkIdType id = vtkIdType(m.points.size());
            m.points.push_back(p);
            m.connectivity->InsertNextCell(1, &id);
            m.types->InsertNextValue(VTK_VERTEX);
        }
    } else {
        std::unordered_map<vtkIdType, vtkIdType> local;
        for (vtkIdType c : set.members) {
            vtkIdType n = 0;
            const vtkIdType *pts = nullptr;
            g->GetCellPoints(c, n, pts);
            std::vector<vtkIdType> ids;
            for (vtkIdType k = 0; k < n; ++k) {
                auto [it, fresh] = local.try_emplace(pts[k], vtkIdType(m.points.size()));
                if (fresh)
                    m.points.push_back(pts[k]);
                ids.push_back(it->second);
            }
            m.connectivity->InsertNextCell(n, ids.data());
            m.types->InsertNextValue(static_cast<unsigned char>(g->GetCellType(c)));
            m.cells.push_back(c);
        }
    }
    for (vtkIdType p : m.points)
        m.coords->InsertNextPoint(g->GetPoint(p));
    return m;
}

vtkSmartPointer<vtkUnstructuredGrid> setGrid(const SetMesh &m, vtkUnstructuredGrid *g,
                                             vtkFieldData *fields)
{
    auto b = vtkSmartPointer<vtkUnstructuredGrid>::New();
    b->SetPoints(m.coords);
    b->SetCells(m.types, m.connectivity);
    vtkPointData *from = g->GetPointData();
    b->GetPointData()->CopyAllocate(from, vtkIdType(m.points.size()));
    for (size_t i = 0; i < m.points.size(); ++i)
        b->GetPointData()->CopyData(from, m.points[i], vtkIdType(i));
    if (!m.cells.empty()) {
        vtkCellData *cfrom = g->GetCellData();
        b->GetCellData()->CopyAllocate(cfrom, vtkIdType(m.cells.size()));
        for (size_t i = 0; i < m.cells.size(); ++i)
            b->GetCellData()->CopyData(cfrom, m.cells[i], vtkIdType(i));
    }
    b->SetFieldData(fields);
    return b;
}

// The grid with its double fields as single-precision copies (the ids and
// the points stay as they are). Solver results are not more precise than
// that: ccx's .frd keeps six digits, its binary form is single precision.
// `kept` stay double: singles would lose their differences.
vtkSmartPointer<vtkUnstructuredGrid> singlePrecision(vtkUnstructuredGrid *g, const std::set<std::string> &kept)
{
    auto out = vtkSmartPointer<vtkUnstructuredGrid>::New();
    out->ShallowCopy(g);
    for (vtkDataSetAttributes *data : {static_cast<vtkDataSetAttributes *>(out->GetPointData()),
                                       static_cast<vtkDataSetAttributes *>(out->GetCellData())}) {
        for (int a = data->GetNumberOfArrays() - 1; a >= 0; --a) {
            vtkDataArray *d = data->GetArray(a);
            if (!d || d->GetDataType() != VTK_DOUBLE || (d->GetName() && kept.count(d->GetName())))
                continue;
            vtkNew<vtkFloatArray> f;
            f->DeepCopy(d);  // converts each value, keeps the name and component names
            data->RemoveArray(a);
            data->AddArray(f);
        }
    }
    return out;
}

// A field some time points have and others lack (a step not asked for the
// reactions the one before it gave): there too, as NaN, "no value". VTK's
// writer keeps one place in the file per field, and its reader gave a time
// point that had none the values of an earlier one, without a word the user
// sees (2026-12-25). Whole numbers have no NaN: -1. The lines say which.
QStringList fillHoles(std::vector<vtkSmartPointer<vtkUnstructuredGrid>> &grids)
{
    QStringList said;
    for (const int cells : {0, 1}) {
        auto data = [&](size_t k) -> vtkDataSetAttributes * {
            return cells ? static_cast<vtkDataSetAttributes *>(grids[k]->GetCellData()) : grids[k]->GetPointData();
        };
        std::map<std::string, vtkSmartPointer<vtkDataArray>> fields;
        for (size_t k = 0; k < grids.size(); ++k)
            for (int a = 0; a < data(k)->GetNumberOfArrays(); ++a)
                if (vtkDataArray *d = data(k)->GetArray(a); d && d->GetName())
                    fields.try_emplace(d->GetName(), d);
        for (const auto &[name, like] : fields) {
            std::vector<size_t> lacking;
            for (size_t k = 0; k < grids.size(); ++k)
                if (!data(k)->GetArray(name.c_str()))
                    lacking.push_back(k);
            if (lacking.empty())
                continue;
            const vtkIdType rows = cells ? grids[lacking[0]]->GetNumberOfCells() : grids[lacking[0]]->GetNumberOfPoints();
            auto none = vtkSmartPointer<vtkDataArray>::Take(like->NewInstance());
            none->SetName(name.c_str());
            none->SetNumberOfComponents(like->GetNumberOfComponents());
            for (int c = 0; c < like->GetNumberOfComponents(); ++c)
                if (like->GetComponentName(c))
                    none->SetComponentName(c, like->GetComponentName(c));
            none->SetNumberOfTuples(rows);
            const bool real = like->GetDataType() == VTK_FLOAT || like->GetDataType() == VTK_DOUBLE;
            none->Fill(real ? std::numeric_limits<double>::quiet_NaN() : -1);
            QStringList at;
            for (size_t n = 0; n < lacking.size(); ++n) {
                data(lacking[n])->AddArray(none);
                const size_t from = lacking[n];
                while (n + 1 < lacking.size() && lacking[n + 1] == lacking[n] + 1)
                    data(lacking[++n])->AddArray(none);
                at << (lacking[n] == from ? QString::number(from + 1) : QString("%1 to %2").arg(from + 1).arg(lacking[n] + 1));
            }
            said << QString("stored: no %1 at time point %2 of %3 (%4 there): not among what its step gave")
                        .arg(QString::fromStdString(name), at.join(", "))
                        .arg(grids.size())
                        .arg(real ? "NaN" : "-1");
        }
    }
    return said;
}

} // namespace

bool writeVtkHdf(const ResultsSeries &series, const QString &path, QString *error)
{
    error->clear();
    if (series.points.empty()) {
        *error = QString("nothing to write to %1: the series has no time points").arg(path);
        return false;
    }
    const QFileInfo target(path);
    if (!target.absoluteDir().exists()) {
        *error = QString("cannot write %1: the folder does not exist").arg(path);
        return false;
    }

    // The blocks: the whole model, then each set under its kind.
    vtkNew<vtkDataAssembly> assembly;
    assembly->SetRootNodeName("Results");
    assembly->AddDataSetIndex(assembly->AddNode("Model"), 0);
    int nodeSets = -1, elementSets = -1;
    vtkUnstructuredGrid *first = series.points.front().grid;
    std::vector<SetMesh> meshes;
    // A node name is what VTK allows of the set's name (letters beyond
    // ASCII and brackets dropped), made unique: two the same were refused
    // by HDF5 and the set lost without a word (review 2026-11-28). The
    // set's own name travels in its block as "set name", and is what
    // readers find it by.
    std::set<std::string> used[2];
    // Sets of the same members share a block, and an element set of every cell
    // is the model itself: the file's assembly is made of links, so each keeps
    // its place and all its fields. Written apart, a part of one solid was in
    // its file seven times over (its solid, its group and ccx's NALL and EALL;
    // a beam shaken at 37 frequencies, 293 MB; 2026-12-25).
    std::vector<QStringList> namesOf(1);                                 // each block's sets, the model's first
    std::map<std::pair<bool, std::vector<vtkIdType>>, unsigned> blockOf;  // by kind and members
    std::vector<vtkIdType> all(size_t(first->GetNumberOfCells()));
    std::iota(all.begin(), all.end(), 0);
    if (!all.empty())
        blockOf[{false, all}] = 0;
    for (const NamedSet &set : series.sets) {
        int &parent = set.nodes ? nodeSets : elementSets;
        if (parent < 0)
            parent = assembly->AddNode(set.nodes ? "NodeSets" : "ElementSets");
        const std::string base = vtkDataAssembly::MakeValidNodeName(set.name.toUtf8().constData());
        std::string name = base;
        for (int n = 2; !used[set.nodes].insert(name).second; ++n)
            name = base + "_" + std::to_string(n);
        std::vector<vtkIdType> members = set.members;
        std::sort(members.begin(), members.end());
        const auto [at, fresh] = blockOf.try_emplace({set.nodes, std::move(members)}, unsigned(meshes.size() + 1));
        if (fresh) {
            meshes.push_back(meshOf(set, first));
            namesOf.push_back({});
        }
        namesOf[at->second] << set.name;
        assembly->AddDataSetIndex(assembly->AddNode(name.c_str(), parent), at->second);
    }

    // The time points are keyed by their times where those increase, as
    // ParaView then shows them; where not (a buckling step's static
    // solution at 0 after a static step's 1, two modes of one factor),
    // a key picks the last point at or before it, and a point would be
    // lost, so they are keyed by their order, 1 to N, and said. Each
    // keeps its own time and name in its field data either way.
    bool increasing = true;
    for (size_t k = 1; k < series.points.size(); ++k)
        increasing = increasing && series.points[k].time > series.points[k - 1].time;
    QString keyed;
    if (!increasing) {
        QStringList first;
        for (size_t k = 0; k < std::min<size_t>(3, series.points.size()); ++k)
            first << QString::number(series.points[k].time, 'g', 6);
        if (series.points.size() > 3)
            first << "...";
        keyed = QString("stored: the times do not increase (%1), so the time points are numbered 1 to %2 in "
                        "order, each with its own time and name in its field data")
                    .arg(first.join(", "))
                    .arg(series.points.size());
    }

    std::vector<vtkSmartPointer<vtkUnstructuredGrid>> grids;
    for (const TimePoint &t : series.points)
        grids.push_back(singlePrecision(t.grid, series.precise));
    const QStringList holes = fillHoles(grids);

    vtkNew<SeriesSource> source;
    for (size_t k = 0; k < series.points.size(); ++k) {
        const TimePoint &t = series.points[k];
        // The provenance travels in every block of every time point.
        vtkNew<vtkStringArray> provenance;
        provenance->SetName("provenance");
        for (const QString &line : series.provenance)
            provenance->InsertNextValue(line.toStdString());
        provenance->InsertNextValue("stored: fields in single precision");
        if (!keyed.isEmpty())
            provenance->InsertNextValue(keyed.toStdString());
        for (const QString &line : holes)
            provenance->InsertNextValue(line.toStdString());
        vtkNew<vtkFieldData> fields;
        fields->DeepCopy(t.grid->GetFieldData());
        fields->AddArray(provenance);
        vtkNew<vtkDoubleArray> time;
        time->SetName("time");
        time->InsertNextValue(t.time);
        fields->AddArray(time);
        vtkNew<vtkStringArray> name;
        name->SetName("time point");
        name->InsertNextValue(t.name.toStdString());
        fields->AddArray(name);

        const vtkSmartPointer<vtkUnstructuredGrid> grid = grids[k];
        auto model = vtkSmartPointer<vtkUnstructuredGrid>::New();
        model->ShallowCopy(grid);
        // The sets a block is, by their own names.
        auto named = [&](size_t block) {
            vtkNew<vtkFieldData> own;
            own->ShallowCopy(fields);
            if (!namesOf[block].isEmpty()) {
                vtkNew<vtkStringArray> setName;
                setName->SetName("set name");
                for (const QString &each : namesOf[block])
                    setName->InsertNextValue(each.toStdString());
                own->AddArray(setName);
            }
            return vtkSmartPointer<vtkFieldData>(own);
        };
        model->SetFieldData(named(0));

        auto c = vtkSmartPointer<vtkPartitionedDataSetCollection>::New();
        c->SetNumberOfPartitionedDataSets(unsigned(meshes.size() + 1));
        c->SetPartition(0, 0, model);
        for (size_t k = 0; k < meshes.size(); ++k)
            c->SetPartition(unsigned(k + 1), 0, setGrid(meshes[k], grid, named(k + 1)));
        c->SetDataAssembly(assembly);
        source->times.push_back(increasing ? t.time : double(k + 1));
        source->collections.push_back(c);
    }

    // Written beside the target and moved over it only once complete.
    const QString part = path + ".part";
    QString failure;
    vtkNew<vtkCallbackCommand> onError;
    onError->SetClientData(&failure);
    onError->SetCallback([](vtkObject *, unsigned long, void *client, void *call) {
        if (static_cast<QString *>(client)->isEmpty())
            *static_cast<QString *>(client) = QString::fromUtf8(static_cast<const char *>(call));
    });
    const auto hdf5 = lockHdf5();  // held until the writer is gone (core/Hdf5.h)
    bool written = false;
    {
    vtkNew<vtkHDFWriter> writer;
    writer->AddObserver(vtkCommand::ErrorEvent, onError);
    writer->SetInputConnection(source->GetOutputPort());
    writer->SetFileName(part.toUtf8().constData());
    writer->SetWriteAllTimeSteps(true);
    // Not compressed: compression (level 4, HDF5's own default) made the
    // writing of a 52-increment plastic run 23 s instead of 2.8, and each
    // reading of it 9 s instead of 1.6, to save 38 % of the size (123 MB
    // against 198; single-precision fields compress poorly). Measured
    // 2026-11-19, examples/crm661-tension; larger chunks were worse still.
    writer->SetCompressionLevel(0);
    // Room is kept a block at a time, for each field of each set: at VTK's
    // 25000 values most of a file with many faces was empty (174 MB of a
    // plate's results for 35 used; 2026-12-23). Of 25000, 4000, 1000 and
    // 250, 1000 gave the smallest file of crm661-tension's 52 steps too, and
    // quicker than 25000 to write (2.4 s for 3.3) and read (1.1 for 1.4).
    writer->SetChunkSize(1000);
    written = writer->Write() == 1 && failure.isEmpty();
    }  // the writer gone, its file closed
    // The same results, the same bytes (study spec 2.3): HDF5's times in
    // the objects' headers cleared (core/Hdf5).
    if (written) {
        QString why;
        if (!clearObjectTimes(part, &why)) {
            failure = "it is not whole, is the disk full? " + why;
            written = false;
        }
    }
    // Whole, as HDF5 could read all of it: VTK's writer says it wrote a file
    // whose last part never reached a full disk.
    const bool whole = written;
    // Read back, its first time point: HDF5 may refuse part of a file
    // without VTK's writer saying so (2026-12-08: a set's link refused,
    // the file said written).
    if (written) {
        vtkNew<vtkHDFReader> reader;
        reader->SetFileName(part.toUtf8().constData());
        reader->UpdateInformation();
        vtkInformation *info = reader->GetOutputInformation(0);
        if (info->Has(vtkStreamingDemandDrivenPipeline::TIME_STEPS())
            && info->Length(vtkStreamingDemandDrivenPipeline::TIME_STEPS()) > 0)
            reader->UpdateTimeStep(info->Get(vtkStreamingDemandDrivenPipeline::TIME_STEPS())[0]);
        else
            reader->Update();
        failure = missingFrom(vtkPartitionedDataSetCollection::SafeDownCast(reader->GetOutputDataObject(0)), series);
        if (!failure.isEmpty())
            failure = "read back, " + failure;
        written = failure.isEmpty();
    }
    // What VTK's reader left open closed (core/Hdf5): open, the file
    // could not be moved into place on Windows.
    // Not of a file that is not whole: walking through what HDF5 left open of
    // it is a crash (review 2026-12-26).
    if (whole)
        closeLeftOpen(part);
    if (!written || (QFile::exists(path) && !QFile::remove(path)) || !QFile::rename(part, path)) {
        QFile::remove(part);
        *error = QString("cannot write %1%2").arg(path, failure.isEmpty() ? "" : ": " + failure.trimmed());
        return false;
    }
    return true;
}

vtkUnstructuredGrid *setBlock(vtkPartitionedDataSetCollection *c, bool nodes, const QString &name)
{
    vtkDataAssembly *a = c ? c->GetDataAssembly() : nullptr;
    if (!a)
        return nullptr;
    const int parent =
        a->GetFirstNodeByPath((std::string("/") + a->GetRootNodeName() + (nodes ? "/NodeSets" : "/ElementSets")).c_str());
    if (parent < 0)
        return nullptr;
    const std::string own = name.toStdString(), valid = vtkDataAssembly::MakeValidNodeName(own.c_str());
    vtkUnstructuredGrid *byNodeName = nullptr;
    bool named = false;  // the file's blocks carry their sets' own names
    for (const int child : a->GetChildNodes(parent, false)) {
        const std::vector<unsigned int> sets = a->GetDataSetIndices(child, false);
        auto *g = sets.size() == 1 ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(sets[0], 0)) : nullptr;
        if (!g)
            continue;
        if (auto *n = vtkStringArray::SafeDownCast(g->GetFieldData()->GetAbstractArray("set name"));
            n && n->GetNumberOfValues() > 0) {
            named = true;
            for (vtkIdType v = 0; v < n->GetNumberOfValues(); ++v)
                if (n->GetValue(v) == own)
                    return g;
        } else if (!byNodeName && valid == a->GetNodeName(child)) {
            byNodeName = g;
        }
    }
    return named ? nullptr : byNodeName;
}

QString missingFrom(vtkPartitionedDataSetCollection *c, const ResultsSeries &series)
{
    vtkDataAssembly *a = c ? c->GetDataAssembly() : nullptr;
    const int node = a ? a->GetFirstNodeByPath((std::string("/") + a->GetRootNodeName() + "/Model").c_str()) : -1;
    const std::vector<unsigned int> ids = node < 0 ? std::vector<unsigned int>{} : a->GetDataSetIndices(node, false);
    auto *model = ids.size() == 1 ? vtkUnstructuredGrid::SafeDownCast(c->GetPartition(ids[0], 0)) : nullptr;
    if (!model)
        return "the model is not in it";
    const vtkIdType points =
        series.points.empty() || !series.points.front().grid ? 0 : series.points.front().grid->GetNumberOfPoints();
    if (model->GetNumberOfPoints() != points)
        return QString("the model holds %1 of its %2 points").arg(model->GetNumberOfPoints()).arg(points);
    for (const NamedSet &set : series.sets) {
        const QString kind = set.nodes ? "node set" : "element set";
        vtkUnstructuredGrid *g = setBlock(c, set.nodes, set.name);
        if (!g)
            return QString("the %1 \"%2\" is not in it").arg(kind, set.name);
        // A set of nothing (a face with no fluid on it) is read back as a
        // grid of -1 cells.
        if (std::max<vtkIdType>(g->GetNumberOfCells(), 0) != vtkIdType(set.members.size()))
            return QString("the %1 \"%2\" holds %3 of its %4 members")
                .arg(kind, set.name)
                .arg(g->GetNumberOfCells())
                .arg(set.members.size());
    }
    return {};
}

vtkUnstructuredGrid *modelBlock(vtkPartitionedDataSetCollection *collection)
{
    vtkDataAssembly *a = collection ? collection->GetDataAssembly() : nullptr;
    if (!a)
        return nullptr;
    const int node = a->GetFirstNodeByPath(("/" + std::string(a->GetRootNodeName()) + "/Model").c_str());
    const std::vector<unsigned int> sets = node < 0 ? std::vector<unsigned int>{} : a->GetDataSetIndices(node, false);
    return sets.size() == 1 ? vtkUnstructuredGrid::SafeDownCast(collection->GetPartition(sets[0], 0)) : nullptr;
}

vtkUnstructuredGrid *solverSet(vtkPartitionedDataSetCollection *collection, const QString &group)
{
    if (vtkUnstructuredGrid *own = setBlock(collection, true, group))
        return own;
    return setBlock(collection, true, QString(group).replace(' ', '_').replace(',', '_'));
}

vtkDataArray *vectorOf(vtkPointData *fields, std::initializer_list<const char *> names)
{
    for (const char *n : names)
        if (vtkDataArray *d = fields->GetArray(n); d && d->GetNumberOfComponents() == 3)
            return d;
    return nullptr;
}

} // namespace gf::core
