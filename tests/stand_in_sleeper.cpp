// A program that waits, for core/ProcessTree's tests: sleeps the seconds
// given (60 if none). With IGNORE_STOP set it does not end when asked
// (SIGTERM, where there is one), as a toolkit that hangs would not.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#ifndef _WIN32
#include <csignal>
#endif

int main(int argc, char **argv)
{
#ifndef _WIN32
    if (std::getenv("IGNORE_STOP"))
        std::signal(SIGTERM, SIG_IGN);
#endif
    // Said once it would ignore a stop: asked before, it would not have.
    std::puts("ready");
    std::fflush(stdout);
    const int seconds = argc > 1 ? std::stoi(argv[1]) : 60;
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    return 0;
}
