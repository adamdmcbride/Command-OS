// SPDX-License-Identifier: MIT
#include "xml.hpp"
struct Registry {
    string api, version, xml, extToken;
    bool applies(Node n) const {
        auto a = attr(n, "api"), p = attr(n, "profile");
        return (a.empty() || includesApi(a, api)) && (p.empty() || (api == "gl" && p == "core"));
    }
    void read(string path, ofstream &fields) const {
        unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
            xmlReadFile((path + "/" + xml + ".xml").c_str(), nullptr, XML_PARSE_NONET), xmlFreeDoc);
        require(bool(doc), "missing " + xml);
        auto root = xmlDocGetRootElement(doc.get());
        require(root && tag(root, "registry"), "expected registry");
        map<string, string> commands;
        set<string> extensions, bits, levels;
        auto row = [&](string kind, string owner, string name, string rev, string extra = "") {
            cout << api << '\t' << kind << '\t' << owner << '\t' << name << '\t' << rev << '\t'
                 << extra << '\n';
        };
        for (auto n = root->children; n; n = n->next) {
            if (tag(n, "feature") && applies(n)) {
                auto rev = attr(n, "number"), id = attr(n, "name");
                require(rev.size() == 3 && rev[1] == '.' && rev <= version,
                        "recheck registry version " + rev);
                levels.insert(rev);
                row("feature", id, id, rev, attr(n, "depends"));
                for (auto block = n->children; block; block = block->next) {
                    if (!applies(block) || (!tag(block, "require") && !tag(block, "remove")))
                        continue;
                    for (auto c = block->children; c; c = c->next) {
                        if (!applies(c))
                            continue;
                        auto name = attr(c, "name");
                        if (tag(c, "command")) {
                            if (tag(block, "remove"))
                                commands.erase(name);
                            else
                                commands.emplace(name, rev);
                        }
                        if (tag(c, "feature"))
                            row("requirement", id, name, rev,
                                attr(c, "struct") + " " + attr(block, "depends"));
                    }
                }
            }
            if (tag(n, "extensions"))
                for (auto e = n->children; e; e = e->next) {
                    if (!tag(e, "extension") || !includesApi(attr(e, "supported"), extToken))
                        continue;
                    auto ext = attr(e, "name");
                    require(extensions.insert(ext).second, "duplicate " + ext);
                    string meta;
                    for (auto key :
                         {"type", "platform", "provisional", "promotedto", "deprecatedby",
                          "obsoletedby", "depends", "requires", "ratified"}) {
                        auto v = attr(e, key);
                        if (!v.empty())
                            meta += string(key) + "=" + v + " ";
                    }
                    row("extension", ext, ext, attr(e, "revision"), meta);
                    for (auto b = e->children; b; b = b->next)
                        if (tag(b, "require") && applies(b))
                            for (auto c = b->children; c; c = c->next)
                                if (tag(c, "command") && applies(c))
                                    row("extension_command", ext, attr(c, "name"), "",
                                        attr(b, "depends"));
                }
            if (api == "vulkan" && tag(n, "types"))
                for (auto t = n->children; t; t = t->next) {
                    if (!tag(t, "type") || !applies(t) || attr(t, "category") != "struct")
                        continue;
                    string name = attr(t, "name");
                    for (int i = 0; i <= 4; ++i) {
                        auto v = "1" + to_string(i);
                        if (name != (i ? "VkPhysicalDeviceVulkan" + v + "Features"
                                       : "VkPhysicalDeviceFeatures"))
                            continue;
                        for (auto m = t->children; m; m = m->next) {
                            if (!tag(m, "member") || !applies(m) || member(m, "type") != "VkBool32")
                                continue;
                            string key = member(m, "name");
                            require(bits.insert(key).second, "duplicate " + key);
                            fields << "FIELD(v" << v << "," << key << ")\n";
                            row("bit", name, "v" + v + "." + key, "1." + to_string(i));
                        }
                    }
                }
        }
        require(levels.count(version) && !commands.empty() && !extensions.empty(),
                "incomplete " + api);
        if (api == "gl")
            require(!commands.count("glBegin") && commands.count("glSpecializeShader"),
                    "GL profile");
        if (api == "gles2")
            require(!commands.count("glBegin") && commands.count("glBlendBarrier"), "GLES profile");
        if (api == "vulkan")
            require(bits.count("hostImageCopy") && bits.count("robustBufferAccess") &&
                        commands.count("vkMapMemory2"),
                    "Vulkan 1.4");
        for (auto &[name, rev] : commands)
            row("core_command", "core", name, rev);
        cerr << api << " " << version << " commands=" << commands.size()
             << " extensions=" << extensions.size() << " bits=" << bits.size() << "\n";
    }
};
int main(int argc, char **argv) try {
    require(argc == 3, "usage: catalog XML_DIR features.inc >catalog.tsv");
    ofstream fields(argv[2]);
    cout << "api\tkind\towner\tname\tversion\tmetadata\n";
    for (auto &r : {Registry{"gl", "4.6", "gl", "glcore"}, Registry{"gles2", "3.2", "gl", "gles2"},
                    Registry{"egl", "1.5", "egl", "egl"}, Registry{"opencl", "3.1", "cl", "opencl"},
                    Registry{"vulkan", "1.4", "vk", "vulkan"}})
        r.read(argv[1], fields);
    fields.close();
    cout.flush();
    require(bool(fields) && bool(cout), "write failed");
    return 0;
} catch (const exception &err) {
    cerr << err.what() << "\n";
    return 1;
}
