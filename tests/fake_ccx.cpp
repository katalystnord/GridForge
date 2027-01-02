// Stands in for ccx in the tests, so they run where ccx is not installed,
// on Linux, macOS and Windows alike (it was a shell script, which Windows
// cannot start as a program; 2026-12-14). Built as ccx (ccx.exe) into the
// build's tests/fake-ccx/, and named to GridForge by GF_CCX.
//
// Called as ccx is (ccx -i JOB, in the job's work folder), it replays what
// ccx 2.23 really wrote for the fixture in $FAKE_CCX_FROM (its job
// $FAKE_CCX_JOB, "tension" if unset): the log on standard output, then
// .sta, .cvg and .frd under the job name asked for. Asked -v, it answers
// as ccx 2.23 does. The rest is set by the environment:
//
//   FAKE_CCX_FAIL        fails as ccx does on a bad deck: an *ERROR line and
//                        exit 201; "cutbacks": as it gives up on a solve,
//                        exit 201; "quiet": the error printed, the results
//                        written all the same, and exit 0, which no ccx has
//                        been seen to do (the adapter must not pass them on)
//   FAKE_CCX_SLOW        the first increment written, then a wait of that
//                        many seconds, as ccx deep in a long solve (only ever
//                        cancelled). On Linux and macOS the wait is sleep's
//                        own process, as the shell stand-in's was: a test
//                        that looks for it afterwards gives a number only it
//                        uses (60.<its process id>)
//   FAKE_CCX_GATE        the first increment written, then a wait until the
//                        file it names exists, then the rest as ccx would
//   FAKE_CCX_RENDEZVOUS  a folder where each solve leaves its mark, then
//                        waits (60 s at most, else fails) until
//                        $FAKE_CCX_RENDEZVOUS_COUNT (2 if unset) solves have:
//                        proof that they ran at the same time
//   FAKE_CCX_DIFFER      a solver that does not repeat itself: the .frd's
//                        last value line has its first number's last digit
//                        before an exponent made 7
//   FAKE_CCX_PIDFILE     its process id written there as it starts: a test
//                        that kills the adapter looks for it afterwards
//   FAKE_CCX_THREADS     a file to write CCX_NPROC_EQUATION_SOLVER to, as it came
//   FAKE_CCX_TERM_PARENT a Stop pressed just as ccx ends: SIGTERM to the
//                        adapter (this program's parent), then exit 0
//                        (Linux and macOS: Windows has no SIGTERM)

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <regex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <process.h>
#else
#include <csignal>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

std::string env(const char *name, const std::string &otherwise = {})
{
    const char *v = std::getenv(name);
    return v ? std::string(v) : otherwise;
}

bool set(const char *name) { return !env(name).empty(); }

std::string readAll(const fs::path &file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "fake ccx: cannot read %s\n", file.string().c_str());
        std::exit(2);
    }
    return std::string(std::istreambuf_iterator<char>(in), {});
}

void writeAll(const fs::path &file, const std::string &bytes)
{
    std::ofstream out(file, std::ios::binary);
    out << bytes;
    if (!out) {
        std::fprintf(stderr, "fake ccx: cannot write %s\n", file.string().c_str());
        std::exit(2);
    }
}

// The first n lines, each with its own line ending, as head -n gives them.
std::string firstLines(const std::string &bytes, int n)
{
    std::size_t at = 0;
    for (int i = 0; i < n && at < bytes.size(); ++i) {
        const std::size_t end = bytes.find('\n', at);
        at = end == std::string::npos ? bytes.size() : end + 1;
    }
    return bytes.substr(0, at);
}

// The last line starting " -1" with its first "<digit>E" made "7E", as the
// shell stand-in's awk did.
std::string differ(const std::string &frd)
{
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at < frd.size()) {
        const std::size_t end = frd.find('\n', at);
        const std::size_t next = end == std::string::npos ? frd.size() : end + 1;
        lines.push_back(frd.substr(at, next - at));
        at = next;
    }
    for (auto line = lines.rbegin(); line != lines.rend(); ++line)
        if (line->rfind(" -1", 0) == 0) {
            *line = std::regex_replace(*line, std::regex("[0-9]E"), "7E", std::regex_constants::format_first_only);
            break;
        }
    std::string out;
    for (const std::string &l : lines)
        out += l;
    return out;
}

int processId()
{
#ifdef _WIN32
    return _getpid();
#else
    return int(getpid());
#endif
}

void wait(double seconds) { std::this_thread::sleep_for(std::chrono::duration<double>(seconds)); }

} // namespace

