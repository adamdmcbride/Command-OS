// SPDX-License-Identifier: MIT
//! Linux only. Caller holds exclusive locks on an authenticated offline image.
use std::ffi::{CString, OsString};
use std::fs::{self, File, OpenOptions, Permissions};
use std::io::{self, Write};
use std::os::unix::{
    ffi::OsStrExt,
    fs::{MetadataExt, OpenOptionsExt, PermissionsExt},
};
use std::path::Path;
use std::process::Command;

const PATHS: [&str; 3] = ["OpenCL", "vendors", "rusticl.icd"];
const VENDOR: &str = "/opt/command-os/rusticl-de4ef02374f7/lib/command-rusticl.so\n";
const SUMS: &str = include_str!("compute.sha256");

fn check(ok: bool, reason: &'static str) -> io::Result<()> {
    if ok {
        Ok(())
    } else {
        Err(io::Error::other(reason))
    }
}
fn metadata(path: &Path, dev: u64, file: bool) -> io::Result<u64> {
    let m = path.symlink_metadata()?;
    check(
        m.dev() == dev
            && m.uid() == 0
            && m.gid() == 0
            && if file {
                m.is_file() && m.nlink() == 1 && m.mode() & 0o7777 == 0o644
            } else {
                m.is_dir() && m.mode() & 0o022 == 0
            },
        "unexpected object",
    )?;
    Ok(m.ino())
}
fn entries(path: &Path, names: &[&str]) -> io::Result<()> {
    let mut seen = fs::read_dir(path)?
        .map(|e| e.map(|d| d.file_name()))
        .collect::<io::Result<Vec<_>>>()?;
    seen.sort();
    let mut want = names.iter().map(OsString::from).collect::<Vec<_>>();
    want.sort();
    check(seen == want, "inventory changed")
}
fn providers(base: &Path, dev: u64) -> io::Result<()> {
    let root = base.join("rusticl-de4ef02374f7");
    let lib = root.join("lib");
    for dir in [&root, &lib] {
        metadata(dir, dev, false)?;
        check(
            dir.symlink_metadata()?.mode() & 0o7777 == 0o755,
            "compute directory mode",
        )?;
    }
    entries(&root, &["lib"])?;
    let mut names = Vec::new();
    for line in SUMS.lines() {
        let (hash, name) = line
            .split_once("  ./lib/")
            .ok_or(io::Error::other("bad manifest"))?;
        names.push(name);
        metadata(&lib.join(name), dev, true)?;
        let r = Command::new("/usr/bin/sha256sum")
            .arg(name)
            .current_dir(&lib)
            .output()?;
        check(
            r.status.success()
                && r.stderr.is_empty()
                && r.stdout == format!("{hash}  {name}\n").as_bytes(),
            "provider mismatch",
        )?;
    }
    check(names.len() == 9, "incomplete manifest")?;
    entries(&lib, &names)
}
fn missing(p: &Path) -> io::Result<bool> {
    match p.symlink_metadata() {
        Ok(_) => Ok(false),
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(true),
        Err(e) => Err(e),
    }
}
fn create(path: &Path, first: usize) -> io::Result<()> {
    if first == 2 {
        let mut f = OpenOptions::new()
            .write(true)
            .create_new(true)
            .mode(0o600)
            .open(path)?;
        f.write_all(VENDOR.as_bytes())?;
        f.set_permissions(Permissions::from_mode(0o644))?;
        f.sync_all()
    } else {
        fs::create_dir(path)?;
        fs::set_permissions(path, Permissions::from_mode(0o755))?;
        create(&path.join(PATHS[first + 1]), first + 1)?;
        File::open(path)?.sync_all()
    }
}
fn identity(path: &Path, dev: u64, first: usize) -> io::Result<String> {
    let ino = metadata(path, dev, first == 2)?;
    if first == 2 {
        check(
            path.symlink_metadata()?.len() == VENDOR.len() as u64
                && fs::read(path)? == VENDOR.as_bytes(),
            "wrong ICD",
        )?;
        Ok(ino.to_string())
    } else {
        check(
            path.symlink_metadata()?.mode() & 0o7777 == 0o755,
            "changed branch mode",
        )?;
        let next = PATHS[first + 1];
        entries(path, &[next])?;
        Ok(format!(
            "{}-{}",
            ino,
            identity(&path.join(next), dev, first + 1)?
        ))
    }
}
fn publish(from: &Path, to: &Path) -> io::Result<()> {
    extern "C" {
        fn renameat2(
            a: i32,
            b: *const std::ffi::c_char,
            c: i32,
            d: *const std::ffi::c_char,
            flags: u32,
        ) -> i32;
    }
    let a = CString::new(from.as_os_str().as_bytes())?;
    let b = CString::new(to.as_os_str().as_bytes())?;
    // AT_FDCWD, RENAME_NOREPLACE. Never replace a pre-existing vendor.
    if unsafe { renameat2(-100, a.as_ptr(), -100, b.as_ptr(), 1) } != 0 {
        return Err(io::Error::last_os_error());
    }
    Ok(())
}
fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args().collect();
    let action = args.get(1).map(String::as_str).unwrap_or("");
    let prep = action == "prepare";
    let undo = action == "rollback";
    check(
        (prep && args.len() == 3) || ((undo || action == "activate") && args.len() == 4),
        "prepare ROOT or activate|rollback ROOT RECEIPT",
    )?;
    let root = Path::new(&args[2]).canonicalize()?;
    let dev = root.metadata()?.dev();
    check(
        dev != Path::new("/").metadata()?.dev(),
        "separate offline root required",
    )?;
    let base = root.join("opt/command-os");
    let mut parent = root.join("etc");
    let slot = base.join(".rusticl-de4ef02374f7.pending");
    let mut ids = String::new();
    for dir in [&root, &root.join("opt"), &base, &parent] {
        ids.push_str(&format!("-{}", metadata(dir, dev, false)?));
    }
    let mut first = 0usize;
    if undo {
        first = match args[3].split('-').next() {
            Some("0") => 0,
            Some("1") => 1,
            Some("2") => 2,
            _ => return Err(io::Error::other("bad receipt")),
        };
    }
    for (i, name) in PATHS[..2].iter().enumerate() {
        let child = parent.join(name);
        if undo {
            if i == first {
                break;
            }
        } else if missing(&child)? {
            break;
        } else {
            first += 1;
        }
        ids.push_str(&format!("-{}", metadata(&child, dev, false)?));
        parent = child;
    }
    if first == 2 {
        entries(&parent, if undo { &["rusticl.icd"] } else { &[] })?;
    }
    let live = parent.join(PATHS[first]);
    let (src, dst) = if undo { (&live, &slot) } else { (&slot, &live) };
    check(missing(dst)?, "destination occupied")?;
    if !undo {
        metadata(&root.join("usr"), dev, false)?;
        metadata(&root.join("usr/share"), dev, false)?;
        check(
            missing(&root.join("usr/share/OpenCL"))?,
            "other vendor tree",
        )?;
        providers(&base, dev)?;
    }
    let saved = File::open(&base)?;
    let current = File::open(&parent)?;
    if prep {
        create(&slot, first)?;
        saved.sync_all()?;
    }
    let branch = identity(src, dev, first)?;
    let receipt = format!("{first}{ids}-{branch}");
    if prep {
        println!("{receipt}");
        return Ok(());
    }
    check(receipt == args[3], "receipt mismatch")?;
    publish(src, dst)?;
    current.sync_all()?;
    saved.sync_all()?;
    check(
        missing(src)? && identity(dst, dev, first)? == branch,
        "verify selection state",
    )?;
    println!("COMPUTE_OK {action} {receipt}");
    Ok(())
}
