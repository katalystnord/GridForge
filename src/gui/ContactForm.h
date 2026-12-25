#pragma once

// A new contact's Properties form (homework 3c, 2026-12-15, out of the
// window): two groups of faces, and how they meet (ccx's face-to-face
// penalty contact with a stiffness, friction, or tied; or mortar, hard
// without a stiffness). Checked and added to the study by the form; it
// says what it did (edited) or why it could not (problem), and the window
// says it and opens the study again.

#include <QString>
#include <QStringList>
#include <QWidget>

namespace gf::gui {

class ContactForm : public QWidget
{
    Q_OBJECT
public:
    struct Context {
        QString folder;          // the study's
        QStringList faceGroups;  // the study's groups of faces, in order
        bool mortarFirst = false;  // ccx takes one kind in a deck: the study's first contact's
        int contactsBefore = 0;    // how many the study has: the new one's number
        QString perLength = "MPa/mm";  // pressure per length, in the study's units
        // ccx's own rule for its penalty, 50 times the first Young's
        // modulus given in the study; empty if none is.
        bool impact = false;  // its stiffness may be left to the solve
        QString proposedStiffness;
        // The study has a heat step (then every pair needs a conductance), and
        // whether that is all it has: how the faces hold each other means
        // nothing then. A thermal stress step takes tied faces only.
        bool hot = false, heatAlone = false;
        QString conductanceUnit = "mW/(mm^2 K)";
    };

    explicit ContactForm(const Context &context, QWidget *parent = nullptr);

signals:
    // The study changed: `message` to say, and the tree row to select once
    // it is opened again ("contact:<n>").
    void edited(const QString &message, const QString &selectKey);
    void problem(const QString &message);

private:
    Context m_context;
};

} // namespace gf::gui
