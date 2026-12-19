// FreeCAD's material folders, found by FreeCAD's own rules (FreeCAD 26.3:
// MaterialManagerLocal::getConfiguredLibraries, ApplicationDirectories,
// its packaging) on Linux, Windows and macOS, over a pretend file system:
// every platform's rules are tested on every platform.

#include "core/FreeCadFolders.h"

#include <QFile>

#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include <vector>

using namespace gf::core;

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
#endif

namespace {

int failures = 0;
std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};
#define CASE(name)                                  \
    void name();                                    \
    static Register reg_##name(#name, name);        \
    void name()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

// A pretend file system: the folders named and every folder above them,
// and files by content.
struct Pretend {
    std::set<QString> dirs;
    std::map<QString, QByteArray> files;
    void dir(const QString &path)
    {
        QString p = path;
        while (!p.isEmpty() && p != "/" && !dirs.count(p)) {
            dirs.insert(p);
            const int slash = p.lastIndexOf('/');
            p = slash <= 0 ? QString() : p.left(slash);
            if (p.endsWith(':'))  // "C:"
                break;
        }
    }
    FileView view() const
    {
        FileView v;
        v.isDir = [this](const QString &p) { return dirs.count(p) > 0; };
        v.folders = [this](const QString &p) {
            QStringList out;
            for (const QString &d : dirs)
                if (d.startsWith(p + "/") && !d.mid(p.size() + 1).contains('/'))
                    out << d.mid(p.size() + 1);
            return out;
        };
        v.read = [this](const QString &p) {
            const auto it = files.find(p);
            return it == files.end() ? QByteArray() : it->second;
        };
        return v;
    }
};

const QString cards = "/Mod/Material/Resources/Materials";

QStringList listed(const std::vector<LibraryFolder> &folders)
{
    QStringList out;
    for (const LibraryFolder &f : folders)
        out << f.name + " = " + f.path;
    return out;
}

QByteArray fixtureCfg()
{
    QFile f(QString(GF_FIXTURES) + "/freecad/user-material.cfg");
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

FreeCadPlaces linux()
{
    FreeCadPlaces p;
    p.platform = Platform::Linux;
    p.home = "/home/ada";
    p.dataHome = "/home/ada/.local/share";
    p.configHome = "/home/ada/.config";
    return p;
}

} // namespace

CASE(the_material_part_of_a_user_cfg_is_read)
{
    const FreeCadMaterialSettings s = readFreeCadMaterialSettings(fixtureCfg());
    CHECK(!s.useConfigDir);
    CHECK(s.useCustomDir && s.useModules);  // not written: FreeCAD's default, on
    CHECK(s.customDir == "/work/cards");    // not the Fem group's
    CHECK(s.modules.size() == 1 && s.modules[0].first == "Woods"
          && s.modules[0].second == "/addons/Woods/Resources/Materials");
}

CASE(a_missing_or_broken_user_cfg_means_freecads_defaults)
{
    const FreeCadMaterialSettings s = readFreeCadMaterialSettings("<FCParameters><FCParam");
    CHECK(s.useConfigDir && s.useCustomDir && s.useModules);
    CHECK(s.customDir.isEmpty() && s.modules.empty());
}

CASE(nothing_installed_gives_no_folders)
{
    Pretend fs;
    fs.dir("/home/ada");
    CHECK(freecadMaterialFolders(linux(), fs.view()).empty());
}

CASE(linux_packages_flatpaks_and_the_snap_are_found_where_present)
{
    Pretend fs;
    fs.dir("/usr/share/freecad" + cards);  // Debian, Ubuntu, Fedora
    fs.dir("/var/lib/flatpak/app/org.freecad.FreeCAD/current/active/files/share" + cards);
    fs.dir("/home/ada/.local/share/flatpak/app/org.freecad.FreeCAD/current/active/files/share" + cards);
    fs.dir("/snap/freecad/current/usr/share/freecad" + cards);
    fs.dir("/usr/local/share/freecad");  // a FreeCAD, but no cards: not listed
    CHECK(listed(freecadMaterialFolders(linux(), fs.view()))
          == QStringList({"FreeCAD System (/usr/share/freecad) = /usr/share/freecad" + cards,
                          "FreeCAD System (Flatpak) = /var/lib/flatpak/app/org.freecad.FreeCAD/current/active/files/share" + cards,
                          "FreeCAD System (Flatpak, this user) = /home/ada/.local/share/flatpak/app/org.freecad.FreeCAD/current/active/files/share" + cards,
                          "FreeCAD System (Snap) = /snap/freecad/current/usr/share/freecad" + cards}));
}

CASE(the_newest_version_folder_is_the_users_as_freecad_chooses_it)
{
    Pretend fs;
    fs.dir("/home/ada/.local/share/FreeCAD/v1-0/Material");
    fs.dir("/home/ada/.local/share/FreeCAD/v9-2/Material");
    fs.dir("/home/ada/.local/share/FreeCAD/v26-3/Material");  // 26 > 9, by number
    fs.dir("/home/ada/.local/share/FreeCAD/backup/Material");
    CHECK(listed(freecadMaterialFolders(linux(), fs.view()))
          == QStringList({"FreeCAD User = /home/ada/.local/share/FreeCAD/v26-3/Material"}));
}

