#pragma once

// OpenCFD's OpenFOAM® for Windows (its mingw package) run without its MSYS2
// shell: the few variables its programs read. The package's own
// setEnvVariables .bat of v2512 names v2506's folder, so they are worked out
// from where the program is.

#include <QProcessEnvironment>
#include <QString>

namespace gf::openfoam {

// `base` with what <install>/platforms/<platform>/bin/<program> needs: its
// folder first on PATH (its DLLs are there), WM_PROJECT_DIR the install,
// where it finds its etc/controlDict. `separator` is PATH's.
QProcessEnvironment nativeEnvironment(const QString &program, QProcessEnvironment base, QChar separator);

} // namespace gf::openfoam
