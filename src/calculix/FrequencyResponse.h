#pragma once

// A part shaken by loads that come and go, over a range of frequencies (study
// spec 4.12). ccx gives each frequency's displacements and stresses as two
// parts a quarter of a turn apart (DISP and DISPI, STRESS and STRESSI): what
// moves is R cos(wt) - I sin(wt). Neither alone is what the part goes through:
// at a resonance the first is next to nothing. What the cycle reaches is
// worked out here, exactly: the square of a length, and of a von Mises stress,
// is a sum of squares in the components, so over the cycle it swings about a
// mean at twice the frequency.

#include "calculix/FrdReader.h"
#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/TimeTable.h"

#include <QString>
#include <QStringList>

#include <array>
#include <optional>
#include <vector>

class vtkUnstructuredGrid;

namespace gf::calculix {

// The largest of |R cos t - I sin t| over the cycle, from R.R, I.I and R.I.
double largestInCycle(double rr, double ii, double ri);
// The t at which it is reached (or half a cycle from it).
double largestAt(double rr, double ii, double ri);

// Adds what the cycle reaches to a grid with both parts of either: the names
// core/Stress.h gives them. False if the grid has neither.
bool addCycle(vtkUnstructuredGrid *grid);

// The natural frequencies ccx lists in its .dat, in Hz, the lowest first. Empty,
// and *error saying why, for a file that has none.
std::vector<double> naturalFrequencies(const QString &dat, QString *error);

// Which of the modes found lie in the step's range, counted from 0. All of them
// without a range, and where none does: `note` says so then, and where the modes
// asked for end below the range's end, for ccx looks from the lowest up.
std::vector<size_t> modesInRange(const std::vector<double> &found, const gf::core::AnalysisStep &step, QString *note);

// How much of the part's mass each mode moves along x, y and z: ccx's effective
// modal mass over its total, 0 to 1, a mode each, the lowest first. Empty where the
// .dat has none, or not one for every mode.
std::vector<std::array<double, 3>> modeMasses(const QString &dat);
// In words, a mode each and all of them together ("the 6 modes together move 90 %
// of the mass along x, ..."); what is under 1 % left out.
QString modeWords(const std::array<double, 3> &shares);
QString modesTogether(const std::vector<std::array<double, 3>> &modes);

// What to say of a loaded part's natural frequencies where the loads before
// them have buckled it already: ccx gives such a mode 0 Hz, and an imaginary
// part in its .dat. Empty where none has, or the step has no preload.
QStringList buckledNotes(const QString &dat, const gf::core::Setup &setup);

// What to say of a buckling step's factors: one below zero is no answer (ccx 2.24 looks
// for the largest, and gives some huge one that changes with the load), and a ccx
// without GridForge's repairs misses those below 1.
QStringList factorNotes(const gf::core::ResultsSeries &results, const gf::core::Setup &setup, bool repaired);

// A loaded part shaken: ccx's file holds the loads' own step and the modes first, and
// its time runs on from the loads'. Only what follows the modes is the swing, its times
// counted from the shaking's start.
void keepWhatFollowsTheModes(FrdFile &frd);
void timesFromTheShaking(gf::core::ResultsSeries &series, const gf::core::OverTime &over);

// The most any point moves, and the largest von Mises stress, at each frequency:
// the frequencies first. Empty for results that are no frequency response.
gf::core::TimeTable responseTable(const gf::core::ResultsSeries &series, const gf::core::Setup &setup);

// The largest acceleration any point goes through at each frequency, in g, as a gauge on the part
// reads it: with that of what the part stands on, where gravity shakes it. Empty without
// displacements, and where gravity acts on some solids alone, which is no shaken base.
std::vector<double> largestAccelerations(const gf::core::ResultsSeries &series, const gf::core::Setup &setup);

// Shaken at random (a gravity load's spectrum, study spec 4.12): the root mean square of
// what the part does, each size's mean square being its square for 1 g times the
// spectrum, summed over the frequencies; between two of them both go straight on scales of tens.
// The von Mises stress is Segalman's: its square is a sum of products, so it needs no
// guess of how the components go together. Adds a time point named "random, 1 sigma" to
// the series; `floor` is the spectrum's own, g. None for a step without a spectrum.
struct RandomSizes {
    double floor = 0, displacement = 0, vonMises = 0, acceleration = 0;  // the largest anywhere
};
std::optional<RandomSizes> addRandom(gf::core::ResultsSeries &series, const gf::core::Setup &setup);
// The sum of heights times a spectrum, over the frequencies the heights are at.
double underSpectrum(const std::vector<double> &hz, const std::vector<double> &heights, const std::vector<std::array<double, 2>> &spectrum);

// What a reader must be told before trusting it: too few modes found for the
// range asked. Empty when there is nothing to say.
QStringList responseNotes(const std::vector<double> &natural, const gf::core::AnalysisStep &step);

// A step damped by its mass and stiffness: the modes that get more than a tenth of
// critical by it, where such a law is no longer relied on (Abaqus' guide).
QStringList dampingNotes(const std::vector<double> &natural, const gf::core::AnalysisStep &step);

// A response over time (study spec 4.13): the most any point has moved and the
// largest von Mises stress at each time kept, the times first. Empty for others.
gf::core::TimeTable swingTable(const gf::core::ResultsSeries &series, const gf::core::Setup &setup);

// What a reader must be told before trusting its largest: the times kept are too
// far apart to catch a swing, or it is still growing at the end.
QStringList swingNotes(const std::vector<double> &natural, const gf::core::TimeTable &table, const gf::core::AnalysisStep &step);

} // namespace gf::calculix
