use super::*;
use std::os::unix::fs::symlink;

fn machine(name: &str) -> Machine {
    let base = std::env::temp_dir().join(format!("command-release-{name}-{}", std::process::id()));
    let _ = fs::remove_dir_all(&base);
    let (root, boot) = (base.join("root"), base.join("boot"));
    let w = |p: PathBuf, s: &str| {
        fs::create_dir_all(p.parent().unwrap()).unwrap();
        fs::write(p, s).unwrap();
    };
    w(boot.join("kernel8.img"), "pi os kernel");
    w(boot.join("bcm2712-rpi-5-b.dtb"), "tree");
    w(boot.join("config.txt"), "personal, not part of a release");
    w(boot.join("overlays/vc4.dtbo"), "overlay");
    w(boot.join("command-valve-1/kernel8.img"), "command kernel");
    w(root.join("usr/lib/modules/7.4-r26/kernel/v3d.ko"), "module");
    w(root.join("opt/command-os/mesa27/lib/libvulkan_broadcom.so"), "mesa 27");
    w(root.join("opt/command-os/mesa-command/lib/libvulkan_broadcom.so"), "mesa command");
    fs::create_dir_all(root.join("opt/command-os/graphics")).unwrap();
    symlink("/opt/command-os/mesa27", root.join("opt/command-os/graphics/current")).unwrap();
    w(root.join("var/lib/command-os/omarchy/omarchy-root.sfs.sha256"), "abc  omarchy-root.sfs\n");
    w(root.join("usr/lib/steam/bin_steam.sh"), "steam");
    w(root.join("var/lib/pacman/local/kwin-6.6.2-1/desc"), "%NAME%\nkwin\n\n%VERSION%\n6.6.2-1\n\n");
    w(root.join("var/lib/pacman/local/gamescope-3.16-4/desc"), "%NAME%\ngamescope\n\n%VERSION%\n3.16-4\n");
    Machine { root, boot, prefix: "command-valve-1".into(), kernel: "7.4-r26".into() }
}

#[test]
fn steamos_uses_holo_packages_even_with_stale_var() {
    let m = machine("holo");
    let holo = m.root.join("usr/lib/holo/pacmandb/local");
    fs::create_dir_all(holo.parent().unwrap()).unwrap();
    fs::rename(m.root.join("var/lib/pacman/local"), &holo).unwrap();
    fs::write(holo.join("ALPM_DB_VERSION"), "9\n").unwrap();
    fs::create_dir(holo.join("plasma-workspace-6.6-1")).unwrap();
    let plasma = holo.join("plasma-workspace-6.6-1/desc");
    fs::write(&plasma, "%NAME%\nplasma-workspace\n\n%VERSION%\n6.6-1\n").unwrap();
    let before = record(&m).unwrap();
    let rows = write(&before);
    assert!(rows.contains("desktop package kwin 6.6.2-1\n"));
    assert!(rows.contains("desktop package plasma-workspace 6.6-1\n"));
    assert!(rows.contains("packages list usr/lib/holo/pacmandb/local 3 "));
    let stale = m.root.join("var/lib/pacman/local/kwin-old");
    fs::create_dir_all(&stale).unwrap();
    fs::write(stale.join("desc"), "%NAME%\nkwin\n\n%VERSION%\nold\n").unwrap();
    assert_eq!(before, record(&m).unwrap());
    fs::write(&plasma, "%NAME%\nplasma-workspace\n\n%VERSION%\n6.7-1\n").unwrap();
    assert_eq!(compare(&before, &record(&m).unwrap()).len(), 2);
    fs::write(&plasma, "%NAME%\nplasma-workspace\n").unwrap();
    assert_eq!(record(&m).unwrap_err().kind(), io::ErrorKind::InvalidData);
}

#[test]
fn omarchy_image_is_measured_without_a_sidecar_and_with_a_stale_one() {
    let m = machine("image");
    let image = "var/lib/command-os/omarchy/omarchy-root.sfs";
    let pin = m.root.join(format!("{image}.sha256"));
    fs::remove_file(&pin).unwrap();
    let missing = record(&m).unwrap();
    fs::write(m.root.join(image), "abc").unwrap();
    let before = record(&m).unwrap();
    assert_eq!(compare(&missing, &before), vec![format!("new desktop {image}: {}", sha256::hash(b"abc"))]);
    fs::write(&pin, "unchanged").unwrap();
    let pinned = record(&m).unwrap();
    fs::write(m.root.join(image), "xyz").unwrap();
    let diff = compare(&pinned, &record(&m).unwrap());
    assert_eq!(diff.len(), 1);
    assert!(diff[0].starts_with(&format!("changed desktop {image}: ")));
    fs::remove_file(&pin).unwrap();
    fs::remove_file(m.root.join(image)).unwrap();
    assert_eq!(missing, record(&m).unwrap());
}

