// gui/CompareForm: a comparison with a test's Properties form, apart from
// the window: the test's curve, where the force acts, the extensometer's
// two points and the model's share of the test piece; kept in the study,
// changed or taken out by the form. Qt's offscreen platform.

#include "gui/CompareForm.h"
#include "box_study.h"
#include "core/StudyEdit.h"

#include <QApplication>
#include <QComboBox>
#include <QJsonArray>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>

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
    void listen(CompareForm &form)
    {
        QObject::connect(&form, &CompareForm::edited, [this](const QString &m, const QString &k) {
            message = m;
            key = k;
        });
        QObject::connect(&form, &CompareForm::problem, [this](const QString &m) { problem = m; });
    }
};

CompareForm::Context fresh(const BoxStudy &box)
{
    CompareForm::Context c;
    c.folder = box.folder;
    c.faceGroups = {"Back", "Side", "Bottom", "Pulled"};
    return c;
}

const QString curve = QString(GF_FIXTURES) + "/tensense/Zx3.vtp";

QJsonObject compareStep(const BoxStudy &box)
{
    for (const QJsonValue &s : box.study()["steps"].toArray())
        if (s.toObject()["kind"].toString() == "compare")
            return s.toObject();
    return {};
}

CASE(a_new_comparison_asks_for_a_test_file_and_offers_groups_of_faces)
{
    BoxStudy box;
    CompareForm form(fresh(box));
    CHECK(form.findChild<QLineEdit *>("testFile")->isEnabled());
    CHECK(form.findChild<QPushButton *>("applyCompare")->text() == "Compare");
    CHECK(!form.findChild<QPushButton *>("removeCompare"));
    CHECK(form.findChild<QComboBox *>("forceOn")->count() == 4);
    CHECK(form.findChild<QSpinBox *>("modelShare")->value() == 1);
}

CASE(a_gauge_point_that_is_not_three_numbers_is_refused)
{
    BoxStudy box;
    CompareForm form(fresh(box));
    Heard heard;
    heard.listen(form);
    form.findChild<QLineEdit *>("testFile")->setText(curve);
    form.findChild<QLineEdit *>("gaugeFrom")->setText("2, 10, 15");
    form.findChild<QLineEdit *>("gaugeTo")->setText("8, 10");
    form.findChild<QPushButton *>("applyCompare")->click();
    CHECK(heard.problem == "Cannot compare: the gauge's points are each x, y, z");
    CHECK(compareStep(box).isEmpty());
}

CASE(a_comparison_is_kept_in_the_study_with_its_curve)
{
    BoxStudy box;
    CompareForm form(fresh(box));
    Heard heard;
    heard.listen(form);
    form.findChild<QLineEdit *>("testFile")->setText(curve);
    form.findChild<QComboBox *>("forceOn")->setCurrentText("Pulled");
    form.findChild<QLineEdit *>("gaugeFrom")->setText("2, 10, 15");
    form.findChild<QLineEdit *>("gaugeTo")->setText("8, 10, 15");
    form.findChild<QSpinBox *>("modelShare")->setValue(4);
    form.findChild<QPushButton *>("applyCompare")->click();
    if (!heard.problem.isEmpty())
        std::printf("  (%s)\n", qPrintable(heard.problem));
    const QJsonObject step = compareStep(box);
    const QString id = step["id"].toString();
    CHECK(!id.isEmpty());
    CHECK(heard.message == QString("Comparison %1 kept in the study; it runs again with every solve").arg(id));
    CHECK(heard.key == "compare:" + id);
    CHECK(step["parameters"].toObject()["forceOn"].toString() == "Pulled");
    CHECK(step["parameters"].toObject()["modelShare"].toInt() == 4);
    CHECK(QFile::exists(box.folder + "/inputs/Zx3.vtp"));
}

// A kept comparison: its curve is the study's own now, not chosen again;
// changed, or taken out.
CASE(a_kept_comparison_is_changed_or_taken_out)
{
    BoxStudy box;
    QString id, error;
    CHECK(gf::core::addComparison(box.folder, curve, "Pulled", {2, 10, 15}, {8, 10, 15}, 4, &id, &error));
    CompareForm::Context c = fresh(box);
    c.id = id;
    c.file = "inputs/Zx3.vtp";
    c.forceOn = "Pulled";
    c.gaugeFrom = "2, 10, 15";
    c.gaugeTo = "8, 10, 15";
    c.modelShare = 4;
    CompareForm form(c);
    Heard heard;
    heard.listen(form);
    CHECK(!form.findChild<QLineEdit *>("testFile")->isEnabled());
    CHECK(form.findChild<QComboBox *>("forceOn")->currentText() == "Pulled");
    CHECK(form.findChild<QSpinBox *>("modelShare")->value() == 4);
    CHECK(form.findChild<QPushButton *>("applyCompare")->text() == "Apply");
    form.findChild<QSpinBox *>("modelShare")->setValue(2);
    form.findChild<QPushButton *>("applyCompare")->click();
    CHECK(heard.message == QString("Comparison %1 changed").arg(id));
    CHECK(heard.key == "compare:" + id);
    CHECK(compareStep(box)["parameters"].toObject()["modelShare"].toInt() == 2);
    form.findChild<QPushButton *>("removeCompare")->click();
    CHECK(heard.message == QString("Comparison %1 taken out of the study").arg(id));
    CHECK(heard.key.isEmpty());
    CHECK(compareStep(box).isEmpty());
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
