// gui/ContactForm: a contact's Properties form, apart from the window:
// two groups of faces and how they meet (ccx's face-to-face penalty or
// mortar contact), checked and added to the study. Qt's offscreen
// platform: no display needed.

#include "gui/ContactForm.h"
#include "box_study.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QJsonArray>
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
    void listen(ContactForm &form)
    {
        QObject::connect(&form, &ContactForm::edited, [this](const QString &m, const QString &k) {
            message = m;
            key = k;
        });
        QObject::connect(&form, &ContactForm::problem, [this](const QString &m) { problem = m; });
    }
};

ContactForm::Context context(const BoxStudy &box)
{
    ContactForm::Context c;
    c.folder = box.folder;
    c.faceGroups = {"Back", "Side", "Bottom", "Pulled"};
    c.perLength = "MPa/mm";
    c.proposedStiffness = "10500000";  // 50 times the steel's 210000 MPa, ccx's rule
    return c;
}

template <class T> T *field(ContactForm &f, const char *name)
{
    return f.findChild<T *>(name);
}

// Whether a field's row shows, its label with it.
bool rowShown(ContactForm &f, QWidget *w)
{
    auto *form = static_cast<QFormLayout *>(f.layout());
    QWidget *label = form->labelForField(w);
    return !w->isHidden() && (!label || !label->isHidden());
}

QJsonObject firstContact(const BoxStudy &box)
{
    return box.setup()["contact"].toArray().at(0).toObject();
}

CASE(a_new_contact_proposes_two_groups_and_ccxs_stiffness)
{
    BoxStudy box;
    ContactForm form(context(box));
    CHECK(field<QComboBox>(form, "contactDependent")->currentText() == "Back");
    CHECK(field<QComboBox>(form, "contactIndependent")->currentText() == "Side");
    CHECK(field<QLineEdit>(form, "contactStiffness")->text() == "10500000");
    CHECK(rowShown(form, field<QLineEdit>(form, "contactFriction")));
    CHECK(!rowShown(form, field<QLineEdit>(form, "contactStickSlope")));
}

CASE(a_contact_is_added_and_the_form_says_so)
{
    BoxStudy box;
    ContactForm form(context(box));
    Heard heard;
    heard.listen(form);
    field<QLineEdit>(form, "contactFriction")->setText("0.2");
    field<QPushButton>(form, "applyContact")->click();
    if (!heard.problem.isEmpty())
        std::printf("  (%s)\n", qPrintable(heard.problem));
    CHECK(heard.message == "Contact between Back and Side added; the mesh keeps touching solids apart");
    CHECK(heard.key == "contact:0");
    const QJsonObject c = firstContact(box);
    CHECK(c["between"].toArray() == (QJsonArray{"Back", "Side"}));
    CHECK(c["stiffness"].toDouble() == 10500000.0);
    CHECK(c["friction"].toDouble() == 0.2);
}

CASE(a_contact_with_a_stiffness_or_friction_not_a_number_is_refused)
{
    BoxStudy box;
    ContactForm form(context(box));
    Heard heard;
    heard.listen(form);
    field<QLineEdit>(form, "contactStiffness")->setText("stiff");
    field<QPushButton>(form, "applyContact")->click();
    CHECK(heard.problem == "Cannot add the contact: the stiffness is a number");
    field<QLineEdit>(form, "contactStiffness")->setText("1e7");
    field<QLineEdit>(form, "contactFriction")->setText("some");
    field<QPushButton>(form, "applyContact")->click();
    CHECK(heard.problem == "Cannot add the contact: the friction coefficient is a number, or blank");
    CHECK(heard.message.isEmpty());
    CHECK(box.setup()["contact"].toArray().isEmpty());
}

// Tied: held together, sideways by a stick slope (friction means nothing
// to tied faces), which starts as the stiffness.
CASE(tied_faces_ask_a_stick_slope_in_place_of_friction)
{
    BoxStudy box;
    ContactForm form(context(box));
    Heard heard;
    heard.listen(form);
    auto *stick = field<QLineEdit>(form, "contactStickSlope");
    field<QCheckBox>(form, "contactTied")->setChecked(true);
    CHECK(rowShown(form, stick) && !rowShown(form, field<QLineEdit>(form, "contactFriction")));
    CHECK(stick->text() == "10500000");
    stick->clear();
    field<QPushButton>(form, "applyContact")->click();
    CHECK(heard.problem == "Cannot add the contact: tied faces need a stick slope, a number");
    stick->setText("2e6");
    field<QPushButton>(form, "applyContact")->click();
    const QJsonObject c = firstContact(box);
    CHECK(c["tied"].toBool() && c["stick slope"].toDouble() == 2e6);
}

// Mortar: hard without a stiffness; no friction, never tied.
CASE(mortar_contact_is_hard_without_a_stiffness)
{
    BoxStudy box;
    ContactForm form(context(box));
    Heard heard;
    heard.listen(form);
    auto *method = field<QComboBox>(form, "contactMethod");
    method->setCurrentIndex(method->findData("mortar"));
    CHECK(field<QLineEdit>(form, "contactStiffness")->text().isEmpty());
    CHECK(!rowShown(form, field<QLineEdit>(form, "contactFriction")));
    CHECK(field<QCheckBox>(form, "contactTied")->isHidden());
    field<QPushButton>(form, "applyContact")->click();
    const QJsonObject c = firstContact(box);
    CHECK(c["method"].toString() == "mortar" && !c.contains("stiffness"));
    CHECK(heard.key == "contact:0");
}

// A heat step: how well heat passes is asked, and nothing of how the faces
// hold each other where heat is all there is; for thermal stress, tied.
CASE(a_heat_step_asks_a_conductance)
{
    BoxStudy box;
    ContactForm::Context c = context(box);
    c.hot = c.heatAlone = true;
    ContactForm form(c);
    Heard heard;
    heard.listen(form);
    auto *conductance = field<QLineEdit>(form, "contactConductance");
    CHECK(rowShown(form, conductance) && conductance->placeholderText() == "needed for heat");
    for (const char *name : {"contactStiffness", "contactFriction", "contactStickSlope"})
        CHECK(!rowShown(form, field<QLineEdit>(form, name)));
    CHECK(!rowShown(form, field<QComboBox>(form, "contactMethod")) && field<QCheckBox>(form, "contactTied")->isHidden());
    field<QPushButton>(form, "applyContact")->click();
    CHECK(heard.problem == "Cannot add the contact: a heat step needs its conductance");
    conductance->setText("-3");
    field<QPushButton>(form, "applyContact")->click();
    CHECK(heard.problem == "Cannot add the contact: the conductance is a number above 0");
    c.heatAlone = false;
    ContactForm stress(c);
    CHECK(field<QCheckBox>(stress, "contactTied")->isChecked() && rowShown(stress, field<QLineEdit>(stress, "contactStickSlope")));
    field<QLineEdit>(stress, "contactConductance")->setText("3");
    field<QPushButton>(stress, "applyContact")->click();
    const QJsonObject pair = firstContact(box);
    CHECK(pair["conductance"].toDouble() == 3 && pair["tied"].toBool() && pair["stiffness"].toDouble() == 10500000);
}

CASE(a_study_with_mortar_contact_offers_mortar_first)
{
    BoxStudy box;
    ContactForm::Context c = context(box);
    c.mortarFirst = true;
    c.contactsBefore = 1;
    ContactForm form(c);
    CHECK(field<QComboBox>(form, "contactMethod")->currentData().toString() == "mortar");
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
