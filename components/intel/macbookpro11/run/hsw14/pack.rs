//! Assemble a second, optional desktop payload for the exact HSW14 trial.
//! Data files contain only bytes. The boot program owns paths, modes and links.
#[path = "../../../../gaming/updates/sha256.rs"]
mod sha256;
use std::collections::BTreeMap;
use std::fs;
use std::io::{Error, Result};
use std::os::unix::fs::MetadataExt;
use std::path::Path;

const INPUTS: [(&str, &str); 3] = [
    (
        "early-live.cpp",
        "ed7a4b1b5f2b232da3c1c26b1c03a3c03ca2ae547396dda503ea5172583167e7",
    ),
    (
        "layout.inc",
        "5e12bae2801e44328e0feb81101d6ab70773871504b23f13956c116f1e946c29",
    ),
    (
        "unpack.hpp",
        "4a19d6b899f3cceaa679c8a093d5deb021b80340a3fa160c99587ebf6e6e75ed",
    ),
];

fn collect(root: &Path, dir: &Path, entries: &mut BTreeMap<String, (u32, Vec<u8>)>) -> Result<()> {
    for e in fs::read_dir(dir)? {
        let path = e?.path();
        let rel = path
            .strip_prefix(root)
            .unwrap()
            .to_str()
            .ok_or_else(|| Error::other("non-UTF8 path"))?;
        if !rel
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"@_./-\\".contains(&b))
        {
            return Err(Error::other("unexpected file name"));
        }
        let meta = path.symlink_metadata()?;
        if meta.is_dir() {
            collect(root, &path, entries)?;
        } else if meta.is_symlink() {
            let name = path.file_name().unwrap().to_str().unwrap();
            if !matches!(
                rel,
                "systemd/system/multi-user.target.wants/command-wifi-watchdog.service"
                    | r"systemd/system/local-fs.target.wants/usr-local-bin-command\x2dos\x2dsession.mount"
                    | r"systemd/system/local-fs.target.wants/usr-bin-command\x2domarchy\x2dsession.mount"
            ) || fs::read_link(&path)?.as_os_str()
                != Path::new(&format!("../{name}")).as_os_str()
            {
                return Err(Error::other("unexpected link"));
            }
            entries.insert(rel.into(), (0, vec![]));
        } else {
            let executable = rel.starts_with("command-os/bin/")
                || (rel.starts_with("command-os/lib/") && !rel.ends_with("switch.env"))
                || matches!(
                    rel,
                    "command-os/omarchy/command-omarchy-ready"
                        | "command-os/omarchy/systemd-run"
                        | "command-os/omarchy/uwsm-app"
                );
            let mode = if executable { 0o755 } else { 0o644 };
            if !meta.is_file()
                || meta.nlink() != 1
                || meta.len() == 0
                || meta.len() > 8 << 20
                || meta.mode() & 0o7777 != mode
            {
                return Err(Error::other(format!(
                    "unexpected file or permissions {rel}"
                )));
            }
            entries.insert(rel.into(), (meta.mode() & 0o777, fs::read(path)?));
        }
    }
    Ok(())
}

// The pinned unsigned image has no PE checksum or signature. Its last section
// is XZ. Keep section offsets and all other bytes, including the kernel, intact.
fn assemble(base: &Path, initrd: &Path, output: &Path) -> Result<()> {
    use std::io::Write;
    use std::process::{Command, Stdio};
    let mut image = fs::read(base)?;
    if image.len() != 17_662_464
        || sha256::hash(&image)
            != "edb96f93e8d4e7e7e78ac5c2e5cef713bb35ebf16cac5adb5c011ee5931df94a"
    {
        return Err(Error::other("expected the unmodified HSW14 trial"));
    }
    let section = &mut image[0x1029800..][..715_148];
    let xz = fs::read(initrd)?;
    if xz.len() > section.len()
        || xz.len() % 4 != 0
        || !xz.starts_with(b"\xfd7zXZ\0")
        || !xz.ends_with(b"YZ")
    {
        return Err(Error::other("expected a fitting XZ stream"));
    }
    let mut check = Command::new("xz")
        .args(["--format=xz", "--test", "--memlimit-decompress=128MiB"])
        .env_remove("XZ_DEFAULTS")
        .env_remove("XZ_OPT")
        .stdin(Stdio::piped())
        .spawn()?;
    let sent = check.stdin.take().unwrap().write_all(&xz);
    if !check.wait()?.success() || sent.is_err() {
        return Err(Error::other("invalid initramfs compression"));
    }
    section.fill(0);
    section[..xz.len()].copy_from_slice(&xz);
    fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(output)?
        .write_all(&image)
}

