#include <array>
#include <vector>
#include <fstream>
#include <filesystem>
#include <elf.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <unistd.h>

using std::string;
static void set(const char *key, const string &value) {
  if (setenv(key, value.c_str(), 1))
    throw std::runtime_error(key);
}
int main(int argc, char **argv) try {
  if (argc < 2) {
    std::fputs("Usage: iris-graphics-unified application [arguments...]\n", stderr);
    return 2;
  }
  if (!getuid() || getuid() != geteuid() || getgid() != getegid())
    return 126;
  const char *home = getenv("HOME");
  if (!home || *home != '/' || string(home).find(':') != string::npos)
    return 125;
  const string base = std::filesystem::canonical("/proc/self/exe").parent_path().string();
  if (base.find(":") != string::npos)
    return 125;
  const string lib = base + "/lib64", small = base + "/lib32";
  const string icd = base + "/hasvk.json", egl = base + "/egl.json";
  for (const auto &p : {icd, egl, lib + "/libcommand_hasvk27.so", small + "/libcommand_hasvk27.so",
                        lib + "/dri/crocus_dri.so", small + "/dri/crocus_dri.so",
                        lib + "/libEGL_mesa.so.0", small + "/libEGL_mesa.so.0"}) {
    if (access(p.c_str(), R_OK))
      throw std::runtime_error("Missing file " + p);
  }
  for (const char *v :
       {"MESA_VK_VERSION_OVERRIDE", "MESA_GL_VERSION_OVERRIDE", "MESA_GLES_VERSION_OVERRIDE",
        "MESA_GLSL_VERSION_OVERRIDE", "MESA_EXTENSION_OVERRIDE", "MESA_LOADER_DRIVER_OVERRIDE",
        "LIBGL_ALWAYS_SOFTWARE", "GALLIUM_DRIVER", "VK_ADD_DRIVER_FILES"})
    if (getenv(v))
      throw std::runtime_error(string("Remove graphics override ") + v);
  string path = lib + ":" + small + ":/opt/command-os/graphics/lib:/opt/command-os/graphics/lib32";
  if (const char *old = getenv("LD_LIBRARY_PATH"); old && *old)
    path += ":" + string(old);
  set("LD_LIBRARY_PATH", path);
  set("MESA_SHADER_CACHE_DIR", string(home) + "/.cache/command-os/iris67");
  set("LIBGL_DRIVERS_PATH", lib + "/dri:" + small + "/dri");
  set("GBM_BACKENDS_PATH", lib + "/gbm:" + small + "/gbm");
  set("__EGL_VENDOR_LIBRARY_FILENAMES", egl);
  set("__GLX_VENDOR_LIBRARY_NAME", "mesa");
  set("HASVK_HSW_COMPUTE_IMAGES", "false");
  set("VK_DRIVER_FILES", icd);
  set("VK_ICD_FILENAMES", icd);
  // The HasVK driver provides shader objects. Do not enable an external provider.
  if (const char *layers = getenv("VK_INSTANCE_LAYERS");
      layers && string(layers).find("VK_LAYER_KHRONOS_shader_object") != string::npos)
    throw std::runtime_error("Remove VK_LAYER_KHRONOS_shader_object for the native profile");
  string disabled = "VK_LAYER_KHRONOS_shader_object";
  if (const char *old = getenv("VK_LOADER_LAYERS_DISABLE"); old && *old)
    disabled += "," + string(old);
  set("VK_LOADER_LAYERS_DISABLE", disabled);
  const string iris = string(home) + "/.local/share/command-os/iris";
  if (access("/lib/ld-linux.so.2", F_OK) && string(argv[1]).find('/') != string::npos) {
    struct stat st{};
    if (!stat(argv[1], &st) && S_ISREG(st.st_mode) && !access(argv[1], X_OK) &&
        !(st.st_mode & (S_ISUID | S_ISGID))) {
      Elf32_Ehdr hdr{};
      std::ifstream stream(argv[1], std::ios::binary);
      if (stream.read(reinterpret_cast<char *>(&hdr), sizeof hdr) &&
          std::string(reinterpret_cast<char *>(hdr.e_ident), SELFMAG) == ELFMAG &&
          hdr.e_ident[EI_CLASS] == ELFCLASS32 && hdr.e_ident[EI_DATA] == ELFDATA2LSB &&
          hdr.e_machine == EM_386 && (hdr.e_type == ET_EXEC || hdr.e_type == ET_DYN) &&
          hdr.e_phentsize == sizeof(Elf32_Phdr) && hdr.e_phnum < 256) {
        stream.seekg(hdr.e_phoff);
        for (unsigned i = 0; i < hdr.e_phnum; ++i) {
          Elf32_Phdr ph{};
          if (!stream.read(reinterpret_cast<char *>(&ph), sizeof ph))
            break;
          if (ph.p_type != PT_INTERP)
            continue;
          constexpr char interpreter[] = "/lib/ld-linux.so.2";
          std::array<char, sizeof interpreter> value{};
          stream.seekg(ph.p_offset);
          if (ph.p_filesz != value.size() || !stream.read(value.data(), value.size()) ||
              !std::equal(value.begin(), value.end(), interpreter))
            break;
          auto loader = iris + "/runtime32/ld-linux.so.2";
          auto libs = path + ":" + iris + "/runtime32";
          auto exe = std::filesystem::absolute(argv[1]).string();
          char option[] = "--library-path";
          std::vector<char *> args{loader.data(), option, libs.data(), exe.data()};
          args.insert(args.end(), argv + 2, argv + argc);
          args.push_back(nullptr);
          execv(loader.c_str(), args.data());
          std::perror("mesa27 i386 runtime");
          return 127;
        }
      }
    }
  }
  execvp(argv[1], argv + 1);
  std::perror("iris-graphics-unified");
  return 127;
} catch (const std::exception &e) {
  std::fprintf(stderr, "iris-graphics-unified: %s\n", e.what());
  return 125;
}
