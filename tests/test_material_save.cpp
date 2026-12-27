// A study's material kept in the user's library (core/MaterialSave): read
// back with the same values in either system of units, each value's source
// said, nothing written over, and what a card does not hold named.

#include "core/MaterialSave.h"

#include "core/MaterialCard.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace gf::core;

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

const QString materials = QString(GF_FIXTURES) + "/materials";
const QDate day(2026, 12, 27);

bool near(double a, double b) { return std::abs(a - b) <= 1e-12 * std::abs(b); }

QString textOf(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

// Every value a card holds, in mm, N, s.
Setup typed()
{
    Setup s;
    s.units = Units::MillimetreNewtonSecond;
    Material m;
    m.name = "My \"steel\": 1/2";
    m.values = {{"YoungsModulus", 211500}, {"PoissonRatio", 0.29}, {"Density", 7.85e-9}, {"KinematicViscosity", 1.5},
                {"ThermalConductivity", 45.5}, {"ThermalExpansionCoefficient", 1.23e-5}, {"SpecificHeat", 4.9e8},
                {"RelativePermittivity", 5}, {"ElectricalConductivity", 5.8e6}, {"RelativePermeability", 1000}};
    s.materials.push_back(m);
    return s;
}

} // namespace

CASE(every_value_is_read_back_in_either_units)
{
    QTemporaryDir dir;
    const Setup s = typed();
    const SavedCard saved = saveMaterialCard(s, dir.filePath("study"), s.materials[0].name, dir.filePath("mine"), day);
    CHECK(saved.error.isEmpty() && saved.left.isEmpty() && !saved.already);
    CHECK(saved.path == dir.filePath("mine/My -steel-- 1-2.FCMat"));
    const MaterialCard mm = readMaterialCard(saved.path, Units::MillimetreNewtonSecond);
    CHECK(mm.ok() && mm.name == s.materials[0].name && mm.uuid.size() == 36);
    CHECK(mm.values.size() == s.materials[0].values.size());
    for (const auto &[key, value] : s.materials[0].values)
        CHECK(mm.values.count(key) && near(mm.values.at(key).value, value));
    // By hand: 7.85e-9 t/mm^3 is 7850 kg/m^3; 4.9e8 mJ/(t K) is 490 J/(kg K).
    CHECK(mm.values.at("Density").asWritten == "7850 kg/m^3" && mm.values.at("SpecificHeat").asWritten == "490 J/kg/K");
    const MaterialCard si = readMaterialCard(saved.path, Units::MetreNewtonSecond);
    CHECK(near(si.values.at("YoungsModulus").value, 2.115e11) && near(si.values.at("KinematicViscosity").value, 1.5e-6));

    // And from a study in m, N, s.
    Setup metres = s;
    metres.units = Units::MetreNewtonSecond;
    metres.materials[0].name = "SI";
    metres.materials[0].values = {{"YoungsModulus", 7e10}, {"PoissonRatio", 0.33}, {"Density", 2700}, {"SpecificHeat", 900}};
    const SavedCard other = saveMaterialCard(metres, dir.filePath("study"), "SI", dir.filePath("mine"), day);
    const MaterialCard back = readMaterialCard(other.path, Units::MillimetreNewtonSecond);
    CHECK(near(back.values.at("YoungsModulus").value, 70000) && near(back.values.at("Density").value, 2.7e-9)
          && near(back.values.at("SpecificHeat").value, 9e8));
}

CASE(a_value_typed_over_a_card_is_kept_and_each_source_said)
{
    QTemporaryDir dir;
    Setup s;
    s.units = Units::MillimetreNewtonSecond;
    Material m;
    m.name = "Mine";
    m.card = "Steel-Generic.FCMat";  // 200000 MPa, by Juergen Riegel, CC-BY-3.0
    m.values = {{"YoungsModulus", 205000}};
    s.materials.push_back(m);
    const SavedCard saved = saveMaterialCard(s, materials, "Mine", dir.path(), day);
    const MaterialCard card = readMaterialCard(saved.path, s.units);
    CHECK(card.ok() && card.values.at("YoungsModulus").value == 205000 && near(card.values.at("Density").value, 7.9e-9));
    const QString text = textOf(saved.path);
    CHECK(text.contains("Saved from the study materials, 2026-12-27.") && text.contains("Young's modulus: entered in the study"));
    CHECK(text.contains("Density: 7900 kg/m^3 in Steel-Generic.FCMat") && text.contains("Steel-Generic.FCMat is by Juergen Riegel, CC-BY-3.0."));
}

CASE(nothing_is_written_over_and_the_same_is_not_kept_twice)
{
    QTemporaryDir dir;
    Setup s = typed();
    s.materials[0].name = "Steel";
    const SavedCard first = saveMaterialCard(s, "study", "Steel", dir.path(), day);
    const QString was = textOf(first.path);
    const SavedCard again = saveMaterialCard(s, "study", "Steel", dir.path(), day);
    CHECK(again.already && again.path == first.path);
    s.materials[0].values["YoungsModulus"] = 190000;
    const SavedCard other = saveMaterialCard(s, "study", "Steel", dir.path(), day);
    CHECK(!other.already && other.path == dir.filePath("Steel-2.FCMat"));
    CHECK(readMaterialCard(other.path, s.units).name == "Steel 2" && !was.isEmpty() && textOf(first.path) == was);
    CHECK(QDir(dir.path()).entryList(QDir::Files).size() == 2);
}

CASE(what_a_card_does_not_hold_is_named_and_what_is_refused_leaves_no_file)
{
    QTemporaryDir dir;
    Setup s = typed();
    Material &m = s.materials[0];
    m.name = "Bar";
    m.values = {{"YoungsModulus", 210000}, {"PoissonRatio", 0.3}, {"SpeedOfSound", 5100}};
    m.plastic = "inputs/curve.inp";
    m.byTemperature["YoungsModulus"] = {{293.15, 210000}, {573.15, 180000}};
    const SavedCard saved = saveMaterialCard(s, "study", "Bar", dir.path(), day);
    CHECK((saved.left == QStringList{"speed of sound", "the plastic curve", "young's modulus against temperature"}));
    m = {};
    m.name = "Odd";
    m.values = {{"RelativePermittivity", 0.5}};  // below empty space's: the reader refuses it
    const SavedCard odd = saveMaterialCard(s, "study", "Odd", dir.path(), day);
    CHECK(odd.path.isEmpty() && odd.error.contains("below 1"));
    m.values = {{"SpeedOfSound", 340}};
    CHECK(saveMaterialCard(s, "study", "Odd", dir.path(), day).error == "Odd has no values a card holds");
    m.ceramic = "PZT-4";
    CHECK(!canBeCard(m));
    CHECK(QDir(dir.path()).entryList(QDir::Files) == QStringList{"Bar.FCMat"});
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
