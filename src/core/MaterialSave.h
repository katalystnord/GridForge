#pragma once

// A study's material kept as a card in the user's library, "My cards"
// (docs/material-window.md), to be used in other studies: COMSOL's "Add to
// Library". The card is FreeCAD's .FCMat, which FreeCAD reads as well, with
// each value's source in its description. Nothing in the library is written
// over, and the study is left as it is.

#include "core/Setup.h"

#include <QDate>
#include <QString>
#include <QStringList>

namespace gf::core {

struct SavedCard {
    QString path;          // the card's file; empty when it could not be saved
    bool already = false;  // a card with these values was there under this name
    QStringList left;      // what the material has and a card does not hold
    QString error;
};

// Whether there is anything of `material` a card can hold: not for a foam's
// terms or a ceramic, whose numbers are not a card's.
bool canBeCard(const Material &material);

SavedCard saveMaterialCard(const Setup &setup, const QString &studyDir, const QString &material,
                           const QString &library, const QDate &when = QDate::currentDate());

} // namespace gf::core
