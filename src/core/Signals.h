#pragma once

// Being asked to stop, as the toolkits spec (section 5) and gf-study
// have it: SIGTERM, and SIGINT (Ctrl+C) where a person runs the program.
// POSIX's sigaction where there is one, the C library's signal on
// Windows, which has no SIGTERM from another process: a run's Stop there
// is still to be made (ROADMAP, Windows and macOS).

#include <initializer_list>

namespace gf::core {

// `handler` called on each of `which`; it only sets a flag.
void catchSignals(std::initializer_list<int> which, void (*handler)(int));

} // namespace gf::core
