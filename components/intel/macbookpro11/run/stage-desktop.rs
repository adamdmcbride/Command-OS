//! Build a complete, disposable Intel /run tree. Run from the Command OS root.
use std::env;
use std::fs::{self, Permissions};
use std::io::{self, Error, Result};
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};
use std::process::Command;

const BASE: &str = "components/intel/macbookpro11/run";
const OMARCHY: &str = "components/omarchy/files";

fn manifest(root: &Path, dir: &Path, entries: &mut Vec<PathBuf>) -> Result<()> {
    for file in fs::read_dir(dir)? {
        let file = file?;
        let path = file.path();
        let kind = file.file_type()?;
        if kind.is_dir() {
            manifest(root, &path, entries)?;
        } else if kind.is_file() && path != root.join("MANIFEST") {
            entries.push(Path::new(".").join(path.strip_prefix(root).unwrap()));
        }
    }
    Ok(())
}

fn inventory(root: &Path) -> Result<String> {
    let mut entries = vec![];
    manifest(root, root, &mut entries)?;
    // Match the base tree's LC_ALL=C sort and GNU escaping of systemd mount names.
    entries.sort_by(|a, b| a.as_os_str().cmp(b.as_os_str()));
    let output = Command::new("sha256sum")
        .current_dir(root)
        .args(entries)
        .output()?;
    if !output.status.success() {
        return Err(Error::other("sha256sum failed"));
    }
    String::from_utf8(output.stdout).map_err(Error::other)
}

fn install(root: &Path, path: &str, data: &[u8], mode: u32) -> Result<()> {
    let dest = root.join(path);
    fs::create_dir_all(dest.parent().unwrap())?;
    // The build account may use umask 077. The desktop account must traverse these.
    for dir in dest.ancestors().skip(1).take_while(|dir| *dir != root) {
        fs::set_permissions(dir, Permissions::from_mode(0o755))?;
    }
    let mut file = fs::File::create_new(dest)?;
    io::Write::write_all(&mut file, data)?;
    file.set_permissions(Permissions::from_mode(mode))
}

fn desktop(root: &Path) -> Result<()> {
    // Older SteamOS images have an Omarchy wrapper that ignores the
    // session overrides. Bind the generated version only for this boot.
    let generator = root.parent().unwrap().join("emit-intel-session");
    if !Command::new(env::var_os("HOSTCXX").unwrap_or_else(|| "c++".into()))
        .args(["-std=c++20", "components/intel/src/desktop.cpp", "-o"])
        .arg(&generator)
        .status()?
        .success()
    {
        return Err(Error::other("cannot build Intel session converter"));
    }
    let wrapper = Command::new(&generator)
        .args(["--emit-session", OMARCHY])
        .output()?;
    fs::remove_file(generator)?;
    if !wrapper.status.success() || wrapper.stdout.is_empty() {
        return Err(Error::other("cannot convert Intel session wrapper"));
    }
    install(
        root,
        "command-os/bin/command-omarchy-session",
        &wrapper.stdout,
        0o755,
    )?;
    let mount = r"usr-bin-command\x2domarchy\x2dsession.mount";
    install(
        root,
        &format!("systemd/system/{mount}"),
        &fs::read(Path::new(BASE).join("omarchy-session.mount"))?,
        0o644,
    )?;
    std::os::unix::fs::symlink(
        format!("../{mount}"),
        root.join("systemd/system/local-fs.target.wants")
            .join(mount),
    )?;
    for (name, mode) in [
        ("uwsm-app", 0o755),
        ("systemd-run", 0o755),
        ("command-omarchy-ready", 0o755),
        ("omarchy-session.lua", 0o644),
        ("share/applications/command-modes.desktop", 0o644),
        ("share/applications/command-os-steam.desktop", 0o644),
        (
            "share/applications/command-os-return-to-gaming.desktop",
            0o644,
        ),
    ] {
        let data = fs::read(Path::new(OMARCHY).join(name))?;
        install(root, &format!("command-os/omarchy/{name}"), &data, mode)?;
    }
    install(
        root,
        "command-os/omarchy/share/applications/command-steam-800p.desktop",
        &fs::read(Path::new(BASE).join("command-steam-800p.desktop"))?,
        0o644,
    )?;
    install(
        root,
        "command-os/share/applications/command-modes.desktop",
        &fs::read("components/gaming/modes/user/macbookpro11/command-modes.desktop")?,
        0o644,
    )?;
    for unit in ["command-omarchy-console", "command-seat"] {
        let path = format!("systemd/system/{unit}.service.d/60-command-modes.conf");
        install(
            root,
            &path,
            &fs::read(Path::new(BASE).join(format!("{unit}.conf")))?,
            0o644,
        )?;
    }
    Ok(())
}

fn main() -> Result<()> {
    let args: Vec<_> = env::args_os().collect();
    if args.len() != 3 {
        return Err(Error::other("usage: stage-desktop NEW-OUTPUT X86_64-CXX"));
    }
    let out = Path::new(&args[1]);
    fs::create_dir(out)?;
    let tree = out.join("command-run.partial");
    if !Command::new("bash")
        .arg(Path::new(BASE).join("stage-run.sh"))
        .arg(&tree)
        .arg(&args[2])
        .status()?
        .success()
    {
        return Err(Error::other("base staging failed"));
    }
    if inventory(&tree)? != fs::read_to_string(tree.join("MANIFEST"))? {
        return Err(Error::other("base manifest mismatch"));
    }
    for tool in [
        "bin/command-os-session",
        "bin/command-game-quiet",
        "bin/command-steam-check",
        "lib/command-desktop-ready",
    ] {
        let file = fs::read(tree.join("command-os").join(tool))?;
        if !file.starts_with(b"\x7fELF\x02\x01\x01") || file.get(18..20) != Some(&[62, 0]) {
            return Err(Error::other("expected x86-64 Linux tools"));
        }
    }
    desktop(&tree)?;
    let index = inventory(&tree)?;
    fs::write(tree.join("MANIFEST"), &index)?;
    if !Command::new("sha256sum")
        .current_dir(&tree)
        .args(["--quiet", "-c", "MANIFEST"])
        .status()?
        .success()
    {
        return Err(Error::other("desktop manifest mismatch"));
    }
    fs::rename(&tree, out.join("command-run"))?;
    println!(
        "Intel command-run with KDE and Omarchy, {} files",
        index.lines().count()
    );
    Ok(())
}
