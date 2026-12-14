#pragma once

// A file replaced whole, never half written: the bytes go to a file beside
// it, which then takes its place (QSaveFile).
//
// On Windows a file cannot be replaced while another process has it open
// to read, as Qt opens files without FILE_SHARE_DELETE: a study edited in
// the window failed with "Access is denied" while gf-study status read it
// (ports, 2026-12-14). Such a reader holds it for milliseconds, so the
// replacing is tried again for up to two seconds before it is given up.

#include <QByteArray>
#include <QString>

namespace gf::core {

// False with *error naming the file and what the system said.
bool replaceFile(const QString &path, const QByteArray &bytes, QString *error = nullptr);

} // namespace gf::core
