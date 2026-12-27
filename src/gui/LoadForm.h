#pragma once

// The Properties form for a support or a load on a group of faces, laid
// out from the precedents (docs/survey/loads-and-supports.md):
//
//   Support   [Fixed] [Per direction] [Symmetry] [Elastic]
//   Load      [Move] [Force] [Pressure]
//   Heat      [Temperature] [Heat flux] [Film]  (a heat or thermal stress step's)
//   Where     From the start, in every step | In step Pull | ...
//   Direction [Normal] [X] [Y] [Z] [Edge] [Components]  [Flip]
//             (Edge: the view waits for an edge to be clicked)
//             +z                       (what it comes to, in words)
//   Size      2 mm                      (a force: "N, total, spread over the faces by area")
//   Over time Always the same | By a table  (heat's, in a step over time)
//   Others    free | held               (a move only)
//   [Apply] [Delete]
//
// An axis button clicked again turns the direction round, as Altair
// Inspire's do; Flip does the same for any direction. The form holds a
// core::LoadChoice; the window writes it (core::entryOf, addItem).

#include "core/LoadChoice.h"

#include <QStringList>
#include <QWidget>

#include <functional>
#include <optional>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

namespace gf::gui {

class ShareView;

class LoadForm : public QWidget
{
    Q_OBJECT
public:
    struct Context {
        QString length = "mm", force = "N", stress = "MPa";
        QStringList steps;  // the analysis steps' names
        bool placed = false;  // its place was chosen by hand already
        // Heat's loads offered (a heat or a thermal stress step), and the
        // supports and forces with them (not in a heat step).
        bool heat = false, mechanical = true;
        bool piezo = false;   // a piezoelectric step: no more than it takes (study spec 4.20)
        bool shaken = false;  // a frequency response: nothing is moved by a given distance
        bool overTime = false;  // the step's: heat's values may change
        bool lags = false;      // a frequency response: a load may come behind the others
        bool shares = false;    // a response over time: a force and a pressure may come and go
        std::array<double, 2> range{};  // a frequency response's, Hz: its loads may change over it
        QStringList cavities;   // the step's, by name, to radiate in
        QString power = "mW";
        // The group's faces' outward normal, measured on the mesh; none,
        // with *problem, if they have no one normal.
        std::function<std::optional<gf::core::Vec3>(QString *problem)> normal;
        // The solids the faces are of, in words ("solid 1"), for a heat
        // source; empty if the mesh does not say.
        QString solids;
        int firstFace = 0;  // named in "outward normal of face <n>"
        // A straight edge's direction, measured on the mesh; none, with
        // *problem, if it is curved or not there.
        std::function<std::optional<gf::core::Vec3>(int edge, QString *problem)> edge;
        bool editing = false;
    };

    // Shows `start`, placed at `place` ("supports" or "step:<i>").
    LoadForm(const Context &context, const gf::core::LoadChoice &start, const QString &place,
             QWidget *parent = nullptr);

    // The choice as the form now stands, the group left as given.
    gf::core::LoadChoice choice() const;
    QString place() const;
    // Why the choice cannot be written as it stands ("the size is not a
    // number"); empty if it can.
    QString problem() const;

    // The edge picked in the view for a direction along it.
    void setEdge(int edge);
    // The mesh was made: the direction measured on it, said anew.
    void meshChanged() { showDirection(); }
    // What another form of new faces was given, kept as one more is picked.
    void takeFrom(const LoadForm &other);
    // Whether something is chosen or typed that Apply would write.
    bool pending() const;
    // Whether Edge is the direction chosen (an edge still wanted or given).
    bool wantsEdge() const;

signals:
    void applyClicked();
    void refused(const QString &why);  // rows pasted that are no table
    void removeClicked();
    // Edge chosen: the window is to let an edge be picked in the view.
    void edgeWanted();
    void placeChosen(const QString &place);  // by hand

private:
    void showKind();
    void showDirection();
    void changed();
    gf::core::LoadChoice::Kind kind() const;

    Context m_context;
    gf::core::LoadChoice m_choice;  // what the form started from, for its group and edge
    QButtonGroup *m_kinds = nullptr;
    QButtonGroup *m_directions = nullptr;
    int m_lastDirection = -1;
    bool m_reversed = false;
    int m_edge = 0;  // the edge picked for Edge; 0 until one is
    QComboBox *m_place = nullptr;
    bool m_placeChosen = false;  // by hand: no longer follows the kind
    QWidget *m_directionRow = nullptr;
    QLabel *m_directionText = nullptr;
    QLabel *m_sizeLabel = nullptr;
    QLineEdit *m_size = nullptr;
    QLabel *m_unit = nullptr;
    QComboBox *m_per = nullptr;  // a heat source: in all, or per volume
    QComboBox *m_sees = nullptr;    // radiation: what the faces see
    QComboBox *m_cavity = nullptr;  // its cavity, by name
    QWidget *m_aroundRow = nullptr;
    QLineEdit *m_around = nullptr;  // a film: the temperature around it, degrees C
    // Over time: what a table gives, that table, and whether it repeats.
    QComboBox *m_varies = nullptr;
    ShareView *m_table = nullptr;
    QCheckBox *m_repeats = nullptr;
    bool byTable(bool around) const;  // the magnitude, or a film's surroundings
    bool byShares() const;  // a table of shares of the size above it
    void showTable();
    int m_tableFor = -1;  // the kind and the row the table was filled for
    QWidget *m_othersRow = nullptr;
    QComboBox *m_others = nullptr;
    QWidget *m_axesBox = nullptr;
    QComboBox *m_axisState[3] = {};
    QLineEdit *m_axisValue[3] = {};
    QWidget *m_forceBox = nullptr;
    QLineEdit *m_component[3] = {};
    QLabel *m_componentUnit[3] = {};
    QComboBox *m_pushes = nullptr;   // an elastic support: both ways, or pushing only
    QWidget *m_alongRow = nullptr;
    QLineEdit *m_along = nullptr;    // and its stiffness along the faces; empty: they slide freely
    QLabel *m_alongUnit = nullptr;
    QWidget *m_lagRow = nullptr;
    QLineEdit *m_lag = nullptr;      // a shaking load: degrees behind the others; empty: none
    QComboBox *m_through = nullptr;  // a force: evenly over the faces, or through a point
    QWidget *m_atBox = nullptr;
    QLineEdit *m_at[3] = {};
    QLabel *m_note = nullptr;
    QPushButton *m_apply = nullptr;
};

} // namespace gf::gui
