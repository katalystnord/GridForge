#pragma once

// A comparison with a test's Properties form (homework 3d, 2026-12-15,
// out of the window): the test's curve (TenSense's .vtp), the group of
// faces the force acts on, the extensometer's two points and the model's
// share of the test piece. A new one kept in the study, a kept one changed
// or taken out, by the form; it says what it did (edited) or why not
// (problem). The window says it, opens the study again, and runs a kept
// or changed comparison on the results there are.

#include <QString>
#include <QStringList>
#include <QWidget>

namespace gf::gui {

class CompareForm : public QWidget
{
    Q_OBJECT
public:
    struct Context {
        QString folder;          // the study's
        QStringList faceGroups;  // the study's groups of faces, in order
        // A kept comparison's (kind "compare"): its step's id, its curve's
        // file, and its parameters. Empty id for a new one.
        QString id;
        QString file;
        QString forceOn;
        QString gaugeFrom, gaugeTo;  // "x, y, z"
        int modelShare = 1;
    };

    explicit CompareForm(const Context &context, QWidget *parent = nullptr);

signals:
    // The study changed: `message` to say, and the tree row to select once
    // it is opened again ("compare:<id>" for one kept or changed, which
    // the window then runs; empty once taken out).
    void edited(const QString &message, const QString &selectKey);
    void problem(const QString &message);

private:
    Context m_context;
};

} // namespace gf::gui
