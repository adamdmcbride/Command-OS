// Minimal test initramfs for QEMU virt. Only the temporary VM sees this file.
// The real Command OS systemd and units come from the completed disk.
#include <cstdio>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <filesystem>
#include <string>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

static void check(bool ok, const char *step) {
    if (!ok) {
        perror(step);
        _exit(1);
    }
}

// systemctl show can report LoadState=not-found without failing. Ask the
// running manager about each instance, including the merged drop-ins.
static bool check_unit(const char *name, bool gaming) {
    int channel[2];
    check(pipe(channel)==0,"unit pipe");
    pid_t child=fork();
    check(child>=0,"unit fork");
    if(!child) {
        close(channel[0]);
        check(dup2(channel[1],STDOUT_FILENO)>=0,"unit output");
        close(channel[1]);
        execl("/usr/bin/systemctl","systemctl","show","--no-pager",
              "-p","LoadState","-p","ActiveState","-p","TTYPath","-p","OnSuccess",
              "-p","OnFailure",name,nullptr);
        _exit(127);
    }
    close(channel[1]);
    std::string report="\n";
    char buf[1024];
    for(;;) {
        auto n=read(channel[0],buf,sizeof buf);
        if(n<0 && errno==EINTR)continue;
        check(n>=0,"unit read");
        if(!n)break;
        report.append(buf,n);
    }
    close(channel[0]);
    int status=0;
    const auto has=[&](const std::string& line){
        return report.find("\n"+line+"\n")!=std::string::npos;
    };
    bool ok=waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0 &&
        has("LoadState=loaded") && (!gaming ||
        (has("ActiveState=inactive") && has("TTYPath=/dev/tty2") &&
         has("OnSuccess=command-desktop-switch@back.service") &&
         has("OnFailure=command-desktop-switch@back.service")));
    std::printf("COMMAND_VM_UNIT %s %s\n",name,ok?"OK":"FAIL");
    if(!ok)std::fputs(report.c_str(),stderr);
    std::fflush(stdout);
    std::fflush(stderr);
    return ok;
}

