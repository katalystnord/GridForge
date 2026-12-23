#include "openfoam/Install.h"

#include <QDir>
#include <QFileInfo>

namespace gf::openfoam {

QProcessEnvironment nativeEnvironment(const QString &program, QProcessEnvironment base, QChar separator)
{
    const QString bin = QFileInfo(program).absolutePath();
    const QString install = QDir::cleanPath(bin + "/../../..");
    const QString path = base.value("PATH");
    base.insert("PATH", QDir::toNativeSeparators(bin) + (path.isEmpty() ? QString() : separator + path));
    base.insert("WM_PROJECT", "OpenFOAM");
    base.insert("WM_PROJECT_DIR", install);
    // OpenFOAM-v2512: its version.
    base.insert("WM_PROJECT_VERSION", QFileInfo(install).fileName().section('-', 1));
    return base;
}

} // namespace gf::openfoam
