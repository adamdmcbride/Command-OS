#pragma once
#include <string>

// The two archives use different prefixes and compression. Both must
// unpack to exactly the same pinned upstream Git tree, including modes.
struct MesaSource {
    std::string revision,gitlab,github;
};
inline MesaSource mesa_source(bool pi) {
    if(pi)return {"2054aebe68aaef8082a7126543acfffe1a2b1234",
        "b9be968e1a650f4371c763a330a1283900e8c9eaf9bf5278536dd4350937b969",
        "076475a76e6aaaaf971e4b4a3b37d00c209fb26ec5e0e7b7a313f3d501f29d5f"};
    return {"7fb148e3c7381f7d093cc7bff94ffdbe547a2fd7",
        "09e76d047554aae63bf54f059bc3959f4e6a9aefd5223cdb12ba2a631a78595f",
        "2c9b6398e98ad5679863f435e4ef192c1adcd0874d0c7fb0ae836de3d60ce842"};
}
