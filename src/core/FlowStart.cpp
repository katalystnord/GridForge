#include "core/FlowStart.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>

#include <filesystem>
#include <system_error>

namespace gf::core {

QString startHash(const QString &folder)
{
    QCryptographicHash all(QCryptographicHash::Sha256);
    for (const QString &name : kStartFields) {
        QFile f(QDir(folder).filePath(name));
        if (!f.open(QIODevice::ReadOnly)) {
            if (name == "U" || name == "p")
                return {};
            continue;
        }
        QCryptographicHash one(QCryptographicHash::Sha256);
        if (!one.addData(&f))
            return {};
        all.addData((name + " " + QString::fromLatin1(one.result().toHex()) + "\n").toUtf8());
    }
    return QString::fromLatin1(all.result().toHex());
}

bool copyStart(const QString &from, const QString &to, QString *error)
{
    QDir().mkpath(to);
    for (const QString &name : kStartFields) {
        const QString source = QDir(from).filePath(name), target = QDir(to).filePath(name);
        QFile::remove(target);
        if (!QFile::exists(source))
            continue;
        // A hard link where it can be: a solved field is never written again.
        std::error_code linked;
        std::filesystem::create_hard_link(source.toStdU16String(), target.toStdU16String(), linked);
        if (linked && !QFile::copy(source, target)) {
            *error = "cannot copy " + source + " to " + target;
            return false;
        }
    }
    return true;
}

} // namespace gf::core
