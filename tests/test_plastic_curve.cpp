// A material's plastic curve (core/PlasticCurve, docs/material-window.md):
// read from TenSense's block and from plain rows, checked, put in the
// study's units, written back, and kept in the study (core/StudyEdit's
// setMaterialPlastic, on the box study). Answers known by hand: the rows below are typed
// here, and TenSense's block is the dogbone example's, its first and last
// rows read off the file.

#include "core/PlasticCurve.h"
#include "core/Study.h"
#include "core/StudyEdit.h"

#include "box_study.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cstdio>
#include <cmath>
#include <functional>
#include <vector>

using namespace gf::core;

#ifndef GF_EXAMPLES
#error "GF_EXAMPLES must point at examples"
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
#define CASE(name)                                  \
    void name();                                    \
    static Register reg_##name(#name, name);        \
    void name()
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

QString readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly | QIODevice::Text) ? QString::fromUtf8(f.readAll()) : QString();
}

QJsonObject materialEntry(const QString &folder, const QString &name)
{
    const QJsonObject study = QJsonDocument::fromJson(readFile(QDir(folder).filePath("study.json")).toUtf8()).object();
    return study["setup"].toObject()["materials"].toObject()[name].toObject();
}

} // namespace

CASE(tensenses_block_is_read_with_where_it_came_from)
{
    QString error;
    const auto c = readPlasticText(readFile(QString(GF_EXAMPLES) + "/dogbone-plastic/materials/tensense-ro-plastic.inp"),
                                   &error);
    CHECK(c && error.isEmpty());
    if (!c)
        return;
    CHECK(c->points.size() > 10);
    CHECK((c->points.front() == PlasticPoint{301.05504, 0}));
    CHECK((c->points[2] == PlasticPoint{380.90102, 0.017672358}));
    CHECK(c->notes.size() == 5);
    CHECK(!c->notes.isEmpty() && c->notes.first().startsWith("Derived by TenSense 0.3.0 from ro-continuous.csv"));
    CHECK(statedStressUnit(*c) == "MPa");
    CHECK(checkPlasticCurve(c->points).problems.isEmpty());
}

CASE(plain_rows_are_read_with_any_separator_under_headings)
{
    QString error;
    const auto c = readPlasticText("# from the lab's sheet\n"
                                   "Yield stress (MPa), Plastic strain\n"
                                   "250,0\n"
                                   "300;0.01\n"
                                   "310\t0.1\n"
                                   "  320   0.2  \n"
                                   "\n",
                                   &error);
    CHECK(c && error.isEmpty());
    if (!c)
        return;
    CHECK((c->points == std::vector<PlasticPoint>{{250, 0}, {300, 0.01}, {310, 0.1}, {320, 0.2}}));
    CHECK(c->notes == QStringList{"from the lab's sheet"});
    CHECK(statedStressUnit(*c).isEmpty());
}

CASE(what_is_not_a_plastic_curve_is_refused_by_name)
{
    QString error;
    CHECK(!readPlasticText("*PLASTIC\n250, 0, 20\n", &error));
    CHECK(error.contains("temperature"));
    CHECK(!readPlasticText("*PLASTIC, HARDENING=KINEMATIC\n250, 0\n", &error));
    CHECK(error.contains("KINEMATIC"));
    CHECK(!readPlasticText("*ELASTIC\n210000, 0.3\n", &error));
    CHECK(error.contains("*ELASTIC"));
    CHECK(!readPlasticText("250, 0\n300, x\n", &error));
    CHECK(error.contains("row 2"));
    CHECK(!readPlasticText("** nothing\n", &error));
    CHECK(error.contains("no rows"));
    // ccx's default named is the same curve
    CHECK(readPlasticText("*PLASTIC, HARDENING=ISOTROPIC\n250, 0\n", &error));
}

CASE(rows_are_checked_as_every_program_checks_them)
{
    CHECK(checkPlasticCurve({}).problems.size() == 1);
    const PlasticCheck late = checkPlasticCurve({{250, 0.002}});
    CHECK(late.problems.size() == 1 && late.problems.first().contains("0"));
    const PlasticCheck back = checkPlasticCurve({{250, 0}, {300, 0.05}, {310, 0.05}});
    CHECK(back.problems.size() == 1 && back.problems.first().contains("row 3"));
    CHECK(!checkPlasticCurve({{0, 0}, {300, 0.05}}).problems.isEmpty());
    const PlasticCheck soft = checkPlasticCurve({{250, 0}, {300, 0.05}, {290, 0.1}});
    CHECK(soft.problems.isEmpty());
    CHECK(soft.warnings.size() == 1 && soft.warnings.first().contains("row 3"));
    CHECK(checkPlasticCurve({{250, 0}, {300, 0.05}}).problems.isEmpty());
}

