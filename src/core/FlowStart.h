#pragma once

// A steady flow begun from another's answer instead of from still fluid
// (2026-12-28): the solver still finishes it, in fewer iterations. The solved
// fields are kept in the study's folder, and the flow step says which, by
// their hash, whose they are and what their speeds are to be multiplied by.

#include <QString>
#include <QStringList>

namespace gf::core {

struct FlowStart {
    QString folder;    // in the study's folder, a name
    QString from;      // whose flow it is, in words
    double scale = 1;  // the speeds asked for over the speeds it was solved for
    QString sha256;    // of the fields (startHash)
};

// The fields a start may hold, as OpenFOAM names them.
inline const QStringList kStartFields{"U", "p", "k", "omega", "nut", "phi"};

// One hash over the fields in a folder, by name; empty when U or p is not there.
QString startHash(const QString &folder);

// The fields copied from one folder to another, those there are; what was
// there before is taken away. False with *error.
bool copyStart(const QString &from, const QString &to, QString *error);

} // namespace gf::core
