#pragma once

// HDF5 as VTK links it here (Ubuntu 26.04's VTK 9.5 against
// libhdf5_openmpi 1.14, H5_HAVE_THREADSAFE undefined) is not thread-safe:
// two threads in it at once crashed the window (2026-12-08, the results
// read on a worker while a comparison read them on the window's thread).
// Every HDF5 read or write in GridForge, and every HDF5 reader or writer's
// destruction (it closes its file), happens while this lock is held.

#include <QString>

#include <mutex>

namespace gf::core {

std::unique_lock<std::recursive_mutex> lockHdf5();

// The times HDF5 keeps in every object's header (its "object modification
// time" message, unless an object is made with times untracked, which
// VTK's writer does not ask) cleared to 0 in the file at `path`, so the
// same contents written twice are the same bytes (study spec 2.3). The
// headers are found through HDF5 (each object's address), and each read
// as the format specifies a version 1 object header: messages of 8 bytes'
// head, continuation chunks followed. False, and *error, on any header
// not of version 1 or a file not as expected; the file is then unchanged
// only if no header was touched yet.
bool clearObjectTimes(const QString &path, QString *error);

// What a reader left open of the file at `path` closed: its groups,
// datasets, types and attributes, then the file itself. VTK 9.5's
// vtkHDFReader leaves a partitioned collection's groups open (/VTKHDF,
// each Block<n> and its PointData, CellData and FieldData) after it is
// gone, so the file stays open until the process ends: Windows then will
// not move or remove it (2026-12-13). Called once a reader is destroyed,
// as nothing may use what it closes; the number of objects closed.
int closeLeftOpen(const QString &path);

// Declared just before a reader, so it outlives it: when the scope ends,
// the reader gone, what it left open of `path` is closed.
class LeftOpenClosed
{
public:
    explicit LeftOpenClosed(const QString &path) : m_path(path) {}
    ~LeftOpenClosed() { closeLeftOpen(m_path); }
    LeftOpenClosed(const LeftOpenClosed &) = delete;
    LeftOpenClosed &operator=(const LeftOpenClosed &) = delete;

private:
    QString m_path;
};

} // namespace gf::core