int main(int argc,char **argv) {
    if(argc==2 && std::string(argv[1])=="--check-units") {
        bool ok=true;
        for(auto name:{"command-kde-console.service","command-omarchy-console.service",
                       "command-desktop-switch@kde.service","command-desktop-switch@omarchy.service",
                       "command-desktop-switch@gaming.service","command-desktop-switch@play.service",
                       "command-desktop-switch@back.service"})
            ok=check_unit(name,false) && ok;
        for(auto name:{"command-gaming@steam.service","command-gaming@play.service"})
            ok=check_unit(name,true) && ok;
        return ok?0:1;
    }
    if (getpid()!=1) return 1;
    check(mount("proc","/proc","proc",0,nullptr)==0,"proc");
    std::string cmd;
    std::getline(std::ifstream("/proc/cmdline"),cmd);
    if (cmd.find("command.image-test=1")==std::string::npos) return 1;
    const bool native=cmd.find("command.board-test=1")!=std::string::npos;
    if(!native && access("/vm-modules",R_OK)!=0)return 1;
    check(mount("devtmpfs","/dev","devtmpfs",0,nullptr)==0,"devtmpfs");
    check(mount("sysfs","/sys","sysfs",0,nullptr)==0,"sysfs");
    std::ifstream list("/vm-modules");
    for (std::string mod; list >> mod;) {
        int fd=open(mod.c_str(),O_RDONLY|O_CLOEXEC);
        check(fd>=0 && syscall(SYS_finit_module,fd,"",0)==0,mod.c_str());
        close(fd);
    }
    list.close();
    for(int i=0;i<100 && access("/dev/vda2",F_OK);i++) usleep(50000);
    check(mount("/dev/vda2","/root","ext4",0,nullptr)==0,"image root");
    const bool seed=cmd.find("command.recovery=seed")!=std::string::npos;
    const bool restore=cmd.find("command.recovery=restore")!=std::string::npos;
    const bool broken=cmd.find("command.recovery=broken")!=std::string::npos;
    if (seed || restore || broken) {
        std::string serial;
        std::getline(std::ifstream("/sys/block/vdb/serial"),serial);
        if (serial!="COMMANDTESTHOME" || int(seed)+int(restore)+int(broken)!=1) return 1;
        check(mount("/dev/vdb","/root/home/steamos","ext4",MS_NODEV|MS_NOSUID|(broken?MS_RDONLY:0),
                    broken?"noload":nullptr)==0,"recovery test home");
    }
    // Supply the VM kernel's matching module tree only to this snapshot.
    utsname kernel{};
    check(uname(&kernel)==0,"uname");
    auto modules=std::string("/root/usr/lib/modules/")+kernel.release;
    check(mount("tmpfs","/root/run","tmpfs",MS_NOSUID|MS_NODEV,"mode=755")==0,"run");
    namespace fs=std::filesystem;
    fs::copy_file("/init","/root/run/command-vm-unit-check");
    if(native) {
        std::string release;
        std::getline(std::ifstream("/root/usr/share/doc/command-os-pi5/kernel.release"),release);
        check(release==kernel.release && release=="7.4.0-rc6-command-pi5-r28-public" &&
              fs::is_regular_file(modules+"/modules.dep.bin") && !fs::exists("/vm-drivers") &&
              !fs::exists("/vm-modules"),"board kernel and module tree");
        std::printf("COMMAND_VM_BOARD %s\n",kernel.release);
    } else {
        fs::copy("/vm-drivers","/root/run/vm-drivers",
                 fs::copy_options::recursive|fs::copy_options::copy_symlinks);
        check(symlink("/run/vm-drivers",modules.c_str())==0,"VM drivers");
    }
    check(mkdir("/root/run/systemd",0755)==0 && mkdir("/root/run/systemd/system",0755)==0,"unit path");
    {
        std::ofstream unit("/root/run/systemd/system/command-vm-check.service");
        unit << R"([Unit]
Description=Check the Command OS test disk
Wants=boot-firmware.mount opt-commandos-omarchy-root.mount
After=boot-firmware.mount opt-commandos-omarchy-root.mount systemd-user-sessions.service
SuccessAction=poweroff
FailureAction=poweroff
[Service]
Type=oneshot
TimeoutStartSec=300s
StandardOutput=journal+console
StandardError=journal+console
ExecStart=/usr/bin/echo COMMAND_VM_CHECK_BEGIN
ExecStart=/run/command-vm-unit-check --check-units
ExecStart=/usr/bin/systemctl is-active boot-firmware.mount
ExecStart=/usr/bin/systemctl is-active opt-commandos-omarchy-media.mount
ExecStart=/usr/bin/systemctl is-active opt-commandos-omarchy-root.mount
ExecStart=/usr/bin/systemctl is-active firewalld.service
ExecStart=/usr/bin/firewall-cmd --state
ExecStart=/usr/bin/test -x /opt/commandos/omarchy/root/usr/bin/Hyprland
ExecStart=/usr/bin/test -f /opt/commandos/omarchy/root/usr/share/omarchy/shell/shell.qml
ExecStart=/usr/bin/test -x /usr/bin/kwin_wayland
ExecStart=/usr/bin/test -x /usr/bin/plasmashell
ExecStart=/usr/bin/test -x /usr/bin/steam
ExecStart=/usr/bin/test -x /usr/bin/gamescope
ExecStart=/usr/bin/test -x /usr/local/lib/command-os/gamescope/gamescope
ExecStart=/usr/bin/test -x /usr/local/lib/command-os/command-gaming-session
ExecStart=/usr/bin/test -x /usr/local/lib/command-os/switch-desktop
ExecStart=/usr/bin/test -x /usr/local/bin/command-os-session
ExecStart=/usr/bin/systemctl show -p Id -p LoadState -p ActiveState -p SubState command-os-first-user.service command-gaming@steam.service command-gaming@play.service
)";
        if (seed || restore) {
            // Create the save under the desktop account only on the baseline.
            // Recovery must read the original bytes without recreating them.
            const std::string user="ExecStart=/usr/bin/setpriv --reuid=1000 --regid=1000 --clear-groups -- ";
            const std::string save="/home/steamos/command-vm-save";
            unit<<"ExecStart=/usr/bin/mountpoint -q /home/steamos\n";
            if (seed)
                unit<<user<<"/usr/bin/dd if=/dev/urandom of="<<save
                    <<" bs=4096 count=1 conv=excl,fsync status=none\n";
            unit<<user<<"/usr/bin/test -O "<<save<<"\n"
                <<user<<"/usr/bin/sha256sum "<<save<<"\n"
                <<user<<"/usr/bin/test -x /home/steamos/.local/share/command-modes/current/command-modes\n";
        }
        unit<<"ExecStart=/usr/bin/echo COMMAND_VM_MOUNTS_OK\n";
        unit.close();
        check(bool(unit),"test service");
    }
    for (std::string path:{"/dev","/proc","/sys"})
        check(mount(path.c_str(),("/root"+path).c_str(),nullptr,MS_MOVE,nullptr)==0,"move mount");
    check(chdir("/root")==0 && mount(".","/",nullptr,MS_MOVE,nullptr)==0 &&
          chroot(".")==0 && chdir("/")==0,"switch root");
    puts("COMMAND_VM_ROOT_OK");
    fflush(stdout);
    execl("/usr/lib/systemd/systemd","/usr/lib/systemd/systemd",nullptr);
    if (broken && errno==ENOEXEC) {
        puts("COMMAND_VM_REJECTED_INVALID_INIT");
        fflush(stdout);
        sync();
        reboot(RB_POWER_OFF);
    }
    check(false,"systemd");
}
