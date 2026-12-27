// FreeCAD material cards read into a study's units (study spec, 4.3),
// against cards with known values (fixtures/materials/README.md): one of
// FreeCAD's own (1.1.4 and 26.3), one TenSense wrote, the rest by hand.

#include "core/MaterialCard.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QFile>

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

QString card(const char *file) { return QString(GF_FIXTURES) + "/materials/" + file; }

bool near(double a, double b) { return std::abs(a - b) <= 1e-12 * std::abs(b); }

double value(const MaterialCard &c, const char *key)
{
    const auto it = c.values.find(key);
    return it == c.values.end() ? NAN : it->second.value;
}

} // namespace

CASE(freecads_own_card_is_read_in_millimetres)
{
    const MaterialCard c = readMaterialCard(card("Steel-Generic.FCMat"), Units::MillimetreNewtonSecond);
    CHECK(c.ok());
    CHECK(c.name == "Steel-Generic");
    CHECK(near(value(c, "YoungsModulus"), 200000));
    CHECK(near(value(c, "PoissonRatio"), 0.3));
    CHECK(near(value(c, "Density"), 7.9e-9));  // 7900 kg/m^3 in t/mm^3
    CHECK(c.values.count("YoungsModulus") && c.values.at("YoungsModulus").asWritten == "200000 MPa");
    CHECK(near(value(c, "ThermalConductivity"), 50));
    CHECK(c.values.size() == 6);  // elastic and thermal; its other models are not read
}

CASE(freecads_own_card_is_read_in_si)
{
    const MaterialCard c = readMaterialCard(card("Steel-Generic.FCMat"), Units::MetreNewtonSecond);
    CHECK(near(value(c, "YoungsModulus"), 2e11));
    CHECK(near(value(c, "Density"), 7900));
}

// FreeCAD's LinearElastic model inherits its Density model, and 135 of
// FreeCAD 26.3's 146 cards keep their density there (2026-12-19).
CASE(a_density_written_in_the_linear_elastic_model_is_read)
{
    const MaterialCard c = readMaterialCard(card("Steel-S235JR.FCMat"), Units::MetreNewtonSecond);
    CHECK(c.ok());
    CHECK(near(value(c, "YoungsModulus"), 2.1e11));
    CHECK(near(value(c, "PoissonRatio"), 0.3));
    CHECK(near(value(c, "Density"), 7800));
    CHECK(c.values.count("Density") && c.values.at("Density").asWritten == "7800 kg/m^3");
}

// FreeCAD's appearance cards have no Models at all, only colors: a card
// with nothing a solver reads, not a broken one (2026-12-19).
CASE(a_card_with_only_an_appearance_is_read_with_no_values)
{
    const MaterialCard c = readMaterialCard(card("appearance-Steel.FCMat"), Units::MillimetreNewtonSecond);
    CHECK(c.ok());
    CHECK(c.name == "Steel");
    CHECK(c.values.empty());
}

// A decimal comma, read as FreeCAD's quantity lexer reads it (2026-12-19).
CASE(a_decimal_comma_is_read_as_freecad_reads_it)
{
    const MaterialCard c = readMaterialCard(card("comma-decimal.FCMat"), Units::MillimetreNewtonSecond);
    CHECK(c.ok());
    CHECK(near(value(c, "YoungsModulus"), 2200.5));
    CHECK(near(value(c, "PoissonRatio"), 0.37));
}

// A fluid's card (FreeCAD's Fluid model, added 2026-12-13): its density
// and kinematic viscosity, which a flow needs; a viscosity of 1.005e-6
// m^2/s is 1.005 mm^2/s.
CASE(freecads_water_card_gives_a_fluids_density_and_viscosity)
{
    const MaterialCard mm = readMaterialCard(card("Water.FCMat"), Units::MillimetreNewtonSecond);
    CHECK(mm.ok());
    CHECK(near(value(mm, "Density"), 9.98e-10));  // 998 kg/m^3 in t/mm^3
    CHECK(near(value(mm, "KinematicViscosity"), 1.005));
    CHECK(mm.values.count("KinematicViscosity") && mm.values.at("KinematicViscosity").asWritten == "1.005e-6 m^2/s");
    CHECK(near(value(mm, "ThermalConductivity"), 0.591));
    CHECK(near(value(mm, "RelativePermittivity"), 80));
    CHECK(near(value(mm, "RelativePermeability"), 0.999992));
    CHECK(near(value(mm, "ElectricalConductivity"), 5.5e-6));
    CHECK(mm.values.size() == 8);  // with its thermal three, its permittivity, conductivity and permeability; its dynamic viscosity and other models are not read
    const MaterialCard si = readMaterialCard(card("Water.FCMat"), Units::MetreNewtonSecond);
    CHECK(near(value(si, "Density"), 998));
    CHECK(near(value(si, "KinematicViscosity"), 1.005e-6));
}

