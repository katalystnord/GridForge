#pragma once

// FreeCAD's material folders, wherever FreeCAD is installed on Linux,
// Windows or macOS, found by FreeCAD's own rules (FreeCAD 26.3, read
// 2026-12-19; docs/material-window.md). GridForge needs none of them: its
// own cards are shipped (MaterialLibrary's shippedMaterialFolders); these
// are further libraries beside them.
//
// FreeCAD has four kinds of library (MaterialManagerLocal::
// getConfiguredLibraries): System, <resources>/Mod/Material/Resources/
// Materials; User, <data>/FreeCAD/<version>/Material; Custom, a folder
// named in user.cfg; and one per workbench that registers its own in
// user.cfg (Modules). <version> is the newest "v<major>-<minor>" folder
// there is, or none before FreeCAD 1.1 (ApplicationDirectories).
//
// Everything here is a pure function over a FileView, so every platform's
// rules are tested on any platform; thisSystemsFreeCadPlaces and
// realFiles are the only parts that look at the running system.

#include "core/MaterialLibrary.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>
#include <utility>
#include <vector>

namespace gf::core {

enum class Platform { Linux, Windows, MacOS };

struct FreeCadPlaces {
    Platform platform = Platform::Linux;
    QString home;
    // Where FreeCAD keeps user data and user.cfg (Qt's GenericDataLocation
    // and GenericConfigLocation, as FreeCAD takes them; on Windows both
    // are the roaming %APPDATA%, as FreeCAD keeps them there).
    QString dataHome, configHome;
    QStringList installs;        // FreeCAD install folders the system names (Windows: the registry)
    QStringList programFolders;  // looked through for FreeCAD* (Windows: Program Files; macOS: Applications)
};

struct FileView {
    std::function<bool(const QString &)> isDir;
    std::function<QStringList(const QString &)> folders;  // the folders directly inside
    std::function<QByteArray(const QString &)> read;      // a file's bytes; empty if none
};

// The Material part of a FreeCAD user.cfg (BaseApp/Preferences/Mod/
// Material/Resources). What is not written is FreeCAD's default: on.
struct FreeCadMaterialSettings {
    bool useConfigDir = true, useCustomDir = true, useModules = true;
    QString customDir;
    std::vector<std::pair<QString, QString>> modules;  // name, ModuleDir
};
FreeCadMaterialSettings readFreeCadMaterialSettings(const QByteArray &userCfg);

// Every FreeCAD material folder that exists: System ones first, then for
// each kind of install (a package, the Flatpak, the Snap) its User,
// Custom and module folders. Each folder once. Named as FreeCAD names its
// libraries, with the install in brackets: "FreeCAD System (Flatpak)".
std::vector<LibraryFolder> freecadMaterialFolders(const FreeCadPlaces &places, const FileView &files);

FreeCadPlaces thisSystemsFreeCadPlaces();
FileView realFiles();

} // namespace gf::core
