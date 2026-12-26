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

class QIODevice;

namespace gf::core {

// All of the bytes written. On a full disk QSaveFile writes some of them, and
// its commit() still says yes (tried 2026-12-26): the size is what tells.
bool writeAll(QIODevice &file, const QByteArray &bytes);

// False with *error naming the file and what the system said.
bool replaceFile(const QString &path, const QByteArray &bytes, QString *error = nullptr);

// Whether `path` is `folder` or in it, links followed, and by names as the
// system compares them (Windows and macOS: not by case). Neither need be
// there yet. By the paths' text alone a folder reached through a link was
// another one, and a mesh check written there removed the study's own
// geometry (review 2026-12-26).
bool liesIn(const QString &path, const QString &folder);

} // namespace gf::core
