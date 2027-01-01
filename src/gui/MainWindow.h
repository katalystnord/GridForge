#pragma once

#include "core/FoamFit.h"
#include "core/LoadChoice.h"
#include "core/ToolkitInstall.h"
#include "core/Examples.h"
#include "core/MaterialLibrary.h"

// The application window: layout A of docs/survey/gui-layouts.md (David,
// 2026-11-17), ParaView's layout with one study tree. It binds widgets to
// gf_core and gf_mesh and holds no logic of its own (headless core, thin
// GUI): what the tree shows is core::studyOutline, what a mesh is comes
// from gf_mesh.
//
//   Study dock (top left)        the study's outline
//   Properties | Information     the selected item (below it, tabbed)
//   the view (centre)            Model and Results tabs; the mesh
//   Messages | Job | Steps | Deck  docks along the bottom
//   status bar                   what is happening, and the study's units
//
// The window never waits (tenet 7): meshing runs on another thread.

#include "core/JobRunner.h"
#include "core/MeshRun.h"
#include "core/Refine.h"
#include "gui/NextStep.h"
#include "gui/ResultsFile.h"
#include "gui/MappedLook.h"
#include "gui/ResultsView.h"
#include "gui/Film.h"
#include "gui/StudyProcess.h"
#include "gui/Tone.h"
#include "core/ResultsSeries.h"
#include "core/Convergence.h"
#include "core/Study.h"
#include "core/StudyHistory.h"
#include "core/TestCurve.h"

#include <QFutureWatcher>
#include <QJsonObject>
#include <QMainWindow>
#include <QPoint>
#include <QPointer>
#include <QElapsedTimer>
#include <QProcess>
#include <QTemporaryDir>

#include <vtkSmartPointer.h>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

class QSettings;
class QToolButton;
class QComboBox;
class QHBoxLayout;
class QToolBar;
class QDoubleSpinBox;
class QDockWidget;
class QLabel;
class QMenu;
class QPushButton;
class QSlider;
class QPlainTextEdit;
class QProgressBar;
class QAction;
class QTabBar;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QVTKOpenGLNativeWidget;
class QFormLayout;
class vtkRenderer;
class vtkActor;
class vtkPolyData;
class vtkStaticCellLocator;

namespace gf::gui {

class FlowForm;
class PotentialForm;
class CompareForm;
class LoadForm;
class MetricPlot;
class PlasticPlot;
class PlasticTable;

// What meshing on another thread hands back: the mesh, or why not, and
// which opening of a study it was for.
// A read of a run's results on the worker: a file opened and its first
// time point, or another time point of the file already open.
struct ResultsRead {
    std::shared_ptr<ResultsFile> file;
    bool opened = false;  // a file opened, not a time point of the one shown
    QString path, error;
    int opening = 0;
    ResultsFrame frame;
};

// The study's comparisons with a run, made on a worker: what to say, and
// the curves to plot.
struct ComparisonsDone {
    int opening = 0;
    std::vector<std::pair<QString, Tone>> said;
    std::optional<std::pair<gf::core::TestCurve, gf::core::TestCurve>> plot;  // measured, predicted
};

struct MeshDone {
    gf::core::ResultsSeries mesh;
    QString error;
    QString groupProblem;  // the groups do not fit the mesh (the mesh is fine)
    int opening = 0;
    size_t ownSets = 0;  // the mesh's own sets (Face<n>, Solid<n>) come first; the groups' after
    // Worked out with the mesh, off the window's thread (tenet 7): its
    // quality in words, and the surface and element edges it is drawn with.
    QString detail;
    QStringList summary;
    bool solverReady = false;
    vtkSmartPointer<vtkPolyData> surface, edges;
    // Of a mesh of several solids: every side of each, for hiding some.
    vtkSmartPointer<vtkPolyData> solidSurfaces, solidEdges;
};

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    // Waits for a meshing still running: it must not outlive the window.
    ~MainWindow() override;

    // Opens a study folder (or its study.json): fills the tree, the step
    // chooser and the units, and starts meshing it in the background.
    // False, and said in the Messages dock, if it cannot be read.
    bool openStudy(const QString &path);

    const gf::core::Study &study() const { return m_study; }

