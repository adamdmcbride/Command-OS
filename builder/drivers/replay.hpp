// Shared by the kernel and Mesa source verifiers. Linux and macOS.
#pragma once
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace replay {
namespace fs = std::filesystem;
using fs::path;
using std::string;
using std::vector;
using std::runtime_error;

inline void require(bool ok, const string& message) {
    if (!ok) throw runtime_error(message);
}

inline path workspace(const path& directory) {
    for (auto key : {"GIT_DIR", "GIT_INDEX_FILE", "GIT_WORK_TREE", "GIT_OBJECT_DIRECTORY",
                     "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_COMMON_DIR"})
        require(!std::getenv(key), string("unset ") + key + " before running");
    require(::mkdir(directory.c_str(), 0700) == 0, "need a new output directory");
    auto out = fs::canonical(directory);
    // Applying a kernel patch must never discover a surrounding checkout.
    require(!setenv("GIT_CEILING_DIRECTORIES", out.c_str(), 1) &&
            !setenv("GIT_CONFIG_NOSYSTEM", "1", 1) &&
            !setenv("GIT_CONFIG_GLOBAL", "/dev/null", 1), "cannot isolate Git configuration");
    return out;
}

inline string read_text(const path& file) {
    std::ifstream input(file);
    require(bool(input), "cannot read " + file.string());
    return string(std::istreambuf_iterator<char>(input), {});
}

inline void finish(const path& out, const string& value) {
    std::ofstream record;
    record.exceptions(std::ios::failbit | std::ios::badbit);
    record.open(out / "verified.partial");
    record << value << '\n';
    record.close();
    fs::rename(out / "verified.partial", out / "verified");
}

// Pass names as individual arguments. The Mesa importer pipes a NUL-delimited
// file list through a temporary file, so even a large tree fits in one call.
inline string run(vector<string> args, const path& cwd = {}, const path& input = {},
                  const path& output = {}) {
    vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    int pipefd[2];
    require(pipe(pipefd) == 0, "pipe failed");
    pid_t pid = fork();
    if (pid == 0) {
        close(pipefd[0]);
        if (!cwd.empty() && chdir(cwd.c_str())) _exit(126);
        if (!input.empty() && dup2(open(input.c_str(), O_RDONLY), STDIN_FILENO) < 0) _exit(126);
        int fd = output.empty() ? pipefd[1] : open(output.c_str(), O_CREAT | O_WRONLY | O_EXCL, 0600);
        if (dup2(fd, STDOUT_FILENO) < 0) _exit(126);
        close(pipefd[1]);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    close(pipefd[1]);
    require(pid > 0, "fork failed");
    string result;
    char buf[8192];
    ssize_t n;
    while ((n = read(pipefd[0], buf, sizeof(buf))) != 0) {
        if (n > 0) result.append(buf, size_t(n));
        else if (errno != EINTR) break;
    }
    close(pipefd[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) throw runtime_error("waitpid failed");
    require(n == 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0,
            args.front() + " failed: " + args.back());
    return result;
}

inline vector<string> checksum() {
#ifdef __APPLE__
    return {"shasum", "-a", "256"};
#else
    return {"sha256sum"};
#endif
}

inline void verify(const path& file, const string& expected) {
    auto digest = run(checksum(), {}, file);
    require(expected.size() == 64 && digest.starts_with(expected + " "), "checksum for " + file.string());
}

inline path local_file(const path& root, const path& relative) {
    require(!relative.empty() && !relative.is_absolute(), "invalid path");
    for (const auto& part : relative)
        require(part != ".." && part != "." && !part.empty(), "invalid path " + relative.string());
    auto file = fs::canonical(root / relative);
    auto local = file.lexically_relative(root);
    require(!local.empty() && *local.begin() != ".." && fs::is_regular_file(file),
            "expected local file " + relative.string());
    return file;
}
} // namespace replay
