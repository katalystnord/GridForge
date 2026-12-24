#pragma once

// What each face of a cavity sees of the others, by ccx, mended before it
// solves with it. ccx looks from the middle of flat triangles, and closes a
// cavity by scaling each face's row to 1 by itself: what one face gives another
// is then not what that one takes. A ball inside a sphere, 2000 mW made in it:
// 2055 to 2329 mW arrived, by the mesh (ccx 2.23, docs/heat.md). So ccx writes
// its factors in a run of its own (*VIEWFACTOR, WRITE ONLY), they are fitted
// here, and it solves with those (*VIEWFACTOR, READ).
//
// The file (ccx's writeview.f): four Fortran records, each between two counts
// of its bytes: ccx's version, 80 letters; each face's view of itself; of the
// others, below the diagonal column by column and then the mirror of each; and
// what it sees past them all. The faces are those of cavityFaces, in its order;
// pairs in different cavities are not in it.

#include <QByteArray>
#include <QString>

#include <vector>

namespace gf::calculix {

struct CavityFace {
    long long element = 0;  // its number in the deck
    int side = 0;           // ccx's
    int cavity = 0;         // from 1, in the order the step first names them
    double area = 0;        // on its curved shape, as ccx sums it
};

struct ViewFactors {
    QByteArray version;
    std::vector<double> self, others, beyond;
};

// Empty with *error for a file that is not one, or not of so many faces.
ViewFactors readViewFactors(const QString &path, const std::vector<CavityFace> &faces, QString *error);
bool writeViewFactors(const ViewFactors &views, const QString &path, QString *error);

struct FittedViews {
    double seen = 0;    // how much of all round a cavity's faces saw of each other, by area, before
    int rounds = 0;     // 0: only made alike both ways (an open cavity)
    bool fits = true;   // false: no fit was found; its factors are left alike both ways only
};
// Each pair made alike both ways, area times factor (what one gives is what the
// other takes), and in a closed cavity all scaled together until every face
// sees 1 in all: the symmetric scaling F = D S D. closed[k]: cavity k + 1. One
// answer for each cavity.
std::vector<FittedViews> fitViewFactors(ViewFactors &views, const std::vector<CavityFace> &faces, const std::vector<bool> &closed);

} // namespace gf::calculix
