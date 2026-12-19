#include "core/FreeCadFolders.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QXmlStreamReader>

#include <set>

namespace gf::core {

namespace {

const QString materials = "Mod/Material/Resources/Materials";

// The newest "v<major>-<minor>" folder in `base`, by number (FreeCAD's
// mostRecentAvailableConfigVersion); `base` itself when there is none, as
// before FreeCAD 1.1; empty when `base` does not exist.
QString versioned(const QString &base, const FileView &files)
{
    if (!files.isDir(base))
        return {};
    static const QRegularExpression version("^v(\\d+)-(\\d+)$");
    int bestMajor = -1, bestMinor = -1;
    QString best;
    for (const QString &name : files.folders(base)) {
        const auto m = version.match(name);
        if (!m.hasMatch())
            continue;
        const int major = m.captured(1).toInt(), minor = m.captured(2).toInt();
        if (major > bestMajor || (major == bestMajor && minor > bestMinor)) {
            bestMajor = major;
            bestMinor = minor;
            best = name;
        }
    }
    return best.isEmpty() ? base : base + "/" + best;
}

// One kind of install's user side: where its data and its user.cfg are.
struct UserSide {
    QString label;  // "" for a package, "Flatpak", "Snap"
    QString data, config;  // the "FreeCAD" folders, before the version
};

QString named(const QString &kind, const QString &label)
{
    return label.isEmpty() ? "FreeCAD " + kind : QString("FreeCAD %1 (%2)").arg(kind, label);
}

} // namespace

FreeCadMaterialSettings readFreeCadMaterialSettings(const QByteArray &userCfg)
{
    FreeCadMaterialSettings s;
    const QStringList resources = {"Root", "BaseApp", "Preferences", "Mod", "Material", "Resources"};
    QXmlStreamReader xml(userCfg);
    QStringList path;
    FreeCadMaterialSettings read;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const QString element = xml.name().toString();
            const QString name = xml.attributes().value("Name").toString();
            if (element == "FCParamGroup") {
                path << name;
                continue;
            }
            if (path == resources && element == "FCBool") {
                const bool on = xml.attributes().value("Value") != QLatin1String("0");
                if (name == "UseMaterialsFromConfigDir")
                    read.useConfigDir = on;
                else if (name == "UseMaterialsFromCustomDir")
                    read.useCustomDir = on;
                else if (name == "UseMaterialsFromWorkbenches")
                    read.useModules = on;
            } else if (path == resources && element == "FCText" && name == "CustomMaterialsDir") {
                read.customDir = xml.readElementText();
            } else if (path.size() == resources.size() + 2 && path.mid(0, resources.size()) == resources
                       && path[resources.size()] == "Modules" && element == "FCText" && name == "ModuleDir") {
                read.modules.push_back({path.last(), xml.readElementText()});
            }
        } else if (xml.isEndElement() && xml.name() == QLatin1String("FCParamGroup") && !path.isEmpty()) {
            path.removeLast();
        }
    }
    // A file that is not whole is not half believed: FreeCAD's defaults.
    return xml.hasError() ? s : read;
}

