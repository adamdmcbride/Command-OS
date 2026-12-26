// Boot the kernel extracted from the Pi image. Only the test initramfs is external.
#define main builder_main
#include "main.cpp"
#undef main

int main(int argc,char** argv) try {
    require(argc==4 && geteuid()!=0,"usage (unprivileged): pi-boot IMAGE TEST-INIT NEW-DIRECTORY");
    const auto disk=fs::absolute(argv[1]),init=fs::absolute(argv[2]),out=fs::absolute(argv[3]);
    require(fs::is_regular_file(fs::symlink_status(disk)) && fs::file_size(disk)==root_size+offset &&
            access(disk.c_str(),W_OK)!=0,"need a read-only Pi disk image");
    int fd=open(disk.c_str(),O_RDONLY|O_NOFOLLOW);
    require(fd>=3,"cannot open image");
    prepare_workspace(out);
    fs::current_path(out);
    run({"mcopy","-i",disk.string()+"@@4194304","::/kernel8.img","kernel8.img"});
    run({"gzip","-dc","kernel8.img"},"Image");
    for(auto d:{"dev","sys","proc","root"})fs::create_directory(d);
    install(init,out/"init","0755");
    write_text(out/"list","dev\nsys\nproc\nroot\ninit\n");
    run({"cpio","--quiet","-o","-H","newc","--owner=0:0"},"test.cpio","list");
    try {
        run({"timeout","-k","6","900","qemu-system-aarch64","-no-user-config","-nodefaults",
            "-M","virt,gic-version=3","-cpu","max","-smp","2","-m","3072","-accel","tcg",
            "-nic","none","-display","none","-monitor","none","-serial","stdio","-no-reboot",
            "-kernel","Image","-initrd","test.cpio","-append",
            "console=ttyAMA0,115200 command.image-test=1 command.board-test=1 "
            "systemd.wants=command-vm-check.service systemd.show_status=1 systemd.log_target=console "
            "systemd.default_timeout_start_sec=180s systemd.default_timeout_stop_sec=8s "
            "systemd.mask=serial-getty@ttyAMA0.service "
            "command.kde=1 command.omarchy=1 panic=3",
            "-add-fd","fd="+to_string(fd)+",set=1","-drive",
            "if=none,id=test,file=/dev/fdset/1,format=raw,snapshot=on","-device","virtio-blk-pci,drive=test"},
            "serial.log");
        close(fd);
        const auto log=read_text("serial.log");
        for(const string& marker:vector<string>{"COMMAND_VM_BOARD "+board_release(true),"COMMAND_VM_ROOT_OK",
                "COMMAND_VM_UNIT command-gaming@steam.service OK","COMMAND_VM_UNIT command-gaming@play.service OK",
                "COMMAND_VM_MOUNTS_OK"}) {
            require(log.find(marker)!=string::npos,"missing "+marker);
            cout<<marker<<endl;
        }
    } catch(...) {
        run({"tail","-1800","serial.log"});
        throw;
    }
    return 0;
} catch(const exception& e) {
    cerr<<"pi-boot: "<<e.what()<<'\n';
    return 1;
}
