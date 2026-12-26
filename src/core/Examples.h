// The worked examples GridForge ships (examples/): found, listed, and copied
// to where they can be written, since an installed folder cannot.
#pragma once

#include <QString>

#include <vector>

namespace gf::core {

struct Example {
    QString name;    // its folder's
    QString title;   // its README's first line
    QString folder;
    QString study;   // the study's folder within it, "" where it is itself one
};

// <program>/../share/gridforge/examples when installed, else `compiled` (the
// sources' examples), else empty.
QString shippedExamplesFolder(const QString &programDir, const QString &compiled);

// Those in `folder` that hold a study, by title.
std::vector<Example> examples(const QString &folder);

// The example copied into a new folder of its name in `into` (its name and a
// number where that is taken), its results left behind. The study's folder to
// open; empty, with the error, if it could not be.
QString copyExample(const Example &example, const QString &into, QString *error);

} // namespace gf::core
