#pragma once

// An analysis step's Properties forms (homework 3e, 2026-12-15, out of
// the window): a new step, its name proposed and its kind explained; and a
// kept one renamed, moved among the others, or deleted with its own loads
// and supports. Each edits the study itself and says what it did (edited)
// or why not (problem); the window says it and opens the study again.

#include "core/Setup.h"

#include <QString>
#include <QStringList>
#include <QWidget>

#include <array>
#include <map>
#include <optional>

namespace gf::gui {

// The first "Step <n>" no step is named, n from one past their count.
QString proposedStepName(const QStringList &names);

class NewStepForm : public QWidget
{
    Q_OBJECT
public:
    struct Context {
        QString folder;     // the study's
        QStringList names;  // its steps', in order
    };

    explicit NewStepForm(const Context &context, QWidget *parent = nullptr);

signals:
    // The study changed: `message` to say, and the new step's tree row
    // ("step:<n>") to select once it is opened again.
    void edited(const QString &message, const QString &selectKey);
    void problem(const QString &message);

private:
    Context m_context;
};

class StepEditForm : public QWidget
{
    Q_OBJECT
public:
    struct Context {
        QString folder;  // the study's
        int index = 0;   // the step's place among them, from 0
        int count = 1;   // how many steps the study has
        QString name;
        int loads = 0, supports = 0;  // its own
        double gravity = 0;   // 1 g, for a step that takes it; 0: it takes none
        bool shaken = false;  // a frequency response or a response over time
        bool spins = false;   // it takes a spin
        std::map<int, double> damping;  // of single modes, a share of critical; when shaken
        std::optional<core::DampingLaw> law;  // or by the mass and the stiffness
        bool starts = false;  // parts of it may be moving as it starts: an impact, a response over time
        QStringList solids;  // the groups that may move as it starts
        std::map<QString, std::array<double, 3>> moving;
        QString speedUnit;
    };

    explicit StepEditForm(const Context &context, QWidget *parent = nullptr);

signals:
    // The study changed: `message` to say, and the step's tree row where
    // it is now ("step:<n>"); empty once deleted.
    void edited(const QString &message, const QString &selectKey);
    void problem(const QString &message);

private:
    Context m_context;
};

} // namespace gf::gui
