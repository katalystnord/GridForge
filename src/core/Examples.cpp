#include "core/Examples.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

namespace gf::core {

QString shippedExamplesFolder(const QString &programDir, const QString &compiled)
{
    const QString installed = QDir::cleanPath(programDir + "/../share/gridforge/examples");
    if (QFileInfo(installed).isDir())
        return installed;
    return QFileInfo(compiled).isDir() ? QDir::cleanPath(compiled) : QString();
}

std::vector<Example> examples(const QString &folder)
{
    std::vector<Example> out;
    if (folder.isEmpty())
        return out;
    const QDir dir(folder);
    for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        Example e{name, name, dir.filePath(name), {}};
        if (!QFile::exists(e.folder + "/study.json")) {
            if (!QFile::exists(e.folder + "/study/study.json"))
                continue;
            e.study = "study";
        }
        QFile readme(e.folder + "/README.md");
        if (readme.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString line = QString::fromUtf8(readme.readLine()).trimmed();
            if (line.startsWith("# "))
                e.title = line.mid(2);
        }
        out.push_back(e);
    }
    std::sort(out.begin(), out.end(), [](const Example &a, const Example &b) { return a.title.localeAwareCompare(b.title) < 0; });
    return out;
}

QString copyExample(const Example &example, const QString &into, QString *error)
{
    const QDir parent(into);
    QString to = parent.filePath(example.name);
    for (int n = 2; QFileInfo::exists(to); ++n)
        to = parent.filePath(QString("%1-%2").arg(example.name).arg(n));
    const QDir from(example.folder);
    QStringList files;
    QDirIterator each(example.folder, QDir::Files, QDirIterator::Subdirectories);
    while (each.hasNext()) {
        const QString file = from.relativeFilePath(each.next());
        // Solved in the sources: its results, hundreds of megabytes, stay there.
        const QStringList parts = file.split('/');
        if (std::none_of(parts.begin(), parts.end() - 1, [](const QString &p) { return p == "steps" || p == "job" || p.startsWith("job-"); }))
            files << file;
    }
    for (const QString &file : files) {
        const QString copy = QDir(to).filePath(file);
        if (!QDir().mkpath(QFileInfo(copy).path()) || !QFile::copy(from.filePath(file), copy)) {
            *error = "cannot write " + QDir::toNativeSeparators(copy);
            return {};
        }
        // A copy keeps its permissions, and an installed file may be read-only.
        QFile::setPermissions(copy, QFile::permissions(copy) | QFile::WriteOwner);
    }
    error->clear();
    return example.study.isEmpty() ? to : QDir(to).filePath(example.study);
}

} // namespace gf::core
