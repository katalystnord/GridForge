#pragma once

// The material window's logic, apart from its widgets (docs/material-
// window.md, step 3). Each piece follows a program that does it well
// (docs/survey/materials.md, section 4): the values a study needs marked
// on every card, and what it lacks shown missing (COMSOL's required and
// used marks); a card that cannot be used saying why (Fusion); cards side
// by side (ANSYS Mechanical); the last five chosen kept (ANSYS, FreeCAD).

#include "core/MaterialLibrary.h"
#include "core/Setup.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace gf::core {

// What the study's steps need of a material, in this order: Young's
// modulus and Poisson's ratio (a solid's step), density (a gravity load,
// natural frequencies, or a flow), kinematic viscosity (a flow).
QStringList neededValues(const Setup &setup);

// "Young's modulus"; and the unit a value has in a study's units, "MPa".
QString valueLabel(const QString &key);
QString valueUnit(const QString &key, Units units);

struct ValueRow {
    QString key, label;
    QString value;   // in the study's units, as GridForge writes numbers; empty when missing
    QString unit;
    QString source;  // valueSource's; "not in this card" when missing
    bool needed = false;
};

// Every value the card gives and every one needed, in the order of
// neededValues' keys.
std::vector<ValueRow> valueRows(const LibraryCard &card, const QStringList &needed, Units units);

// Empty when the card can be used; else why not: its error, or what it
// lacks ("no Young's modulus, no Poisson's ratio").
QString unusableReason(const LibraryCard &card, const QStringList &needed);

struct CompareRow {
    QString label;      // "Young's modulus (MPa)"
    QStringList cells;  // one per card; "-" where it gives none
};
struct CompareTable {
    QStringList columns;  // the cards' names
    std::vector<CompareRow> rows;  // each value any of them gives
};
CompareTable compareCards(const std::vector<const LibraryCard *> &cards, Units units);

// The Recent list with `key` chosen: newest first, once, the last five.
QStringList remembered(const QStringList &recent, const QString &key);

// A card's name for Recent and Favorites, the same in a build and an
// install: "<library>:<group>/<file>".
QString cardKey(const LibraryCard &card);

// The card a key names, in the folders given (by id, or by name for a
// folder with none); empty when no folder holds it. Never a file outside
// its library's folder.
QString libraryCardPath(const QString &key, const std::vector<LibraryFolder> &folders);

// A material's copy of its card against the library's card it was
// chosen from: none kept, the same bytes, different, or not on this
// computer. *libraryPath the library's card when found.
enum class CardLink { None, Matches, Differs, Missing };
CardLink cardLink(const Material &material, const QString &studyFolder, const std::vector<LibraryFolder> &folders,
                  QString *libraryPath);

} // namespace gf::core
