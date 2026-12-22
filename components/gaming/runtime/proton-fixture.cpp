// Report the environment received by a stand-in Proton process.
#include <cstdlib>
#include <cstring>
#include <iostream>
int main(int argc,char **argv) {
    if (argc!=4) return 1;
    if (auto expected=std::getenv("TEST_DXVK_CONFIG")) {
        auto path=std::getenv("DXVK_CONFIG_FILE");
        if (!path || std::strcmp(expected,path)) return 2;
    }
    auto value=std::getenv("PROTON_DXVK_SAREK");
    std::cout << (value ? value : "unset") << '\n' << std::getenv("DXVK_STATE_CACHE_PATH")
              << '\n' << argv[1] << '\n' << argv[2] << '\n' << argv[3] << '\n';
}
