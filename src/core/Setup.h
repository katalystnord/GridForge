#pragma once

// A study's set-up (docs/specs/study-v1.md, section 4): units, named
// groups of the geometry, materials, their assignment, supports and the
// analysis steps with their loads. Read from study.json's "setup" and
// checked: every name used is defined, every solid has one material.
// Solver-neutral; the CalculiX deck is written from it elsewhere.
//
// Version 1 here: supports (fixed, displacement, symmetry) and static
// steps with loads; a steady flow step with its inlets and outlets: a given displacement, a total force or a pressure on
// a group of faces, gravity on the solids (all, or a group's); contact
// pairs between groups of faces.

#include "core/Direction.h"
#include "core/FaceSignature.h"
#include "core/Orientation.h"
#include "core/Mapped.h"
#include "core/Temperature.h"

#include "core/FlowStart.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <array>
#include <map>
#include <optional>
#include <vector>

namespace gf::core {

enum class Units { MillimetreNewtonSecond, MetreNewtonSecond };

struct Group {
    QString name;
    std::vector<int> faces;   // the geometry's face numbers, from 1
    std::vector<int> solids;  // the geometry's solid numbers, from 1
    // Each face's signature when the group was made, by face number; a
    // group written by hand may have none (study spec 4.2).
    std::map<int, FaceSignature> signatures;
};

// One term of a hyperfoam's strain energy (study spec 4.3): Ogden's foam,
// as Abaqus and ccx take it, 2 mu / alpha^2 (l1^alpha + l2^alpha +
// l3^alpha - 3 + (J^(-alpha beta) - 1) / beta), beta = nu / (1 - 2 nu).
struct FoamTerm {
    double mu = 0, alpha = 0, nu = 0;
};

// Johnson and Cook's law for a metal struck fast (study spec 4.3), ccx's: it yields
// at (A + B strain^n) (1 + C ln(rate / reference rate)).
struct StrikeLaw {
    double a = 0, b = 0, n = 1;  // the study's stress; the plastic strain's power
    double c = 0;
    double rate = 1;             // 1/s
};

// Johnson and Cook's law for where a metal tears (study spec 4.3): each bit of plastic
// strain uses up its share of (D1 + D2 exp(D3 triaxiality)) (1 + D4 ln(rate / reference
// rate)), and at a whole one it tears. The signs are the 1985 paper's: D3 is below 0 for
// most metals. ccx and Abaqus take it the other way round.
struct TearLaw {
    double d1 = 0, d2 = 0, d3 = 0, d4 = 0;
    double rate = 1;  // 1/s
};
// The plastic strain it tears at, slowly, under one triaxiality: a third in a pulled bar.
double strainAtTearing(const TearLaw &law, double triaxiality);

// What a wet gel or tissue swells by (study spec 4.3, "Swelling"): charges fixed to its solid draw
// salt water in, until the solid's stress holds it back (Donnan's equilibrium). Concentrations in mol/m3,
// which is mmol per liter, in either unit system.
struct Swelling {
    double charge = 0;       // the fixed charge, per volume of water, before it swells
    double water = 0;        // the water's share of the volume, before it swells
    double bath = 0;         // the osmolarity around it, both ions counted; 300 is the body's
    double temperature = kRoomTemperature;  // K
    // The pressure the water has within it, more than outside, when the volume is `volume` times what it was; Pa.
    double pressure(double volume) const;
};

struct Material {
    QString name;
    QString card;     // a FreeCAD .FCMat in the study, or empty
    QString plastic;  // TenSense's *PLASTIC block in the study, or empty
    // A hyperfoam's terms, 1 to 3, in the study's units; empty for an
    // elastic material. A foam's stiffness is all here (no elastic values).
    std::vector<FoamTerm> hyperfoam;
    // The measured curve its terms were fitted to, in the study, and how well
    // (core/FoamFit); both empty for terms given.
    QString fittedTo, fittedHow;
    // How far that test went, as parts of 1; 0 for a way it did not go.
    double testPressed = 0, testPulled = 0;
    std::optional<StrikeLaw> strike;  // in place of a plastic curve, for an impact
    std::optional<TearLaw> tears;     // beside either
    // Values given in the study itself, by FreeCAD's property names
    // ("YoungsModulus", "PoissonRatio", "Density"), in the study's units.
    // They fill or replace the card's, and are recorded as entered by hand.
    std::map<QString, double> values;
    // Those given against temperature (study spec 4.3): K and the value, straight
    // between and held beyond; `values` then has the one at 20 degrees C, which
    // is what a step without temperatures takes.
    std::map<QString, std::vector<std::array<double, 2>>> byTemperature;
    // Where each value came from, for the deck's comments: "entered in the
    // study", or the card and the value as written there.
    std::map<QString, QString> source;
    // The library card `card` is a copy of, as core::cardKey names it
    // ("gridforge:Standard/Metal/Steel/Steel-Generic.FCMat"), or empty.
    QString library;
    // The cards `card` inherits values from, in the study, nearest first.
    QStringList parents;
    // A piezoelectric ceramic (core/Ceramic) by its name, "PZT-5A": all its numbers are
    // that table's, in place of any above (study spec 4.20).
    QString ceramic;
    // Those of its stiffness given against density (study spec 4.3), in the study's units:
    // straight between the rows and held beyond, for a part whose density a file gives.
    std::map<QString, std::vector<std::array<double, 2>>> byDensity;
    // What it takes along its own X, Y and Z (study spec 4.3, "Limits"), by limitKey; those the study gives, none asked for.
    std::map<QString, double> limits;
    // How much shorter it would be along its own X, Y and Z were it free (study spec 4.3, "Shrinkage"), as parts of 1;
    // below 0 it swells. What holds it back is stress the part has before any load. Nothing: none.
    std::optional<std::array<double, 3>> shrinkage;
    std::optional<Swelling> swelling;
    // Its elastic law at large strain is the neo-Hookean one (study spec 4.3, "Law"), not the straight line from
    // stress to strain; the two are alike where strains are small.
    bool neoHookean = false;
};
// The first material given to a part that shrinks; null if none does.
struct Setup;
const Material *shrinks(const Setup &setup);
// The same of one that swells.
const Material *swells(const Setup &setup);
// Said by a solver that does not take one of these in a material given to a part: "shrinkage", "swelling" or
// "law"; empty where there is none but those it `takes`.
QString materialNotTaken(const Setup &setup, const QString &solver, const QStringList &takes = {});

// "X tension" and "X compression" for a pull and a push along X, Y or Z; "XY" for a shear.
QString limitKey(const QString &way, bool pressed);
QJsonObject limitsJson(const std::map<QString, double> &limits);  // as the study has them
QJsonObject swellingJson(const Swelling &swelling);

// A given movement of some directions (the others free), or none.
struct Movement {
    std::optional<double> x, y, z;
};

struct Support {
    QString group;
    bool fixed = false;
    bool symmetry = false;
    // Resting on something that gives: the pressure that moves the faces by one
    // length across themselves, and the shear that slides them by one (0: they slide
    // freely; study spec 4.6).
    std::optional<double> elastic;
    double elasticAlong = 0;
    bool pushesOnly = false;  // elastic: the faces may lift off
    Movement displacement;  // used when none of the others
};

// How much of a value there is at a time: (time in s, share) pairs, straight
// between them and held after the last, or the whole gone through again and
// again. Empty: all of it, always.
struct ShareOverTime {
    std::vector<std::array<double, 2>> points;
    bool repeats = false;
};
// The same as points that reach `until` without repeating.
std::vector<std::array<double, 2>> unrolled(const ShareOverTime &share, double until);

struct Load {
    // The last five are heat's ("heat" and "thermal stress" steps, study
    // spec 4.11): a face held at a temperature, heat into a face, a film of
    // moving fluid on a face, heat made inside the solids, radiation between
    // a face and what is around it, or the other faces of its cavity.
    // Bolt: a shank tightened to a force (study spec 4.14). Moment: a turning
    // of the faces about their middle (4.6). Spin: solids turning at a steady
    // speed about an axis (4.6). Unbalance: a mass off the axis it goes round, its
    // pull going round with it and growing with the square of the speed (4.12).
    enum class Kind { Displacement, Force, Moment, Pressure, Gravity, Spin, Bolt, Unbalance, Temperature, HeatFlux, Film, HeatSource, Radiation };
    Kind kind = Kind::Displacement;
    QString group;          // for gravity and a spin, empty: every solid
    Movement displacement;  // Displacement
    Movement vector;        // Force: the total, N; Moment: N times the length;
                            // Unbalance: along the axis, by the right hand, the mass
                            // times how far off it is, g mm in either unit system;
                            // Gravity: the acceleration
    // Force: the point it acts through, by which it also turns the faces;
    // none: evenly over them. Spin: a point on the axis; `vector` is along it.
    std::optional<std::array<double, 3>> at;
    double rpm = 0;         // Spin: turns a minute, above 0
    double pressure = 0;    // Pressure: normal, positive inward
    double force = 0;       // Bolt: what each shank of the group is tightened to, N
    double temperature = 0; // Temperature: the face's; Film: the fluid's, K;
                            // Radiation: of what is around it, K
    double heat = 0;        // HeatFlux: per area, positive into the part;
                            // HeatSource: per volume; Film: the coefficient,
                            // per area and kelvin; Radiation: the emissivity
    bool total = false;     // HeatSource: in all, spread over the solids' volume
    // Radiation: with the other faces of this cavity, by what each sees of the
    // rest; what it sees past them is at `temperature`, or, closed, there is
    // nothing past them and no temperature is given.
    QString cavity;
    bool closed = false;
    // Over time (study spec 4.11): the values themselves against time, K and as
    // `heat` is, in place of `temperature` and `heat`, which are then the first.
    ShareOverTime temperatures, heats;
    // In a frequency response (study spec 4.12): how far it comes behind a load
    // that lags by nothing, in degrees of the cycle.
    double lag = 0;
    // In a response over time (study spec 4.13): how much of the force, the
    // pressure or the gravity acts at each time. Empty: all of it, at once.
    ShareOverTime share;
    // In a frequency response: against the frequency in Hz (4.12), held beyond both ends.
    // Gravity in a frequency response: what the part stands on shaken at random along it, as
    // Hz and g2/Hz, straight between on scales of tens; nothing outside (4.12).
    std::vector<std::array<double, 2>> spectrum;
    std::optional<Direction> direction;  // Displacement, Force, Moment, Unbalance: how it was given, if not by components
};

// A step's increments (ccx's *STATIC data line): the first, the step's
// length in time, the smallest and largest allowed. None given: the
// solver's own.
struct Increments {
    std::optional<double> initial, period, min, max;
};

// Where a flow comes in (study spec 4.10): through a group's faces, at a
// uniform speed into the fluid, in the study's lengths per second; or from
// still fluid at a pressure, its total pressure, in the study's pressure
// units: what comes in is then the flow's to say.
struct Inlet {
    QString group;
    double speed = 0;                     // 0 with a total pressure
    bool developed = false;               // that mean speed, spread as down a long duct of its shape
    std::optional<double> totalPressure;
    ShareOverTime share;  // of the speed or of the total pressure, in a flow over time
    // With a turbulence model, what turbulence it brings: the size of its
    // fluctuations over the speed, and its eddy viscosity over the fluid's.
    double turbulenceIntensity = 0.05;
    double viscosityRatio = 10;
};

// Where a flow leaves: through a group's faces, held at a static
// pressure, in the study's pressure units.
struct Outlet {
    QString group;
    double pressure = 0;
};

// A flow over time rather than a steady one (study spec 4.10): from rest, for
// `duration` seconds. A heat or a thermal stress step's too (4.11): from its
// start temperature throughout; it has no Courant number and no steady start.
struct OverTime {
    double duration = 0;
    double timeStep = 0;                 // the longest, s
    bool fromSteady = false;             // from the steady flow of its first moment, not from rest
    std::optional<double> largestCourant;  // steps cut to keep to it; none: as given
    double keepEvery = 0;                // s between the times kept, a whole number of them
};

// What a flow's solve asks of a toolkit (toolkits spec, kinds).
inline const QString kSteadyFlow = QStringLiteral("fluid.incompressible.steady");
inline const QString kTransientFlow = QStringLiteral("fluid.incompressible.transient");

inline const QString kOmegaSst = QStringLiteral("k-omega SST");

// Loads that come and go as a sine, all together, at every frequency of a range
// (study spec 4.12): how far the part then swings.
inline const QString kFrequencyResponse = QStringLiteral("frequency response");
struct ResponseRange {
    double from = 0, to = 0;  // Hz
    double damping = 0;       // of every mode, as a share of critical
    int points = 10;          // frequencies from one natural frequency to the next, both counted
};

// Loads that come and go as they are told to, and how the part swings from rest
// (study spec 4.13).
inline const QString kResponseOverTime = QStringLiteral("response over time");

// Parts that hit each other (study spec 4.15): some already moving as it starts,
// followed through their contacts by many small steps.
inline const QString kImpact = QStringLiteral("impact");
struct Moving {
    QString group;                      // of solids
    std::array<double, 3> velocity{};   // the study's lengths per second
};

// Damping by the mass and the stiffness (Rayleigh's): C = mass M + stiffness K, a mode's share
// of critical then mass / (2 w) + stiffness w / 2, w its natural frequency in 1/s times 2 pi.
struct DampingLaw {
    double mass = 0;       // 1/s
    double stiffness = 0;  // s
    double share(double hertz) const;
};
// The one that gives two shares of critical at two frequencies, Hz, as measured. None, with
// *error, where it would take a mass or a stiffness below 0: that feeds a swing.
std::optional<DampingLaw> dampingThrough(double hertz, double share, double otherHertz, double otherShare, QString *error);

// The electric field between conductors in what fills the solids (study spec
// 4.16): some groups of faces held at a potential, every other face without a
// charge, as a plane of symmetry is.
inline const QString kElectricField = QStringLiteral("electric field");
inline const QString kElectrostatic = QStringLiteral("electric.static");  // what its solve asks of a toolkit
// The current through what conducts (study spec 4.17): the same, every other
// face insulated; one group may be given its current in place of its potential.
inline const QString kElectricCurrent = QStringLiteral("electric current");
inline const QString kElectricConduction = QStringLiteral("electric.current");
// What the air in a closed or partly open space rings at (study spec 4.18): every
// face a rigid wall but the openings.
inline const QString kAcousticResonance = QStringLiteral("acoustic resonance");
inline const QString kAcousticModes = QStringLiteral("acoustic.modes");
// The steady current through what conducts and the magnetic field it makes in
// everything (study spec 4.19): the current's own potentials, no field through
// the outside.
inline const QString kMagneticField = QStringLiteral("magnetic field");
inline const QString kMagnetostatic = QStringLiteral("magnetic.static");
// Parts of piezoelectric ceramic, bonded to others or alone (study spec 4.20): how far
// they move under a voltage and what they give when pressed; or what they ring at.
inline const QString kPiezo = QStringLiteral("piezoelectric");
inline const QString kPiezoStatic = QStringLiteral("piezoelectric.static");
inline const QString kPiezoResonance = QStringLiteral("piezoelectric resonance");
inline const QString kPiezoModes = QStringLiteral("piezoelectric.modes");
struct Potential {
    QString group;
    double volts = 0;
    std::optional<double> amps;  // the current into the part there, which settles its potential
    bool unconnected = false;  // a piezoelectric step's: an electrode joined to nothing, at whatever potential it takes
};

// Which way the ceramic of a group of solids is poled: the way it lengthens
// when its field points against it.
struct Poling {
    QString group;
    std::array<double, 3> along{};       // its length does not matter
    std::optional<Direction> direction;  // how it was given, if not by components
};

struct AnalysisStep {
    QString name;
    QString kind;  // "static"; "buckle": linear buckling, the factors
                   // its own loads are multiplied by to buckle; "frequency":
                   // the lowest natural frequencies and their shapes; "flow":
                   // incompressible flow, steady or over time, of the fluid
                   // that fills the solids (study spec 4.10); "heat": the
                   // temperatures, steady or over time; "thermal stress": those and the
                   // stress their expansion causes (study spec 4.11);
                   // "frequency response": kFrequencyResponse; "response over
                   // time": kResponseOverTime; "impact": kImpact; "electric
                   // field": kElectricField
    std::optional<bool> nonlinearGeometry;
    Increments increments;
    std::vector<Support> supports;
    std::vector<Load> loads;
    QStringList output;  // "displacement", "reaction", "stress", "strain", ...
    QStringList raw;     // keyword lines given by hand
    bool replace = false;
    int modes = 1;  // "buckle", "frequency": how many factors or frequencies
                    // (and mode shapes); a frequency step's 10 if not said, a
                    // frequency response's and a response over time's 20
    std::optional<ResponseRange> response;  // a frequency response's, always
    // "frequency": only the modes from the one to the other, in Hz, among the
    // `modes` lowest; either may be left out.
    std::optional<double> lowestFrequency, highestFrequency;
    std::optional<double> damping;  // a response over time's, always: of every mode, a share of critical
    // A frequency response's and a response over time's: single modes, counted from
    // 1, with a damping of their own in place of the step's.
    std::map<int, double> dampingByMode;
    // Or, in place of all these (then 0), damping by the mass and the stiffness.
    std::optional<DampingLaw> dampingLaw;
    // "buckle", "frequency" and those made of modes: the loads of the steps before it as a preload (ccx's
    // PERTURBATION); otherwise they are no part of it.
    bool preload = false;
    // "flow": its inlets, outlets and planes of symmetry (groups of
    // faces); every other face is a wall. The most iterations its solver
    // may take.
    std::vector<Inlet> inlets;
    std::vector<Outlet> outlets;
    QStringList symmetryPlanes;
    int iterations = 2000;
    std::optional<OverTime> overTime;  // none: steady
    std::optional<FlowStart> start;    // "flow", steady: another flow's answer it is begun from
    std::vector<Potential> potentials;  // "electric field", "electric current": what is held at a potential
    std::vector<Poling> poling;        // the piezoelectric steps': of each ceramic solid
    QStringList open;                  // "acoustic resonance": the groups of faces open to the air
    std::vector<Moving> moving;        // "impact", "response over time": what moves as it starts, and how fast
    // Its turbulence model: empty, laminar; or kOmegaSst, Menter's k-omega
    // SST with a wall function that holds from the wall outwards.
    QString turbulence;
    // "heat", "thermal stress": the part's one temperature before, where it
    // is free of thermal stress, K.
    double startTemperature = kRoomTemperature;
};

// Two groups of faces that may touch (study spec 4.9), as ccx's
// face-to-face penalty contact: pressure is the stiffness times how far
// one surface has gone into the other; frictionless unless a friction
// coefficient is given.
struct Contact {
    QString dependent, independent;  // ccx's slave and master surfaces
    double stiffness = 0;            // pressure per length of overclosure; 0: none given (mortar, heat, an impact)
    std::optional<double> friction;    // the coefficient; none: frictionless
    std::optional<double> stickSlope;  // stress per length of slip; none: ccx's own
    // Tied (ccx's PRESSURE-OVERCLOSURE=TIED): held together in tension as in
    // pressure, and sideways by the stick slope, which it then needs.
    bool tied = false;
    // Mortar (ccx's TYPE=MORTAR) rather than face-to-face penalty: hard,
    // none going into the other, when no stiffness is given (0 here).
    bool mortar = false;
    // Heat across it: per area and per degree between its two sides (mW/(mm^2 K)
    // or W/(m^2 K)). A heat or a thermal stress step needs it.
    std::optional<double> conductance = std::nullopt;
};

// Whether the step is one of heat's, or a load one of theirs.
bool isHeat(const AnalysisStep &step);
bool isHeat(Load::Kind kind);
// The material values that may be given against temperature.
QStringList valuesByTemperature();
// A table's value at a temperature.
double valueAt(const std::vector<std::array<double, 2>> &table, double kelvin);
// The Stefan-Boltzmann constant in a study's units, per area and K^4: exact in
// the SI, 5.670374419e-8 W/(m2 K4).
double stefanBoltzmann(Units units);
// "mW/(mm^2 K)" or "W/(m^2 K)": a film's coefficient, a contact's conductance.
QString conductanceUnit(Units units);
// The study file's word for them, "mm-N-s" or "m-N-s": results.json's "units".
QString unitsName(Units units);
// The provenance line every results file carries (docs/specs/results-v1.md): VTK
// has no place for a field's unit, and 0.15 may be mm or m. "units: mm-N-s
// (lengths in mm, ...)"; empty for a name that is neither.
QString unitsLine(const QString &name);
// Whether something sets the step's temperature: a face held at one, a film or
// radiation. A flux or a source alone sets no level.
bool setsTemperature(const AnalysisStep &step);
// The step with its loads as they are at a time: a table's value then as the
// load's own.
AnalysisStep loadsAt(const AnalysisStep &step, double time);
// What a table says at a time; `without` for an empty one.
double valueOverTime(const ShareOverTime &table, double time, double without);
// Whether a step is made of the part's modes: a frequency response or a response over time.
bool ofModes(const AnalysisStep &step);
// How a response over time goes: steps that fit a whole number of times between
// the times kept, none longer than asked. ccx's modes are exact between them
// whatever their length, but it takes the loads as straight from one to the next,
// and runs past the end when they do not fit.
struct FittedSteps {
    double length = 0;  // s
    int perKept = 1;
};
FittedSteps fittedSteps(const OverTime &over);
// The least and the most of a table, or `value` twice without one.
std::array<double, 2> spanOf(const ShareOverTime &table, double value);
// A heat step may go without one over time: heat put in warms it as it goes.
bool hasHeat(const AnalysisStep &step);

struct Setup {
    Units units = Units::MillimetreNewtonSecond;
    std::vector<Group> groups;
    std::vector<Material> materials;
    std::map<QString, QString> assign;  // group of solids -> material
    std::map<QString, Orientation> orientations;  // group of solids -> how its material is turned, where said (4.3)
    std::map<QString, Mapped> mapped;             // group of solids -> values place by place from a file (4.3)
    std::vector<Support> supports;      // from the start
    std::vector<AnalysisStep> steps;
    std::vector<Contact> contacts;
    QString quickLook;  // how it was made coarse, if it is a quick look (core/QuickLook); else empty

