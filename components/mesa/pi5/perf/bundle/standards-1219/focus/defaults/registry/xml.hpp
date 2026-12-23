// SPDX-License-Identifier: MIT
#include <algorithm>
#include <fstream>
#include <iostream>
#include <libxml/parser.h>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
using namespace std;
using Node = xmlNodePtr;
static string attr(Node n, const char *key) {
    auto v = xmlGetProp(n, BAD_CAST key);
    if (!v)
        return {};
    string s(reinterpret_cast<const char *>(v));
    xmlFree(v);
    return s;
}
static string member(Node n, const char *key) {
    for (auto c = n->children; c; c = c->next)
        if (xmlStrEqual(c->name, BAD_CAST key)) {
            auto v = xmlNodeGetContent(c);
            string s(reinterpret_cast<const char *>(v));
            xmlFree(v);
            return s;
        }
    return {};
}
static bool tag(Node n, const char *key) { return xmlStrEqual(n->name, BAD_CAST key); }
static bool includesApi(string s, const string &token) {
    replace(s.begin(), s.end(), '|', ',');
    return ("," + s + ",").find("," + token + ",") != string::npos;
}
static void require(bool ok, string why) {
    if (!ok)
        throw runtime_error(why);
}
