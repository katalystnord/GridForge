#pragma once

// A group's Properties form (homework 3b, 2026-12-15, out of the window):
// its name changed wherever the study uses it, or the group deleted if
// nothing does; a finer mesh on its faces; and, after a new geometry, its
// faces followed to their new numbers or kept as they are (study spec
// 4.2). Each button edits the study itself and says what it did
// (edited) or why it could not (problem); the window says it and opens
// the study again.

#include "core/StudyEdit.h"

#include <QString>
#include <QWidget>

#include <map>
#include <vector>

namespace gf::gui {

// "face 3" or "faces 1, 4": a group's faces in words.
QString facesText(const std::vector<int> &faces);
// "solid 1", "solids 1, 2".
QString solidsText(const std::vector<int> &solids);

class GroupForm : public QWidget
{
    Q_OBJECT
public:
    struct Context {
        QString folder;          // the study's
        QString group;           // its name
        std::vector<int> faces;  // its faces, as the study has them
        std::vector<int> solids; // its solids
        // A finer mesh offered (a mesh step GridForge's or Gmsh's, the
        // group of faces): its size now, if set, in the study's length.
        bool finerShown = false;
        QString unit = "mm";
        double finer = 0;
        // Its faces not those it was made on (mesh::faceChange), empty if
        // they are; the faces found numbered anew (mesh::followFaces), and
        // whether any were not found.
        QString changed;
        std::map<int, int> moved;
        bool lostAny = false;
        // The faces' signatures as the geometry has them now, kept when
        // asked to keep them.
        std::map<int, core::FaceSignature> signatures;
    };

    explicit GroupForm(const Context &context, QWidget *parent = nullptr);

signals:
    // The study changed: `message` to say, and the tree row to select once
    // it is opened again ("group:<name>"; empty for none).
    void edited(const QString &message, const QString &selectKey);
    void problem(const QString &message);

private:
    Context m_context;
};

} // namespace gf::gui
