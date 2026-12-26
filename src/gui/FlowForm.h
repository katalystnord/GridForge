#pragma once

// The Properties form for a flow's condition on a group of faces (study
// spec 4.10), in place of the load form when the study is a flow:
//
//   Flow      [Inlet] [Outlet] [Symmetry]
//   Given by  [Speed v]             (an inlet: or its total pressure)
//   Speed     10 mm/s               (into the fluid, along the faces' normal)
//   Over time [Always all of it v]  (an inlet of a flow over time: or a table)
//   Pressure  0 MPa                 (an outlet: the static pressure there)
//   [Apply] [Delete]
//
// Every face given none of these is a wall, the fluid still on it.

#include <QJsonObject>
#include <QWidget>

class QButtonGroup;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace gf::gui {

class ShareView;

class FlowForm : public QWidget
{
    Q_OBJECT
public:
    enum Kind { Inlet = 0, Outlet = 1, Symmetry = 2 };
    struct Start {
        int kind = -1;  // none chosen yet, for new faces
        double value = 0;
        bool byPressure = false;  // an inlet's value is its total pressure
        bool developed = false;   // or its mean speed, fully developed
        bool editing = false;
        QString length = "mm", stress = "MPa";
        bool overTime = false;   // the step is a flow over time
        bool turbulent = false;  // the step has a turbulence model
        double intensity = 0.05;
        QJsonObject was;  // the entry, for what the form does not show
    };
    FlowForm(const Start &start, QWidget *parent = nullptr);

    // The entry study.json holds for the choice on `group`; empty, with
    // *problem, if it cannot be written as it stands.
    QJsonObject entry(const QString &group, QString *problem) const;

    // What another form of new faces was given, kept as one more is picked.
    void takeFrom(const FlowForm &other);
    // Whether something is chosen or typed that Apply would write.
    bool pending() const;

signals:
    void applyClicked();
    void removeClicked();
    void refused(const QString &why);  // rows that could not be pasted

private:
    void showKind();

    Start m_start;
    QButtonGroup *m_kinds = nullptr;
    bool byPressure() const;  // an inlet, by its total pressure
    bool m_wasPressure = false;
    QComboBox *m_given = nullptr;
    QLabel *m_givenLabel = nullptr;
    QLabel *m_valueLabel = nullptr, *m_unit = nullptr, *m_note = nullptr;
    QLineEdit *m_value = nullptr;
    QComboBox *m_varies = nullptr;
    QLabel *m_variesLabel = nullptr;
    ShareView *m_share = nullptr;
    QWidget *m_valueRow = nullptr, *m_intensityRow = nullptr;
    QLabel *m_intensityLabel = nullptr;
    QLineEdit *m_intensity = nullptr;
    QPushButton *m_apply = nullptr;
};

} // namespace gf::gui
