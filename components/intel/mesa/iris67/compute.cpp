// Private, per-process controller. This does not alter the system ICD list.
#include <array>
#include <vector>
#include <string>
#include <fstream>
#include <filesystem>
#include <stdexcept>
#include <iostream>
#include <elf.h>
#include <sys/stat.h>
#include <unistd.h>
namespace fs = std::filesystem;
using namespace std;
void require(bool ok, string msg) {
  if (!ok)
    throw runtime_error(msg);
}
bool x86(const fs::path &p) {
  struct stat st{};
  require(!stat(p.c_str(), &st) && S_ISREG(st.st_mode) && !(st.st_mode & (S_ISUID | S_ISGID)) &&
              !access(p.c_str(), X_OK),
          "Expected a regular, executable program");
  Elf32_Ehdr hdr{};
  require(bool(ifstream(p, ios::binary).read((char *)&hdr, sizeof hdr)) &&
              string((char *)hdr.e_ident, SELFMAG) == ELFMAG && hdr.e_ident[EI_DATA] == ELFDATA2LSB &&
              (hdr.e_type == ET_DYN || hdr.e_type == ET_EXEC),
          "Expected a Linux ELF file");
  if (hdr.e_machine == EM_386 && hdr.e_ident[EI_CLASS] == ELFCLASS32)
    return true;
  require(hdr.e_machine == EM_X86_64 && hdr.e_ident[EI_CLASS] == ELFCLASS64,
          "Expected an Intel program");
  return false;
}
#include <cerrno>
#include <sys/wait.h>
static void unpack(const string &archive, const string &typed) {
  // The caller is inside the application's private tmpfs. All runtime files
  // vanish when the last process in the mount namespace leaves.
  require(!mkdir("/tmp/irisrt", 0700), "Cannot create private runtime directory");
  auto child = fork();
  require(child != -1, "Cannot start extraction");
  if (!child) {
    if (chdir("/tmp/irisrt"))
      _exit(120);
    execl("/usr/bin/tar", "tar", "--no-same-owner", "--no-same-permissions", "--zstd",
          "--exclude=libRusticlOpenCL.so.1", "--exclude=files.sums", "-xf", archive.c_str(),
          (char *)nullptr);
    _exit(121);
  }
  int status = 0;
  while (waitpid(child, &status, 0) < 0)
    if (errno != EINTR)
      throw runtime_error("Cannot wait for unpacker");
  require(WIFEXITED(status) && !WEXITSTATUS(status), "Runtime extraction failed");
  for (const auto *file : {"libRusticlOpenCL.so.1", "files.sums"})
    fs::copy_file(typed + "/" + file, string("/tmp/irisrt/") + file);
  child = fork();
  require(child != -1, "Cannot start verification");
  if (!child) {
    if (chdir("/tmp/irisrt"))
      _exit(122);
    execl("/usr/bin/sha256sum", "sha256sum", "-c", "--quiet", "files.sums", (char *)nullptr);
    _exit(123);
  }
  while (waitpid(child, &status, 0) < 0)
    if (errno != EINTR)
      throw runtime_error("Cannot wait for verifier");
  require(WIFEXITED(status) && !WEXITSTATUS(status), "Runtime verification failed");
}
int main(int argc, char **argv) try {
  require(getuid() == 1000 && getuid() == geteuid() && getgid() == getegid(),
          "Run from the Command OS desktop account");
  const string self = fs::canonical("/proc/self/exe").string();
  const string base = fs::path(self).parent_path().string();
  require(base.starts_with("/home/deck/") && base.find(':') == string::npos, "Unexpected runtime path");
  if (argc == 1 || string(argv[1]) == "--help") {
    cout << "iris-opencl31-unified --info | --test 32|64 "
            "INT|LOCAL|IL|SUB|FX|FP64|BIG|SLOTS|SHAPES|SAMPLERS|RW|MANY | [--crocus] "
            "/path/to/compute-program [args...]\n"
         << "Uses the local Iris GPU. Only the program's current directory and a private temporary "
            "directory are writable. Network access is disabled.\n";
    return 0;
  }
  string mode = argv[1];
  if (mode == "--unpack-in-private-tmp") {
    require(argc >= 4 && getenv("IRIS_PRIVATE_TMP") && string(getenv("IRIS_PRIVATE_TMP")) == "1",
            "Missing private runtime");
    unsetenv("IRIS_PRIVATE_TMP");
    bool small = x86(argv[3]);
    const string bits = small ? "32" : "64", suf = small ? "32" : "";
    require(bits == argv[2], "Wrong architecture");
    const string libc = base + "/libc" + suf + "/usr/lib" + suf;
    const string ld = libc + (small ? "/ld-linux.so.2" : "/ld-linux-x86-64.so.2");
    const string libraries = libc + ":" + base + "/icd" + suf + ":/tmp/irisrt:/usr/lib" + suf;
    unpack(base + "/pack" + bits + ".zst", base + "/typed" + bits);
    vector<const char *> args{ld.c_str(), "--library-path", libraries.c_str()};
    for (int i = 3; i < argc; ++i)
      args.push_back(argv[i]);
    args.push_back(nullptr);
    execv(ld.c_str(), const_cast<char *const *>(args.data()));
    perror("OpenCL");
    return 127;
  }
  const bool crocus = mode == "--crocus";
  if (crocus)
    require(argc >= 3, "Use --crocus with an executable");
  const bool test = mode == "--test", info = mode == "--info";
  string exe, work;
  if (test) {
    require(argc == 4 && (string(argv[2]) == "32" || string(argv[2]) == "64"),
            "Use --test with a width and workload");
    work = argv[3];
    string name;
    if (work == "FP64")
      name = "fp64";
    else if (work == "BIG")
      name = "big";
    else if (work == "SLOTS")
      name = "fan";
    else if (work == "SHAPES")
      name = "formats";
    else if (work == "SAMPLERS")
      name = "samplers";
    else if (work == "RW")
      name = "rw";
    else if (work == "MANY")
      name = "many";
    else if (work == "INT" || work == "LOCAL" || work == "IL" || work == "SUB" || work == "FX")
      name = "work";
    else
      throw runtime_error("Unknown workload");
    exe = base + "/" + name + argv[2];
  } else if (info) {
    require(argc == 2, "Use --info alone");
    exe = "/usr/bin/clinfo";
  } else
    exe = fs::canonical(argv[crocus ? 2 : 1]).string();
  const string bits = x86(exe) ? "32" : "64";
  const string driver = base + "/clbg/driver" + bits + ".json";
  require(!access("/dev/dri/renderD128", R_OK | W_OK) && !access(driver.c_str(), R_OK),
          "Missing Intel GPU or ICD");
  vector<string> args = {"/usr/bin/bwrap",
                         "--die-with-parent",
                         "--unshare-net",
                         "--ro-bind",
                         "/",
                         "/",
                         "--dev",
                         "/dev",
                         "--dev-bind",
                         "/dev/dri/renderD128",
                         "/dev/dri/renderD128",
                         "--proc",
                         "/proc",
                         "--tmpfs",
                         "/tmp",
                         "--clearenv",
                         "--setenv",
                         "HOME",
                         "/tmp",
                         "--setenv",
                         "PATH",
                         "/usr/bin",
                         "--setenv",
                         "LC_ALL",
                         "C",
                         "--setenv",
                         "XDG_CACHE_HOME",
                         "/tmp/cache",
                         "--setenv",
                         "XDG_RUNTIME_DIR",
                         "/tmp",
                         "--setenv",
                         "OCL_ICD_VENDORS",
                         base + "/vendors",
                         "--setenv",
                         "MESA_LOADER_DRIVER_OVERRIDE",
                         crocus ? "crocus" : "zink",
                         "--setenv",
                         "RUSTICL_ENABLE",
                         crocus ? "crocus" : "zink:0",
                         "--setenv",
                         "HASVK_HSW_COMPUTE_IMAGES",
                         crocus ? "false" : "true",
                         "--setenv",
                         "VK_DRIVER_FILES",
                         driver,
                         "--setenv",
                         "IRIS_PRIVATE_TMP",
                         "1"};
  if (test || info)
    args.insert(args.end(), {"--chdir", base});
  else {
    string wd = fs::current_path().string();
    require(wd.starts_with("/home/deck/") && !wd.starts_with(base) && !base.starts_with(wd + "/"),
            "Use a separate work folder under your home directory");
    args.insert(args.end(), {"--bind", wd, wd, "--chdir", wd});
  }
  if (crocus || work == "FP64")
    args.insert(args.end(), {"--setenv", "RUSTICL_FEATURES", "fp64"});
  args.insert(args.end(), {self, "--unpack-in-private-tmp", bits, exe});
  if (test && (work == "INT" || work == "FX" || work == "SUB" || work == "LOCAL" || work == "IL"))
    args.insert(args.end(), {work, "3.1"});
  if (!test && !info)
    for (int i = crocus ? 3 : 2; i < argc; i++)
      args.emplace_back(argv[i]);
  vector<char *> ptr;
  for (auto &arg : args)
    ptr.push_back(arg.data());
  ptr.push_back(nullptr);
  execv(ptr[0], ptr.data());
  perror("bwrap");
  return 1;
} catch (const exception &e) {
  cerr << e.what() << '\n';
  return 2;
}