    // The window's size and its docks, kept as the user left them and found
    // again next time. False if nothing usable is kept: the window as it
    // starts.
    void saveLayout(QSettings &settings) const;
    bool restoreLayout(const QSettings &settings);
    // True from the start of meshing until the window has taken the mesh
    // in (or said why not), not only while the meshing thread runs.
    bool meshing() const { return m_meshPending; }

    // True while a run's files are checked and written on a worker, before
    // its solver starts.
    bool preparingRun() const { return m_preparing; }

    // What the view shows as a picture at `path`, or as a film (Results, Save
    // Picture and Save Animation, once their forms are filled in).
    void savePicture(const PictureAsk &ask, const QString &path);
    void keepPicture(const PictureAsk &ask, const QString &name);  // to be drawn again (gui/KeptPicture)
    void saveFilm(FilmAsk ask);

    // Shows a run's results in the Results tab (and switches to it); they
    // are read on a worker and drawn when read. `loaded`: they are
    // m_results already, kept as shown.
    bool showResults(const QString &resultsFile, bool loaded = false);
    // True while results asked for are still being read (or wait to be).
    bool readingResults() const
    {
        return m_resultsBusy || !m_openWanted.isEmpty() || m_frameWanted || m_comparing || m_compareWanted;
    }

    // The command that opens a file in ParaView: paraview where it is on
    // PATH, else ParaView's Flatpak (sharing the file's folder), else none.
    // `paraview`: the program found, or empty.
    static QStringList paraviewCommand(const QString &file, const QString &paraview, bool flatpak);
    // ParaView's program on PATH, else in a folder its Windows installer makes
    // ("ParaView 6.0.1") in one of `installs`, the newest; empty where there is none.
    static QString paraviewProgram(const QStringList &installs);

    // Where the colour legend's box starts, as a fraction of the view's
    // width: at 0.86, or further left so its title (which VTK centres over
    // the box) ends 8 pixels inside the view.
    // The mesh as the next run gets it, with the groups' sets.
    const gf::core::ResultsSeries &mesh() const { return m_mesh; }
    bool valuesShown() const { return !m_lookView.empty(); }  // a part's, place by place, in place of the mesh

    // A factor for the deformed shape that makes the largest displacement
    // about a tenth of the model's size, rounded down to 1, 2 or 5 times a
    // power of ten; never below 1 (true scale).
    // A new study in `folder` for the geometry at `geometry` (a STEP or
    // FreeCAD's .brep, with its group file if beside it), opened; its
    // mesh size suggested from the part's size.
    bool newStudy(const QString &geometry, const QString &folder);
    // File, New Study from an Example: its copy in `into`, opened.
    bool newStudyFromExample(const core::Example &example, const QString &into);
    // Study, Replace Geometry: the new file in the study's place (the old
    // kept), meshed, and each group's faces checked on it.
    bool replaceGeometry(const QString &geometry);
    // Properties of a material, "Read from file...": its plastic curve's
    // table filled from a *PLASTIC block (TenSense's) or rows of stress and
    // plastic strain, in the study's units, the file named in its notes;
    // applied with Apply. False, and said, if the file cannot be read or no
    // material's plastic curve is shown.
    bool readPlasticCurveFile(const QString &path);
    // A file of values place by place looked at beside the window, then offered in the part's Properties.
    void readMapped(const QString &group, const QString &path);
    // The Add Material form's foam terms filled in from a compression test
    // (core/FoamFit). False, and said, for a file that is none, or no such form.
    bool fitFoamTo(const QString &path);

