// Stands in for the Python that trains a model (gf-study train): called as
//   python -m gridforge.surrogate SWEEP -o MODEL
// it copies the model FAKE_MODEL names to MODEL; with none named it refuses,
// as the trainer does, with exit code 2.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

int main(int argc, char **argv)
{
    if (argc != 6 || std::string(argv[1]) != "-m" || std::string(argv[2]) != "gridforge.surrogate"
        || std::string(argv[4]) != "-o") {
        std::fprintf(stderr, "fake python: not asked to train\n");
        return 1;
    }
    std::printf("50 solved cases of 50\n");
    std::fflush(stdout);
    const char *model = std::getenv("FAKE_MODEL");
    if (!model || !*model) {
        std::fprintf(stderr, "gridforge.surrogate: a case has no stress\n");
        return 2;
    }
    std::error_code e;
    // File by file into a folder made new: not std::filesystem::copy on the
    // folder itself, which on Windows copies its attributes too.
    std::filesystem::create_directories(argv[5], e);
    for (const auto &file : std::filesystem::directory_iterator(model))
        if (!e)
            std::filesystem::copy_file(file.path(), std::filesystem::path(argv[5]) / file.path().filename(), e);
    if (e)
        std::fprintf(stderr, "fake python: %s\n", e.message().c_str());
    return e ? 1 : 0;
}
