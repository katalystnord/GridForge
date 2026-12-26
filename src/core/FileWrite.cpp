#include "core/FileWrite.h"

#include <QFileInfo>
#include <QDir>
#include <QElapsedTimer>
#include <QSaveFile>
#include <QThread>

namespace gf::core {

bool writeAll(QIODevice &file, const QByteArray &bytes)
{
    return file.write(bytes) == bytes.size();
}

bool replaceFile(const QString &path, const QByteArray &bytes, QString *error)
{
    QElapsedTimer clock;
    clock.start();
    for (;;) {
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit())
            return true;
        const QString why = f.errorString();
#ifdef Q_OS_WIN
        // Kept from being replaced by a reader: tried again, a while.
        if (f.error() == QFileDevice::RenameError && clock.elapsed() < 2000) {
            QThread::msleep(50);
            continue;
        }
#endif
        if (error)
            *error = "cannot write " + path + ": " + why;
        return false;
    }
}

namespace {

// The path with every link in it followed, as far as it is there.
QString real(const QString &path)
{
    QString at = QDir::cleanPath(QFileInfo(path).absoluteFilePath()), rest;
    while (!QFileInfo::exists(at)) {
        const QString up = QFileInfo(at).absolutePath();
        if (up == at)
            break;
        rest = "/" + QFileInfo(at).fileName() + rest;
        at = up;
    }
    const QString whole = QFileInfo(at).canonicalFilePath();
    return QDir::cleanPath((whole.isEmpty() ? at : whole) + rest);
}

} // namespace

bool liesIn(const QString &path, const QString &folder)
{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    constexpr Qt::CaseSensitivity by = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity by = Qt::CaseSensitive;
#endif
    const QString at = real(path) + "/", in = real(folder) + "/";
    return at.startsWith(in.endsWith("//") ? in.chopped(1) : in, by);
}

} // namespace gf::core