    // A view (the direction looked in, and up) turned to show a movement
    // along `moved`: tipped in the plane of the view and the movement until
    // it is at least 70 degrees from it, so the movement is seen at 94 % of
    // its length and the view keeps some depth; up kept as near as it was.
    // A view already that far across, or nothing moved, is left as given.
    static std::pair<std::array<double, 3>, std::array<double, 3>>
    viewAcross(const std::array<double, 3> &view, const std::array<double, 3> &up, const std::array<double, 3> &moved);


signals:
    void meshReady();

protected:
    // A click in the view (pressed and let go without moving) picks a face.
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    // A study, or a part's geometry, dropped on the window: opened, or a new study's.
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    static void describeMesh(MeshDone &done);
    void buildActions();
    void buildDocks();
    void say(const QString &message, Tone tone = Tone::Normal);
    void showProperties(QTreeWidgetItem *item);
    void startMeshing();
    // The tree's row for the mesh the window makes or reads; none if absent.
    QTreeWidgetItem *meshItem() const;
    void onMeshed();
    void onMeshRunEnded(const gf::core::MeshEnd &end);
    void meshArrived(const MeshDone &done);
    void setCamera(double dx, double dy, double dz, double ux, double uy, double uz);
    void run();
    void onJobLine(const gf::core::ProtocolLine &line);
    void onJobFinished(int exitCode, const QString &results, bool stopped);
    void setJobState(const QString &state);
    void updateActions();
    void showLayer(int layout);
    void placeLegend();
    void showIncrement(int k);
    void readNextResults();
    void onResultsRead();
    void drawFrame(const ResultsFrame &frame);
    void exaggerate();
    QString latestResults() const;  // of a solve
    QString shownResults() const;   // the same, or what was derived from them
    void updateNextStep();
    void applyEdits();
    QString selectedKey() const;
    int faceAt(const QPoint &at, std::array<double, 3> *where = nullptr);  // the geometry face drawn there; 0 if none
    void hover(int face);
    // Solids hidden in the view, so that a face between two can be seen and
    // picked; they stay in the study. The menu for the one under a click.
    void hideSolids(const std::set<int> &hidden);
    void solidMenu(const QPoint &at);
    std::vector<int> shownSolids() const;
    void drawSurface();
    void showPick(bool keepTyped);
    void pickAt(const QPoint &at, bool add);
    void lightFaces(const std::vector<int> &faces);
    void showPicked();
    void makeGroup();
    // The fluid inside the part meshed, from the faces picked: the first
    // one it touches, the rest around its openings; none: the part again.
    void meshFluidInside(const std::vector<int> &faces);
    // The group the faces are already, or a free name for a new one ("Face 6").
    QString groupFor(const std::vector<int> &faces) const;
    // The solids the faces are of, in the mesh shown; and the group that is
    // these solids already, or a name for a new one.
    std::vector<int> solidsOf(const std::vector<int> &faces) const;
    QString groupForSolids(const std::vector<int> &solids) const;
    // The support and load form: for the picked faces (no key), or for the
    // item at `key` as study.json holds it.
    // `placed`: the step chosen by hand for a new one, with what the form had till then.
    void showLoadForm(const QString &key, const QJsonObject &entry, const QString &placed = {}, const core::LoadChoice *so = nullptr);
    void applyLoad(LoadForm *form, const QString &key);
    template<class Form> void wireBodyLoad(Form *form, const QString &key);
    void showGravityForm(const QString &key, const QJsonObject &entry);
    void removeShownItem(const QString &key);  // a load or a support, by its Delete
    // A flow's condition on faces (study spec 4.10): inlet, outlet or
    // plane of symmetry, in place of the load form.
    void showFlowForm(const QString &key, const QJsonObject &entry);
    void showPoling(const QString &key, const QJsonObject &entry);
    // How a part's material is turned, and its values place by place (study spec 4.3): by the face
    // picked, and in the part's own Properties, where it has any.
    QString groupTurned(const std::vector<int> &faces) const;
    void showAxesOfFace();
    void showPart(const QString &group);
    void orient(const QString &group, const std::optional<core::Orientation> &turned);  // none: as the model's
    void onMappedRead();
    void useMapped(const core::Mapped &chosen);
    // A part's values place by place, seen on it before a solve (gui/MappedLook), while it is the item selected.
    void lookAtValues(const QString &group);
    void onLooked();
    void drawLook();
    void onLookDrawn();
    void endLook();
    void showLookChoices();
    void pole(bool into);
    bool isCeramic(int solid) const;
    void showPotentialForm(const QString &key, const QJsonObject &entry);
    // What a form gives for the faces picked, or for the item at `key`, put in
    // the study's one step: a flow's, an electric field's.
    void applyCondition(const std::function<QJsonObject(const QString &, QString *)> &entryOn, const QString &key);
    // The study tree's own menu, and what it, F2 and Delete do to its item.
    void treeMenu(const QPoint &at);
    void renameShown();
    void renamed(const QString &key, const QString &from, const QString &to);
    void deleteShown();
    void saveGraph(class Graph *graph);  // asked where, and kept there
    void saveShownCard();  // the material chosen in the tree, into My cards
    void newStudyFrom(const QString &geometry);
    void removeCondition(const QString &key);
    bool isFlow() const;
    void showOpeningForm(const QString &key, const QJsonObject &entry);
    bool isElectric() const;
    void showGroupEditing(const QString &group);
    // The study opened again (after an edit), the tree's row with this key
    // selected; none for an empty key.
    void reopenAt(const QString &key);
    // The tree's row with this key selected; false if there is none.
    bool selectKey(const QString &key);
    // What is typed in Properties and not applied yet, by its fields' names:
    // taken before the form is built anew, and put back in the new one.
    struct Typed {
        std::map<QString, QString> lines;
        std::map<QString, int> choices;
        bool plastic = false, plasticRead = false, plasticTyped = false;
        std::vector<std::pair<QString, QString>> rows;
        QStringList notes;
    };
    Typed typed() const;
    // Whether Properties holds values Apply would write, and, if so, that
    // said: nothing runs on a study without them (Run, Refine, the checks).
    bool unapplied(const QString &what = {});
    bool meshIsLatest() const;  // the mesh shown is the mesh step's latest run's
    QString m_placeWhenMeshed;  // a first material, to go on every solid once they are known
    void typeAgain(const Typed &t);
    // A Properties form's edits said, and the study opened again at the
    // row the form names (gui/GroupForm, ContactForm, StepForms).
    template <class Form> void connectEdits(Form *form)
    {
        connect(form, &Form::problem, this, [this](const QString &m) { say(m, Tone::Problem); });
        connect(form, &Form::edited, this, [this](const QString &m, const QString &key) {
            say(m, Tone::Done);
            reopenAt(key);
        });
    }
    void showDeck(const QString &path, int run);
    void fillSteps();
    // The supports and loads that hold in the step chosen in the toolbar,
    // drawn on the model; the selected item's in ember.
    void refreshMarkers();
    // Each signed group checked against the mesh (study spec 4.2): one
    // whose faces changed is marked in the tree, said, and stops a solve.
    void checkGroups();
    // The group file FreeCAD's macro writes beside the study's geometry
    // (<name>.groups.json, docs/specs/groups-v1.md); empty if there is none.
    QString freecadGroupsFile() const;
    // Said once a mesh is ready, if that file holds groups the study lacks.
    void offerFreecadGroups();
    void addFreecadGroups();
    // How many of the FreeCAD group file's groups the study lacks.
    int freecadGroupsMissing() const;
    // "Blank material": the form for a material of typed values, no card.
    void showMaterialForm();
    // Study, Add Material: the material window, then the material placed.
    void addMaterialFromWindow();
    std::optional<core::LibraryCard> chooseMaterialCard(bool offerBlank, bool *blank);
    std::vector<core::LibraryFolder> materialLibraries() const;
    void placeNewMaterial(const QString &material);
    // A material's row in Properties: its card, the groups it is on, the
    // values typed over the card's.
    void showMaterialEditing(const QString &material);
    // Its plastic curve (docs/material-window.md): a table typed, pasted or
    // read from a file into, its plot and check, Apply and Take it off.
    void showPlasticCurve(const QString &material);
    void plasticRowsChanged();
    void showStepForm();
    void showStepEditing(int index);
    void showContactForm();
    // Measured against predicted: a test's curve (TenSense's .vtp) beside
    // the run shown, plotted in its dock, said, and kept in the run's folder.
    void showCompareForm(const QString &id = {});
    // Every comparison kept in the study whose solve made `resultsFile`,
    // run on it: said, its CSV kept, and the first (or `shown`) plotted.
    // The study's comparisons with a run, on a worker (each reads every time
    // point: crm661's 1.8 s); said and plotted when done.
    void runComparisons(const QString &resultsFile, const QString &shown = {});
    void compareNext();
    void onCompared();
    // The picked faces' signatures, as the mesh measured them.
    std::map<int, gf::core::FaceSignature> signaturesOf(const std::vector<int> &faces) const;
    // Edge picking for a load along an edge: the geometry's edges drawn,
    // the next click in the view picks the nearest for `form`.
    void startEdgePick(LoadForm *form);
    void showEdgesToPick();
    // The next click on the part is a landmark's place, for the form asking.
    void startLandmarkPick(CompareForm *form, const QString &name);
    void pickLandmarkAt(const QPoint &at);
    void pickEdgeAt(const QPoint &at);
    void endEdgePick();