fn main() -> Result<()> {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    if let [op, base, initrd, out] = args.as_slice() {
        if op == "--assemble" {
            return assemble(Path::new(base), Path::new(initrd), Path::new(out));
        }
    }
    let [base, tree, out] = args.as_slice() else {
        return Err(Error::other("usage: pack HSW14-DIR COMMAND-RUN NEW-OUTPUT"));
    };
    let tree = Path::new(tree);
    let out = Path::new(out);
    let mut inputs = BTreeMap::new();
    for (name, hash) in INPUTS {
        let s = fs::read_to_string(Path::new(base).join(name))?;
        if sha256::hash(s.as_bytes()) != hash {
            return Err(Error::other(format!("changed {name}")));
        }
        inputs.insert(name, s);
    }
    let mut entries = BTreeMap::new();
    collect(tree, tree, &mut entries)?;
    if entries.len() != 46
        || entries.values().filter(|e| e.0 == 0).count() != 3
        || !entries.contains_key("command-os/lib/command-desktop-ready")
        || !entries.contains_key("systemd/system/command-seat.service.d/50-command-kde.conf")
        || !entries.contains_key("command-os/bin/command-omarchy-session")
    {
        return Err(Error::other("incomplete desktop"));
    }
    let mut list = String::new();
    let mut layout = String::from("constexpr DesktopFile desktopFiles[]={\n");
    let mut bytes = Vec::new();
    for (path, (mode, data)) in &entries {
        if *mode != 0 && path != "MANIFEST" {
            if path.contains('\\') {
                list.push('\\');
            }
            list.push_str(&format!(
                "{}  ./{}\n",
                sha256::hash(data),
                path.replace('\\', "\\\\")
            ));
        }
        layout.push_str(&format!("{{{:?},{},0{:o}}},\n", path, data.len(), mode));
        bytes.extend(data);
    }
    if entries.get("MANIFEST").map(|v| v.1.as_slice()) != Some(list.as_bytes())
        || bytes.len() > 16 << 20
    {
        return Err(Error::other("manifest mismatch or payload too large"));
    }
    let hash = sha256::hash(&bytes);
    let file = format!("desktop-{hash}.pack");
    layout.push_str(&format!("}};\nconstexpr size_t desktopSize={};\nconstexpr char desktopHash[]=\"{hash}\";\nconstexpr char desktopPath[]=\"home/deck/.local/share/command-os/boot/{file}\";\n",bytes.len()));
    let mut early = inputs.remove("early-live.cpp").unwrap();
    early = early.replace(
        "#include \"unpack.hpp\"",
        "#include \"unpack.hpp\"\n#include \"desktop.hpp\"",
    );
    let start = early.find("    if(root>=0 && unpack(root))").unwrap();
    let end = early.find("    dprintf(2,\"COMMAND matched").unwrap();
    early.replace_range(
        start..end,
        r#"    const bool modules=root>=0 && unpack(root);
    if(modules) trialModules();
    else dprintf(2,"COMMAND rejected module pack, built-in drivers only\n");
    const bool cooling=runtimeCooling();
    dprintf(2,"COMMAND cooling runtime %s\n",cooling?"ready":"unavailable");
    const bool desktop=modules && cooling && publishDesktop(root);
    dprintf(2,"COMMAND desktop runtime %s\n",desktop?"ready":"skipped");
    if(root>=0)close(root);
"#,
    );
    fs::create_dir(out)?;
    for (name, s) in inputs {
        fs::write(out.join(name), s)?;
    }
    fs::write(out.join("early.cpp"), early)?;
    fs::write(out.join("desktop.hpp"), include_str!("desktop.hpp"))?;
    fs::write(out.join("desktop.inc"), layout)?;
    fs::write(out.join(&file), &bytes)?;
    println!("{file} {} bytes", bytes.len());
    Ok(())
}
