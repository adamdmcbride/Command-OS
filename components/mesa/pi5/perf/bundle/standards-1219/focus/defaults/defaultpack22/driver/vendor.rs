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
fn providers(base: &Path, dev: u64, vendor: &str, sums: &str) -> io::Result<()> {
    let root = base.join(vendor);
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
    for line in sums.lines() {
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
fn exchange(a: &Path, b: &Path) -> io::Result<()> {
    extern "C" {
        fn renameat2(
            oldfd: i32,
            old: *const std::ffi::c_char,
            newfd: i32,
            new: *const std::ffi::c_char,
            flags: u32,
        ) -> i32;
    }
    let a = CString::new(a.as_os_str().as_bytes())?;
    let b = CString::new(b.as_os_str().as_bytes())?;
    // Linux AT_FDCWD and RENAME_EXCHANGE. No unlink-and-create fallback.
    if unsafe { renameat2(-100, a.as_ptr(), -100, b.as_ptr(), 2) } != 0 {
        return Err(io::Error::last_os_error());
    }
    Ok(())
}
const AFTER: &str = include_str!("compute-new.sha256");
const SLOT: &str = include_str!("compute-dir");
fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args().collect();
    check(args.len() == 3, "prepare|activate|rollback OFFLINE_ROOT")?;
    let action = args[1].as_str();
    check(
        matches!(action, "prepare" | "activate" | "rollback"),
        "unknown action",
    )?;
    let root = Path::new(&args[2]).canonicalize()?;
    let dev = root.metadata()?.dev();
    check(
        dev != Path::new("/").metadata()?.dev(),
        "offline root required",
    )?;
    let base = root.join("opt/command-os");
    let dir = root.join("etc/OpenCL/vendors");
    for path in [
        &root,
        &root.join("opt"),
        &base,
        &root.join("etc"),
        &root.join("etc/OpenCL"),
        &dir,
    ] {
        metadata(path, dev, false)?;
    }
    providers(&base, dev, "rusticl-de4ef02374f7", SUMS)?;
    let changed = format!("/opt/command-os/{}/lib/command-rusticl.so\n", SLOT.trim());
    let new = changed.as_str();
    let current = dir.join("rusticl.icd");
    let name = format!(".{}.reserve", SLOT.trim());
    let reserve = dir.join(&name);
    let read = |p: &Path, expected: &str| -> io::Result<u64> {
        let ino = metadata(p, dev, true)?;
        check(
            fs::read(p)? == expected.as_bytes(),
            "ICD selection mismatch",
        )?;
        Ok(ino)
    };
    let rollback = action == "rollback";
    if !rollback {
        providers(&base, dev, SLOT.trim(), AFTER)?;
    }
    let (from, to) = if rollback {
        (new, VENDOR)
    } else {
        (VENDOR, new)
    };
    let old = read(&current, from)?;
    let handle = File::open(&dir)?;
    if action == "prepare" {
        entries(&dir, &["rusticl.icd"])?;
        let mut f = OpenOptions::new()
            .create_new(true)
            .write(true)
            .mode(0o600)
            .open(&reserve)?;
        f.write_all(new.as_bytes())?;
        f.set_permissions(Permissions::from_mode(0o644))?;
        f.sync_all()?;
        handle.sync_all()?;
        read(&reserve, new)?;
        check(old == read(&current, from)?, "prepare changed current")?;
    } else {
        entries(&dir, &["rusticl.icd", &name])?;
        let dest = read(&reserve, to)?;
        exchange(&current, &reserve)?;
        handle.sync_all()?;
        check(
            dest == read(&current, to)? && old == read(&reserve, from)?,
            "exchange mismatch",
        )?;
    }
    println!("RUSTICL_OK {action}");
    Ok(())
}
