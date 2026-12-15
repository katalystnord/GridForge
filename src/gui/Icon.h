#pragma once

// An icon of the window's, by name (resources/icons, ParaView's and
// FreeCAD's copied at pinned commits): ":/icons/<name>.svg".

#include <QIcon>
#include <QString>

namespace gf::gui {

inline QIcon icon(const QString &name)
{
    return QIcon(":/icons/" + name + ".svg");
}

} // namespace gf::gui