// Copper's 59.59 MS/m, in S/m whatever the study's units.
CASE(a_metals_electrical_conductivity_is_read_in_siemens_per_meter)
{
    for (Units units : {Units::MillimetreNewtonSecond, Units::MetreNewtonSecond})
        CHECK(near(value(readMaterialCard(GF_MATERIALS "/freecad/Standard/Metal/Copper/Copper-Generic.FCMat", units), "ElectricalConductivity"), 59.59e6));
}

// FreeCAD's Graphite card gives a relative permittivity of 0.7, less than
// empty space's: said, and the card kept for the rest.
CASE(a_permittivity_below_empty_spaces_is_said_and_left_out)
{
    const MaterialCard c = readMaterialCard(GF_MATERIALS "/freecad/Standard/Carbon/Graphite.FCMat", Units::MillimetreNewtonSecond);
    CHECK(c.ok() && c.values.count("YoungsModulus") && !c.values.count("RelativePermittivity"));
    CHECK(c.unread.count("RelativePermittivity")
          && c.unread.at("RelativePermittivity") == "RelativePermittivity \"0.7\": below 1, that of empty space");
}

CASE(a_card_tensense_wrote_is_read_from_the_other_elastic_model)
{
    const MaterialCard c = readMaterialCard(card("tensense-ro.FCMat"), Units::MillimetreNewtonSecond);
    CHECK(c.ok());
    CHECK(near(value(c, "YoungsModulus"), 199900));  // 199.9 GPa
    CHECK(!c.values.count("PoissonRatio") && !c.values.count("Density"));
}

CASE(other_units_are_converted)
{
    const MaterialCard mm = readMaterialCard(card("hand-units.FCMat"), Units::MillimetreNewtonSecond);
    CHECK(near(value(mm, "YoungsModulus"), 70000));
    CHECK(near(value(mm, "PoissonRatio"), 0.33));
    CHECK(near(value(mm, "Density"), 2.7e-9));
    const MaterialCard si = readMaterialCard(card("hand-units.FCMat"), Units::MetreNewtonSecond);
    CHECK(near(value(si, "YoungsModulus"), 7e10));
    CHECK(near(value(si, "Density"), 2700));
}

CASE(a_unit_not_known_is_refused_not_guessed)
{
    const MaterialCard c = readMaterialCard(card("odd-unit.FCMat"), Units::MillimetreNewtonSecond);
    CHECK(c.error == "odd-unit.FCMat: YoungsModulus \"29000000 psi\": psi is not a unit GridForge converts "
                     "(Pa, kPa, MPa, GPa, N/mm^2, N/m^2)");
}

