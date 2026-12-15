// gui/GroupForm: a group's Properties form, apart from the window. Each
// button edits the study and says so (edited: the message and the tree row
// to select) or says why it could not (problem). Qt's offscreen platform:
// no display needed.

#include "gui/GroupForm.h"
#include "core/StudyEdit.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>

#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::gui;

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
#endif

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

// The box study copied to be changed: groups Back, Side and Bottom hold
// it, Pulled is pulled, Steel part is its solid.
struct Box {
    QTemporaryDir dir;
    QString folder;
    Box()
    {
        folder = QDir(dir.path()).filePath("box-tension");
        QDir().mkpath(folder);
        for (const char *f : {"study.json", "box.step"}) {
            QFile::copy(QString(GF_FIXTURES) + "/studies/box-tension/" + f, folder + "/" + f);
            QFile(folder + "/" + f).setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        }
    }
    QJsonObject study() const
    {
        QFile f(folder + "/study.json");
        f.open(QIODevice::ReadOnly);
        return QJsonDocument::fromJson(f.readAll()).object();
    }
    QJsonObject groups() const { return study()["setup"].toObject()["groups"].toObject(); }
};

// What the form said, the last time.
struct Heard {
    QString message, key, problem;
    void listen(GroupForm &form)
    {
        QObject::connect(&form, &GroupForm::edited, [this](const QString &m, const QString &k) {
            message = m;
            key = k;
        });
        QObject::connect(&form, &GroupForm::problem, [this](const QString &m) { problem = m; });
    }
};

GroupForm::Context context(const Box &box, const QString &group, std::vector<int> faces)
{
    GroupForm::Context c;
    c.folder = box.folder;
    c.group = group;
    c.faces = std::move(faces);
    return c;
}

CASE(a_group_renamed_is_followed_wherever_the_study_uses_it)
{
    Box box;
    GroupForm form(context(box, "Back", {1}));
    Heard heard;
    heard.listen(form);
    form.findChild<QLineEdit *>("groupRename")->setText("Rear");
    form.findChild<QPushButton *>("renameGroup")->click();
    if (!heard.problem.isEmpty())
        std::printf("  (%s)\n", qPrintable(heard.problem));
    CHECK(heard.message == "Group Back renamed Rear, wherever the study uses it");
    CHECK(heard.key == "group:Rear");
    CHECK(box.groups().contains("Rear") && !box.groups().contains("Back"));
    CHECK(box.study()["setup"].toObject()["supports"].toArray().at(0).toObject()["group"].toString() == "Rear");
}

CASE(a_group_something_uses_is_not_deleted_and_the_form_says_why)
{
    Box box;
    GroupForm form(context(box, "Back", {1}));
    Heard heard;
    heard.listen(form);
    form.findChild<QPushButton *>("deleteGroup")->click();
    CHECK(heard.problem.startsWith("Cannot delete: "));
    CHECK(heard.message.isEmpty());
    CHECK(box.groups().contains("Back"));
}

CASE(a_group_nothing_uses_is_deleted_and_its_faces_said)
{
    Box box;
    QString error;
    CHECK(gf::core::addFaceGroup(box.folder, "Spare", {4, 6}, &error));
    GroupForm form(context(box, "Spare", {4, 6}));
    Heard heard;
    heard.listen(form);
    form.findChild<QPushButton *>("deleteGroup")->click();
    CHECK(heard.message == "Group Spare deleted (faces 4, 6)");
    CHECK(heard.key.isEmpty());
    CHECK(!box.groups().contains("Spare"));
}

CASE(a_finer_mesh_on_a_group_is_set_in_the_mesh_step_and_a_bad_size_refused)
{
    Box box;
    GroupForm::Context c = context(box, "Pulled", {2});
    c.finerShown = true;
    c.unit = "mm";
    GroupForm form(c);
    Heard heard;
    heard.listen(form);
    auto *finer = form.findChild<QLineEdit *>("finerMesh");
    CHECK(finer && finer->text().isEmpty());
    finer->setText("x");
    form.findChild<QPushButton *>("applyFinerMesh")->click();
    CHECK(heard.problem == "Cannot mesh Pulled finer: x is not a size");
    finer->setText("2");
    form.findChild<QPushButton *>("applyFinerMesh")->click();
    CHECK(heard.message == "Pulled meshed finer: 2 mm");
    CHECK(heard.key == "group:Pulled");
    double refine = 0;
    for (const QJsonValue &s : box.study()["steps"].toArray())
        if (s.toObject()["id"].toString() == "mesh")
            refine = s.toObject()["parameters"].toObject()["refine"].toObject()["Pulled"].toDouble();
    CHECK(refine == 2.0);
}

CASE(a_mesh_step_that_cannot_mesh_finer_offers_no_finer_mesh)
{
    Box box;
    GroupForm form(context(box, "Pulled", {2}));
    CHECK(!form.findChild<QLineEdit *>("finerMesh"));
}

// Faces numbered anew on a new geometry, every one found: followed when
// asked; keeping the old numbers not offered (study spec 4.2).
CASE(faces_found_on_a_new_geometry_are_followed_when_asked)
{
    Box box;
    GroupForm::Context c = context(box, "Pulled", {2});
    c.changed = "face 2 is not the face it was";
    c.moved = {{2, 6}};
    GroupForm form(c);
    Heard heard;
    heard.listen(form);
    CHECK(!form.findChild<QLabel *>("facesChanged"));
    auto *same = form.findChild<QLabel *>("facesFollow");
    CHECK(same && same->text().contains("face 2 is face 6 now"));
    CHECK(form.findChild<QPushButton *>("keepFaces")->isHidden());
    form.findChild<QPushButton *>("followFaces")->click();
    CHECK(heard.message == "Group Pulled followed its faces to their new numbers: 2 to 6");
    CHECK(heard.key == "group:Pulled");
    CHECK(box.groups()["Pulled"].toObject()["faces"].toArray() == QJsonArray{6});
}

CASE(faces_not_all_found_are_said_and_may_be_kept_as_they_are)
{
    Box box;
    GroupForm::Context c = context(box, "Pulled", {2});
    c.changed = "face 2 is not the face it was";
    c.lostAny = true;
    GroupForm form(c);
    Heard heard;
    heard.listen(form);
    auto *why = form.findChild<QLabel *>("facesChanged");
    CHECK(why && why->text() == "face 2 is not the face it was");
    CHECK(!form.findChild<QPushButton *>("followFaces"));
    auto *keep = form.findChild<QPushButton *>("keepFaces");
    CHECK(keep && !keep->isHidden());
    keep->click();
    CHECK(heard.message == "Group Pulled kept on face 2 as they are now");
    CHECK(heard.key == "group:Pulled");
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
