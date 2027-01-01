#pragma once

// Editing a study from the window's Properties (keys as core::studyOutline
// gives them): what can be edited for an item, and the edit written to
// study.json, checked as readStudy checks it.
//
//   "mesh:<step>"        maxSize, order, throughWall; apart (0 joined,
//                        1 kept apart; none: automatic, apart with contact);
//                        wall layers: layersOn (0 none, k the k-th group
//                        of faces by name), layerCount, firstLayer,
//                        layerGrowth
//   "contact:<i>"        stiffness, friction, stick slope (none:
//                        frictionless, ccx's own); tied (0 no, 1 yes)
//   "load:<s>:<k>"       a displacement or force: x, y, z (none: free / no
//                        component); a pressure: pressure; gravity: x, y, z; a spin: rpm
//   "support:<i>"        a displacement support: x, y, z
//   "material:<name>"    YoungsModulus, PoissonRatio, Density (given in the
//                        study; none: from the card); a hyperfoam: mu1,
//                        alpha1, nu1, ... for each of its terms, Density
//   "step:<i>"           a buckling step: modes, preload (0 no, 1 yes);
//                        a frequency step: modes;
//                        another: initial,
//                        period, min, max (its increments; none:
//                        the solver's own); replace (0 no, 1 yes);
//                        nonlinear geometry (0 off, 1 on; none: automatic)
//                        (renamed, moved and deleted by renameStep, moveStep
//                        and deleteStep)

#include "core/FoamFit.h"
#include "core/Study.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <array>

#include <map>
#include <optional>
#include <vector>

