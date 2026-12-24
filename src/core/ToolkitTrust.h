#pragma once

// A study may bring a toolkit of its own (toolkits spec, section 3), which
// is a program its maker chose. It is not run, nor asked its version, until
// the user has allowed it, as VS Code's workspace trust and Blender's
// Trusted Source have it; before 2026-12-24 opening a study was enough to
// start one. Kept by what the toolkit holds, not where it is: a copy of the
// study (a mesh check's, a parameter study's cases) is not asked about
// again, and a toolkit changed since is.

#include "core/Toolkit.h"

namespace gf::core {

// SHA-256 over every file in the toolkit's folder, with its path in it, and
// over the program its command names where that is a file elsewhere in the
// study. Empty if any cannot be read: never trusted.
QString toolkitContents(const Toolkit &t, const QString &studyFolder);

// Where the allowed ones are kept: the file GF_TRUSTED_TOOLKITS names, else
// GridForge/trusted-toolkits.json with the user's settings.
QString trustedToolkitsFile();

// Every toolkit in the study's own toolkits/ marked `held` unless allowed.
void holdUntrusted(ToolkitSet &set, const QString &studyFolder);

// The held ones, and each allowed from now on; false, with *error, if that
// cannot be written.
std::vector<Toolkit> heldToolkits(const ToolkitSet &set);
bool trustToolkit(const Toolkit &t, const QString &studyFolder, QString *error);

// Why a held toolkit does not run, in words.
QString heldWords(const Toolkit &t);

} // namespace gf::core
