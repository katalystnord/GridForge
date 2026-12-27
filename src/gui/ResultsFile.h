#pragma once

// A run's results as the window shows them: results.vtkhdf (written by the
// toolkit, core::writeVtkHdf), its time points (increments) and the fields
// it holds on the model. No widgets, so it is tested without a display.
//
// Fields offered: each point field of one component (PE, von Mises stress
// (derived)), and each of three as its magnitude ("DISP (magnitude)").
// Tensors (STRESS, TOSTRAIN) are left to ParaView, which shows them whole.

#include "core/TimeTable.h"

#include <QString>
#include <QStringList>

#include <vtkSmartPointer.h>
#include <vtkUnstructuredGrid.h>

#include <map>
#include <utility>
#include <array>
#include <vector>

#include <vtkHDFReader.h>

class vtkPolyData;

namespace gf::gui {

// One time point drawn: what reading it gives, made where it is read (a
// worker thread: the window never waits on a file, tenet 7).
// A flow's slice, as asked (docs/flow-quick-look.md): shown or not,
// across x, y or z (0, 1, 2), at a fraction of the model's extent along
// it, with the velocity's arrows on it or not.
struct SliceAsk {
    bool shown = false;
    int axis = 0;
    double fraction = 0.5;
    bool arrows = true;
};

// Of a run's natural frequencies, lowest first, the mode to show first:
// the first that bends the part. One held nowhere has up to six before it
// near 0, its free movements as a rigid body.
int firstModeShown(const std::vector<double> &frequencies);

// Where a slice across `axis` lies, `fraction` of the way along the
// bounds (xmin, xmax, ymin, ymax, zmin, zmax).
double sliceAt(const double bounds[6], int axis, double fraction);

// The arrows' grid step on a slice whose sides are `a` and `b` long:
// about 400 arrows over it, and at least five across its narrow side.
double arrowSpacing(double a, double b);

struct ResultsFrame {
    int k = -1;
    QString field;
    double deform = 0;
    // The model's outer surface at time point k, moved by the
    // displacements times deform, the field as point scalars ("shown").
    vtkSmartPointer<vtkPolyData> surface;
    // The part's outline (its sharp and boundary edges) undeformed, drawn
    // beside a deformed shape; none when the shape is not deformed.
    vtkSmartPointer<vtkPolyData> outline;
    // The mesh's edges on the surface as drawn, to show faintly over it.
    vtkSmartPointer<vtkPolyData> edges;
    std::pair<double, double> range{0, 0};  // of the field, over the whole model
    // Of the field over every time point (ResultsFile::overall): what one
    // color means the same by in all of them. A mode's is its own: its
    // size is arbitrary.
    std::pair<double, double> overall{0, 0};
    bool held = true;                       // false: this time point's step gave no such field
    bool moves = true;                      // false: nor any displacements, so it is drawn undeformed
    double length = 0;                      // the undeformed model's diagonal
    double largestDisplacement = 0;
    std::array<double, 3> largestDisplacementVector{0, 0, 0};
    // A flow's slice, when asked: the cut through the model, its field
    // as point scalars ("shown"); where it lies.
    vtkSmartPointer<vtkPolyData> slice;
    int sliceAxis = 0;
    double slicedAt = 0;
    // Its arrows, when asked: where they stand (with "velocity"), on an
    // even grid `arrowSpacing` apart, and the arrows drawn, each as long as
    // its speed over the slice's `longestSpeed` times a step.
    vtkSmartPointer<vtkPolyData> arrowBases, arrows;
    double arrowSpacing = 0, longestSpeed = 0;
};

class ResultsFile
{
public:
    ResultsFile();
    ~ResultsFile();

    // False with *error set if the file cannot be read.
    bool open(const QString &path, QString *error);
    QString path() const { return m_path; }

    int timeCount() const { return static_cast<int>(m_times.size()); }
    double time(int k) const { return m_times.at(k); }
    // What time point k is, where its time does not say ("buckling mode 1,
    // factor 10813.54"), from results.json beside the file; else empty.
    QString name(int k) const { return k < int(m_names.size()) ? m_names.at(size_t(k)) : QString(); }
    QStringList fields() const { return m_fields; }
    // How the results were made, as results.json beside the file lists it
    // (solver, source, conversions, what GridForge derived); empty if none.
    QStringList provenance() const { return m_provenance; }
    // The solver that made them, as results.json says it; empty if not.
    QString solver() const { return m_solver; }
    QString trust() const { return m_trust; }  // "solved", "derived": what the solver there did
    // results.json's own words for a trained model's prediction, a line
    // each (core::predictionWords); empty for a solve.
    QStringList prediction() const { return m_prediction; }
    // A quick look's own words for how it was made coarse; empty for a
    // study's own solve (core/QuickLook).
    QString quickLook() const { return m_quickLook; }
    // The field to show first: plastic strain, else von Mises stress, else
    // the first offered.
    QString preferredField() const;

    // The model (the file's Model block) at time point k, with the field
    // asked for as its point scalars (named "shown").
    // Moved by the displacements times `deform` (0: undeformed), as
    // ParaView's Warp By Vector; the colours are of the field all the same.
    vtkSmartPointer<vtkUnstructuredGrid> model(int k, const QString &field, double deform = 0);
    // Whether the file holds displacements to deform by.
    bool canDeform() const { return !m_displacement.isEmpty(); }
    // The largest displacement at time point k (0 if none).
    double largestDisplacement(int k);
    // The displacement of the point that moves most at time point k (0s if none).
    std::array<double, 3> largestDisplacementVector(int k);
    std::pair<double, double> range(int k, const QString &field);
    // The field's smallest and largest over every time point but the modes;
    // {0, 0} if none gave it. Read once for each field, from the file's own
    // numbers where it can be: reading each model for it took seconds.
    std::pair<double, double> overall(const QString &field);
    // Time point k read once and made ready to draw, with its sizes. Uses
    // the reader: one thread at a time. The rest of this class's const
    // accessors are fixed once open() returns, so may be read meanwhile.
    // With a flow's slice and arrows too, when asked and the results
    // hold a velocity.
    ResultsFrame frame(int k, const QString &field, double deform, const SliceAsk &slice = {});
    // Whether the results hold a velocity at the nodes ("velocity"), as
    // a flow's do: what a slice's arrows need.
    bool hasVelocity() const { return m_velocity; }
    // A flow over time, by what results.json says: its times are seconds.
    bool overTime() const { return m_overTime; }
    // What it gave at every step (results.json's "table"); empty if none.
    const core::TimeTable &table() const { return m_table; }
    // The time point to show first: the last, or a buckling's or a
    // frequency step's first mode, or where a shaken part moves most.
    int firstShown() const;

private:
    QString m_path;
    vtkSmartPointer<vtkHDFReader> m_reader;
    QString m_readerPath;  // the file m_reader holds, opened or not
    std::vector<double> m_times;  // each time point's own time
    std::vector<double> m_keys;   // the file's key for it (core::writeVtkHdf)
    std::vector<QString> m_names;
    QStringList m_provenance;
    QString m_show;  // the field results.json asks to be shown first ("show")
    QString m_solver, m_trust, m_quickLook;
    QStringList m_prediction;
    QStringList m_fields;
    QString m_displacement;  // the point field of displacements, if any
    bool m_velocity = false;
    bool m_overTime = false;
    bool m_swings = false;  // a response over time
    core::TimeTable m_table;
    bool m_torn = false;  // elements that tear away, whose nodes' values are not shown
    std::map<QString, std::pair<double, double>> m_overall;
    bool scan(const QString &field, double *lo, double *hi) const;
};

} // namespace gf::gui
