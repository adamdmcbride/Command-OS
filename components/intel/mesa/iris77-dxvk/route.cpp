// SPDX-License-Identifier: MIT
// Run a single verified test. Invoke from a private copy of the kit on Linux.
// The launcher owns no system settings and execs in place for /proc sampling.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>

using namespace std;
namespace fs = std::filesystem;

static void require(bool ok, const char *message) {
  if (!ok)
    throw runtime_error(message);
}
static string env(const char *key) {
  auto value = getenv(key);
  require(value && *value, key);
  return value;
}
static void set(const char *key, const string &value) {
  require(setenv(key, value.c_str(), 1) == 0, key);
}

int main(int argc, char **argv) try {
  require(argc == 4, "usage: route stock|iris77 32|64 caps|9|11|offscreen");
  const string profile = argv[1], bits = argv[2], api = argv[3];
  require(profile == "stock" || profile == "iris77", "unknown profile");
  require(bits == "32" || bits == "64", "unknown ABI");
  require(api == "caps" || api == "9" || api == "11" || api == "offscreen",
          "unknown test");
  require(geteuid() != 0, "a normal user account is required");
  const auto kit = fs::current_path();
  const auto dir = kit / profile / bits;
  const fs::path system = bits == "32" ? "/opt/command-os/graphics/lib32"
                                       : "/opt/command-os/graphics/lib";
  const bool stock = profile == "stock";
  const auto gpu = stock ? system / "libvulkan_intel_hasvk.so"
                         : kit / ("hasvk" + bits + ".so");
  require(fs::is_regular_file(gpu) &&
              fs::is_regular_file(system / "libvulkan.so.1"),
          "missing HasVK or Vulkan loader");
  require(kit.string().find_first_of("\"\\\n\r:") == string::npos,
          "invalid kit path");
  fs::current_path(dir);
  const string icd =
      "{\"file_format_version\":\"1.0.0\",\"ICD\":{\"library_path\":\"" +
      gpu.string() + "\",\"api_version\":\"" + (stock ? "1.3.363" : "1.4.371") +
      "\"}}\n";
  const auto file = dir / "icd.json";
  if (!fs::exists(file)) {
    ofstream out(file);
    out << icd;
    out.close();
    require(out.good(), "write ICD");
  }
  ifstream in(file);
  const string actual{istreambuf_iterator<char>(in), {}};
  require(!fs::is_symlink(file) && actual == icd, "stale ICD");
  // Reject inherited experiments that would silently change this test.
  for (auto it = environ; *it; ++it) {
    string key(*it);
    key = key.substr(0, key.find('='));
    require(key.rfind("HASVK_", 0) != 0 && key.rfind("VK_", 0) != 0 &&
                key.rfind("DXVK_", 0) != 0 && key.rfind("INTEL_", 0) != 0 &&
                key != "MESA_VK_VERSION_OVERRIDE" && key != "LD_PRELOAD",
            "unclean environment");
  }
  set("VK_DRIVER_FILES", file);
  set("VK_ICD_FILENAMES", file);
  set("VK_LOADER_LAYERS_DISABLE", "~implicit~");
  set("LD_LIBRARY_PATH", system);
  set("MESA_SHADER_CACHE_DISABLE", "true");
  set("MESA_SHADER_CACHE_DIR", dir / "cache");
  if (!stock) {
    set("HASVK_RT_PIPELINE", "1");
    set("HASVK_SWEEP", "1");
#ifdef IRIS77_COMPACT_X86
    // The 32-bit Wine probes share their address space with the HasVK
    // command arena. Limit this experiment to the private i386 process.
    if (bits == "32") {
      set("HASVK_HSW_ARENA_MIB", "256");
      cerr << "iris77 arena_mib=256 bits=32 test=" << api << '\n';
    }
#endif
  }
  if (api == "caps") {
    const auto exe = kit / ("caps" + bits);
    execl(exe.c_str(), exe.c_str(), static_cast<char *>(nullptr));
    throw runtime_error("exec caps");
  }
  require(env("WINEARCH") == "win" + bits, "prefix ABI");
  const auto wine = env("WINELOADER");
  require(fs::path(env("WINEPREFIX")).is_absolute() &&
              fs::path(wine).is_absolute(),
          "private Wine paths required");
  const string version = api == "9" ? "9" : "11";
  const auto exe = dir / ("d" + version + "-" + bits + ".exe");
  require(fs::is_regular_file(exe) &&
              fs::is_regular_file(dir / ("d3d" + version + ".dll")) &&
              fs::is_regular_file(dir / "dxgi.dll"),
          "missing Windows probe or DLL");
  set("WINEDLLOVERRIDES",
      "mscoree,mshtml,winemenubuilder.exe,winedbg.exe=;d3d9,d3d11,dxgi=n");
  set("DXVK_LOG_PATH", ".");
  set("DXVK_LOG_LEVEL", "info");
  set("DXVK_STATE_CACHE_PATH", ".");
  set("DXVK_SHADER_CACHE_PATH", ".");
  execl(wine.c_str(), wine.c_str(), exe.c_str(),
        api == "11" ? "present" : nullptr, static_cast<char *>(nullptr));
  throw runtime_error("exec Wine");
} catch (const exception &e) {
  cerr << "route: " << e.what() << '\n';
  return 2;
}
