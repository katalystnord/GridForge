// Undo and Redo for a study (core/StudyHistory): each change of its file one
// step, whatever made it, named as the tree names what changed.

#include "core/Study.h"
#include "core/StudyEdit.h"
#include "core/StudyHistory.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>

using namespace gf::core;

namespace {

int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            ++failures; \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
        } \
    } while (0)

void each_change_is_a_step_back_and_forth()
{
    StudyHistory h;
    CHECK(h.undoWords().isEmpty() && h.redoWords().isEmpty() && !h.undo() && !h.redo());
    h.read("a", "1", "opened");
    CHECK(h.undoWords().isEmpty());
    h.read("a", "1", "the same");  // read again, nothing changed
    CHECK(h.undoWords().isEmpty());
    h.read("a", "2", "two");
    h.read("a", "3", "three");
    CHECK(h.undoWords() == "three" && h.undo() == QByteArray("2"));
    h.read("a", "2", "written and read");  // the window's own reading after it
    CHECK(h.undoWords() == "two" && h.redoWords() == "three");
    CHECK(h.undo() == QByteArray("1") && h.undoWords().isEmpty() && !h.undo());
    CHECK(h.redo() == QByteArray("2") && h.redo() == QByteArray("3") && !h.redo() && h.now() == "3");
}

void a_change_after_an_undo_forgets_what_was_undone()
{
    StudyHistory h;
    h.read("a", "1", {});
    h.read("a", "2", "two");
    h.undo();
    h.read("a", "4", "four");
    CHECK(h.redoWords().isEmpty() && h.undoWords() == "four" && h.undo() == QByteArray("1"));
    CHECK(h.undoWords().isEmpty());  // back at the start: the step undone is not under it
}

void another_study_begins_its_own()
{
    StudyHistory h;
    h.read("a", "1", {});
    h.read("a", "2", "two");
    h.read("b", "9", "opened");
    CHECK(h.undoWords().isEmpty() && !h.undo());
}

void it_holds_so_many_steps_and_no_more()
{
    StudyHistory h;
    for (int k = 0; k <= int(StudyHistory::kMostSteps) + 5; ++k)
        h.read("a", QByteArray::number(k), "s");
    size_t back = 0;
    QByteArray last;
    while (const auto b = h.undo()) {
        last = *b;
        ++back;
    }
    CHECK(back == StudyHistory::kMostSteps && last == "5");
}

void a_change_is_named_as_the_tree_names_it()
{
    QTemporaryDir dir;
    for (const char *f : {"study.json", "box.step"})
        CHECK(QFile::copy(QString(GF_FIXTURES) + "/studies/box-tension/" + f, dir.filePath(f)));
    QString error;
    const Study first = readStudy(dir.path(), &error);
    CHECK(error.isEmpty() && changeWords(first, first) == "the set-up");
    CHECK(removeItem(dir.path(), "load:0:0", &error));
    const Study without = readStudy(dir.path(), &error);
    const QString removed = changeWords(first, without), added = changeWords(without, first);
    CHECK(removed.endsWith(" removed") && added.endsWith(" added"));
    CHECK(removed.section(" removed", 0, 0) == added.section(" added", 0, 0) && removed.contains("Displacement"));
    CHECK(editStudy(dir.path(), "mesh:mesh", {{{"maxSize", 7}}}, &error));
    const QString changed = changeWords(without, readStudy(dir.path(), &error));
    if (!changed.endsWith(" changed") || !removed.contains("Displacement"))
        std::printf("  %s | %s | %s\n", qPrintable(removed), qPrintable(changed), qPrintable(error));
    CHECK(changed.endsWith(" changed") && !changed.contains("more"));
}

} // namespace

int main()
{
    each_change_is_a_step_back_and_forth();
    a_change_after_an_undo_forgets_what_was_undone();
    another_study_begins_its_own();
    it_holds_so_many_steps_and_no_more();
    a_change_is_named_as_the_tree_names_it();
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
