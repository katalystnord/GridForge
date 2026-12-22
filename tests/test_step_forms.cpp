// gui/StepForms: an analysis step's Properties forms, apart from the
// window: a new step (its name proposed, its kind explained) and a kept
// one renamed, moved among the others or deleted with its own loads.
// Qt's offscreen platform.

#include "gui/StepForms.h"
#include "box_study.h"
#include "core/StudyEdit.h"

#include <QApplication>
#include <QComboBox>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::gui;

namespace {

int failures = 0;
std::vector<std::pair<const char *, std::function<void()>>> &cases()
{
    static std::vector<std::pair<const char *, std::function<void()>>> c;
    return c;
}
struct Register {
    Register(const char *n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};
#define CASE(name)                           \
    void name();                             \
    static Register reg_##name(#name, name); \
    void name()
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

struct Heard {
    QString message, key, problem;
    template <class Form> void listen(Form &form)
    {
        QObject::connect(&form, &Form::edited, [this](const QString &m, const QString &k) {
            message = m;
            key = k;
        });
        QObject::connect(&form, &Form::problem, [this](const QString &m) { problem = m; });
    }
};

QStringList stepNames(const BoxStudy &box)
{
    QStringList out;
    for (const QJsonValue &s : box.setup()["steps"].toArray())
        out << s.toObject()["name"].toString();
    return out;
}

// The first "Step <n>" no step has, n from one past the count.
CASE(a_new_step_is_proposed_a_name_no_step_has)
{
    CHECK(proposedStepName({"Pull"}) == "Step 2");
    CHECK(proposedStepName({"Pull", "Step 3"}) == "Step 4");  // "Step 3" taken
    CHECK(proposedStepName({}) == "Step 1");
}

CASE(a_new_step_is_added_after_the_last_and_its_kind_explained)
{
    BoxStudy box;
    NewStepForm form({box.folder, {"Pull"}});
    Heard heard;
    heard.listen(form);
    CHECK(form.findChild<QLineEdit *>("stepName")->text() == "Step 2");
    auto *kind = form.findChild<QComboBox *>("stepKind");
    kind->setCurrentIndex(kind->findData("buckle"));
    bool said = false;
    for (QLabel *l : form.findChildren<QLabel *>())
        said = said || l->text().startsWith("Buckling, after the last step");
    CHECK(said);
    form.findChild<QPushButton *>("applyStep")->click();
    if (!heard.problem.isEmpty())
        std::printf("  (%s)\n", qPrintable(heard.problem));
    CHECK(heard.message == "Step Step 2 added, after the last");
    CHECK(heard.key == "step:1");
    CHECK(stepNames(box) == (QStringList{"Pull", "Step 2"}));
}

CASE(a_frequency_step_is_offered_and_explained)
{
    BoxStudy box;
    NewStepForm form({box.folder, {"Pull"}});
    auto *kind = form.findChild<QComboBox *>("stepKind");
    const int at = kind->findData("frequency");
    CHECK(at >= 0 && kind->itemText(at) == "Natural frequencies");
    kind->setCurrentIndex(at);
    bool said = false;
    for (QLabel *l : form.findChildren<QLabel *>())
        said = said || (l->text().startsWith("Natural frequencies, ") && l->text().contains("density"));
    CHECK(said);
}

CASE(a_step_named_as_another_is_refused)
{
    BoxStudy box;
    NewStepForm form({box.folder, {"Pull"}});
    Heard heard;
    heard.listen(form);
    form.findChild<QLineEdit *>("stepName")->setText("Pull");
    form.findChild<QPushButton *>("applyStep")->click();
    CHECK(heard.problem.startsWith("Cannot add the step: "));
    CHECK(stepNames(box) == QStringList{"Pull"});
}

CASE(the_only_step_cannot_be_moved_or_deleted)
{
    BoxStudy box;
    StepEditForm form({box.folder, 0, 1, "Pull", 1, 0});
    CHECK(!form.findChild<QPushButton *>("stepEarlier")->isEnabled());
    CHECK(!form.findChild<QPushButton *>("stepLater")->isEnabled());
    CHECK(!form.findChild<QPushButton *>("deleteStep")->isEnabled());
}

CASE(a_step_is_renamed_moved_and_deleted_with_its_loads)
{
    BoxStudy box;
    QString error;
    CHECK(gf::core::addStep(box.folder, "Hold", &error));
    Heard heard;
    {
        StepEditForm form({box.folder, 1, 2, "Hold", 0, 0});
        heard.listen(form);
        form.findChild<QLineEdit *>("stepRename")->setText("Rest");
        form.findChild<QPushButton *>("renameStep")->click();
        CHECK(heard.message == "Step Hold renamed Rest");
        CHECK(heard.key == "step:1");
    }
    {
        StepEditForm form({box.folder, 1, 2, "Rest", 0, 0});
        heard.listen(form);
        CHECK(!form.findChild<QPushButton *>("stepLater")->isEnabled());
        form.findChild<QPushButton *>("stepEarlier")->click();
        CHECK(heard.message == "Step Rest moved to place 1 of 2; what it sets now stays from there on");
        CHECK(heard.key == "step:0");
        CHECK(stepNames(box) == (QStringList{"Rest", "Pull"}));
    }
    {
        StepEditForm form({box.folder, 1, 2, "Pull", 1, 0});
        heard.listen(form);
        form.findChild<QPushButton *>("deleteStep")->click();
        CHECK(heard.message == "Step Pull deleted, with its 1 load");
        CHECK(heard.key.isEmpty());
        CHECK(stepNames(box) == QStringList{"Rest"});
    }
}

} // namespace

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_LOGGING_RULES", "qt.svg=false");  // the icons are the program's resources, not the library's
    QApplication app(argc, argv);
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
