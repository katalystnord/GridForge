#pragma once

// Toolkits (docs/specs/toolkits-v1.md): what does a stage of a study
// (mesh, solve, derive). Each is a folder with a toolkit.json and a command;
// the application talks to it through a job folder only, whatever its
// language or licence. The shipped CalculiX and OpenFOAM toolkits use the
// same door as anyone else's.

#include <QProcessEnvironment>
#include <QString>

#include <optional>
#include <QStringList>

#include <map>
#include <vector>

namespace gf::core {

struct ToolkitStage {
    QString stage;        // "mesh", "solve", "derive"
    QStringList kinds;    // e.g. "structural.static", "fluid.incompressible.steady"
    QStringList features; // e.g. "plasticity", "contact"
    QString trust;        // "solved", "surrogate", "derived"
    // The same job gives the same outputs, byte for byte (study spec 2.3);
    // a stage that does not say so is not taken to.
    bool repeatable = false;
};

// A program the toolkit needs: one name, or any one of several.
struct ToolkitRequirement {
    QStringList oneOf;
    // Where its installers put it: whole paths, "~" the home folder, "*" in
    // a folder's name any. Looked in when none is named or on PATH.
    QStringList places;
    // How to ask the program its version, if the manifest says: run with
    // these arguments, the first group of the pattern in what it says.
    QStringList versionArguments;
    QString versionPattern;
};

// Where the maker's own installer of what the toolkit needs is, for one
// platform ("windows", "macos", "linux"); core/ToolkitInstall fetches it.
struct ToolkitInstall {
    QString platform;
    QString name;    // "OpenFOAM v2512 for Windows, by OpenCFD"
    QString url;     // https only
    QString sha256;  // of the file checked with GridForge: any other is not opened
    qint64 bytes = 0;
    QString note;    // what to do in it, and after
};

struct Toolkit {
    QString folder;  // absolute
    QString id, name, toolkitVersion, licence, homepage;
    std::vector<ToolkitStage> stages;
    // "{job}" stands for the job folder, "{toolkit}/..." a file in this
    // one, "{python}" the Python found here (added 2026-12-24).
    QStringList command;
    std::vector<ToolkitRequirement> requirements;  // "requires" in the manifest
    std::vector<ToolkitInstall> installs;          // "install" in the manifest
    QStringList notices;  // to be shown wherever the toolkit is described
    QString contents;     // a study's own: what it holds (core/ToolkitTrust), so its steps are made again when that changes
    bool held = false;    // a study's own, not allowed yet: none of its programs started (core/ToolkitTrust)
};

// Whether a toolkit can do a stage of a kind with the features a study
// needs, and if not, why, in words.
struct Offer {
    const Toolkit *toolkit = nullptr;
    bool can = false;
    QString why;    // empty when it can
    QString trust;  // of the stage that can
};

struct ToolkitSet {
    std::vector<Toolkit> toolkits;
    QStringList problems;  // manifests refused, each with its reason
    QStringList notes;     // e.g. one toolkit overriding another of the same id

    const Toolkit *find(const QString &id) const;
    // Every toolkit with that stage at all, each saying whether it can.
    std::vector<Offer> offers(const QString &stage, const QString &kind,
                              const QStringList &features) const;
};

// The toolkits in each folder's subfolders, in order: a later folder's
// toolkit replaces an earlier one with the same id (shipped, then the
// user's, then a study's own).
ToolkitSet findToolkits(const QStringList &folders);

// Where the toolkits shipped with GridForge are: installed beside the
// program (<programDir>/../lib/gridforge/toolkits, as the packages have it),
// or else `compiled`, the source tree's toolkits/ a build was made from;
// never both (a toolkit in the second would replace the first's).
QStringList shippedToolkitFolders(const QString &programDir, const QString &compiled);

// Where a study's toolkits are found, in order (spec section 3): shipped
// (shippedToolkitFolders), the user's (<data>/GridForge/toolkits, as
// ~/.local/share/GridForge/toolkits), and the study's own toolkits/.
QStringList studyToolkitFolders(const QString &programDir, const QString &compiled, const QString &studyFolder);

// One toolkit's manifest, or an empty id and the reason in *error.
Toolkit readToolkit(const QString &folder, QString *error);

struct Availability {
    bool ready = false;
    QStringList missing;  // programs not found: the command's, or a requirement
};
// Whether the toolkit's programs are there: its command's program (in its
// folder or on PATH) and each requirement (where GF_<PROGRAM> names it,
// e.g. GF_CCX, else on PATH, else in its places).
Availability availability(const Toolkit &t);

// The program the first of `places` that has one names; of several matches,
// the latest version (openfoam14 after openfoam9). Empty if there is none.
QString programInPlaces(const QStringList &places);

// The programs `t` requires that only its places found: GF_<PROGRAM> -> its
// path, which JobRunner gives the adapter, so it runs the one found here.
std::map<QString, QString> namedByPlaces(const Toolkit &t);

// The program GF_<PROGRAM> names (the name upper-cased, other than letters
// and digits as "_": GF_CCX), read the same by the window and every
// adapter (toolkits spec, section 3): a value with a "/" is a path, a bare
// name is looked up on PATH. Not set: no value, each finds the program its
// own way. Set, but naming nothing that runs: empty.
std::optional<QString> namedProgram(const QString &program);

// PATH with `folder` first, in the platform's separator (";" on Windows,
// ":" elsewhere); `path` as it is when it starts with `folder` already.
QString pathWith(const QString &folder, const QString &path);

// The program `name` in `folder` (name.exe on Windows), or empty when
// there is none that runs.
QString programIn(const QString &folder, const QString &name);

// The first toolkit that can do a stage of a kind and whose programs are
// there; null, and *why naming each candidate's reason, if none.
const Toolkit *readyToolkit(const ToolkitSet &set, const QString &stage, const QString &kind, QString *why);

// The toolkit `id` a study's step names, if it can do the stage of that
// kind and its programs are there; null, and *why, if not: never another in
// its place. No id: readyToolkit.
const Toolkit *namedToolkit(const ToolkitSet &set, const QString &id, const QString &stage, const QString &kind, QString *why);

// The versions of the programs a toolkit requires and says how to ask
// (each requirement's "version"): program -> version; a null version for
// one not found here, "unknown" for one that would not say. Asked once
// per program and process.
std::map<QString, QString> programVersions(const Toolkit &t);

// The command to run for a job folder.
QStringList commandFor(const Toolkit &t, const QString &jobFolder);

// What it is started with: the programs found in their places named, and for
// one in Python GridForge's own module on its path.
QProcessEnvironment environmentFor(const Toolkit &t);
// Where that module is: beside an installed GridForge, else in the source.
QString pythonLibraryFolder();
// The Python found: the one GF_PYTHON3 or GF_PYTHON names, else on PATH;
// empty for none. Run with environmentFor a toolkit whose command it starts.
QString pythonProgram();

} // namespace gf::core
