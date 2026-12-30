#pragma once

// A part's values place by place, looked at before a solve: each element in the
// color of what it takes from the file, by the reading the solve uses
// (core::withMapped), so what is seen is what is solved. Its density, each value its
// material's tables give by that, and its material's X and Y as sticks, colored
// by how far each lies off the middle one. Inside too: cut across x, y or z.
// No widgets: tested without a display.

#include "gui/ResultsFile.h"

#include "core/ResultsSeries.h"
#include "core/Setup.h"

namespace gf::gui {

struct MappedLook {
    QString group, error;  // error: why there is nothing to see
    QStringList notes;     // what reading the file said
    struct Shown {
        QString key;                                // "Density", "YoungsModulus", ..., "X" or "Y"
        std::vector<double> values;                 // one to an element; NaN: the file has none there
        std::vector<std::array<double, 3>> ways;    // of X or Y: its direction; the values are degrees off `middle`
        std::array<double, 3> middle{};             // the line they lie along the most
    };
    std::vector<Shown> shown;
    vtkSmartPointer<vtkUnstructuredGrid> part;                 // its elements alone
    vtkSmartPointer<vtkPolyData> outside, edges, outline;      // `outside`: with "element", its number in `part`
    const Shown *find(const QString &key) const;
};

// Read and measured: for a worker, on a large part. The mesh has the groups' sets.
MappedLook lookAtPart(const core::ResultsSeries &mesh, const core::Setup &setup, const QString &group, const QString &studyDir);

// Drawn: `key` one of those shown; cut across `cut.axis` where `cut.shown`, the part faint around it.
ResultsFrame mappedFrame(const MappedLook &look, const QString &key, const SliceAsk &cut);

struct MappedWords {
    QString title, caption;
};
MappedWords mappedWords(const MappedLook &look, const core::Setup &setup, const ResultsFrame &frame);

} // namespace gf::gui