#[test]
fn known_hash() {
    assert_eq!(sha256::hash(b"abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

#[test]
fn same_machine_same_record() {
    let m = machine("same");
    let a = write(&record(&m).unwrap());
    assert_eq!(a, write(&record(&m).unwrap()));
    assert!(a.starts_with("command-os-release 1\n"));
    assert!(a.contains("compositor package gamescope 3.16-4\n"));
    assert!(a.contains("desktop package plasma-workspace absent\n"));
    assert!(a.contains("mesa link opt/command-os/graphics/current /opt/command-os/mesa27\n"));
    assert!(!a.contains("config.txt"), "personal boot settings are not part of a release");
    assert_eq!(read(&a).unwrap(), record(&m).unwrap());
    assert!(compare(&read(&a).unwrap(), &record(&m).unwrap()).is_empty());
}

#[test]
fn says_what_changed() {
    let m = machine("changed");
    let before = record(&m).unwrap();
    let current = m.root.join("opt/command-os/graphics/current");
    fs::remove_file(&current).unwrap();
    symlink("/opt/command-os/mesa-command", &current).unwrap();
    fs::write(m.boot.join("command-valve-1/kernel8.img"), "a test kernel").unwrap();
    fs::write(m.root.join("var/lib/pacman/local/kwin-6.6.2-1/desc"), "%NAME%\nkwin\n\n%VERSION%\n6.7.0-1\n").unwrap();
    let diff = compare(&before, &record(&m).unwrap());
    let has = |s: &str| diff.iter().any(|d| d.starts_with(s));
    assert!(has("changed mesa opt/command-os/graphics/current: /opt/command-os/mesa27 -> /opt/command-os/mesa-command"), "{diff:?}");
    assert!(has("changed kernel boot/command-valve-1"), "{diff:?}");
    assert!(has("changed desktop kwin: 6.6.2-1 -> 6.7.0-1"), "{diff:?}");
    assert!(has("changed packages var/lib/pacman/local"), "{diff:?}");
    assert!(has("missing mesa opt/command-os/mesa27") && has("new mesa opt/command-os/mesa-command"), "{diff:?}");
    assert_eq!(diff.len(), 6, "{diff:?}");
}

#[test]
fn direct_graphics_tree_tracks_both_intel_abis_and_the_icd() {
    let m = machine("direct");
    let graphics = m.root.join("opt/command-os/graphics");
    fs::remove_file(graphics.join("current")).unwrap();
    let files = [
        "lib/libvulkan_intel_hasvk.so",
        "lib32/libvulkan_intel_hasvk.so",
        "share/vulkan/icd.d/intel_hasvk_icd.json",
    ];
    for file in files {
        let path = graphics.join(file);
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(path, "original").unwrap();
    }
    let before = read(&write(&record(&m).unwrap())).unwrap();
    for file in files {
        fs::write(graphics.join(file), "changed").unwrap();
        let diff = compare(&before, &record(&m).unwrap());
        assert_eq!(diff.len(), 1, "{file}: {diff:?}");
        assert!(diff[0].starts_with("changed mesa opt/command-os/graphics: "));
        fs::write(graphics.join(file), "original").unwrap();
    }
    assert_eq!(before, record(&m).unwrap());
    assert!(!graphics.join("current").is_symlink());
}

#[test]
fn no_graphics_install_does_not_add_an_empty_tree() {
    let m = machine("no-graphics");
    fs::remove_dir_all(m.root.join("opt/command-os/graphics")).unwrap();
    let rows = write(&record(&m).unwrap());
    assert!(rows.contains("mesa link opt/command-os/graphics/current absent\n"));
    assert!(!rows.contains("mesa tree "));
}

#[test]
fn file_inside_a_tree_counts() {
    let m = machine("inside");
    let before = record(&m).unwrap();
    fs::write(m.root.join("usr/lib/modules/7.4-r26/kernel/v3d.ko"), "patched").unwrap();
    assert_eq!(compare(&before, &record(&m).unwrap()), vec!["changed kernel usr/lib/modules/7.4-r26: ".to_string() + &before[&("kernel".into(), "tree".into(), "usr/lib/modules/7.4-r26".into())] + " -> " + &record(&m).unwrap()[&("kernel".into(), "tree".into(), "usr/lib/modules/7.4-r26".into())]]);
}

#[test]
fn bad_records_say_why() {
    assert!(read("hello\n").unwrap_err().contains("first line"));
    assert!(read("command-os-release 1\nmesa link\n").unwrap_err().contains("line 2"));
    let usage = run(&["record".into()]).unwrap_err();
    assert!(usage.starts_with("use: command-release"));
}

#[test]
fn check_exit_status() {
    let m = machine("cli");
    let file = m.root.parent().unwrap().join("release.txt");
    let args = |cmd: &str| -> Vec<String> {
        let mut a = vec![cmd.into(), m.root.to_string_lossy().into(), m.boot.to_string_lossy().into(), m.prefix.clone(), m.kernel.clone()];
        if cmd == "check" { a.push(file.to_string_lossy().into()) }
        a
    };
    let (text, ok) = run(&args("record")).unwrap();
    assert!(ok);
    fs::write(&file, text).unwrap();
    let (same, ok) = run(&args("check")).unwrap();
    assert!(ok && same.starts_with("same: "), "{same}");
    fs::write(m.root.join("usr/lib/steam/bin_steam.sh"), "other steam").unwrap();
    let (diff, ok) = run(&args("check")).unwrap();
    assert!(!ok && diff.starts_with("changed steam usr/lib/steam"), "{diff}");
}
