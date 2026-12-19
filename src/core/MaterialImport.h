#pragma once

// Importing cards into the user's library (docs/material-window.md, step
// 1b). GridForge looks in no other program's folders (David, 2026-12-19):
// cards from elsewhere, FreeCAD's included, are copied in, as PrePoMax,
// SolidWorks and Fusion take in another's materials. A copy cannot change
// or vanish under a study when the other program is updated.
//
// A card goes in as <library>/<file name>; a folder as <library>/<folder
// name>/..., its subfolders kept as the cards' groups. Every card is
// copied unchanged, and recorded in <library>/imports.json: the file, where
// it came from, its SHA-256 and when.

#include "core/MaterialLibrary.h"

#include <QDateTime>
#include <QString>
#include <QStringList>

#include <vector>

namespace gf::core {

struct ImportedCard {
    QString from;         // the file offered
    QString to;           // where it is in the library, when copied
    bool copied = false;
    // "imported"; "imported as X-2.FCMat: X.FCMat was taken"; "already in
    // the library as X.FCMat"; or why it was refused.
    QString note;
};

// `sources` are cards and folders of cards; one entry per card, in order.
std::vector<ImportedCard> importCards(const QStringList &sources, const QString &library,
                                      const QDateTime &when = QDateTime::currentDateTimeUtc());

// The user's library: <data>/GridForge/materials (as the user's toolkits
// are in <data>/GridForge/toolkits), "My cards".
LibraryFolder userMaterialFolder();

} // namespace gf::core