    gf::core::Study m_study;
    gf::core::ResultsSeries m_mesh;
    int m_opening = 0;  // counts openStudy calls; a mesh for an older one is dropped
    bool m_meshPending = false;
    QFutureWatcher<MeshDone> m_meshWatch;  // the worker's mesh read, and the groups added to it
    // The mesher runs as a process of its own (core/MeshRun), its mesh
    // written to a folder of the window's own, then read on another thread.
    gf::core::MeshRun m_meshRun;
    QAction *m_compareTest = nullptr;
    class CurvePlot *m_curvePlot = nullptr;
    class TimePlot *m_timePlot = nullptr;
    QTemporaryDir m_meshFolder;  // a mesh's folder when the study's own cannot be written
    // The mesh step's run (study spec 2.2): its folder, and the fingerprint
    // its record is written with when the mesh is made (empty: no record).
    QString m_meshRunFolder, m_meshFile;  // m_meshFile: the file m_mesh was read from
    QJsonObject m_meshFingerprint;
    gf::core::StudyStep m_meshStepRun;
    bool m_meshRepeatable = true;  // its mesher says it repeats
    QElapsedTimer m_meshClock;
    // A run's files being made on a worker (run), then its toolkit started.
    struct RunReady {
        QString why;  // what is wrong, or empty
        QJsonObject fingerprint;
        gf::core::Toolkit toolkit;
        QString folder;
    };
    void onRunPrepared();
    // study.json changed while something new was being filled in: read again
    // when that is added or left.
    bool m_readAgain = false;
    bool jobRunning() const { return m_preparing || m_runner.running(); }
    QFutureWatcher<RunReady> m_prepareWatch;
    // A file being added: looked at, offered, then copied into the study.
    struct MappedSeen {
        QString folder, group, path, error;
        core::MappedFile file;
        bool kept = false;     // copied: `chosen` has its place in the study
        core::Mapped chosen;
    };
    QFutureWatcher<MappedSeen> m_mappedWatch;
    MappedSeen m_mappedSeen;  // offered now; no group: none is
    struct Looked {
        int opening = 0;
        std::shared_ptr<const MappedLook> look;
    };
    struct LookDrawn {
        std::shared_ptr<const MappedLook> look;
        ResultsFrame frame;
    };
    QFutureWatcher<Looked> m_lookWatch;
    QFutureWatcher<LookDrawn> m_lookDrawWatch;
    QString m_lookGroup, m_lookKey;  // no group: none is looked at
    SliceAsk m_lookCut;
    std::shared_ptr<const MappedLook> m_look;
    bool m_lookAgain = false;  // asked for otherwise while one was being drawn
    ResultsView m_lookView;
    bool m_preparing = false, m_prepareStopped = false;
    // The solve run from the window: its record's fingerprint and step.
    QJsonObject m_solveFingerprint;
    gf::core::StudyStep m_solveStepRun;
    QElapsedTimer m_solveClock;
    QStringList m_solveLog;          // the solve's lines, its run's log.txt
    bool m_solveRepeatable = false;  // its toolkit's solve stage says it repeats
    // The rest of a study after its first solve (a mesh sized by its
    // error, a solve on that mesh), run by gf-study run in a process.
    StudyRun m_studyRun;          // gf-study run or refine (gui/StudyProcess)
    StatusQuery m_statusQuery;    // gf-study status, for the Runs item
    class SweepPanel *m_sweep = nullptr;  // the Parameter Study dock
    bool m_restLook = false;    // it is gf-study look: a quick look
    bool m_restSweep = false;   // it is gf-study sweep: the dock's plan run
    void sweepStudy(const QString &plan, const QString &folder, int jobs);
    void trainModel(const QString &sweep, const QString &model);
    // What a toolkit lacks, fetched from its maker (core/ToolkitInstall):
    // asked first; `missing`: said to be, as when a run needs it.
    void offerInstall(const core::Toolkit &toolkit, bool missing);
    core::ToolkitInstaller *m_installer = nullptr;
    class PredictPanel *m_predict = nullptr;  // the Prediction dock
    QString m_training;  // the folder its model goes to
    enum class Predicting { No, Asked, Solving, Training } m_restPredict = Predicting::No;  // it is that dock's
    void runForPrediction(Predicting what, const QStringList &arguments);
    void showPrediction(const QString &resultsFile);
    // The study solved on a coarse mesh beside it, and that shown.
    void quickLook();
    void showQuickLook(const QString &resultsFile);
    // Read on the worker, drawn when read; `reading` said meanwhile.
    void readResultsFile(const QString &resultsFile, const QString &reading);
    bool m_restCheck = false;   // it is gf-study converge: a check against the mesh
    core::MeshCheck m_meshCheck;  // the study's last one, read as it opens and as one ends
    QAction *m_checkMesh = nullptr;
    QAction *m_quickLook = nullptr;
    QString m_quickLookTip;
    bool m_restRefine = false;  // it is gf-study refine: the study read again after
    QString m_refineVerdict;    // its "refine: stopped: ..." line, said when it ends
    // Whether the study has steps after its first solve that the window
    // does not run itself, and that run starting.
    QString m_meshHeld;  // the study's own mesher, not allowed yet; else empty
    void offerSolvers();
    core::ToolkitSet studyToolkits() const;
    bool hasMoreSteps() const;
    // gf-study run on the study, in a process of its own; `again`: steps
    // run again though up to date (--again).
    void runRest(const QStringList &again = {});
    // gf-study refine on the study (core/Refine): passes added to
    // study.json and run until the peak settles, the study read again after.
    void refineStudy(double targetError);
    // The study solved on three meshes beside it, and what they say.
    void checkAgainstMesh();
    void showMeshCheck();
    // gf-study with these arguments on the study, in a process of its own,
    // its lines in the Job dock; the one door for runRest and refineStudy.
    void startStudyProcess(const QStringList &arguments);
    double suggestedSize(const QString &geometry, QString *error);
    bool allowOwnToolkits(const QString &studyFolder);
    bool allowScripts(const QString &plan);  // a parameter study's Gmsh scripts
    bool askTrust(const QString &title, const QString &text, const QString &detail);
    // The step chosen under Runs; empty when the current item is not one.
    QString chosenRun() const;
    void onRestFinished(int exitCode);
    void onStudyLine(const StudyLine &line);
    void onStatus(const QString &folder, const std::map<QString, QString> &said, int exitCode, const QString &error);
    // gf-study: GF_STUDY, else the one beside this program, else the one built.
    QString studyProgram() const;
    // The Runs item's states (study spec 2.2): `gf-study status` asked in a
    // process of its own (it may ask ccx its version), each step's line
    // put beside it when it answers.
    void refreshRuns();
    // VTK's reset, then nearer until the model's box takes nine tenths of
    // the view's width or height: VTK leaves room for the sphere around
    // it, so a long part took half the view (David, 2026-12-14).
    void fitCamera();
    bool m_viewPlaced = false;  // the camera set on what is shown
    // A dock in a group of tabs named by its tab only, its title bar
    // hidden; alone or floating, its title shown. Asked again whenever a
    // dock moves (once per turn of the event loop).
    void nameDocksOnce();
    bool m_namingAsked = false;
    // The mesh in `file` read on a worker, as a made one is.
    void readMesh(const QString &file);
    gf::core::Setup m_meshSetup;  // the set-up the mesh's groups come from
    QJsonObject m_meshInputs;     // what the mesh was made from, its geometry's file stamped
    int m_meshOpening = 0;        // the opening the running meshing is for
    QString m_meshStepId;         // the mesh step the window meshes (the study's first)
    bool m_meshStopped = false;
    gf::core::JobRunner m_runner;
    QString m_solveStep, m_toolkitName;
    int m_runNumber = 0;
    // The running job's own study, run and toolkit: another study may be
    // opened while it runs, and is not given its results.
    QString m_jobStudy, m_jobToolkit;
    int m_jobRun = 0;
    bool jobIsThisStudys() const;
    // Properties holds a form (something to type, choose or tick), not only words.
    bool propertiesTakeInput() const;
    // Properties holds a form for something the study has not yet: a material,
    // or a load or a group on the picked faces.
    bool fillingInNew() const;
    QString m_runFolder;
    QString m_meshProblem, m_progressText;
    QString m_changedGroup;  // the first group whose faces changed, if any
    int m_percent = 0;
    WindowState::Outcome m_outcome = WindowState::Outcome::None;
    // The results shown. Read on a worker (ResultsRead), one read at a
    // time: the window's thread uses only what open() fixed.
    std::shared_ptr<ResultsFile> m_results = std::make_shared<ResultsFile>();
    ResultsFrame m_frame;  // the time point drawn now
    int m_increment = 0;
    QFutureWatcher<ResultsRead> m_resultsWatch;
    bool m_resultsBusy = false;  // a read on the worker, its end not yet taken in
    QString m_openWanted;        // a results file to open next
    int m_openWantedOpening = 0;
    bool m_frameWanted = false;  // the increment, field or shape changed: read it next
    bool m_autoWanted = false;   // Auto asked for before its time point was read
    QFutureWatcher<ComparisonsDone> m_compareWatch;
    bool m_comparing = false;  // comparisons on the worker, their end not yet taken in
    std::optional<std::pair<QString, QString>> m_compareWanted;  // results file, comparison to plot
    vtkActor *m_meshActor = nullptr;     // owned by the renderer while shown
    vtkActor *m_edgesActor = nullptr;    // the mesh's element edges, drawn over it
    ResultsView m_resultsView;  // the results drawn: model, legend, caption (gui/ResultsView)
    vtkActor *m_markersActor = nullptr;  // the supports' and loads' arrows and cones
    vtkActor *m_polingActor = nullptr;   // which way ceramic is poled, drawn over what is before it
    vtkActor *m_edgesPickActor = nullptr;  // the geometry's edges, drawn while one is picked
    vtkSmartPointer<vtkPolyData> m_geometryEdges;
    QPointer<LoadForm> m_edgeFor;  // the form an edge is being picked for
    QPointer<CompareForm> m_landmarkFor;  // whose landmark the next click places
    vtkSmartPointer<vtkPolyData> m_surface;  // the mesh's outside, each triangle with its geometry face
    vtkSmartPointer<vtkPolyData> m_outside, m_outsideEdges;      // the same with no solid hidden
    vtkSmartPointer<vtkPolyData> m_solidSurfaces, m_solidEdges;  // every solid's own sides; none if there is one solid
    std::set<int> m_hidden;                                      // the solids hidden in the view
    QAction *m_renameItem = nullptr, *m_deleteItem = nullptr;
    QTreeWidgetItem *m_renaming = nullptr;  // the tree's item being named anew in place
    QAction *m_hideSolid = nullptr, *m_showSolids = nullptr;
    QLabel *m_hiddenSays = nullptr;
    QPoint m_rightAt{-1, -1};
    vtkSmartPointer<vtkPolyData> m_drawn;    // the same triangles as drawn, three points each
    size_t m_meshOwnSets = 0;
    QString m_meshDetail;    // the mesh in words, as the tree says it (MeshDone::detail)
    bool m_resultsOld = false;  // the study has changed since they were solved (onStatus)
    QString m_resultsStamp;  // the size and time of the results file m_results read
    std::vector<int> m_picked;  // faces picked in the view, in order
    std::vector<int> m_lit;     // faces lit in ember now
    int m_hovered = 0;          // the face under the mouse; 0 if none
    vtkSmartPointer<vtkStaticCellLocator> m_surfaceLocator;
    QPoint m_pressedAt{-1, -1};

