#pragma once

// How far a result can be trusted against the mesh (tenet 9): the same
// study solved on three meshes, each finer by the same ratio, and a value
// taken from each. Richardson extrapolation and Roache's grid convergence
// index, as the procedure of Celik et al. (2008, ASME J. Fluids Eng.
// 130(7) 078001) gives them for a constant refinement ratio r:
//
//   R  = (f2 - f1) / (f3 - f2)     f1 finest, f2 medium, f3 coarsest
//   p  = ln|(f3 - f2) / (f2 - f1)| / ln r          the apparent order
//   f0 = f1 + (f1 - f2) / (r^p - 1)                at zero element size
//   GCI = 1.25 |(f2 - f1) / f1| / (r^p - 1)        the finest mesh's band
//
// 0 < R < 1 converges steadily, -1 < R < 0 oscillates, R > 1 (or R < -1)
// moves away: meshes too coarse yet to tell, or a value that grows without
// end as the mesh is refined (a peak stress at a sharp corner, or under a
// load on an edge or a point), which has no converged value. Unless both moves are under 0.5 % of
// the value (Scattered, GridForge's own limit): a peak read at a node moves
// that much with where the nodes fall, and such growth is far larger (at a
// square inner corner about h^-0.45, 20 % for elements 1.5 times smaller).

#include <QJsonObject>
#include <QString>

#include <vector>

namespace gf::core {

struct Convergence {
    enum class Kind { Converging, Irregular, Oscillating, Climbing, Diverging, Unchanged, Scattered, TooAlike } kind = Kind::Unchanged;
    double ratio = 0;         // R
    double order = 0;         // p, when converging; or climbing (0 where none above 0 fits)
    double extrapolated = 0;  // f0, when converging
    double band = 0;          // the finest mesh's GCI, a fraction, when converging
    bool held = false;        // the order was above kMostOrder: the band is by 2, times 3 for 1.25
    // Whether the value settles as the mesh is refined.
    // One found to converge faster than the elements can (`held`) only does
    // if its wide band is small all the same.
    bool settles() const
    {
        return (kind == Kind::Converging && (!held || band < 0.05)) || kind == Kind::Unchanged || kind == Kind::Scattered;
    }
};

// From the three values, coarsest first, and the ratios between the
// meshes' element sizes (> 1): coarse to medium, then medium to fine.
// With the two ratios equal, the formulas above; with them unequal, as
// meshes give them, the order is the root of
//   (f3 - f2) / (f2 - f1) = r21^p (r32^p - 1) / (r21^p - 1),
// which is f = f0 + C h^p written for h1 = 1, h2 = r21, h3 = r21 r32
// (and the formula above when they are equal), and the rest uses r21.
// Irregular where it would take an order above 10. Climbing, which is not
// converging, under kLeastOrder: the moves hardly shrink, as a sharp corner's
// peak does on its way up, and what they would add up to is no answer
// (David, 2026-12-24; the least order that Eca and Hoekstra's procedure
// trusts, J. Comput. Phys. 262, 2014, as arXiv 2611.18763 gives it).
constexpr double kLeastOrder = 0.5;
// A higher order than the elements' own is a chance of three values, not a
// rate: a plate's hole at order 7.3 was "within 1.1 %" of an answer 11.5 %
// away (review 2026-12-26). More than a tenth above 2, the band takes the order
// as 2 and the factor of safety 3 in place of 1.25, as Roache has it for an
// order not confirmed.
constexpr double kMostOrder = 2.2;
// TooAlike: meshes whose element sizes differ by less than this tell nothing,
// whatever their values do ("a minimum of r >= 1.1", NASA's NPARC tutorial,
// www.grc.nasa.gov/www/wind/valid/tutorial/spatconv.html).
constexpr double kLeastRatio = 1.1;
Convergence convergence(double coarse, double medium, double fine, double rCoarse, double rFine);

// The ratio between two meshes' element sizes, from their element counts
// over the same volume: h as (volume / elements)^(1/3), as NASA's NPARC
// tutorial and Celik et al. take it for unstructured meshes.
double refinementRatio(double coarseElements, double fineElements);

// The verdict in words: "largest displacement: 1.2345 mm on the finest
// mesh; converging (order 1.9), 1.2391 mm at zero element size, the
// finest mesh within 0.42 % of it". `ofAFlow`: the advice for a value that
// does not converge is a flow's, not a stress's.
QString convergenceWords(const QString &quantity, const QString &unit, double coarse, double medium, double fine,
                         double rCoarse, double rFine, bool ofAFlow = false);

// What a convergence check compares, from a results file as GridForge
// writes it (core::writeVtkHdf): at its last time point, the largest
// displacement (its magnitude) and the largest von Mises stress. -1 where
// the file holds no such field; error set if it cannot be read.
struct ResultPeaks {
    double displacement = -1;
    double vonMises = -1;
    double temperatures = -1;  // the hottest node less the coldest, K
    QString error;
};
ResultPeaks resultPeaks(const QString &path);

// A study (study.json) meshed finer by `by` throughout, for a convergence
// check: each mesh step's `finer` times it, and its wall layers' first
// thickness over it (`finer` leaves the layers as asked, and a mesh
// refined everywhere but in its layers is not evenly refined). A turbulent
// flow's layers stay: its wall law wants the thickness they have.
QJsonObject finerStudy(QJsonObject study, double by);

// What a flow's convergence check compares, from its results.json: the
// pressure drop, and the size of the force on each group of walls (study
// spec, "flow"). Empty, and *error, for no flow, or for one whose
// iterations had not converged: what is left of them would be taken for
// the mesh's.
struct FlowValue {
    QString quantity, unit;
    double value = 0;
};
std::vector<FlowValue> flowValues(const QJsonObject &results, QString *error);

// How a turbulent flow's mesh sat at each group of walls, from its
// results.json: "y+ 34 on Wall (29.6 to 61.2)", the average and the range.
// Meshes on different sides of the wall law are not one series. Empty where
// none is given.
QString wallDistanceWords(const QJsonObject &results);

// Where a study's check against its mesh is kept: a folder beside the
// study's, "<study>-mesh-check" (gf-study converge STUDY -o it).
QString meshCheckFolder(const QString &studyFolder);

// What a study's results come from, as one fingerprint: its set-up and
// steps, and the contents of the geometry, cards and curves they name.
QString studyFingerprint(const QString &folder, const QJsonObject &study);

// A study's last check, as gf-study converge wrote it (convergence.json).
struct MeshCheck {
    struct Verdict {
        QString words;
        bool settles = false;
    };
    std::vector<Verdict> verdicts;  // none: never checked
    bool current = false;           // of the study as it is now, by its fingerprint
};
MeshCheck readMeshCheck(const QString &studyFolder);

} // namespace gf::core
