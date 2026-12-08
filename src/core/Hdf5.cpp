#include "core/Hdf5.h"

namespace gf::core {

std::unique_lock<std::recursive_mutex> lockHdf5()
{
    static std::recursive_mutex hdf5;
    return std::unique_lock<std::recursive_mutex>(hdf5);
}

} // namespace gf::core