    QVTKOpenGLNativeWidget *m_view = nullptr;
    vtkRenderer *m_renderer = nullptr;
    vtkRenderer *m_over = nullptr;  // drawn after it, over it
    QTabBar *m_layouts = nullptr;
    QHBoxLayout *m_viewBar = nullptr;  // the row over the view: tabs, step, result controls
    QToolBar *m_resultsBar = nullptr;
    QTreeWidget *m_tree = nullptr;
    QWidget *m_properties = nullptr;
    QFormLayout *m_propertyForm = nullptr;
    // The plastic curve shown in Properties, while it is: the rows' notes
    // (where they came from), whether they were read from a file or typed
    // over since shown, and the material.
    QPointer<PlasticTable> m_plasticTable;
    QPointer<PlasticPlot> m_plasticPlot;
    QPointer<QLabel> m_plasticCheck, m_plasticSource;
    QPointer<QPushButton> m_plasticApply;
    QString m_plasticMaterial;
    // The Add Material form's foam, fitted to a test: the curve, how well, and what
    // was filled in (changed by hand, it is no longer the fit).
    QStringList foamFields() const;
    QString m_foamCurve;
    std::optional<core::FoamFit> m_foamFit;
    QStringList m_foamTexts;
    QPointer<QLabel> m_foamFitted;
    QStringList m_plasticNotes;
    bool m_plasticRead = false, m_plasticTyped = false;
    QString m_editKey;  // the item whose values the Properties fields edit
    QLabel *m_information = nullptr;
    QPlainTextEdit *m_messages = nullptr;
    QPlainTextEdit *m_job = nullptr;
    MetricPlot *m_metricPlot = nullptr;
    QPlainTextEdit *m_deck = nullptr;
    QTableWidget *m_steps = nullptr;
    QComboBox *m_step = nullptr;
    QLabel *m_units = nullptr;
    QLabel *m_nextStep = nullptr;  // in the status bar
    QString m_noted;               // what of it was put in Messages, and of which study
    QProgressBar *m_progress = nullptr;
    QAction *m_runAction = nullptr;
    QAction *m_runAgain = nullptr;  // the step chosen under Runs, run again
    QAction *m_refine = nullptr;    // Refine by Error: gf-study refine
    QString m_refineTip;
    QAction *m_stopAction = nullptr;
    QComboBox *m_colourBy = nullptr;
    QDoubleSpinBox *m_deform = nullptr;
    QAction *m_autoDeform = nullptr;
    // A flow's quick look (docs/flow-quick-look.md): one slice, its axis
    // and place along it, and the velocity's arrows on it.
    QAction *m_slice = nullptr, *m_arrows = nullptr;
    QComboBox *m_sliceAxis = nullptr;
    QSlider *m_slicePosition = nullptr;
    QList<QAction *> m_sliceShown, m_deformShown;  // shown in a flow's results, and in the others'
    SliceAsk sliceAsk() const;
    QAction *m_addFreecadGroups = nullptr;
    QAction *m_addMaterial = nullptr, *m_saveCard = nullptr;
    QString m_limitsFor;  // the material whose limits were asked for, until it has some
    QAction *m_giveLimits = nullptr;
    QString m_swellingFor;  // as m_limitsFor
    QString m_filmFor;  // the mesh step a film was asked for, until it is one
    QAction *m_giveFilm = nullptr, *m_askLayers = nullptr;
    QAction *m_giveSwelling = nullptr;
    QMenu *m_solveWith = nullptr;
    QAction *m_giveDirections = nullptr, *m_giveMapped = nullptr, *m_askMaterialAxes = nullptr;
    // The material window's Favorites and Recent (core::cardKey's), kept
    // in the settings with the layout.
    QStringList m_materialFavorites, m_materialRecent;
    QAction *m_addStep = nullptr;
    QAction *m_addContact = nullptr;
    QAction *m_replaceGeometry = nullptr;
    QAction *m_undo = nullptr, *m_redo = nullptr;
    core::StudyHistory m_history;  // the study's changes, for Edit, Undo
    // Edit, Undo (or Redo): study.json as it was before its last change.
    void stepBack(bool redo);
    QLabel *m_increments = nullptr;
    QAction *m_openParaView = nullptr;
    QAction *m_rescale = nullptr;
    // What the colors are spread over: every time point (the default, so a
    // color means one value in all of them), the one shown, or a range set by
    // hand for a field; and whether in bands.
    QAction *m_overAll = nullptr, *m_overThis = nullptr, *m_overSet = nullptr, *m_bands = nullptr;
    std::map<QString, std::pair<double, double>> m_rangeSet;  // by field
    ColorScale colorScale(const ResultsFrame &frame) const;
    // The color map of each property: its usual one, or the one chosen for it,
    // by the property's name (a flow's "speed" and "velocity" are one).
    QToolButton *m_colorMap = nullptr;
    std::map<QString, QString> m_colorMapOf;
    QString colorMapFor(const QString &field) const;
    void showColorMap();
    void askRange();
    // The words beside a frame, and what the toolbar says of the time point.
    FrameWords wordsOf(const ResultsFrame &frame, QString *timePoint = nullptr) const;
    void askPicture(bool film);
    QMap<QString, QString> aboutPicture() const;  // what made it, for its file
    QAction *m_savePicture = nullptr, *m_saveFilm = nullptr;
    Film *m_film = nullptr;
    void redraw();  // the time point shown, as read, by another scale
    QList<QAction *> m_vcr;  // first, back, play, forward, last, loop
    QAction *m_play = nullptr, *m_loop = nullptr;
    QElapsedTimer m_playedAt;  // when the time point shown was asked for
    void playOn();             // the next one, once this has been seen
};

} // namespace gf::gui
