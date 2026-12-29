#pragma once

// FreeCAD 1.x material cards (.FCMat, YAML), the part a solver needs, in a
// study's units (study spec, section 4.3). Read by the models' UUIDs:
//
//   IsotropicLinearElastic  f6f9e48c-b116-4e82-ad7f-3659a9219c50  E, nu
//   LinearElastic           7b561d1d-fb9b-44f6-9da9-56a4f74d7536  E, nu, density
//   Density                 454661e5-265b-4320-8e6f-fcf6223ac3af  density
//
// (FreeCAD 1.1's own cards use the first, TenSense writes the second;
// both checked in FreeCAD 1.1.4's model files. LinearElastic inherits
// the Density model, and most of FreeCAD 26.3's cards keep their density
// there.) Values carry their unit
// ("200000 MPa", "7900 kg/m^3"); a unit not known here is refused by name,
// never guessed. A card's Inherits are not followed in version 1.

#include "core/Setup.h"

#include <QString>
#include <QStringList>

#include <map>

namespace gf::core {

struct CardValue {
    double value = 0;  // in the study's units
    QString asWritten; // "200000 MPa"
    int line = 0;      // in the card that gave it, from 1
    QString from;      // that card's file, when a parent card gave it (MaterialLibrary)
};

struct MaterialCard {
    QString name;  // General.Name; the file's base name when the card cannot be read
    QString uuid;  // General.UUID
    QString parentUuid;  // Inherits' UUID, if any
    QString author, license;  // General.Author, General.License
    QString standardCode, materialNumber;  // MaterialStandard's StandardCode, MaterialNumber
    std::map<QString, CardValue> values;  // "YoungsModulus", "Density", "ThermalConductivity", ...
    // A thermal value not understood ("ThermalConductivity"), and why; the
    // card stays usable for the rest.
    std::map<QString, QString> unread;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

MaterialCard readMaterialCard(const QString &path, Units units);

// Fills each material's values the study does not give from its card
// (paths relative to studyDir), and records where each came from in
// Material::source. False with *error set if a card cannot be read.
bool fillFromCards(Setup &setup, const QString &studyDir, QString *error);

// Whether its stiffness goes by direction (core/Orientation), its card in `studyDir` asked where the
// study's own values do not say.
bool byDirection(const Material &material, const QString &studyDir, Units units);

} // namespace gf::core
