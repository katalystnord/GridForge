#pragma once

// The material library: every card in a list of folders (docs/material-
// window.md, step 1). The reader knows no platform and no install: which
// folders to read is the caller's: shippedMaterialFolders and
// userMaterialFolder (cards from elsewhere are imported into it,
// MaterialImport).
//
// A card that names a parent (`Inherits`) is filled from it as FreeCAD
// 26.3 does (MaterialLoader::dereference): each value the card does not
// give comes from the parent, the parent's own parent first. A parent in
// no folder read is noted, not an error, as FreeCAD only logs it. In
// FreeCAD 26.3 every parent named is one of its appearance cards (colors
// only, no value a solver reads), which GridForge does not ship: so 121
// of GridForge's own cards note a missing parent, and lose nothing.

#include "core/MaterialCard.h"

#include <QString>

#include <vector>

namespace gf::core {

struct LibraryFolder {
    QString name;  // "GridForge (FreeCAD 26.3)", "My cards"
    QString path;
    // What keys its cards (core::cardKey), kept when the name changes with
    // a new version: "gridforge", "user"; empty: the name.
    QString id;
};

struct LibraryCard {
    MaterialCard card;     // a card that cannot be used has card.error, the reason
    QString library;       // LibraryFolder::name
    QString libraryId;     // LibraryFolder::id, or its name when it has none
    QString path;          // the card's file
    QString group;         // its folder below the library's, "Standard/Metal/Steel"; "" at the top
    QStringList parents;   // the files of the cards it inherits from, the nearest first
    QString parentMissing; // the parent's UUID, when the card names one no folder holds
};

// Folder by folder as given, then by group and file name. A folder that
// does not exist gives no cards.
std::vector<LibraryCard> readLibrary(const std::vector<LibraryFolder> &folders, Units units);

// The files of the cards the card at `path` takes values from, the nearest
// first: what a study needs beside it. None for a card that gives all its
// own, or in none of the folders.
QStringList parentCards(const std::vector<LibraryFolder> &folders, const QString &path);

// Where a value came from: "210000 MPa, Steel-S235JR.FCMat line 28", with
// ", inherited" when the parent gave it. Empty for a value not read.
QString valueSource(const LibraryCard &card, const QString &key);

// GridForge's own cards: <program>/../share/gridforge/materials/freecad
// when installed, else `compiled` (the sources' resources/materials)
// + "/freecad", when it exists.
std::vector<LibraryFolder> shippedMaterialFolders(const QString &programDir, const QString &compiled);

} // namespace gf::core
