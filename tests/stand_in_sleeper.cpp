// A program that waits, for core/ProcessTree's tests: sleeps the seconds
// given (60 if none). With IGNORE_STOP set it does not end when asked
// (SIGTERM, where there is one), as a toolkit that hangs would not. With
// STARTS_ANOTHER it starts a second one first and says its process id.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#ifndef _WIN32
#include <csignal>
#include <unistd.h>
#endif

int main(int argc, char **argv)
{
#ifndef _WIN32
    if (std::getenv("IGNORE_STOP"))
        std::signal(SIGTERM, SIG_IGN);
#endif
#ifndef _WIN32
    if (std::getenv("STARTS_ANOTHER")) {
        unsetenv("STARTS_ANOTHER");
        const pid_t other = fork();
        if (other == 0) {
            // Its "ready" to no one: in the first one's pipe, closed with
            // it, it would end this one, whoever else was to.
            if (!std::freopen("/dev/null", "w", stdout))
                _exit(1);
            execl(argv[0], argv[0], "60", static_cast<char *>(nullptr));
            _exit(1);
        }
        std::printf("%d\n", int(other));
    }
#endif
    // Said once it would ignore a stop: asked before, it would not have.
    std::puts("ready");
    std::fflush(stdout);
    const int seconds = argc > 1 ? std::stoi(argv[1]) : 60;
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    return 0;
}