CASE(before_freecad_1_1_the_user_folder_had_no_version)
{
    Pretend fs;
    fs.dir("/home/ada/.local/share/FreeCAD/Material");
    CHECK(listed(freecadMaterialFolders(linux(), fs.view()))
          == QStringList({"FreeCAD User = /home/ada/.local/share/FreeCAD/Material"}));
}

CASE(the_user_cfg_adds_custom_and_module_folders_and_can_turn_the_user_folder_off)
{
    Pretend fs;
    fs.dir("/home/ada/.var/app/org.freecad.FreeCAD/data/FreeCAD/v26-3/Material");
    fs.dir("/home/ada/.var/app/org.freecad.FreeCAD/config/FreeCAD/v26-3");
    fs.files["/home/ada/.var/app/org.freecad.FreeCAD/config/FreeCAD/v26-3/user.cfg"] = fixtureCfg();
    fs.dir("/work/cards");
    fs.dir("/addons/Woods/Resources/Materials");
    CHECK(listed(freecadMaterialFolders(linux(), fs.view()))
          == QStringList({"FreeCAD Woods (Flatpak) = /addons/Woods/Resources/Materials",
                          "FreeCAD Custom (Flatpak) = /work/cards"}));  // FreeCAD's order
}

CASE(a_folder_the_user_cfg_names_but_that_is_gone_is_not_listed)
{
    Pretend fs;
    fs.dir("/home/ada/.config/FreeCAD/v26-3");
    fs.files["/home/ada/.config/FreeCAD/v26-3/user.cfg"] = fixtureCfg();
    CHECK(freecadMaterialFolders(linux(), fs.view()).empty());
}

CASE(windows_installs_from_the_registry_and_program_files_and_the_roaming_user_folder)
{
    FreeCadPlaces p;
    p.platform = Platform::Windows;
    p.home = "C:/Users/ada";
    p.dataHome = p.configHome = "C:/Users/ada/AppData/Roaming";
    p.installs = {"D:/Tools/FreeCAD"};          // the registry's App Paths, bin's parent
    p.programFolders = {"C:/Program Files"};
    Pretend fs;
    fs.dir("D:/Tools/FreeCAD/data" + cards);
    fs.dir("C:/Program Files/FreeCAD 26.3/data" + cards);
    fs.dir("C:/Program Files/FreeCAD 1.0/data" + cards);
    fs.dir("C:/Program Files/Other/data" + cards);
    fs.dir("C:/Users/ada/AppData/Roaming/FreeCAD/v26-3/Material");
    CHECK(listed(freecadMaterialFolders(p, fs.view()))
          == QStringList({"FreeCAD System (D:/Tools/FreeCAD) = D:/Tools/FreeCAD/data" + cards,
                          "FreeCAD System (C:/Program Files/FreeCAD 1.0) = C:/Program Files/FreeCAD 1.0/data" + cards,
                          "FreeCAD System (C:/Program Files/FreeCAD 26.3) = C:/Program Files/FreeCAD 26.3/data" + cards,
                          "FreeCAD User = C:/Users/ada/AppData/Roaming/FreeCAD/v26-3/Material"}));
}

CASE(macos_app_bundles_and_the_library_folder)
{
    FreeCadPlaces p;
    p.platform = Platform::MacOS;
    p.home = "/Users/ada";
    p.dataHome = "/Users/ada/Library/Application Support";
    p.configHome = "/Users/ada/Library/Preferences";
    p.programFolders = {"/Applications", "/Users/ada/Applications"};
    Pretend fs;
    fs.dir("/Applications/FreeCAD.app/Contents/Resources/share" + cards);
    fs.dir("/Users/ada/Applications/FreeCAD 26.3.app/Contents/Resources/share" + cards);
    fs.dir("/Applications/Other.app/Contents/Resources/share" + cards);
    fs.dir("/Users/ada/Library/Application Support/FreeCAD/v26-3/Material");
    CHECK(listed(freecadMaterialFolders(p, fs.view()))
          == QStringList({"FreeCAD System (/Applications/FreeCAD.app) = /Applications/FreeCAD.app/Contents/Resources/share" + cards,
                          "FreeCAD System (/Users/ada/Applications/FreeCAD 26.3.app) = /Users/ada/Applications/FreeCAD 26.3.app/Contents/Resources/share" + cards,
                          "FreeCAD User = /Users/ada/Library/Application Support/FreeCAD/v26-3/Material"}));
}

CASE(a_folder_reached_twice_is_listed_once)
{
    FreeCadPlaces p;
    p.platform = Platform::Windows;
    p.home = "C:/Users/ada";
    p.dataHome = p.configHome = "C:/Users/ada/AppData/Roaming";
    p.installs = {"C:/Program Files/FreeCAD 26.3"};
    p.programFolders = {"C:/Program Files"};
    Pretend fs;
    fs.dir("C:/Program Files/FreeCAD 26.3/data" + cards);
    CHECK(freecadMaterialFolders(p, fs.view()).size() == 1);
}

int main()
{
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
