#pragma once

// Running a study's steps (study spec, 2.2): each run in its own folder,
// steps/<id>/runs/<n>/, with a run record (run.json) keeping the
// fingerprint of what it was made from and the hash of what it made. A
// step is out of date when its fingerprint now differs from its latest
// record's, or it has none; running a study runs only those, in the
// file's order (every link names a step before it, Study.h).
//
// The record, as written:
//
//   {"format": "gridforge-run", "version": "1.0", "step": "mesh", "run": 2,
//    "fingerprint": {"inputs": {"geometry": [{"link": "part.file", "sha256": "..."}]},
//                    "parameters": {...}, "by": "gridforge",
//                    "who": {"program": "GridForge", "version": "...", "build": "..."}},
//    "outputs": {"mesh": {"file": "mesh.vtu", "sha256": "..."}},
//    "seconds": 1.2, "finished": "2026-12-10T12:00:00Z"}
//
// A run folder without a record is a run that did not finish: kept, and
// passed over.

#include "core/Study.h"
#include "core/Toolkit.h"

#include <QJsonObject>
#include <QSet>
#include <QString>

#include <functional>
#include <map>
#include <vector>

namespace gf::core {

// The file a step's output is, in its run folder: a mesh's "mesh",
// mesh.vtu; a solve's "results", results/results.vtkhdf (the toolkit's
// hand-off, toolkits spec 4). Empty for an output kept elsewhere.
QString outputFile(const QString &kind, const QString &output);

// A file's SHA-256, in hex; empty when it cannot be read.
QString sha256Of(const QString &path);

// Who does a step, as its fingerprint keeps it: this program, by its
// name, version and build; or a toolkit, by its id and its manifest's
// version. The window and gf-study say the same, so a step one ran is up
// to date for the other.
QJsonObject gridforgeWho();
QJsonObject toolkitWho(const Toolkit &toolkit);

// Files known by their size and time (study spec 5.4): a file is hashed
// when written or first seen, and after that one whose size and time are
// unchanged is taken as unchanged. Kept in <study>/steps/hashes.json.
class HashCache
{
public:
    explicit HashCache(const QString &studyFolder);
    // The file's SHA-256: the one kept, when its size and time are those
    // kept with it; else hashed now, and kept. Empty if it cannot be read.
    QString of(const QString &path);
    // Kept as hashed now, whatever was kept before (a full check).
    QString again(const QString &path);
    bool save(QString *error);
    QStringList files() const;  // absolute, every file kept

private:
    QString m_folder;
    QJsonObject m_files;  // path relative to the study -> {size, modified, sha256}
    bool m_changed = false;
};

// The full check (5.4): every file the hashes keep hashed again, and every
// run's outputs against its record. `changed`: files whose bytes changed
// under the same size and time (relative to the study); `outputs`: run
// outputs that are no longer what their run made (relative to the study).
struct StudyCheck {
    int files = 0;
    QStringList changed, outputs;
};
StudyCheck checkStudy(const Study &study, QString *error);

// A step's latest finished run: the highest-numbered run folder with a
// record. run 0 when it has none.
struct RunRecord {
    int run = 0;
    QString folder;  // absolute
    QJsonObject json;
    // An output's file, absolute; empty when the record has none so named.
    QString output(const QString &name) const;
};
// The latest run with a record, passing over a run that did not repeat
// (its record's "repeated": {"same": false}, study spec 2.3).
RunRecord latestRun(const Study &study, const QString &stepId);

// The results derived last from a solve's, given by their file (steps/
// <solve>/runs/<n>/results/results.vtkhdf): of the study's derive steps,
// the last whose latest run took that very file, by its hash in the runs'
// records, or one derived from it, and gave results the window can show.
// Empty when none did.
QString derivedResults(const Study &study, const QString &solveResults);

// The file a link ("step.output") names as it stands: an input step's
// file, or that output of the linked step's latest run. Empty, and *why,
// when the step has not run.
QString linkedFile(const Study &study, const QString &link, QString *why);

// What a step is made from now, as its record keeps it: each input's
// link and the hash of its file; its parameters (a mesh step's as the
// mesher takes them, core::meshParameters, so a refined group's faces and
// the study's lengths are in them; a solve's with the set-up and the hash
// of every material card and plastic table it reads); who does it. Empty,
// and *why, when an input is not made yet or the parameters are refused.
QJsonObject fingerprint(const Study &study, const StudyStep &step, const QJsonObject &who, QString *why,
                        HashCache *hashes = nullptr);

// The steps a step takes from: the steps its links name, each once, in
// the order its inputs name them.
QStringList stepsTaken(const StudyStep &step);

// The steps that may start now, in the file's order: not started, and
// every step they take from done (study spec 2.2: steps on separate
// branches may run at the same time).
std::vector<const StudyStep *> readySteps(const Study &study, const QSet<QString> &done,
                                          const QSet<QString> &started);

// Every step that takes from `failed`, at one remove or more, in the
// file's order: what cannot run when it fails.
QStringList stepsAfter(const Study &study, const QString &failed);

// Whether a step must run: no record, or a record made from anything
// else. A program the record names (who.programs) that is not found here
// now (null) is taken as it was, and *note says so.
bool outOfDate(const Study &study, const StudyStep &step, const QJsonObject &fingerprintNow,
               QString *note = nullptr);

// What changed between a run's fingerprint and the fingerprint now, in
// words, one difference each: an input that is other bytes, a parameter
// changed, given or taken away, the set-up, a file read, who makes it.
// Empty when nothing did.
QStringList whatChanged(const QJsonObject &then, const QJsonObject &now);

// A step's state now (study spec 2.2).
struct StepState {
    QString id;
    int run = 0;              // its latest run with a record; 0: none
    bool upToDate = false;
    QStringList changed;      // what changed since that run (whatChanged)
    QStringList waitsOn;      // steps before it, out of date or not run, that run first
    QString note;             // outOfDate's note (a program not found here)
    QString problem;          // why its fingerprint could not be taken, other than waiting
    // "up to date (run 2)", "out of date since run 1: maxSize 3, now 2.5",
    // "not run yet", "runs after mesh", "run 1; runs after mesh".
    QString words() const;
};

// Every step that runs (not the inputs), in the file's order. `who`
// names who would make a step now (as gf-study run names it), or gives
// an empty object and the reason.
std::vector<StepState> studyState(const Study &study,
                                  const std::function<QJsonObject(const StudyStep &, QString *)> &who,
                                  HashCache *hashes = nullptr);

// A mesh run's outputs, name -> file relative to its folder: "mesh",
// mesh.vtu, and every file under case/ (its finite-volume case, when the
// step asks one) by its own path.
std::map<QString, QString> meshRunOutputs(const QString &folder);

// The record of a run that finished, written to <folder>/run.json: its
// outputs (name -> file, relative to the folder) hashed now, and `extra`'s
// keys beside the rest ("log": the log's file in the folder; "repeatable";
// "repeated": the check of 2.3).
bool writeRunRecord(const QString &folder, const StudyStep &step, const QJsonObject &fingerprint,
                    const std::map<QString, QString> &outputs, double seconds, QString *error,
                    HashCache *hashes = nullptr, const QJsonObject &extra = {});

} // namespace gf::core