// A card with one steel's elastic values and the Thermal model given.
MaterialCard thermalCard(const QByteArray &thermal, Units units)
{
    QTemporaryDir dir;
    QFile f(dir.filePath("hot.FCMat"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("General:\n  Name: \"Hot\"\nModels:\n  LinearElastic:\n"
            "    UUID: '7b561d1d-fb9b-44f6-9da9-56a4f74d7536'\n    YoungsModulus: \"210000 MPa\"\n"
            "  Thermal:\n    UUID: '9959d007-a970-4ea7-bae4-3eb1b8b883c7'\n" + thermal);
    f.close();
    return readMaterialCard(f.fileName(), units);
}

// FreeCAD's Thermal model (Resources/Models/Thermal/Thermal.yml), in the
// units its own cards write. In mm, N, s, W/(m K) is N/(s K), one to one;
// J/(kg K) is 1e6 mJ/(t K).
CASE(a_cards_thermal_values_are_read)
{
    const QByteArray steel = "    ThermalConductivity: \"50 W/m/K\"\n    SpecificHeat: \"460.5 J/kg/K\"\n"
                             "    ThermalExpansionCoefficient: \"0.000011 m/m/K\"\n";
    const MaterialCard mm = thermalCard(steel, Units::MillimetreNewtonSecond);
    CHECK(mm.ok() && near(value(mm, "ThermalConductivity"), 50) && near(value(mm, "SpecificHeat"), 460.5e6)
          && near(value(mm, "ThermalExpansionCoefficient"), 1.1e-5));
    CHECK(mm.values.count("ThermalConductivity") && mm.values.at("ThermalConductivity").asWritten == "50 W/m/K");
    const MaterialCard si = thermalCard(steel, Units::MetreNewtonSecond);
    CHECK(near(value(si, "ThermalConductivity"), 50) && near(value(si, "SpecificHeat"), 460.5)
          && near(value(si, "ThermalExpansionCoefficient"), 1.1e-5));
    // Its cards' other spellings: micrometres (either of the two signs),
    // per kelvin alone, kilojoules, a decimal comma.
    for (const char *written : {"16.9 \xc2\xb5m/m/K", "16.9 \xce\xbcm/m/K", "1.69e-5 1/K", "16,9 \xc2\xb5m/m/K"})
        CHECK(near(value(thermalCard(QByteArray("    ThermalExpansionCoefficient: \"") + written + "\"\n",
                                     Units::MillimetreNewtonSecond), "ThermalExpansionCoefficient"), 1.69e-5));
    CHECK(near(value(thermalCard("    SpecificHeat: \"1.04 kJ/kg/K\"\n", Units::MetreNewtonSecond), "SpecificHeat"), 1040));
}

// A thermal value not understood leaves the card usable for what it was
// before thermal values were read, and is said, not dropped.
CASE(a_thermal_value_not_understood_is_said_and_the_rest_kept)
{
    const MaterialCard c = thermalCard("    ThermalConductivity: \"30 BTU/h/ft/F\"\n", Units::MillimetreNewtonSecond);
    CHECK(c.ok() && near(value(c, "YoungsModulus"), 210000) && !c.values.count("ThermalConductivity"));
    CHECK(c.unread.count("ThermalConductivity")
          && c.unread.at("ThermalConductivity") == "ThermalConductivity \"30 BTU/h/ft/F\": BTU/h/ft/F is not a unit "
                                                   "GridForge converts (W/m/K)");
}

CASE(a_poissons_ratio_with_a_unit_is_refused)
{
    const MaterialCard c = readMaterialCard(card("poisson-unit.FCMat"), Units::MillimetreNewtonSecond);
    CHECK(c.error == "poisson-unit.FCMat: PoissonRatio \"0.3 MPa\": Poisson's ratio has no unit");
}

CASE(a_file_that_is_not_yaml_is_refused)
{
    const MaterialCard c = readMaterialCard(card("broken.FCMat"), Units::MillimetreNewtonSecond);
    CHECK(c.error.startsWith("broken.FCMat: not a material card: "));
    const MaterialCard missing = readMaterialCard(card("no-such.FCMat"), Units::MillimetreNewtonSecond);
    CHECK(missing.error == "cannot read " + card("no-such.FCMat"));
}

CASE(the_study_fills_from_cards_and_says_where_each_value_came_from)
{
    QString error;
    Setup s = readSetup(QJsonDocument::fromJson(R"({
        "units": "mm-N-s",
        "groups": {"Part": {"solids": [1]}},
        "materials": {"Steel": {"card": "materials/Steel-Generic.FCMat",
                                "values": {"YoungsModulus": 210000}}},
        "assign": {"Part": "Steel"},
        "steps": [{"name": "S", "kind": "static"}]})").object(), &error);
    CHECK(error.isEmpty());
    CHECK(fillFromCards(s, GF_FIXTURES, &error) && error.isEmpty());
    const Material *m = s.material("Steel");
    CHECK(m && m->values.at("YoungsModulus") == 210000);  // the study's own value wins
    CHECK(m && near(m->values.at("PoissonRatio"), 0.3) && near(m->values.at("Density"), 7.9e-9));
    CHECK(m && m->source.at("YoungsModulus") == "entered in the study");
    CHECK(m && m->source.at("PoissonRatio") == "0.3 in Steel-Generic.FCMat");
    CHECK(m && m->source.at("Density") == "7900 kg/m^3 in Steel-Generic.FCMat");
}

CASE(a_card_that_cannot_be_read_stops_the_study)
{
    QString error;
    Setup s = readSetup(QJsonDocument::fromJson(R"({
        "units": "mm-N-s",
        "groups": {"Part": {"solids": [1]}},
        "materials": {"Odd": {"card": "materials/odd-unit.FCMat"}},
        "assign": {"Part": "Odd"},
        "steps": [{"name": "S", "kind": "static"}]})").object(), &error);
    CHECK(!fillFromCards(s, GF_FIXTURES, &error));
    CHECK(error.startsWith("material Odd: odd-unit.FCMat: YoungsModulus"));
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
