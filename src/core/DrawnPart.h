#pragma once

// A part drawn anew with other dimensions, by the program its file belongs
// to: a Gmsh script (.geo) by Gmsh, a FreeCAD file (.FCStd) by FreeCAD, both
// run as programs of their own (tenet 6). A parameter study varies the
// dimensions they let be set (core/Sweep):
//
// - a script's DefineConstant[ ]s;
// - in FreeCAD, named as its own expressions name them: a spreadsheet's
//   cells that have an alias ("Spreadsheet.radius"), a VarSet's properties
//   ("VarSet.thickness") and a sketch's named constraints
//   ("Sketch.Constraints.width"); numbers, lengths and angles, not what an
//   expression works out from others.

#include "core/Sweep.h"

#include <QString>
#include <QStringList>

#include <map>
#include <vector>

namespace gf::core {

bool isFreeCadFile(const QString &file);  // by its name: .FCStd

// FreeCAD without its window, and the arguments that come before a script:
// GF_FREECADCMD if set, else freecadcmd on PATH, the Flatpak, the Snap, or
// on Windows the newest in Program Files. Empty: none.
QStringList freeCadCommand();

// The dimensions `file` lets be set, with their values now. FreeCAD takes
// seconds: not on the window's thread. *error if it cannot be read; none,
// and no error, if it lets none be set.
std::vector<ScriptConstant> dimensionsOf(const QString &file, QString *error);

// The part with these values, as a STEP file. False and *error if it was
// not drawn, or not with these values. *by: FreeCAD and its version (Gmsh writes its
// own into the STEP file).
bool drawPart(const QString &file, const std::map<QString, double> &values, const QString &step, QString *error,
              QString *by = nullptr);

} // namespace gf::core
