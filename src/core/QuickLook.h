#pragma once

// A quick look at a study's strength (2026-12-28): the study solved by
// CalculiX as it is, on elements twice as large, in a folder beside it. A
// real solve, about two to six times sooner on the worked examples
// (docs/quick-look.md), and never taken for the study's: the set-up says "quick look", so the job, the
// results and every picture of them do. The study is not touched.

#include "core/Study.h"

#include <QJsonObject>
#include <QString>

namespace gf::core {

// The study (study.json's object) made coarse: its first CalculiX solve on a
// mesh made in the study, that mesh and its geometry, nothing after them. Every size twice as large, one element fewer
// asked for through a thin wall, and always curved elements: straight ones
// this large bend far too little (docs/survey/surrogates.md, section 9).
// Empty, and *error, when there is no quick look at it.
QJsonObject quickLookStudy(const QJsonObject &study, QString *error);

// Why there is none, in words; empty if there is.
QString whyNoQuickLook(const Study &study);

// Where it is solved: beside the study, as a parameter study's cases are.
QString quickLookFolder(const QString &studyFolder);

// What a quick look's results say of themselves, from what its set-up says.
QString quickLookWords(const QString &how);

} // namespace gf::core
