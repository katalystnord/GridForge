#include "core/Signals.h"

#include <csignal>

namespace gf::core {

void catchSignals(std::initializer_list<int> which, void (*handler)(int))
{
    for (const int s : which) {
#ifdef _WIN32
        std::signal(s, handler);
#else
        struct sigaction action = {};
        action.sa_handler = handler;
        sigaction(s, &action, nullptr);
#endif
    }
}

} // namespace gf::core