std::vector<LibraryFolder> freecadMaterialFolders(const FreeCadPlaces &places, const FileView &files)
{
    std::vector<LibraryFolder> out;
    std::set<QString> seen;
    auto add = [&](const QString &name, const QString &path) {
        const QString clean = QDir::cleanPath(path);
        if (!clean.isEmpty() && files.isDir(clean) && seen.insert(clean).second)
            out.push_back({name, clean});
    };
    // Every FreeCAD* folder in each program folder, in name order.
    auto programs = [&](const QString &suffix) {
        QStringList found;
        for (const QString &folder : places.programFolders) {
            QStringList names = files.folders(folder);
            names.sort();
            for (const QString &name : names)
                if (name.startsWith("FreeCAD") && name.endsWith(suffix))
                    found << folder + "/" + name;
        }
        return found;
    };

    std::vector<UserSide> users;
    switch (places.platform) {
    case Platform::Linux: {
        // Packages: Debian's freecad-common and Fedora's (RESOURCEDIR
        // /usr/share/freecad), and one built from source to /usr/local.
        for (const QString &root : {QString("/usr/share/freecad"), QString("/usr/local/share/freecad")})
            add(named("System", root), root + "/" + materials);
        // Flathub's org.freecad.FreeCAD, system-wide and per user: its
        // files/share holds Mod (seen in the 26.3 Flatpak, 2026-12-19).
        const QString flatpak = "app/org.freecad.FreeCAD/current/active/files/share/" + materials;
        add(named("System", "Flatpak"), "/var/lib/flatpak/" + flatpak);
        add(named("System", "Flatpak, this user"), places.home + "/.local/share/flatpak/" + flatpak);
        // The Snap installs with prefix /usr (FreeCAD-snap's snapcraft.yaml);
        // its /usr/share/freecad inferred from that, not seen.
        add(named("System", "Snap"), "/snap/freecad/current/usr/share/freecad/" + materials);
        users = {{"", places.dataHome + "/FreeCAD", places.configHome + "/FreeCAD"},
                 {"Flatpak", places.home + "/.var/app/org.freecad.FreeCAD/data/FreeCAD",
                  places.home + "/.var/app/org.freecad.FreeCAD/config/FreeCAD"},
                 // The Snap's home is ~/snap/freecad/current (snapd's
                 // rule for strict snaps; not seen).
                 {"Snap", places.home + "/snap/freecad/current/.local/share/FreeCAD",
                  places.home + "/snap/freecad/current/.config/FreeCAD"}};
        break;
    }
    case Platform::Windows:
        // MSVC builds keep resources in <install>/data (FreeCAD's
        // ConfigureCMakeVariables); the installer puts it in
        // Program Files/FreeCAD <major>.<minor> and names it in the registry.
        for (const QString &root : places.installs + programs(""))
            add(named("System", QDir::cleanPath(root)), root + "/data/" + materials);
        users = {{"", places.dataHome + "/FreeCAD", places.configHome + "/FreeCAD"}};
        break;
    case Platform::MacOS:
        // The app bundle's prefix is Contents/Resources (FreeCAD's
        // package/bundle/osx), its data in share.
        for (const QString &app : programs(".app"))
            add(named("System", app), app + "/Contents/Resources/share/" + materials);
        users = {{"", places.dataHome + "/FreeCAD", places.configHome + "/FreeCAD"}};
        break;
    }

    for (const UserSide &user : users) {
        const QString config = versioned(user.config, files);
        const FreeCadMaterialSettings settings =
            readFreeCadMaterialSettings(config.isEmpty() ? QByteArray() : files.read(config + "/user.cfg"));
        // Modules before User, as FreeCAD lists them; then Custom.
        if (settings.useModules)
            for (const auto &[name, dir] : settings.modules)
                add(named(name, user.label), dir);
        const QString data = versioned(user.data, files);
        if (settings.useConfigDir && !data.isEmpty())
            add(named("User", user.label), data + "/Material");
        if (settings.useCustomDir && !settings.customDir.isEmpty())
            add(named("Custom", user.label), settings.customDir);
    }
    return out;
}

FreeCadPlaces thisSystemsFreeCadPlaces()
{
    FreeCadPlaces p;
    p.home = QDir::homePath();
    p.dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    p.configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
#if defined(Q_OS_WIN)
    p.platform = Platform::Windows;
    // FreeCAD keeps both in the roaming application data (CSIDL_APPDATA).
    p.dataHome = p.configHome = QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA"));
    // The installer's App Paths entry, for all users or this one:
    // <install>\bin\FreeCAD.exe.
    for (const char *hive : {"HKEY_LOCAL_MACHINE", "HKEY_CURRENT_USER"}) {
        const QSettings key(QString("%1\\Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\FreeCAD.exe").arg(hive),
                            QSettings::NativeFormat);
        const QString exe = QDir::fromNativeSeparators(key.value(".").toString());
        if (!exe.isEmpty())
            p.installs << QFileInfo(QFileInfo(exe).path()).path();
    }
    for (const char *var : {"ProgramFiles", "ProgramW6432"})
        if (!qEnvironmentVariable(var).isEmpty())
            p.programFolders << QDir::fromNativeSeparators(qEnvironmentVariable(var));
    p.programFolders.removeDuplicates();
#elif defined(Q_OS_MACOS)
    p.platform = Platform::MacOS;
    p.programFolders = {"/Applications", p.home + "/Applications"};
#else
    p.platform = Platform::Linux;
#endif
    return p;
}

FileView realFiles()
{
    FileView v;
    v.isDir = [](const QString &p) { return QFileInfo(p).isDir(); };
    v.folders = [](const QString &p) { return QDir(p).entryList(QDir::Dirs | QDir::NoDotAndDotDot); };
    v.read = [](const QString &p) {
        QFile f(p);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    return v;
}

} // namespace gf::core
