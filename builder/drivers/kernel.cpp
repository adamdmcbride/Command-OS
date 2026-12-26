// Reconstruct the affected upstream files, then reverse every kernel patch.
#include "replay.hpp"
#include <sstream>

using namespace replay;

static void check(const path& root, const path& manifest) {
    auto args = checksum();
    args.insert(args.end(), {"-c", manifest});
    std::cout << run(args, root);
}

static void patch(const path& root, const path& file, bool reverse, const vector<string>& subset = {}) {
    vector<string> args{"git", "apply", "--whitespace=nowarn"};
    if (reverse) args.push_back("-R");
    for (const auto& name : subset) args.push_back("--include=" + name);
    args.push_back(file);
    run(args, root);
}

static vector<string> download(const path& root, const path& stock, const string& revision) {
    std::istringstream in(read_text(stock));
    vector<string> names;
    for (string row; std::getline(in, row);) {
        require(row.find("  ./") == 64, "invalid upstream manifest");
        string name = row.substr(68);
        require(!name.empty() && name.front() != '/' &&
                name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-") == string::npos,
                "invalid upstream filename");
        for (const auto& part : path(name))
            require(!part.empty() && part != "." && part != "..", "invalid upstream path");
        run({"curl", "-qfsSL", "--proto", "=https", "--retry", "3", "--max-time", "90", "--create-dirs",
             "https://raw.githubusercontent.com/torvalds/linux/" + revision + "/" + name, "-o", root / name});
        names.push_back(name);
    }
    require(!names.empty(), "empty upstream manifest");
    check(root, stock);
    return names;
}

int main(int argc, char** argv) try {
    require(argc == 3, "usage: kernel-source pi5|intel NEW_DIRECTORY");
    const string target = argv[1];
    const bool pi = target == "pi5";
    require(pi || target == "intel", "unknown target");
    const auto repo = fs::current_path();
    const auto kernel = repo / "components/pi5/kernel";
    const auto board = kernel / "board/r28/source";
    const auto intel = repo / "components/intel/macbookpro11/kernel";
    const auto stock = (pi ? board : intel / "hsw13") / "linux-stock.sha256";
    const string revision = pi ? "292ac9b693fa0ccb541abb54c60a8507507ce364"
                               : "0c2bc7e77f8a46125d6da37a048612fe7dd4be24";
    const auto out = workspace(argv[2]);
    const auto root = out / "source";
    fs::create_directory(root);
    auto paths = download(root, stock, revision);
    vector<path> series;
    auto add = [&](const path& file) {
        patch(root, file, false);
        series.push_back(file);
    };
    const auto r26 = kernel / "board/r26/command-r26.patch";
    if (pi) {
        check(board, board / "inputs.sha256");
        // r26 touches unrelated drivers. Apply only the pinned subset.
        patch(root, r26, false, paths);
        const auto v3d = kernel / "v3d/patches";
        std::istringstream list(read_text(v3d / "series"));
        for (string name; std::getline(list, name);) add(local_file(v3d, name));
        add(kernel / "v3d/0001-v3d-syncobj-timeline.patch");
        const auto io = kernel / "board/r28/board-io";
        check(root, io / "base.sha");
        check(root, io / "combined/gpu.sha");
        add(repo / "components/mesa/pi5/hw/kernel/0003-v3d-userptr-r28.patch");
        add(io / "board.patch");
        add(io / "combined/joint.patch");
        check(root, io / "combined/changed.sha");
        fs::copy_file(io / "command_io.rs", root / "lib/command_io.rs");
        for (auto file : {"rtc-d0.patch", "axi.patch", "pmic.patch"}) add(board / file);
        check(root, board / "updated.sha256");
    } else {
        for (string name : {"hsw13", "hsw14"}) {
            add(intel / name / (name + ".patch"));
            check(root, intel / name / (name + ".sha256"));
        }
    }

    const auto reverse = out / "reverse";
    fs::copy(root, reverse, fs::copy_options::recursive);
    for (auto it = series.rbegin(); it != series.rend(); ++it) {
        patch(reverse, *it, true);
        if (it->filename() == "hsw14.patch") check(reverse, intel / "hsw13/hsw13.sha256");
    }
    if (pi) {
        require(fs::remove(reverse / "lib/command_io.rs"), "missing board source");
        patch(reverse, r26, true, paths);
    }
    check(reverse, stock);
    finish(out, revision);
    std::cout << "Verified " << paths.size() << " upstream paths for " << revision << " in both directions\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "kernel-source: " << error.what() << '\n';
    return 1;
}
