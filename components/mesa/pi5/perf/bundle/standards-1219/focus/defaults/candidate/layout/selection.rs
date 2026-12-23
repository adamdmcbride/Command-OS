// SPDX-License-Identifier: MIT
//! Linux offline view only. Caller holds the exclusive image and selection locks.
#[allow(dead_code)]
mod prefix;
use std::ffi::{CString, OsStr};
use std::fs::{self, File};
use std::io;
use std::os::unix::ffi::OsStrExt;
use std::os::unix::fs::{symlink, MetadataExt};
use std::path::Path;
use std::process::Command;
const STOCK: &str = "/opt/command-os/mesa-command";
const NEXT: &str = "/opt/command-os/mesa-next-de4ef02374f7";
fn require(ok: bool, reason: &str) -> io::Result<()> {
    if ok {
        Ok(())
    } else {
        Err(io::Error::other(reason.to_owned()))
    }
}
fn target(path: &Path, expected: &str) -> io::Result<()> {
    let m = path.symlink_metadata()?;
    require(
        m.is_symlink()
            && m.nlink() == 1
            && m.uid() == 0
            && fs::read_link(path)?.as_os_str() == OsStr::new(expected),
        "unexpected selection",
    )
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
fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args().collect();
    require(args.len() == 3, "prepare|activate|rollback OFFLINE_ROOT")?;
    let action = args[1].as_str();
    let root = Path::new(&args[2]).canonicalize()?;
    let device = root.metadata()?.dev();
    require(
        device != Path::new("/").metadata()?.dev(),
        "expected separate offline filesystem",
    )?;
    let dir = root.join("opt/command-os/graphics");
    let stock = root.join(&STOCK[1..]);
    for path in [
        root.clone(),
        root.join("opt"),
        root.join("opt/command-os"),
        dir.clone(),
        stock.clone(),
        stock.join("lib"),
    ] {
        let m = path.symlink_metadata()?;
        require(
            m.is_dir() && m.dev() == device && m.uid() == 0 && m.mode() & 0o022 == 0,
            "wrong parent",
        )?;
    }
    for (name, want) in [
        (
            "lib/libgallium-27.0.0-devel.so",
            "58bca1ec30e2b0fe6ee38607e34c1a76dbdaaa6d64addcda96bb517fd857c9d1",
        ),
        (
            "lib/libvulkan_broadcom.so",
            "ef92b30f8f01aa7a4d6ff1daf2127430cc6c79c63466cab93eb2bd338764ddb9",
        ),
    ] {
        let m = stock.join(name).symlink_metadata()?;
        require(
            m.is_file() && m.uid() == 0 && m.mode() & 0o022 == 0,
            "wrong previous driver",
        )?;
        let r = Command::new("/usr/bin/sha256sum")
            .arg(name)
            .current_dir(&stock)
            .output()?;
        require(
            r.status.success() && r.stdout == format!("{want}  {name}\n").as_bytes(),
            "previous driver mismatch",
        )?;
    }
    let current = dir.join("current");
    let prior = dir.join("prior-de4ef02374f7");
    let directory = File::open(&dir)?;
    let (before, after) = match action {
        "prepare" | "activate" => {
            target(&current, STOCK)?;
            let candidate = root.join(&NEXT[1..]);
            prefix::prefix(&candidate, None)?;
            require(
                candidate.symlink_metadata()?.dev() == device,
                "different volume",
            )?;
            if action == "prepare" {
                symlink(NEXT, &prior)?;
                directory.sync_all()?;
                target(&prior, NEXT)?;
                target(&current, STOCK)?;
                println!("PREPARED current={STOCK} reserve={NEXT}");
                return Ok(());
            }
            (STOCK, NEXT)
        }
        // Returning to the old provider must work even if the new one is broken.
        "rollback" => (NEXT, STOCK),
        _ => return Err(io::Error::other("unknown action")),
    };
    target(&current, before)?;
    target(&prior, after)?;
    exchange(&current, &prior)?;
    directory.sync_all()?;
    target(&current, after)?;
    target(&prior, before)?;
    println!("EXCHANGED current={after} reserve={before}");
    Ok(())
}
