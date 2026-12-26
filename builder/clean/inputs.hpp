// Public downloads and independently checked inner files. Keep each release
// together: Steam Deck uses a release-local store, Frame uses a shared one.
#pragma once
#include <string>
#include <vector>
// Accept prior encodings only after checking extracted contents and modes.
struct Asset {
    std::string name,sha,url;
    std::vector<std::string> alternatives{}, mirrors{};
};
struct GamescopeSource { Asset archive; std::string destination,license; };
inline std::vector<GamescopeSource> gamescope_sources() {
    return {
        {{"gamescope.tgz","38844e4b992cfad63fe2d0253ce6d6b7dae431b6905b968d44566780a81c03e3",
          "https://codeload.github.com/anatase-org/gamescope/tar.gz/5832f1af2d45c45dee94b53451d81e92d0f6c178"},
         ".","LICENSE"},
        {{"reshade.tgz","3aa6feda7773cc8ffa8fb012fe95e6207c776101e29198d0e0d34a0c5e339f6a",
          "https://codeload.github.com/misyltoad/reshade/tar.gz/696b14cd6006ae9ca174e6164450619ace043283"},
         "src/reshade","LICENSE.md"},
        {{"SPIRV-Headers.tgz","90141b3f6261dba643fe546d56b4539e61fe40e307c5c3b9985ea9fa0622ac3f",
          "https://codeload.github.com/KhronosGroup/SPIRV-Headers/tar.gz/d790ced752b5bfc06b6988baadef6eb2d16bdf96"},
         "thirdparty/SPIRV-Headers","LICENSE"},
        {{"stb.tgz","d00921d49b06af62aa6bfb97c1b136bec661dd11dd4eecbcb0da1f6da7cedb4c",
          "https://codeload.github.com/nothings/stb/tar.gz/5736b15f7ea0ffb08dd38af21067c314d6a3aae9"},
         "subprojects/stb","LICENSE"},
        {{"glm.tgz","e7f187d83523f505eb38dd25d297ea6c0d4ed856d733e808f18253f5a8fa88a0",
          "https://codeload.github.com/g-truc/glm/tar.gz/0af55ccecd98d4e5a8d1fad7de25ba429d60e863"},
         "subprojects/glm","copying.txt"},
        {{"wlroots.tgz","20c37b521dc3054b6e9627b79bdd45fc716db9ebc58bdf97e57e84d04b04610f",
          "https://deb.debian.org/debian/pool/main/w/wlroots/wlroots_0.20.2.orig.tar.bz2",
          {"972c7ac44b17828f4702bfae7cd8347346a3fb5b2c1076cfa2c3fcedac5ec343",
           "d4d7c5f4ff5729d5eff33859b58ab7ced812aca54367b75ecbdaf9aae448fff6"}},
         "subprojects/wlroots","LICENSE"},
        // Keep the cache key for verified older downloads. The release
        // mirror supplies the unchanged upstream source in bzip2 format.
        {{"libdisplay-info.tgz","5b88699ca21dceb10ab8fb1b41d1cbd9eabeb3b775e11e86ce9d7d6a3158a318",
          "https://deb.debian.org/debian/pool/main/libd/libdisplay-info/libdisplay-info_0.4.0.orig.tar.bz2",
          {"34f2109f3ba5a56f4e12062210261c98214f32b5568684311aa029da518bf2fd",
           "787b58aec473830b0030251ba2b880560b4b3853dc5d6961a6e9701abae29b55"}},
         "subprojects/libdisplay-info","LICENSE"},
        {{"libliftoff.tgz","ccb6db68a3262c28be96e5cd5b3b7d2b84a57876c736f887e978d31645e8d1f8",
          "https://deb.debian.org/debian/pool/main/libl/libliftoff/libliftoff_0.5.0.orig.tar.xz",
          {"8de28aee6f90f47b7fc7037dcd2360166197c0b5d2033f3afdbd34f2ea1bf216",
           "2ed21be3c563b129bd8f188195a23256017e15908c195f3edcd3697584caf1c8"}},
         "subprojects/libliftoff","LICENSE"},
        {{"FidelityFX-SDK.tgz","eff7e8e371b2d461b980f8c75583133f771e940ed7aa00779dbbaf6dd2f88746",
          "https://codeload.github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tar.gz/c6efa6bf7f2027b3ec94f28578bb5965eabb9e55"},
         "subprojects/FidelityFX-SDK","LICENSE.txt"}
    };
}
inline constexpr char intel_build[] = "20261217.1";
struct Release {
    std::string arch, index, store, root, capsule;
    std::vector<Asset> files;
};
inline Asset valve_helpers() {
    return {"steam-runtime-tools.tar.xz","c0255b8651d8825487ab7c38b473ede1c7d8c97739f3f9df6568c64115b53b12",
        "https://repo.steampowered.com/steamrt-images-sniper/snapshots/3.0.20261209.273065/sources/steam-runtime-tools_0.20261208.0.tar.xz"};
}
inline Release release(bool pi) {
    const Asset mesa{"mesa.tar.xz","a517285df253e605b5f5cb3ed600c2b2d44540e32ce46aa118d244bec89b103d",
        "https://archive.mesa3d.org/mesa-26.3.2.tar.xz",{},
        {"https://sources.buildroot.net/mesa3d/mesa-26.3.2.tar.xz",
         "https://distfiles.alpinelinux.org/distfiles/v3.25/mesa-26.3.2.tar.xz"}};
    if (pi) {
        Release frame{
        "aarch64","17f6efc774bb56189d4228b42b9e711fed38be93550f68635cab2af07c937342",
        "https://holo-images.steamos.cloud/vr/chunks.castr",
        "89a5256b132aa070fd1c75ee2230a7b462481f7364b4d76303bc4a348cb754db",
        "0108987473efb03c6d684da1b54575c085038a7ea33819af207c2d5e9ac83813", {
        {"base.raucb","a754be06b2aa577f749d558dfcedcb51281fd61efe71aabe912ac6c15e928c73",
         "https://holo-images.steamos.cloud/vr/20261201.6121205/deckard-stable-20261201.6121205-0.5.11.raucb"},
        {"omarchy.iso","22a8bed537f8983c06c2ce262f73810ea6f382ffd48807b1df221e48e2f0c37d",
         "https://iso.omarchy.org/omarchy-4.6.1-aarch64.iso"},
        {"donor.img.xz","0e3fef94294c589a1ef202f07f57edccaed405609b3e14b30527fa426aea62fb",
         "https://downloads.raspberrypi.com/raspios_lite_arm64/images/raspios_lite_arm64-2026-12-10/2026-12-10-raspios-trixie-arm64-lite.img.xz"},
        {"vulkan.pkg.tar.xz","f4e5ba7ccb04fa257fdec6fe76a5c80510947580f8585f8b21b8fd67f17b6fa4",
         "https://arm-stable-mirror.omarchy.org/aarch64/extra/vulkan-broadcom-1:26.3.1-3-aarch64.pkg.tar.xz"},mesa}};
        for(const auto& source:gamescope_sources())frame.files.push_back(source.archive);
        frame.files.push_back(valve_helpers());
        return frame;
    }
    const std::string deck = std::string("https://holo-images.steamos.cloud/steamdeck/") +
        intel_build + "/steamdeck-" + intel_build + "-3.9.10";
    return {
        "x86_64","5112c885b0ae7963acb9c69ad35c30d0d588856ff9c91e6859d6e004f32f67ef",
        deck+".castr",
        "bef2ee825c04bcad71f6b50feb9c7e663baf66f9bfce20350d7314102f3db92f",
        "45ca9ef8d71c62fc2cf16742900509b3c9361e753f62cfcc7dea9d14a0af0e9c", {
        {"base.raucb","d11191c6e0ad55258c3842e1f182cda1f8ca5d26b0c489204ec84075700af848",deck+".raucb"},
        {"omarchy.iso","c96912857727a267c074d984a5a6c86a3aa0665dd790a410ac64c2bc88472272",
         "https://iso.omarchy.org/omarchy-4.6.3-x86.iso"},mesa}};
}