// The bolts' nodes (GFBOLTS) come after the mesh's last, and another computer's mesh
// may end at another: the fixture's numbers in its .dat are made those of the deck asked for.
std::string boltsAs(const std::string &wrote, const std::string &asked, std::string dat)
{
    auto nodes = [](const std::string &deck) {
        std::vector<std::string> out;
        const std::string card = "*NODE, NSET=GFBOLTS\n";
        size_t at = deck.find(card);
        if (at == std::string::npos)
            return out;
        for (at += card.size(); at < deck.size() && deck[at] != '*'; at = deck.find('\n', at) + 1)
            out.push_back(deck.substr(at, deck.find(',', at) - at));
        return out;
    };
    const std::vector<std::string> from = nodes(wrote), to = nodes(asked);
    for (size_t b = 0; b < from.size() && b < to.size(); ++b)
        dat = std::regex_replace(dat, std::regex("(^|\n)( +)" + from[b] + " "), "$1$02" + to[b] + " ");
    return dat;
}

int main(int argc, char *argv[])
{
#ifdef _WIN32
    // The log's bytes as ccx wrote them, no line endings changed.
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    const std::string first = argc > 1 ? argv[1] : "";
    if (first == "-v") {
        std::fputs("This is Version 2.23\n\n", stdout);
        return 0;
    }
    if (first != "-i" || argc < 3) {
        std::fputs("fake ccx: called without -i\n", stderr);
        return 2;
    }
    const std::string job = argv[2];
    if (set("FAKE_CCX_PIDFILE"))
        writeAll(env("FAKE_CCX_PIDFILE"), std::to_string(processId()));
    if (!fs::is_regular_file(job + ".inp")) {
        std::fprintf(stderr, "fake ccx: no %s.inp\n", job.c_str());
        return 2;
    }
    if (set("FAKE_CCX_THREADS"))
        writeAll(env("FAKE_CCX_THREADS"), env("CCX_NPROC_EQUATION_SOLVER", "not said"));
    if (!set("FAKE_CCX_FROM")) {
        std::fputs("fake ccx: FAKE_CCX_FROM must name a fixture folder\n", stderr);
        return 2;
    }
    const fs::path from = env("FAKE_CCX_FROM");
    const std::string fixture = env("FAKE_CCX_JOB", "tension");
    if (set("FAKE_CCX_FAIL")) {
        std::fputs(env("FAKE_CCX_FAIL") == "cutbacks"
                       ? " *ERROR: too many cutbacks\n best solution and residuals are in the frd file\n"
                       : " *ERROR reading *MATERIAL. Card image:\n        *MATERIAL\n",
                   stdout);
        std::fflush(stdout);
        if (env("FAKE_CCX_FAIL") != "quiet")
            return 201;
    }
    const std::string log = readAll(from / "ccx.log");
    std::fwrite(log.data(), 1, log.size(), stdout);
    std::fflush(stdout);
    const std::string sta = readAll(from / (fixture + ".sta"));

    if (set("FAKE_CCX_SLOW")) {
        writeAll(job + ".sta", firstLines(sta, 3));
        const std::string seconds = env("FAKE_CCX_SLOW");
#ifndef _WIN32
        // sleep's own process in this one's place, as the shell's exec.
        execlp("sleep", "sleep", seconds.c_str(), static_cast<char *>(nullptr));
#endif
        wait(std::atof(seconds.c_str()));
        return 0;
    }
    if (set("FAKE_CCX_GATE")) {
        writeAll(job + ".sta", firstLines(sta, 3));
        while (!fs::exists(env("FAKE_CCX_GATE")))
            wait(0.1);
    }
    if (set("FAKE_CCX_RENDEZVOUS")) {
        const fs::path meet = env("FAKE_CCX_RENDEZVOUS");
        fs::create_directories(meet);
        writeAll(meet / std::to_string(processId()), "");
        const long want = std::strtol(env("FAKE_CCX_RENDEZVOUS_COUNT", "2").c_str(), nullptr, 10);
        for (int waited = 0;; ++waited) {
            long here = 0;
            for (auto it = fs::directory_iterator(meet); it != fs::directory_iterator(); ++it)
                ++here;
            if (here >= want)
                break;
            if (waited >= 600) {
                std::fputs(" *ERROR fake ccx: alone at the rendezvous after 60 s\n", stdout);
                return 9;
            }
            wait(0.1);
        }
    }
    writeAll(job + ".sta", sta);
    writeAll(job + ".cvg", readAll(from / (fixture + ".cvg")));
    if (std::filesystem::exists(from / (fixture + ".dat")))
        writeAll(job + ".dat", boltsAs(readAll(from / (fixture + ".inp")), readAll(job + ".inp"), readAll(from / (fixture + ".dat"))));
    const std::string frd = readAll(from / (fixture + ".frd"));
    writeAll(job + ".frd", set("FAKE_CCX_DIFFER") ? differ(frd) : frd);
#ifndef _WIN32
    if (set("FAKE_CCX_TERM_PARENT"))
        kill(getppid(), SIGTERM);
#endif
    return 0;
}