namespace gf::core {

struct EditableField {
    QString name;                 // as in study.json: "maxSize", "x", "YoungsModulus"
    QString label;                // for people: "Largest element", "x"
    QString unit;                 // in the study's units: "mm", "N", "MPa", "" for none
    std::optional<double> value;  // as the study gives it now; none: not given
    QString hint;                 // shown when none is given ("200000 MPa in Steel-Generic.FCMat", "free")
    // A choice in place of a number: the value is the chosen one's index,
    // none the default, which `hint` names ("automatic: on, ...").
    QStringList choices;
    // What it is while none is given, where that is known: its card's.
    std::optional<double> inherited;
};

std::vector<EditableField> editableFields(const Study &study, const QString &key);

using Edit = std::map<QString, std::optional<double>>;  // name -> new value (none: remove)

// study.json's object with the edit made; an empty object and *error if
// the key or a name is not editable.
QJsonObject withEdit(const QJsonObject &study, const QString &key, const Edit &edit, QString *error);

// Reads <folder>/study.json, makes the edit, checks the result as readStudy
// does, and writes it back. False with *error (and the file unchanged) if
// any of that fails.
bool editStudy(const QString &folder, const QString &key, const Edit &edit, QString *error);

// A new study in `folder` (made if need be; refused over a study) for the
// geometry at `geometry` (a STEP or a FreeCAD .brep): the geometry copied
// into inputs/, with the group file beside it if there is one
// (<name>.groups.json, docs/specs/groups-v1.md); its mesh at `maxSize`,
// quadratic; a CalculiX solve; one static step, in mm, N, s.
bool createStudy(const QString &folder, const QString &geometry, double maxSize, QString *error);

// Adds a group of faces and/or solids, with its faces' signatures, as it
// is (a group from FreeCAD, docs/specs/groups-v1.md). False with *error
// and the file unchanged without faces or solids or with a name taken.
bool addGroup(const QString &folder, const Group &group, QString *error);

// Adds a material (study spec 4.3): its values, as the study's units,
// and, if `card` names a FreeCAD .FCMat, that card copied into inputs/
// (values given override the card's). False with *error, the file kept,
// for a name taken or a material with no card, Young's modulus or thermal
// conductivity (all a heat step needs).
// `library` is the card's key in its library (core::cardKey), kept as
// the material's link to it, or empty. `parents`: the cards it takes values
// from (core::parentCards), copied into inputs/ too.
bool addMaterial(const QString &folder, const QString &name, const std::map<QString, double> &values,
                 const QString &card, QString *error, const QString &library = {}, const QStringList &parents = {});

// Adds an analysis step after the last (study spec 4.5), static,
// "buckle" or "frequency", with no loads and the last step's outputs (a
// frequency step's: its shapes, the displacement). False with *error,
// the file kept, for no name, a name taken, another kind, or a step the
// study would refuse there (nothing after a buckling or a frequency step, or a flow).
// Kind "flow" (study spec 4.10) makes the study a flow: that step its
// only one, its GridForge mesh steps straight-edged (order 1), its solve
// steps OpenFOAM's for fluid.incompressible.steady; refused while a
// support, load or contact is set, which would be lost.
bool addStep(const QString &folder, const QString &name, QString *error, const QString &kind = "static");

// The step at `index` (as "step:<index>") renamed, less spaces at either
// end; moved to `to`, the others closing up around it; or deleted, with
// its own loads and supports. What a step sets stays for the steps after
// it, so a move or a delete changes what the later steps hold. False with
// *error, the file kept, for no step there, no name, a name another step
// has, a place out of range, or the last step left.
bool renameStep(const QString &folder, int index, const QString &name, QString *error);
bool moveStep(const QString &folder, int index, int to, QString *error);
bool deleteStep(const QString &folder, int index, QString *error);

// A contact pair (study spec 4.9) added after the others, every step then
// asking for the contact results; or the one at `index` taken out (the
// list with it, and the steps' contact results, when it was the last).
// False with
// *error, the file kept, for a pair the study would refuse or no pair
// there.
bool addContact(const QString &folder, const Contact &contact, QString *error);
bool removeContact(const QString &folder, int index, QString *error);

// How the material of a group of solids is turned there (study spec 4.3, "orientations"); and no longer said.
bool orient(const QString &folder, const QString &group, const Orientation &turned, QString *error);
bool removeOrientation(const QString &folder, const QString &group, QString *error);
// A file of values place by place put in the study's inputs/, its place there in *kept: one there already is taken as
// it is, and another of its name is numbered beside it. It may be large: not for the window's own thread.
bool keepMapped(const QString &folder, const QString &path, QString *kept, QString *error);
// What such a file in the study gives a group of solids (study spec 4.3, "mapped"); and taken out again, the file kept.
bool giveMapped(const QString &folder, const QString &group, const Mapped &from, QString *error);
bool removeMapped(const QString &folder, const QString &group, QString *error);
// A value of a material's stiffness by a table against density, in the study's units; no rows: its own value again.
bool setValueByDensity(const QString &folder, const QString &material, const QString &key, const std::vector<std::array<double, 2>> &rows, QString *error);
// How much a material takes, by core::limitKey, in the study's units (study spec 4.3, "Limits"); none: no limits.
bool setLimits(const QString &folder, const QString &material, const std::map<QString, double> &limits, QString *error);
// The mesh step's thin film as study.json has it (study spec 2.1, "film"), or nothing for a solid as any other. What a
// film cannot be meshed with is refused, and why said; an order of 1 goes, a film's elements being quadratic.
bool setFilm(const QString &folder, const QString &meshStep, const std::optional<QJsonObject> &film, QString *error);

// How a material swells in water, or nothing when it does not, and its solid's law (study spec 4.3, "Swelling", "Law").
bool setSwelling(const QString &folder, const QString &material, const std::optional<Swelling> &swelling, bool neoHookean, QString *error);
// Every solve step of the study given to the toolkit of this id, its inputs and parameters kept.
bool solveWith(const QString &folder, const QString &toolkit, QString *error);
// One more result asked of a step, or no longer.
bool setStepOutput(const QString &folder, int step, const QString &output, bool asked, QString *error);
// A material given the nine values by direction that are the same as its Young's modulus and Poisson's ratio, the
// study's or its card's, to be changed from there. The solve is the same, to a millionth, until one is changed.
bool makeByDirection(const QString &folder, const QString &material, QString *error);

// Adds a piezoelectric ceramic (study spec 4.20) by its name in core/Ceramic.
bool addCeramic(const QString &folder, const QString &name, const QString &ceramic, QString *error);

// Poles solids along a direction, in the study's one piezoelectric step: in place of how the group of
// just these solids is poled, or new, their group made if there is none (named `group`).
// Its key; empty with *error.
QString poleSolids(const QString &folder, const QString &group, const std::vector<int> &solids, const std::array<double, 3> &along,
                   const QString &direction, QString *error);

// Adds a hyperfoam (study spec 4.3) by its terms, in the study's units.
// False with *error, the file kept, for a name taken or terms the study
// would refuse (said as reading the study says it).
// Terms fitted to a measured curve (core/FoamFit) name its file, copied into inputs/
// beside any other of that name, and say how well they follow it, until one is changed.
bool addFoamMaterial(const QString &folder, const QString &name, const std::vector<FoamTerm> &terms,
                     QString *error, const QString &curve = {}, const FoamFit *fit = nullptr);

// Gives a group of solids its material (study spec 4.4), in place of any
// it had. False with *error for no such group or material, or a group of
// no solids.
bool assignMaterial(const QString &folder, const QString &group, const QString &material, QString *error);

// A material named anew, wherever the study uses it; and one taken out, off the
// solids it was given to too (named in *from).
bool renameMaterial(const QString &folder, const QString &from, const QString &to, QString *error);
bool deleteMaterial(const QString &folder, const QString &name, QString *error, QStringList *from = nullptr);

// A material's name from `base` (a chosen card's name), not yet taken:
// "base", else "base 2", "base 3", ...
QString freeMaterialName(const Setup &setup, const QString &base);

// The first group whose solids are exactly solids 1 to `solids` (every
// solid of the mesh), or empty: the first material goes on every solid
// (docs/material-window.md, answer 2).
QString groupOfEverySolid(const Setup &setup, int solids);

// Gives a group of solids a material, as assignMaterial, keeping every
// solid to one material: a group given a material before whose solids
// all lie in this one is taken from it, and *note says so ("moved from
// Steel (group Part)"; empty when nothing moved). False with *error, the
// file kept, as assignMaterial, or when a group given a material holds
// solids this one does not, which would leave them split.
bool giveMaterial(const QString &folder, const QString &group, const QString &material, QString *note,
                  QString *error);

// The material's card replaced by `card`, copied into inputs/ as
// addMaterial copies; the values typed over the old card are dropped and
// named in *dropped (a material is replaced whole, as COMSOL and ANSYS
// replace it). False with *error, the file kept, for no such material, no
// card there, or inputs/ holding another card of that file name.
// The link becomes `library`, the new card's key, or none.
bool setMaterialCard(const QString &folder, const QString &name, const QString &card, QStringList *dropped,
                     QString *error, const QString &library = {}, const QStringList &parents = {});

// The library's card, changed since it was chosen, in place of the
// study's copy: copied into inputs/ beside the old copy, which stays
// (tenet 10), numbered when the name is taken ("Steel-Generic-2.FCMat",
// in *kept); the typed values and the link kept. False with *error for
// no such material or no card there.
bool updateMaterialCard(const QString &folder, const QString &name, const QString &libraryCard, QString *kept,
                        QString *error, const QStringList &parents = {});

// The material's link to its library card dropped; its card stays.
bool unlinkMaterial(const QString &folder, const QString &name, QString *error);

// The material's plastic curve (core/PlasticCurve, study spec 4.3),
// written as a *PLASTIC block into inputs/<name>-plastic.inp and named in
// its "plastic". The same curve there already is taken as it is; another
// in that file stays, and the new one is numbered beside it
// ("Steel-plastic-2.inp"), as a card updated from the library is
// (tenet 10). False with *error, nothing written, for no such material,
// a hyperfoam, or rows checkPlasticCurve finds a problem in.
struct PlasticCurve;
bool setMaterialPlastic(const QString &folder, const QString &name, const PlasticCurve &curve, QString *error);

// The material's plastic curve taken off: elastic again. Its file stays.
bool removeMaterialPlastic(const QString &folder, const QString &name, QString *error);

// Signs a group's faces again (study spec 4.2): `signatures` for its own
// faces replace those it had, as the faces are now. False with *error if
// there is no such group.
bool signGroup(const QString &folder, const QString &name, const std::map<int, FaceSignature> &signatures,
               QString *error);

// A new geometry (STEP or .brep) in place of the study's: copied into
// inputs/ (the same file taken as it is; another of that name put beside
// it, numbered, never over it), and the mesh's geometry input made to
// name it. The old file stays (tenet 10); the groups are checked on the
// new mesh (study spec 4.2). False with *error, the study kept, for a file
// that cannot be read or is no geometry.
bool replaceGeometry(const QString &folder, const QString &geometry, QString *error);

// A group's faces followed to their new numbers (old -> new, from
// gf::mesh::followFaces): the same faces, each keeping its signature.
// False with *error, the file kept, for no such group or a face it lacks.
bool moveGroupFaces(const QString &folder, const QString &name, const std::map<int, int> &moved, QString *error);

// Adds a group of the geometry's faces (numbered from 1, as gf_mesh's
// Face<n> sets) to <folder>/study.json, named as given less spaces at
// either end. False with *error (and the file unchanged) without a name,
// with a name a group has already, or without faces. Each face's signature
// in `signatures` is kept with the group (study spec 4.2); others ignored.
bool addFaceGroup(const QString &folder, const QString &name, const std::vector<int> &faces, QString *error,
                  const std::map<int, FaceSignature> &signatures = {});

// Renames a group, and every support and load that names it. False with
// *error (the file unchanged) without a new name, with a name a group has
// already, or if no group has the old name.
bool renameGroup(const QString &folder, const QString &from, const QString &to, QString *error);

// A finer mesh on a group of faces: its largest element there, in the
// GridForge mesh step's "refine" (study spec 2.1); 0 takes it out.
bool setFinerMesh(const QString &folder, const QString &group, double size, QString *error);

// The fluid inside the part meshed instead of the part (study spec 2.1,
// "inside"): from face `wet`, one the fluid touches, closed at the flat
// faces around its openings; wet 0: the part itself again. In the study's
// GridForge mesh step. The two number their faces differently, so with
// groups of faces in the study it is refused, the groups named: they
// would come to lie on other faces.
bool setFluidInside(const QString &folder, int wet, const std::vector<int> &openings, QString *error);

// A comparison with a test (study spec 2.1, kind "compare"): the test's
// curve (TenSense's .vtp) copied into inputs/, an input step for it, and a
// compare step taking the first solve's results and the curve, with the
// group the force acts on, the extensometer's two points and the model's
// share of the test piece. *id is the compare step's.
bool addComparison(const QString &folder, const QString &curve, const QString &forceOn,
                   const std::array<double, 3> &from, const std::array<double, 3> &to, int modelShare, QString *id,
                   QString *error);
// Its group, gauge and share changed.
bool setComparison(const QString &folder, const QString &id, const QString &forceOn,
                   const std::array<double, 3> &from, const std::array<double, 3> &to, int modelShare,
                   QString *error);
// The same for a field a camera measured (a .vtu, core/FieldCompare): its
// parameters are study spec 2.5's, checked as the study is read.
bool addFieldComparison(const QString &folder, const QString &field, const QJsonObject &parameters, QString *id, QString *error);
bool setFieldComparison(const QString &folder, const QString &id, const QJsonObject &parameters, QString *error);
// Taken out, with its input step (the curve's file stays in inputs/).
bool removeComparison(const QString &folder, const QString &id, QString *error);

// Deletes a group nothing uses. False with *error (the file unchanged),
// saying what uses it, if a support or load does.
bool deleteGroup(const QString &folder, const QString &name, QString *error);

// A support or load as core::entryOf writes it, added to <folder>/study.json
// at `place`: "supports" (from the start, in every step) or "step:<i>" (a
// fixed or symmetry support among the step's supports, anything else among
// its loads). Its key ("support:2", "support:0:1", "load:0:3"), or empty
// with *error (and the file unchanged) if the study cannot take it.
QString addItem(const QString &folder, const QString &place, const QJsonObject &entry, QString *error);

// The item at `key` replaced by `entry`, in its place: the same list, or
// the step's other one if the entry belongs there. Its key now, or empty.
QString replaceItem(const QString &folder, const QString &key, const QJsonObject &entry, QString *error);

// The item at `key` taken out.
bool removeItem(const QString &folder, const QString &key, QString *error);

// The entry at `key` in a study's "setup", as study.json holds it; empty
// if there is none.
QJsonObject itemEntry(const QJsonObject &setup, const QString &key);

// A material's value against temperature, degrees C and the value, in place of
// one number; no rows: one number again, the table's at 20 degrees C.
bool setValueByTemperature(const QString &folder, const QString &name, const QString &key,
                           const std::vector<std::array<double, 2>> &celsius, QString *error);

// A mode, counted from 1, of a frequency response or a response over time given a
// damping of its own, a share of critical; none: the step's again.
// setDampingLaw: every mode damped by the mass and the stiffness instead, so that two of
// them, at two frequencies in Hz, get the shares of critical measured; the step's one share
// and those of single modes go.
bool setDampingLaw(const QString &folder, int step, double hertz, double share, double otherHertz, double otherShare, QString *error);
bool setDampingOfMode(const QString &folder, int step, int mode, std::optional<double> damping, QString *error);

// How fast a group of solids already goes as an impact step starts, in the study's
// lengths per second; 0 every way: it stands still again.
bool setMoving(const QString &folder, int step, const QString &group, const std::array<double, 3> &velocity, QString *error);

} // namespace gf::core
