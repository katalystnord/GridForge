#include "core/FileWrite.h"

#include <QElapsedTimer>
#include <QSaveFile>
#include <QThread>

namespace gf::core {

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

} // namespace gf::core
