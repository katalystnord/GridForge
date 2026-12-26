// Undo and Redo for a study: what study.json held before and after each
// change, told apart as the window reads the file again, so that every change is
// one step, whatever made it (a form, a deletion, a refinement's added steps, the
// file edited by hand and reloaded). FreeCAD's transactions are the model: a
// step is named, and what is only seen (the camera, what is selected) is none.
// Runs and the files brought in are never touched; no files are read or written
// here.
#pragma once

#include <QByteArray>
#include <QString>

#include <optional>
#include <vector>

namespace gf::core {

struct Study;

class StudyHistory {
public:
    // The study in `folder` was read and its file holds `file`: the first
    // time, or of another folder, where its history begins; else, if it is not
    // what it was, a step called `words`, and what was undone is forgotten.
    void read(const QString &folder, const QByteArray &file, const QString &words);

    // The step that would be undone or done again, in its words; empty: none.
    QString undoWords() const;
    QString redoWords() const;

    // What the file is to hold after it. The caller writes it, and takes it
    // back with the other one if it cannot.
    std::optional<QByteArray> undo();
    std::optional<QByteArray> redo();

    // What the file held when it was last read, or was to hold after undo or
    // redo: anything else in it now was put there by someone else.
    const QByteArray &now() const { return m_now; }

    static constexpr size_t kMostSteps = 100;

private:
    struct Step {
        QByteArray before, after;
        QString words;
    };
    QString m_folder;
    QByteArray m_now;
    std::vector<Step> m_steps;
    size_t m_done = 0;  // of m_steps, those not undone
};

// What changed from one to the other, in a few words, as the tree names its
// items: "Force: Right added", "Steel changed", "Fixed: Left removed, and 2
// more". "the set-up" where the tree shows no difference.
QString changeWords(const Study &before, const Study &after);

} // namespace gf::core
