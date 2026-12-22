// Included only in the HSW14 bootstrap after the original module loader.
// The disk holds a flat byte stream. The trusted UKI supplies the entire layout.
struct DesktopFile { const char *name; size_t length; mode_t mode; };
#include "desktop.inc"

static bool publishDesktop(int root) {
    open_how how{};
    how.flags = O_PATH | O_NOFOLLOW | O_CLOEXEC;
    how.resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_XDEV;
    int fd = syscall(SYS_openat2, root, desktopPath, &how, sizeof(how));
    if (fd < 0) return false;
    struct stat st{};
    bool ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == 1000 &&
              st.st_nlink == 1 && !(st.st_mode & 0022) && st.st_size == off_t(desktopSize);
    int input = ok ? open(("/proc/self/fd/" + std::to_string(fd)).c_str(), O_RDONLY | O_CLOEXEC) : -1;
    close(fd);
    if (input < 0) return false;
    std::unique_ptr<uint8_t[]> data(new uint8_t[desktopSize]);
    for (size_t offset = 0; ok && offset < desktopSize;) {
        auto n = read(input, data.get() + offset, desktopSize - offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) ok = false;
        else offset += size_t(n);
    }
    close(input);
    char digest[65]{};
    if (!ok || !SHA256Data(data.get(), desktopSize, digest) || strcmp(digest, desktopHash))
        return false;

    // runtimeCooling already mounted this tmpfs. systemd has not started.
    // Retain its unit and links even if publishing the optional desktop fails.
    const std::string base = "/newroot/run/";
    size_t offset = 0, created = 0;
    for (const auto &file : desktopFiles) {
        std::string path = base + file.name;
        for (auto i = path.find('/', base.size()); i != std::string::npos; i = path.find('/', i + 1)) {
            auto dir = path.substr(0, i);
            if ((mkdir(dir.c_str(), 0755) && errno != EEXIST) || lstat(dir.c_str(), &st) ||
                !S_ISDIR(st.st_mode) || st.st_uid || (st.st_mode & 0022)) {
                ok = false;
                break;
            }
        }
        if (!ok || file.length > desktopSize - offset) { ok = false; break; }
        if (!file.mode) {
            if (symlink(("../" + path.substr(path.rfind('/') + 1)).c_str(), path.c_str())) {
                ok = false;
                break;
            }
            ++created;
            continue;
        }
        int out = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, file.mode);
        if (out < 0) { ok = false; break; }
        ++created;
        auto n = write(out, data.get() + offset, file.length);
        if (close(out) || n != ssize_t(file.length)) { ok = false; break; }
        offset += file.length;
    }
    if (ok && offset == desktopSize) return true;
    while (created) {
        if (unlink((base + desktopFiles[--created].name).c_str())) {
            dprintf(2, "COMMAND desktop rollback failed\n");
        }
    }
    return false;
}
