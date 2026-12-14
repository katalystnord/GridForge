// Stands in for the mesher (gf-study's mesh worker) in the tests of how
// GridForge takes a mesher that crashes, hangs or ends at once, on Linux,
// macOS and Windows alike (it was a shell script per case, which Windows
// cannot start as a program; 2026-12-14). A test copies it under the name
// that says what it does:
//
//   crashing...  says what a crash in a real mesher said ("double free or
//                corruption (out)", glibc's) and crashes: SIGABRT on Linux
//                and macOS, as the script's kill -ABRT; on Windows the
//                process ends with an access violation's code, as a crash
//                does, without Windows' crash dialog
//   slow...      waits 60 seconds, as a mesher deep in its work (stopped)
//   anything else ends at once, successfully

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

int main(int, char *argv[])
{
    const std::string name = std::filesystem::path(argv[0]).stem().string();
    if (name.rfind("crashing", 0) == 0) {
        std::fputs("double free or corruption (out)\n", stderr);
        std::fflush(stderr);
#ifdef _WIN32
        TerminateProcess(GetCurrentProcess(), 0xC0000005);  // EXCEPTION_ACCESS_VIOLATION
#endif
        std::abort();
    }
    if (name.rfind("slow", 0) == 0) {
        std::this_thread::sleep_for(std::chrono::seconds(60));
        return 0;
    }
    return 0;
}