CASE(a_curve_in_megapascals_is_put_in_the_studys_units)
{
    PlasticCurve c{{{301.5, 0}, {380, 0.02}}, {"Units: MPa (N/mm2) and true plastic strain"}};
    const PlasticCurve same = inStudyUnits(c, Units::MillimetreNewtonSecond);
    CHECK(same.points == c.points && same.notes == c.notes);
    const PlasticCurve si = inStudyUnits(c, Units::MetreNewtonSecond);
    CHECK((si.points == std::vector<PlasticPoint>{{301.5e6, 0}, {380e6, 0.02}}));
    CHECK(si.notes.size() == 2 && si.notes.last().contains("Pa") && si.notes.last().contains("1e6"));
    CHECK(statedStressUnit(si) == "Pa");
    // none stated: taken as the study's
    const PlasticCurve bare{{{250e6, 0}}, {}};
    CHECK(inStudyUnits(bare, Units::MetreNewtonSecond).points == bare.points);
}

CASE(a_curve_that_states_gigapascals_is_converted)
{
    // Taken for MPa, a part yielded at 0.3 for 300 (review 2026-12-26).
    for (const auto &[unit, one] :
         std::vector<std::pair<const char *, double>>{{"GPa", 1000}, {"kPa", 0.001}, {"N/mm^2", 1}, {"ksi", 6.894757293168361}}) {
        const PlasticCurve c{{{2, 0}, {3, 0.1}}, {QString("Units: %1").arg(unit)}};
        const PlasticCurve mm = inStudyUnits(c, Units::MillimetreNewtonSecond), m = inStudyUnits(c, Units::MetreNewtonSecond);
        CHECK(std::abs(mm.points[0].stress / (2 * one) - 1) < 1e-12);
        CHECK(std::abs(m.points[1].stress / (3e6 * one) - 1) < 1e-12);
    }
}

CASE(a_written_block_reads_back_the_same)
{
    const PlasticCurve c{{{301.05504, 0}, {380.90102, 0.017672358}, {1.5e8, 0.25}}, {"Typed in GridForge", "two"}};
    const QString text = writePlasticBlock(c);
    CHECK(text.startsWith("** Typed in GridForge\n** two\n*PLASTIC\n"));
    QString error;
    const auto back = readPlasticText(text, &error);
    CHECK(back && back->points == c.points && back->notes == c.notes);
}

CASE(a_curve_is_kept_in_the_study_and_an_old_one_is_not_lost)
{
    BoxStudy box;
    const QString folder = box.folder;
    const QDir dir(folder);
    QString error;
    const PlasticCurve first{{{250, 0}, {300, 0.05}}, {"Typed in GridForge"}};
    CHECK(setMaterialPlastic(folder, "Steel", first, &error));
    CHECK(error.isEmpty());
    CHECK(materialEntry(folder, "Steel")["plastic"].toString() == "inputs/Steel-plastic.inp");
    CHECK(readFile(dir.filePath("inputs/Steel-plastic.inp")) == writePlasticBlock(first));
    const Study read = readStudy(folder, &error);
    CHECK(read.setup.material("Steel") && read.setup.material("Steel")->plastic == "inputs/Steel-plastic.inp");

    // The same curve again: the same file
    CHECK(setMaterialPlastic(folder, "Steel", first, &error));
    CHECK(materialEntry(folder, "Steel")["plastic"].toString() == "inputs/Steel-plastic.inp");
    // Another: beside it, numbered; the first stays (tenet 10)
    const PlasticCurve second{{{260, 0}, {320, 0.05}}, {"Typed in GridForge"}};
    CHECK(setMaterialPlastic(folder, "Steel", second, &error));
    CHECK(materialEntry(folder, "Steel")["plastic"].toString() == "inputs/Steel-plastic-2.inp");
    CHECK(readFile(dir.filePath("inputs/Steel-plastic.inp")) == writePlasticBlock(first));

    // Taken off: the material is elastic again, the files stay
    CHECK(removeMaterialPlastic(folder, "Steel", &error));
    CHECK(!materialEntry(folder, "Steel").contains("plastic"));
    CHECK(QFile::exists(dir.filePath("inputs/Steel-plastic-2.inp")));
}

CASE(a_curve_that_fails_its_check_or_a_foam_is_refused)
{
    BoxStudy box;
    const QString folder = box.folder;
    const QDir dir(folder);
    QString error;
    CHECK(!setMaterialPlastic(folder, "Steel", PlasticCurve{{{250, 0.01}}, {}}, &error));
    CHECK(error.contains("0"));
    CHECK(!QFile::exists(dir.filePath("inputs/Steel-plastic.inp")));
    CHECK(!setMaterialPlastic(folder, "Nothing", PlasticCurve{{{250, 0}}, {}}, &error));
    CHECK(error.contains("Nothing"));
    std::vector<FoamTerm> terms{{0.1, 8, 0}};
    CHECK(addFoamMaterial(folder, "Foam", terms, &error));
    CHECK(!setMaterialPlastic(folder, "Foam", PlasticCurve{{{250, 0}}, {}}, &error));
    CHECK(error.contains("hyperfoam"));
}

int main()
{
    for (auto &[name, run] : cases()) {
        const int before = failures;
        run();
        std::printf("%s %s\n", failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
