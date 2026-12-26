// The material library: every card in a list of folders, read with its
// group, its standard numbers and where each value came from, a parent
// card's values filled in as FreeCAD fills them (MaterialLoader::
// dereference, FreeCAD 26.3). Fixtures: fixtures/material-library
// (README.md there gives each known answer); and GridForge's own shipped
// cards, resources/materials/freecad.

#include "core/MaterialLibrary.h"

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
#ifndef GF_SHIPPED_MATERIALS
#error "GF_SHIPPED_MATERIALS must point at resources/materials"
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

bool near(double a, double b) { return std::abs(a - b) <= 1e-12 * std::abs(b); }

const QString root = QString(GF_FIXTURES) + "/material-library";

// Read once and kept, so the pointers find() returns stay good.
const std::vector<LibraryCard> &fixtureLibrary()
{
    static const std::vector<LibraryCard> cards = readLibrary(
        {{"Built-in", root + "/builtin"}, {"Mine", root + "/user"}}, Units::MetreNewtonSecond);
    return cards;
}

const LibraryCard *find(const std::vector<LibraryCard> &cards, const QString &name)
{
    for (const LibraryCard &c : cards)
        if (c.card.name == name)
            return &c;
    return nullptr;
}

double value(const LibraryCard *c, const char *key)
{
    if (!c)
        return NAN;
    const auto it = c->card.values.find(key);
    return it == c->card.values.end() ? NAN : it->second.value;
}

} // namespace

CASE(every_card_in_every_folder_is_listed_once_in_a_fixed_order)
{
    const auto &cards = fixtureLibrary();
    QStringList seen;
    for (const LibraryCard &c : cards)
        seen << c.library + ":" + c.group + "/" + QFileInfo(c.path).fileName();
    // Folder by folder as given, then by group and file name.
    CHECK(seen == QStringList({"Built-in:Appearance/Steel.FCMat", "Built-in:Fluid/Water.FCMat",
                               "Built-in:Standard/Metal/Steel/Steel-S235JR.FCMat",
                               "Mine:/Loop-A.FCMat", "Mine:/Loop-B.FCMat",
                               "Mine:/Orphan.FCMat", "Mine:/broken.FCMat",
                               "Mine:Mine/My-S235.FCMat"}));
}

CASE(a_card_gives_its_standard_numbers_author_and_license)
{
    const LibraryCard *s = find(fixtureLibrary(), "S235JR");
    CHECK(s && s->card.uuid == "4a96627d-6518-458c-8ccf-846f69fd8a50");
    CHECK(s && s->card.standardCode == "EN 10025");
    CHECK(s && s->card.materialNumber == "1.0037");
    CHECK(s && s->card.author == "M. Münch");
    CHECK(s && s->card.license == "LGPL-2.0-or-later");
}

// A card's own thermal value that cannot be read is said; its parent's
// does not quietly stand in for it.
CASE(a_parents_value_does_not_hide_one_that_could_not_be_read)
{
    QTemporaryDir dir;
    auto write = [&](const char *name, const QByteArray &uuid, const QByteArray &parent, const QByteArray &conductivity) {
        QFile f(dir.filePath(QString(name) + ".FCMat"));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("General:\n  UUID: \"" + uuid + "\"\n  Name: \"" + name + "\"\n"
                + (parent.isEmpty() ? QByteArray() : "Inherits:\n  Base:\n    UUID: \"" + parent + "\"\n")
                + "Models:\n  Thermal:\n    UUID: '9959d007-a970-4ea7-bae4-3eb1b8b883c7'\n    ThermalConductivity: \""
                + conductivity + "\"\n");
    };
    write("Base", "aaaa", "", "50 W/m/K");
    write("Child", "bbbb", "aaaa", "30 BTU/h/ft/F");
    const std::vector<LibraryCard> cards = readLibrary({{"Mine", dir.path()}}, Units::MetreNewtonSecond);
    const LibraryCard *base = find(cards, "Base"), *child = find(cards, "Child");
    CHECK(base && value(base, "ThermalConductivity") == 50);
    CHECK(child && child->card.ok() && !child->card.values.count("ThermalConductivity")
          && child->card.unread.count("ThermalConductivity"));
}

// Every card GridForge ships has thermal values it can read. One value of
// all is not taken, and that said: FreeCAD's Graphite gives a relative
// permittivity of 0.7, less than empty space's (study spec 4.16).
CASE(the_shipped_cards_thermal_values_are_all_understood)
{
    int conductivities = 0;
    for (const LibraryCard &c : readLibrary({{"FreeCAD", GF_SHIPPED_MATERIALS}}, Units::MillimetreNewtonSecond)) {
        conductivities += int(c.card.values.count("ThermalConductivity"));
        for (const auto &[key, why] : c.card.unread)
            std::printf("  (%s: %s)\n", qPrintable(c.card.name), qPrintable(why));
        const bool graphite = c.card.name == "Graphite" && c.card.unread.size() == 1 && c.card.unread.count("RelativePermittivity");
        CHECK(c.card.unread.empty() || graphite);
    }
    CHECK(conductivities > 40);
}

// S235JR's parent is FreeCAD's Appearance/Steel card, as for 96 of
// FreeCAD 26.3's cards: found, it gives colors only, no value read.
CASE(a_parent_with_only_an_appearance_is_found_and_adds_no_values)
{
    const LibraryCard *s = find(fixtureLibrary(), "S235JR");
    CHECK(s && s->card.ok() && s->parentMissing.isEmpty());
    CHECK(s && s->card.values.size() == 4);  // its own elastic three and its expansion
    for (const auto &[key, v] : s ? s->card.values : std::map<QString, CardValue>())
        CHECK(v.from.isEmpty());
}

