#include "core/Job.h"
#include "core/PlasticCurve.h"
#include "core/FileWrite.h"


#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include <vtkCellData.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkUnsignedCharArray.h>
#include <vtkXMLUnstructuredGridReader.h>
#include <vtkXMLUnstructuredGridWriter.h>

#include <filesystem>
#include <system_error>

namespace gf::core {

namespace {

const char *setPrefix = "set ";

// A material's name as a file name: what a deck could take too.
QString fileName(QString name)
{
    for (QChar &c : name)
        if (!c.isLetterOrNumber() && c != '-' && c != '.')
            c = '_';
    return name;
}

} // namespace

bool writeSolveJob(const QString &folder, const QString &kind, const Setup &setup, const QJsonObject &setupJson,
                   const QString &studyDir, const ResultsSeries &mesh, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (mesh.points.empty() || !mesh.points.front().grid)
        return fail("no mesh for the job");
    const QDir job(folder);
    for (const char *sub : {"mesh", "materials", "results", "work"})
        if (!job.mkpath(sub))
            return fail(QString("cannot make %1").arg(job.filePath(sub)));
    // An earlier solve's in this folder: were this one to fail, they would
    // be taken for its.
    for (const char *old : {"results/results.json", "results/results.vtkhdf"})
        if (job.exists(old) && !QFile::remove(job.filePath(old)))
            return fail(QString("cannot remove the earlier %1").arg(job.filePath(old)));

    // The flow a steady one is begun from.
    for (const AnalysisStep &step : setup.steps)
        if (step.start) {
            const QString kept = QDir(studyDir).filePath(step.start->folder);
            if (startHash(kept) != step.start->sha256)
                return fail(QString("the flow to begin from (%1) is not the one the set-up names: its files in %2 are gone or changed").arg(step.start->from, kept));
            QString why;
            if (!copyStart(kept, job.filePath("start"), &why))
                return fail(why);
        }

    // The set-up, resolved: values in, cards out, plastic blocks copied in.
    QJsonObject resolved = setupJson;
    QJsonObject materials;
    for (const Material &m : setup.materials) {
        QJsonObject values, source, out;
        for (const auto &[key, value] : m.values)
            if (const auto table = m.byTemperature.find(key); table != m.byTemperature.end()) {
                QJsonArray rows;
                for (const auto &[kelvin, there] : table->second)
                    rows.append(QJsonArray{kelvin, there});
                values[key] = rows;
            } else {
                values[key] = value;
            }
        for (const auto &[key, from] : m.source)
            source[key] = from;
        out["values"] = values;
        out["source"] = source;
        if (!m.ceramic.isEmpty())
            out["ceramic"] = m.ceramic;
        if (!m.byDensity.empty()) {
            QJsonObject tables;
            for (const auto &[key, table] : m.byDensity) {
                QJsonArray rows;
                for (const auto &[density, value] : table)
                    rows.append(QJsonArray{density, value});
                tables[key] = rows;
            }
            out["by density"] = tables;
        }
        if (!m.limits.empty())
            out["limits"] = limitsJson(m.limits);
        if (m.shrinkage)
            out["shrinkage"] = QJsonObject{{"X", (*m.shrinkage)[0]}, {"Y", (*m.shrinkage)[1]}, {"Z", (*m.shrinkage)[2]}};
        if (const auto &s = m.swelling)
            out["swelling"] = swellingJson(*s);
        if (m.neoHookean)
            out["law"] = "neo-Hookean";
        if (!m.hyperfoam.empty()) {
            QJsonArray terms;
            for (const FoamTerm &t : m.hyperfoam)
                terms.append(QJsonObject{{"mu", t.mu}, {"alpha", t.alpha}, {"nu", t.nu}});
            out["hyperfoam"] = terms;
            if (!m.fittedTo.isEmpty())
                out["fitted to"] = QJsonObject{{"file", m.fittedTo}, {"how", m.fittedHow}, {"pressed by", m.testPressed}, {"pulled by", m.testPulled}};
        }
        if (const auto &law = m.strike)
            out["johnson cook"] = QJsonObject{{"A", law->a}, {"B", law->b}, {"n", law->n}, {"C", law->c}, {"reference rate", law->rate}};
        if (const auto &law = m.tears)
            out["tearing"] = QJsonObject{{"D1", law->d1}, {"D2", law->d2}, {"D3", law->d3}, {"D4", law->d4}, {"reference rate", law->rate}};
        if (!m.plastic.isEmpty()) {
            const QString inJob = "materials/" + fileName(m.name) + "-plastic.inp";
            QFile::remove(job.filePath(inJob));
            // Read as the window reads it: a block that states other units
            // than the study's goes in converted, with a note saying so;
            // otherwise its bytes go in as they are. The study's file is
            // never changed.
            QFile in(QDir(studyDir).filePath(m.plastic));
            if (!in.open(QIODevice::ReadOnly | QIODevice::Text))
                return fail(QString("material %1: cannot read %2").arg(m.name, m.plastic));
            const QString text = QString::fromUtf8(in.readAll());
            in.close();
            QString why;
            const std::optional<PlasticCurve> curve = readPlasticText(text, &why);
            if (!curve)
                return fail(QString("material %1: %2: %3").arg(m.name, m.plastic, why));
            const PlasticCurve inUnits = inStudyUnits(*curve, setup.units);
            // As the window checks one typed in: ccx takes strains that fall,
            // and solves with them (review 2026-12-26).
            if (const PlasticCheck check = checkPlasticCurve(inUnits.points); !check.problems.isEmpty())
                return fail(QString("material %1: %2: %3").arg(m.name, m.plastic, check.problems.join("; ")));
            if (inUnits.notes.size() == curve->notes.size()) {
                if (!QFile::copy(in.fileName(), job.filePath(inJob)))
                    return fail(QString("material %1: cannot copy %2 into the job").arg(m.name, m.plastic));
            } else {
                QSaveFile converted(job.filePath(inJob));
                if (!converted.open(QIODevice::WriteOnly | QIODevice::Text)
                    || !gf::core::writeAll(converted, writePlasticBlock(inUnits).toUtf8()) || !converted.commit())
                    return fail(QString("material %1: cannot write %2").arg(m.name, job.filePath(inJob)));
            }
            out["plastic"] = inJob;
        }
        materials[m.name] = out;
    }
    resolved["materials"] = materials;
    // What files say place by place, one value to an element, on the mesh: the job needs no such file.
    vtkSmartPointer<vtkUnstructuredGrid> withValues;
    if (!setup.mapped.empty()) {
        std::map<QString, QStringList> notes;
        QString why;
        withValues = withMapped(mesh, setup, studyDir, &notes, &why);
        if (!withValues)
            return fail(why);
        QJsonObject all = resolved["mapped"].toObject();
        for (const auto &[group, said] : notes) {
            QJsonObject one = all[group].toObject();
            one["notes"] = QJsonArray::fromStringList(said);
            all[group] = one;
        }
        resolved["mapped"] = all;
    }
    const QJsonObject document{{"format", "gridforge-job"}, {"version", "1.0"}, {"stage", "solve"},
                               {"kind", kind},              {"setup", resolved}};
    QSaveFile json(job.filePath("job.json"));
    if (!json.open(QIODevice::WriteOnly) || !gf::core::writeAll(json, QJsonDocument(document).toJson()) || !json.commit())
        return fail("cannot write " + job.filePath("job.json"));

    // The mesh, its sets as arrays on a copy of the grid.
    vtkUnstructuredGrid *grid = withValues ? withValues.Get() : mesh.points.front().grid.Get();
    auto copy = vtkSmartPointer<vtkUnstructuredGrid>::New();
    copy->ShallowCopy(grid);
    for (const NamedSet &set : mesh.sets) {
        vtkNew<vtkUnsignedCharArray> flag;
        flag->SetName((setPrefix + set.name).toUtf8().constData());
        const vtkIdType n = set.nodes ? grid->GetNumberOfPoints() : grid->GetNumberOfCells();
        flag->SetNumberOfValues(n);
        flag->FillValue(0);
        for (vtkIdType m : set.members)
            flag->SetValue(m, 1);
        if (set.nodes)
            copy->GetPointData()->AddArray(flag);
        else
            copy->GetCellData()->AddArray(flag);
    }
    vtkNew<vtkXMLUnstructuredGridWriter> writer;
    writer->SetFileName(job.filePath("mesh/mesh.vtu").toUtf8().constData());
    writer->SetInputData(copy);
    if (writer->Write() != 1)
        return fail("cannot write " + job.filePath("mesh/mesh.vtu"));
    if (error)
        error->clear();
    return true;
}

bool writeDeriveJob(const QString &folder, const QString &kind, const QJsonObject &parameters,
                    const std::map<QString, std::vector<std::pair<QString, QString>>> &inputs, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    const QDir job(folder);
    for (const char *sub : {"results", "work"})
        if (!job.mkpath(sub))
            return fail(QString("cannot make %1").arg(job.filePath(sub)));
    QJsonObject named;
    for (const auto &[name, files] : inputs) {
        if (!job.mkpath("inputs/" + name))
            return fail("cannot make " + job.filePath("inputs/" + name));
        QJsonArray list;
        int k = 0;
        for (const auto &[link, file] : files) {
            const QString inJob = QString("inputs/%1/%2-%3").arg(name).arg(++k).arg(QFileInfo(file).fileName());
            const QString to = job.filePath(inJob);
            QFile::remove(to);
            // A hard link: the same bytes, never written again; else a copy.
            // An input step's file is the user's own, and is copied: a
            // toolkit that wrote in its job wrote in it (review 2026-12-26).
            std::error_code linked = std::make_error_code(std::errc::not_supported);
            if (!link.endsWith(".file"))
                std::filesystem::create_hard_link(file.toStdU16String(), to.toStdU16String(), linked);
            if (linked && !QFile::copy(file, to))
                return fail(QString("cannot put %1 (%2) into the job").arg(file, link));
            list.append(QJsonObject{{"link", link}, {"file", inJob}});
        }
        named[name] = list;
    }
    const QJsonObject document{{"format", "gridforge-job"}, {"version", "1.0"}, {"stage", "derive"},
                               {"kind", kind},              {"parameters", parameters},
                               {"inputs", named}};
    QSaveFile json(job.filePath("job.json"));
    if (!json.open(QIODevice::WriteOnly) || !gf::core::writeAll(json, QJsonDocument(document).toJson()) || !json.commit())
        return fail("cannot write " + job.filePath("job.json"));
    if (error)
        error->clear();
    return true;
}

SolveJob readSolveJob(const QString &folder, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return SolveJob{};
    };
    const QDir job(folder);
    QFile json(job.filePath("job.json"));
    if (!json.open(QIODevice::ReadOnly))
        return fail("no job.json in " + folder);
    const QJsonObject document = QJsonDocument::fromJson(json.readAll()).object();
    if (document["format"].toString() != "gridforge-job" || document["stage"].toString() != "solve")
        return fail(job.filePath("job.json") + ": not a solve job");
    const QString meshPath = job.filePath("mesh/mesh.vtu");
    if (!QFileInfo(meshPath).isFile())
        return fail("no mesh/mesh.vtu in " + folder);
    vtkNew<vtkXMLUnstructuredGridReader> reader;
    reader->SetFileName(meshPath.toUtf8().constData());
    reader->Update();
    auto grid = vtkSmartPointer<vtkUnstructuredGrid>::New();
    grid->ShallowCopy(reader->GetOutput());
    if (grid->GetNumberOfCells() == 0)
        return fail(meshPath + ": no cells");

    SolveJob out;
    out.kind = document["kind"].toString();
    out.setup = document["setup"].toObject();
    // The sets back from their arrays, which leave the grid.
    for (bool nodes : {true, false}) {
        vtkFieldData *data = nodes ? static_cast<vtkFieldData *>(grid->GetPointData()) : grid->GetCellData();
        QStringList names;
        for (int a = 0; a < data->GetNumberOfArrays(); ++a)
            if (QString(data->GetArrayName(a)).startsWith(setPrefix))
                names << data->GetArrayName(a);
        for (const QString &name : names) {
            vtkDataArray *flag = data->GetArray(name.toUtf8().constData());
            NamedSet set{name.mid(QString(setPrefix).size()), nodes, {}};
            for (vtkIdType i = 0; i < flag->GetNumberOfTuples(); ++i)
                if (flag->GetTuple1(i) != 0)
                    set.members.push_back(i);
            out.mesh.sets.push_back(set);
            data->RemoveArray(name.toUtf8().constData());
        }
    }
    out.mesh.points.push_back({0.0, grid});
    if (error)
        error->clear();
    return out;
}

} // namespace gf::core
