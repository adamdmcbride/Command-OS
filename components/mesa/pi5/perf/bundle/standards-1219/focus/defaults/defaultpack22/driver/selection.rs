// SPDX-License-Identifier: MIT
//! Linux offline view only. Caller holds the exclusive image and selection locks.
#[allow(dead_code)]
mod prefix;
#[allow(dead_code)]
mod previous;
use std::ffi::{CString, OsStr};
use std::fs::{self, File};
use std::io;
use std::os::unix::ffi::OsStrExt;
use std::os::unix::fs::{symlink, MetadataExt};
use std::path::Path;
const STOCK: &str = "/opt/command-os/mesa-next-8bb810b789f5";
const NEXT: &str = "/opt/command-os/mesa-next-80c435d4b8d4";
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
    previous::prefix(&stock, None)?;
    verify_tree(&stock, device)?;
    let original = dir.join("prior-de4ef02374f7");
    target(&original, "/opt/command-os/mesa-command")?;
    target(&dir.join("prior-b47f8edd3bfe"), "/opt/command-os/mesa-next-de4ef02374f7")?;
    target(&dir.join("prior-3341efa89e14"), "/opt/command-os/mesa-next-b47f8edd3bfe")?;
    target(&dir.join("prior-8bb810b789f5"), "/opt/command-os/mesa-next-3341efa89e14")?;
    let current = dir.join("current");
    let prior = dir.join("prior-80c435d4b8d4");
    let directory = File::open(&dir)?;
    let (before, after) = match action {
        "prepare" | "activate" => {
            target(&current, STOCK)?;
            let candidate = root.join(&NEXT[1..]);
            prefix::prefix(&candidate, None)?;
            verify_tree(&candidate, device)?;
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
    target(&original, "/opt/command-os/mesa-command")?;
    target(&dir.join("prior-b47f8edd3bfe"), "/opt/command-os/mesa-next-de4ef02374f7")?;
    target(&dir.join("prior-3341efa89e14"), "/opt/command-os/mesa-next-b47f8edd3bfe")?;
    target(&dir.join("prior-8bb810b789f5"), "/opt/command-os/mesa-next-3341efa89e14")?;
    println!("EXCHANGED current={after} reserve={before}");
    Ok(())
}
fn verify_tree(dir: &Path, device: u64) -> io::Result<()> {
    let m = dir.symlink_metadata()?;
    require(m.is_dir() && m.dev() == device && m.uid() == 0 && m.gid() == 0,
            "prefix directory ownership")?;
    for entry in fs::read_dir(dir)? {
        let path = entry?.path();
        let m = path.symlink_metadata()?;
        if m.is_dir() {
            verify_tree(&path, device)?;
        } else {
            require((m.is_file() || m.is_symlink()) && m.dev() == device &&
                m.nlink() == 1 && m.uid() == 0 && m.gid() == 0, "prefix file ownership")?;
        }
    }
    Ok(())
}
