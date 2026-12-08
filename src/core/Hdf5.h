#pragma once

// HDF5 as VTK links it here (Ubuntu 26.04's VTK 9.5 against
// libhdf5_openmpi 1.14, H5_HAVE_THREADSAFE undefined) is not thread-safe:
// two threads in it at once crashed the window (2026-12-08, the results
// read on a worker while a comparison read them on the window's thread).
// Every HDF5 read or write in GridForge, and every HDF5 reader or writer's
// destruction (it closes its file), happens while this lock is held.

#include <mutex>

namespace gf::core {

std::unique_lock<std::recursive_mutex> lockHdf5();

} // namespace gf::core