CASE(each_value_says_which_line_of_which_card_it_came_from)
{
    const LibraryCard *s = find(fixtureLibrary(), "S235JR");
    CHECK(near(value(s, "YoungsModulus"), 2.1e11));
    CHECK(s && valueSource(*s, "YoungsModulus") == "210000 MPa, Steel-S235JR.FCMat line 28");
    CHECK(s && valueSource(*s, "Density") == "7800 kg/m^3, Steel-S235JR.FCMat line 22");
    CHECK(s && valueSource(*s, "ShearModulus").isEmpty());  // not a value GridForge reads
}

CASE(a_parent_cards_values_fill_what_the_card_does_not_give)
{
    const LibraryCard *m = find(fixtureLibrary(), "My-S235");
    CHECK(m && m->card.ok());
    CHECK(near(value(m, "YoungsModulus"), 2.05e11));  // its own
    CHECK(near(value(m, "Density"), 7800));            // S235JR's
    CHECK(near(value(m, "PoissonRatio"), 0.3));        // S235JR's
    CHECK(m && valueSource(*m, "YoungsModulus") == "205 GPa, My-S235.FCMat line 14");
    CHECK(m && valueSource(*m, "Density") == "7800 kg/m^3, Steel-S235JR.FCMat line 22, inherited");
    CHECK(m && m->parentMissing.isEmpty());
}

CASE(a_parent_in_no_library_is_noted_not_an_error)
{
    const LibraryCard *o = find(fixtureLibrary(), "Orphan");
    CHECK(o && o->card.ok());
    CHECK(o && o->parentMissing == "00000000-0000-4000-8000-000000000000");
    CHECK(near(value(o, "YoungsModulus"), 7e10));
}

CASE(cards_that_inherit_from_each_other_are_refused_not_followed_forever)
{
    const auto &cards = fixtureLibrary();
    const LibraryCard *a = find(cards, "Loop-A");
    const LibraryCard *b = find(cards, "Loop-B");
    CHECK(a && !a->card.ok() && a->card.error.contains("inherits from itself"));
    CHECK(b && !b->card.ok() && b->card.error.contains("inherits from itself"));
}

CASE(a_card_that_cannot_be_read_is_listed_with_the_reason)
{
    const auto &cards = fixtureLibrary();
    const LibraryCard *broken = nullptr;
    for (const LibraryCard &c : cards)
        if (QFileInfo(c.path).fileName() == "broken.FCMat")
            broken = &c;
    CHECK(broken && !broken->card.ok() && broken->card.error.startsWith("broken.FCMat: not a material card"));
    CHECK(broken && broken->card.name == "broken");  // named by its file
    CHECK(find(cards, "S235JR") && find(cards, "S235JR")->card.ok());  // the rest still read
}

CASE(a_folder_that_does_not_exist_gives_no_cards)
{
    CHECK(readLibrary({{"Gone", root + "/no-such-folder"}}, Units::MetreNewtonSecond).empty());
}

// GridForge's own library (resources/materials/freecad/README.md): all 146
// of FreeCAD 26.3's cards read, each value's unit known; one refused:
// Argon's "13.59-6 m^2/s", which FreeCAD's own grammar reads as 13.59
// minus 6, 7.59 m^2/s, half a million times argon's viscosity.
CASE(every_shipped_card_is_read_without_a_fault)
{
    const auto cards = readLibrary({{"GridForge", QString(GF_SHIPPED_MATERIALS) + "/freecad"}},
                                   Units::MillimetreNewtonSecond);
    CHECK(cards.size() == 146);
    QStringList faults;
    int withDensity = 0;
    for (const LibraryCard &c : cards) {
        if (!c.card.ok())
            faults << c.card.error;
        withDensity += c.card.values.count("Density") ? 1 : 0;
    }
    CHECK(faults == QStringList({"Argon.FCMat: KinematicViscosity \"13.59-6 m^2/s\": not a number"}));
    CHECK(withDensity == 145);  // all: 135 in LinearElastic, 5 in Density, 6 in Fluid; less Argon
    const LibraryCard *pc = find(cards, "PC-Molded");  // "2200,00 MPa"
    CHECK(pc && pc->card.ok() && near(value(pc, "YoungsModulus"), 2200));
    const LibraryCard *g = find(cards, "Steel-Generic");
    CHECK(g && g->group == "Standard/Metal/Steel");
    CHECK(near(value(g, "YoungsModulus"), 200000));
}

CASE(the_installed_library_is_found_before_the_one_in_the_sources)
{
    const QString base = QDir::temp().filePath("gf-test-shipped-materials");
    QDir(base).removeRecursively();
    QDir().mkpath(base + "/bin");
    // From a build: only the sources' copy.
    auto folders = shippedMaterialFolders(base + "/bin", GF_SHIPPED_MATERIALS);
    CHECK(folders.size() == 1 && folders[0].path == QString(GF_SHIPPED_MATERIALS) + "/freecad");
    // Installed: <prefix>/share/gridforge/materials/freecad beside <prefix>/bin.
    QDir().mkpath(base + "/share/gridforge/materials/freecad");
    folders = shippedMaterialFolders(base + "/bin", GF_SHIPPED_MATERIALS);
    CHECK(folders.size() == 1
          && folders[0].path == QDir::cleanPath(base + "/share/gridforge/materials/freecad"));
    CHECK(folders.size() == 1 && folders[0].name == "GridForge (FreeCAD 26.3)");
    QDir(base).removeRecursively();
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
