// SPDX-License-Identifier: MIT
#include "xml.hpp"

// Generate one independent feature query per advertised extension structure.
// No logical device is required. Only include direct, unconditional types
// owned by non-platform, non-provisional Vulkan device extensions.
int main(int argc, char **argv) try {
    require(argc == 2, "usage: extra vk.xml >extra.inc");
    unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> xml(xmlReadFile(argv[1], nullptr, XML_PARSE_NONET),
                                                  xmlFreeDoc);
    require(bool(xml), "missing vk.xml");
    auto root = xmlDocGetRootElement(xml.get());
    require(root && tag(root, "registry"), "registry");
    map<string, Node> types;
    set<string> core, seen;
    auto valid = [](Node n) {
        auto a = attr(n, "api");
        return a.empty() || includesApi(a, "vulkan");
    };
    for (auto n = root->children; n; n = n->next)
        if (tag(n, "types"))
            for (auto t = n->children; t; t = t->next)
                if (tag(t, "type") && valid(t) && attr(t, "category") == "struct") {
                    auto name = attr(t, "name");
                    if (name == "VkPhysicalDeviceFeatures" ||
                        (name.find("VkPhysicalDeviceVulkan1") == 0 &&
                         name.find("Features") != string::npos)) {
                        for (auto m = t->children; m; m = m->next)
                            if (tag(m, "member") && valid(m) && member(m, "type") == "VkBool32")
                                core.insert(member(m, "name"));
                    } else if (includesApi(attr(t, "structextends"), "VkPhysicalDeviceFeatures2"))
                        types[name] = t;
                }
    for (auto n = root->children; n; n = n->next)
        if (tag(n, "extensions"))
            for (auto e = n->children; e; e = e->next) {
                if (!tag(e, "extension") || !includesApi(attr(e, "supported"), "vulkan") ||
                    attr(e, "type") != "device" || !attr(e, "platform").empty() ||
                    attr(e, "provisional") == "true")
                    continue;
                auto extension = attr(e, "name");
                for (auto b = e->children; b; b = b->next)
                    if (tag(b, "require") && valid(b) && attr(b, "depends").empty())
                        for (auto c = b->children; c; c = c->next)
                            if (tag(c, "type") && valid(c)) {
                                auto name = attr(c, "name");
                                auto it = types.find(name);
                                if (it == types.end())
                                    continue;
                                string id;
                                set<string> fields;
                                for (auto m = it->second->children; m; m = m->next)
                                    if (tag(m, "member") && valid(m)) {
                                        auto f = member(m, "name");
                                        if (f == "sType")
                                            id = attr(m, "values");
                                        if (member(m, "type") == "VkBool32" && !core.count(f))
                                            fields.insert(f);
                                    }
                                if (fields.empty())
                                    continue;
                                require(id.find("VK_STRUCTURE_TYPE_") == 0, "sType " + name);
                                if (!seen.insert(extension + "." + name).second)
                                    continue;
                                cout << "BEGIN(" << extension << "," << name << "," << id << ")\n";
                                for (auto &f : fields)
                                    cout << "READ(" << f << ")\n";
                                cout << "END()\n";
                            }
            }
    require(cout.good() && seen.size() > 100, "incomplete");
    return 0;
} catch (const exception &e) {
    cerr << e.what() << "\n";
    return 1;
}
