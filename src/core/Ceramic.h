#pragma once

// The piezoelectric ceramics GridForge knows, with all the numbers one takes: a
// ceramic poled along p is as stiff every way across p and otherwise along it,
// and moves with a field by three constants (study spec 4.20).
//
// The numbers are Morgan Electro Ceramics' (Berlincourt, Krueger and Near,
// "Properties of Morgan Electro Ceramic Ceramics", Technical Publication
// TP-226, section III): typical ones at room temperature and small signals,
// which its authors say vary from batch to batch. Its elastic, piezoelectric and
// dielectric tables were held against each other (2026-12-27); they agree, but
// for one: see PZT-8's d31 in Ceramic.cpp.

#include <QString>

#include <array>
#include <optional>
#include <vector>

namespace gf::core {

struct Ceramic {
    QString name;
    // Compliance with the electrodes joined (constant field), 1/Pa; 3 is along the poling.
    double s11 = 0, s12 = 0, s13 = 0, s33 = 0, s44 = 0;
    double d31 = 0, d33 = 0, d15 = 0;  // strain for a field, free to move, m/V
    double k11 = 0, k33 = 0;           // relative permittivity, free to move
    double density = 0;                // kg/m3
    double curie = 0;                  // degrees C: warmer, its poling is lost
    QString note;                      // what was changed from the source, or empty
};
const std::vector<Ceramic> &ceramics();
const Ceramic *ceramic(const QString &name);  // or nullptr

// The same in space, poled along a direction: stress = stiffness strain - coupling^T
// field, charge = coupling strain + permittivity field. Strains and stresses in the
// order xx yy zz yz xz xy, the shears engineering ones.
struct PoledCeramic {
    std::array<std::array<double, 6>, 6> stiffness{};     // at constant field, Pa
    std::array<std::array<double, 6>, 3> coupling{};      // C/m2
    std::array<std::array<double, 3>, 3> permittivity{};  // at constant strain, F/m
};
// None for a direction without a length.
std::optional<PoledCeramic> poled(const Ceramic &of, const std::array<double, 3> &along);

} // namespace gf::core