    const Group *group(const QString &name) const;
    const Material *material(const QString &name) const;
    // How the material of a group is turned: as the study says, or else as the model's x, y and z.
    Orientation orientationOf(const QString &group) const;
};

// Whether its first step tightens bolts.
bool tightensBolts(const Setup &setup);

// Reads and checks "setup". On a fault, an empty set-up and *error saying
// what and where ("steps[0].loads[1]: no group \"Top\"").
Setup readSetup(const QJsonObject &setup, QString *error);

// Whether the steps have the loads they need: one anywhere, or a step of
// natural frequencies, which takes none.
bool loadsSet(const Setup &setup);
// An electric field's or current's step, or a magnetic field's, which a current makes; and whether something drives it: two
// potentials, or a current and a potential it leaves by.
bool isElectric(const AnalysisStep &step);
bool isElectric(const Setup &setup);
bool isAcoustic(const Setup &setup);
// "an electric field", "a magnetic field": a kind of step in a sentence.
QString withArticle(const QString &kind);
bool isMagnetic(const Setup &setup);
// Whether a group of faces may be given its current: an electric current's, a magnetic field's.
bool takesCurrent(const AnalysisStep &step);
// Of piezoelectric ceramic: under a voltage or a load, or its resonances.
bool isPiezo(const AnalysisStep &step);
bool isPiezo(const Setup &setup);
// One of openCFS's, the only step of its study: electric, acoustic or piezoelectric.
bool byOpenCfs(const AnalysisStep &step);
bool byOpenCfs(const Setup &setup);
bool electricDriven(const AnalysisStep &step);

// A name as a solver tells names apart: upper case, and every mark but a
// letter, digit, "-" or "." made "_" ("Pulled grip" and "pulled,grip" are
// both PULLED_GRIP). At least as coarse as every name a writer makes from a
// study's (a CalculiX set or material, a file in a job), so two names with
// different keys are never written alike. readSetup refuses two groups or
// two materials with one key.
QString nameKey(const QString &name);

// A text on one line: line ends and other control characters are spaces. What
// a study says goes into a deck's or a case's comments through this: a line
// end in a material's name ended the comment, and what followed it was read
// as OpenFOAM's own input, which can run programs (review 2026-12-26).
QString oneLine(const QString &text);

// What is wrong with a region of space meshed at its own size (study
// spec 2.1, "regions"): shape "box" (at: x0, y0, z0, x1, y1, z1, each
// first below its second) or "ball" (at: x, y, z, r above 0), size above
// 0. Empty when nothing is. size NaN: not given.
QString regionProblem(const QString &shape, const std::vector<double> &at, double size);

// A GridForge mesh step's parameters as the mesher takes them: its
// "refine" (a group of faces -> its largest element there, study spec
// 2.1) turned into "faceSizes", [[face, size], ...] by face, the smaller
// size where groups share a face; and "apart" when the set-up has contact,
// which needs the touching solids meshed apart. On a fault, an empty
// object and *error.
QJsonObject meshParameters(const QJsonObject &parameters, const Setup &setup, QString *error);

// Whether a material given to a part has limits.
bool hasLimits(const Setup &setup);
// Said by a solve that holds nothing against them; empty where there are none.
QString limitsNotLookedAt(const Setup &setup);

// A value of the stiffness at a density: its table's, straight between the rows and held
// beyond; the material's own where it has no table.
double valueAtDensity(const Material &m, const QString &key, double density);

// The groups given a material that hold a solid of this one's.
QStringList materialGroupsOf(const Setup &setup, const QString &group);

} // namespace gf::core
