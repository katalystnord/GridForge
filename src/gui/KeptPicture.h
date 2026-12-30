#pragma once

// A picture kept with its study, to be drawn again (docs/pictures-and-
// animations.md, 6): not the pixels but how they were made: the step whose
// results it shows, the field, its colors, the shape's scale, the slice, the
// eye and the size. ParaView keeps a view so, as a state file. They are in
// pictures.json beside study.json, not in it, so that keeping one never puts a
// run out of date.
//
// `GridForge --pictures STUDY` draws them all, each from its step's latest run,
// with no window; `gf-study picture` runs it.

#include "gui/Picture.h"

#include "core/Setup.h"

#include <QMap>
#include <QString>

#include <array>
#include <optional>
#include <vector>

class vtkCamera;

namespace gf::gui {

struct KeptPicture {
    QString name;     // its file's, without the ending
    QString results;  // "steps/<step>/runs/*/results/results.vtkhdf", the latest run's
    QString field;
    int k = -1;       // the time point; -1: the last, however many there are
    double deform = 0;
    SliceAsk slice;
    enum Over { AllTimes, ThisTime, Set } over = AllTimes;  // what the colors are spread over
    double from = 0, to = 0;                                // when Set, in the study's units
    bool bands = false;
    QString map;  // the color map's key (gui/ColorMap); empty: the field's usual one
    std::array<double, 3> position{0, 0, 1}, focus{0, 0, 0}, up{0, 1, 0};
    double angle = 30;
    std::optional<double> parallel;  // the scale of a parallel view
    PictureAsk ask;
};

void setEye(KeptPicture &picture, vtkCamera *camera);
void placeEye(vtkCamera *camera, const KeptPicture &picture);

// The step's results a file is of, as KeptPicture::results; empty for a file
// that is no run's of this study.
QString resultsOf(const QString &studyFolder, const QString &file);
// The latest run's file for that; empty if none is there.
QString latestOf(const QString &studyFolder, const QString &results);

// Empty when there is no pictures.json, or, with *error set, when it cannot be read.
std::vector<KeptPicture> keptPictures(const QString &studyFolder, QString *error);
// Beside those there, in place of one by the same name. A file that cannot be
// read is not written over.
bool keepPicture(const QString &studyFolder, const KeptPicture &picture, QString *error);

// What the colors are spread over in one frame, and which they are (`map`, as KeptPicture's).
ColorScale colorsOver(const ResultsFrame &frame, KeptPicture::Over over, double from, double to, bool bands, const QString &map = {});
// The words beside a frame; the time point's own in *timePoint.
FrameWords frameWords(const ResultsFile &results, const ResultsFrame &frame, const ColorScale &scale, core::Units units,
                      QString *timePoint = nullptr);
// What made a picture, for its file: never where the study lies on this computer.
QMap<QString, QString> aboutPicture(const QString &studyFolder, const QString &results, const QString &caption);

struct Drawn {
    QString name, file;  // the PNG written; empty when it was not
    QString of;          // "solve, run 3, solved by CalculiX ..."
    QString error;
};
// Every kept picture as <folder>/<name>.png.
std::vector<Drawn> drawKept(const QString &studyFolder, const QString &folder, QString *error);

} // namespace gf::gui
