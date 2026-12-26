// Rebuild and reverse the Pi and Haswell driver sources from public Mesa archives.
#include "replay.hpp"
#include "mesa.hpp"
#include <sstream>

using namespace replay;

struct Variant {
    string name, tree;
    vector<Variant> children{};
};

class Replay {
    const path out;
    const path repo;
    const path source = fs::current_path();
    const path lists = source / "builder/drivers";
    vector<std::pair<path, bool>> patches;

    void git_patch(const path& file, bool reverse) const {
        vector<string> args{"git", "apply", "--cached", "--whitespace=nowarn"};
        if (reverse) args.push_back("-R");
        args.push_back(file);
        run(args, repo);
    }

    void tree(const string& expected) const {
        auto actual = run({"git", "write-tree"}, repo);
        require(actual == expected + "\n", "expected tree " + expected + ", got " + actual);
        std::cout << "verified " << expected << '\n';
    }

    void series(const string& name) {
        std::istringstream list(read_text(lists / (name + ".series")));
        for (string row; std::getline(list, row);) {
            if (row.empty() || row.front() == '#') continue;
            if (row.starts_with("tree ")) {
                tree(row.substr(5));
                continue;
            }
            bool reverse = row.starts_with("undo ");
            require((reverse || row.starts_with("pick ")) && row.size() > 70 && row[69] == ' ',
                    "invalid patch operation in " + name);
            auto file = local_file(source, row.substr(70));
            verify(file, row.substr(5, 64));
            git_patch(file, reverse);
            patches.emplace_back(file, reverse);
        }
    }

    void restore(size_t count) {
        while (patches.size() > count) {
            const auto& [file, reverse] = patches.back();
            git_patch(file, !reverse);
            patches.pop_back();
        }
    }

    void publish(const string& base, const vector<Variant>& variants) {
        auto checkpoint = patches.size();
        for (const auto& variant : variants) {
            series(variant.name);
            tree(variant.tree);
            auto dir = out / variant.name;
            require(fs::create_directory(dir), "existing export " + dir.string());
            run({"git", "checkout-index", "--all", "--prefix=" + dir.string() + "/"}, repo);
            std::cout << "exported " << dir.string() << '\n';
            publish(variant.tree, variant.children);
            restore(checkpoint);
            tree(base);
        }
    }

public:
    explicit Replay(const path& output) : out(workspace(output)), repo(out / "upstream") {}

    void rebuild(const path& archive, const string& target, const string& upstream,
                 const string& base, const vector<Variant>& variants) {
        auto pins=mesa_source(target=="pi5");
        auto digest=run(checksum(),{},archive);
        require(digest.starts_with(pins.gitlab+" ")||digest.starts_with(pins.github+" "),
                "checksum for "+archive.string());
        fs::create_directory(repo);
        run({"tar", "-xzf", archive, "--strip-components=1", "-C", repo});
        run({"git", "init", "-q", "--object-format=sha1"}, repo);
        run({"git", "config", "core.ignorecase", "false"}, repo);
        auto index = out / "upstream.files";
        run({"git", "ls-files", "--others", "-z"}, repo, {}, index);
        run({"git", "update-index", "--add", "-z", "--stdin"}, repo, index);
        fs::remove(index);
        tree(upstream);
        // Omit exactly the original Haswell package helpers in the index.
        // Leave the extracted sources untouched throughout the replay.
        const string helpers = "subprojects/packagefiles";
        if (target == "intel") {
            auto omissions = lists / "intel-omissions.txt";
            verify(omissions, "c746ba81c7937f3e8ef006846322fa90a7f85f5e80771c9a54af816731749c04");
            require(run({"git", "ls-files", "--", helpers}, repo) == read_text(omissions),
                    "unexpected list of Intel package helpers");
            run({"git", "rm", "-rq", "--cached", "--", helpers}, repo);
        }
        series(target);
        tree(base);
        publish(base, variants);
        restore(0);
        if (target == "intel")
            run({"git", "restore", "--staged", "--source", upstream, "--", helpers}, repo);
        tree(upstream);
        finish(out, target + " " + upstream);
    }
};

int main(int argc, char** argv) try {
    require(argc == 4, "usage: driver-source pi5|intel UPSTREAM.tar.gz NEW_DIRECTORY");
    const string target = argv[1];
    if (target == "pi5") {
        Replay(argv[3]).rebuild(argv[2], target,
            "288081e4a7b960dc575228e1fa0f157c0176271d",
            "f45be9fbf54982b338d59055a6c81a9e477f5d47",
            {{"pi5-base", "f45be9fbf54982b338d59055a6c81a9e477f5d47"},
             {"pi5-dense", "29ff5715dda402b5e4d5d2d79b93fa8c3705ec31"},
             {"pi5-gallium", "0f1b2cfe59d331d195dfe9578f6deac732884cd6"},
             {"pi5-control", "713487346d4a0af42380f7df7c2a7e7ea0ccba15"},
             {"pi5-v3dv", "3838fc80365ef3fbf11329848f3d5e0a8b0e2c62"},
             {"pi5-rusticl", "d6bea853d95604136c3d35a153debacbbcec6a3f"}});
    } else if (target == "intel") {
        Replay(argv[3]).rebuild(argv[2], target,
            "5d1d3667a18266830183a2cde58b241f6d593049",
            "ea1c397de99e2d4315b78510a6d502c0a655c241",
            {{"intel-joint-v", "a8bfb406d19f1c2695c53086aa00f5a0c203dee3"},
             {"intel-bs", "773539d0eaac21255e4a0abecd4aea7d15031716",
              {{"intel-bw", "3b213d56a7cfab65245ef83cceb91a79d361a2c8",
                {{"intel-waits","b79e768fbc13b92289d50586f68cce83d653b98f"}}}}},
             {"intel-rusticl", "b07cb0e3d47a5d86e47841f99b57d52f0e5d3b21"}});
    } else throw runtime_error("unknown target");
    return 0;
} catch (const std::exception& error) {
    std::cerr << "driver-source: " << error.what() << '\n';
    return 1;
}
