//! Private per-user store on one local Unix filesystem. All cooperating writers
//! lock the *directory* so a dead process never leaves a stale owner file.
use super::*;
use std::os::unix::{
    fs::{DirBuilderExt, MetadataExt, OpenOptionsExt, PermissionsExt},
    io::AsRawFd,
};
use std::path::Component;

extern "C" {
    fn geteuid() -> u32;
    fn flock(fd: i32, operation: i32) -> i32;
}

fn uid() -> u32 {
    // POSIX geteuid takes no arguments and cannot fail.
    unsafe { geteuid() }
}

pub fn exists(p: &Path) -> Result<bool> {
    match p.symlink_metadata() {
        Ok(_) => Ok(true),
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(false),
        Err(e) => Err(e.into()),
    }
}

pub fn sync(p: &Path) -> Result<()> {
    File::open(p)?.sync_all()?;
    Ok(())
}

pub fn folder(dir: &Path, create: bool) -> Result<()> {
    if create && !exists(dir)? {
        fs::DirBuilder::new().mode(0o700).create(dir)?;
        sync(dir.parent().ok_or("missing parent")?)?;
    }
    let m = dir.symlink_metadata()?;
    ensure(
        m.is_dir() && m.uid() == uid() && m.mode() & 0o7777 == 0o700,
        "expected owned 0700 directory",
    )
}

pub struct Transaction(File);

impl Drop for Transaction {
    fn drop(&mut self) {
        // LOCK_UN releases this open file description even if another thread
        // forked a capacity probe and its close-on-exec has not happened yet.
        // A process exit still closes the descriptor automatically.
        unsafe {
            flock(self.0.as_raw_fd(), 8);
        }
    }
}

// Check each ancestor before descending through it. A sticky root-owned
// temporary directory is safe for isolated tests.
pub fn lock(root: &Path, create: bool) -> Result<Option<Transaction>> {
    ensure(uid() != 0, "run as the unprivileged desktop user")?;
    ensure(
        root.is_absolute()
            && root.file_name().is_some()
            && !root.components().any(|part| part == Component::ParentDir),
        "need an absolute private root",
    )?;
    let mut path = PathBuf::new();
    for part in root.components() {
        match part {
            Component::RootDir => {
                path.push(part);
                continue;
            }
            Component::Normal(s) => path.push(s),
            _ => return Err("unsafe root component".into()),
        }
        if !exists(&path)? {
            if !create {
                return Ok(None);
            }
            folder(&path, true)?;
        }
        let m = path.symlink_metadata()?;
        ensure(
            m.is_dir()
                && (m.uid() == 0 || m.uid() == uid())
                && (m.mode() & 0o022 == 0 || m.mode() & 0o1000 != 0),
            "root ancestor must be trusted and free of symlinks",
        )?;
    }
    folder(root, false)?;
    let handle = File::open(root)?;
    // Linux and Darwin use LOCK_EX (2) | LOCK_NB (4). The FD remains
    // open for this transaction. Closing it releases the kernel lock.
    if unsafe { flock(handle.as_raw_fd(), 2 | 4) } != 0 {
        return Err(format!(
            "store busy or lock unavailable: {}",
            io::Error::last_os_error()
        )
        .into());
    }
    let m = handle.metadata()?;
    let p = root.symlink_metadata()?;
    ensure(
        p.is_dir() && p.dev() == m.dev() && p.ino() == m.ino(),
        "root changed during lock",
    )?;
    Ok(Some(Transaction(handle)))
}

#[test]
fn finished_transaction_unlocks_while_descriptor_copy_exists() -> Result<()> {
    let root = env::temp_dir()
        .canonicalize()?
        .join(format!("command-transaction-{}", std::process::id()));
    let owner = lock(&root, true)?.unwrap();
    let copy = owner.0.try_clone()?;
    ensure(lock(&root, false).is_err(), "second writer entered early")?;
    drop(owner);
    let next = lock(&root, false)?.unwrap();
    drop(copy);
    ensure(
        lock(&root, false).is_err(),
        "descriptor copy released next writer",
    )?;
    drop(next);
    fs::remove_dir(root)?;
    Ok(())
}

pub fn entries(dir: &Path, expected: &[&str]) -> Result<()> {
    ensure(dir.symlink_metadata()?.is_dir(), "expected real directory")?;
    let mut count = 0;
    for entry in fs::read_dir(dir)? {
        let name = entry?.file_name();
        ensure(
            expected.iter().any(|&s| name == s),
            "foreign entry in release",
        )?;
        count += 1;
    }
    ensure(count == expected.len(), "incomplete release")
}

pub fn file(p: &Path, cap: u64, mode: Option<u32>) -> Result<File> {
    let m = p.symlink_metadata()?;
    ensure(
        m.is_file() && m.nlink() == 1 && m.len() > 0 && m.len() <= cap,
        "expected bounded regular file, no links",
    )?;
    if let Some(mode) = mode {
        ensure(
            m.uid() == uid() && m.mode() & 0o7777 == mode,
            "unexpected file owner or permissions",
        )?;
    }
    let f = File::open(p)?;
    let read = f.metadata()?;
    ensure(
        read.dev() == m.dev() && read.ino() == m.ino() && read.len() == m.len(),
        "file changed while opening",
    )?;
    Ok(f)
}

pub fn text(p: &Path, mode: Option<u32>) -> Result<String> {
    let f = file(p, 4096, mode)?;
    let mut contents = String::new();
    f.take(4097).read_to_string(&mut contents)?;
    ensure(contents.len() <= 4096, "oversize metadata")?;
    Ok(contents)
}

pub fn write(p: &Path, mut src: impl Read, size: u64, mode: u32, digest: &str) -> Result<()> {
    if mode == 0o500 || size > 4096 {
        space::require(p.parent().ok_or("missing staging directory")?, size)?;
    }
    let mut out = fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(p)?;
    ensure(
        sha256::transfer(&mut src, &mut out, size)? == digest,
        "copy digest mismatch",
    )?;
    out.set_permissions(fs::Permissions::from_mode(mode))?;
    out.sync_all()?;
    Ok(())
}

pub fn record(p: &Path, data: &str) -> Result<()> {
    write(
        p,
        data.as_bytes(),
        data.len() as u64,
        0o400,
        &sha256::hash(data.as_bytes()),
    )
}

pub const INCOMING: &str = ".incoming";
pub const NEXT: &str = ".next";

// An empty directory is an atomic layout marker. An unrelated private
// directory may have a ".next" link of its own. Never recover that link.
pub fn layout(root: &Path, create: bool) -> Result<bool> {
    let marker = root.join(".command-modes-v1");
    if !exists(&marker)? {
        for name in [
            INCOMING,
            NEXT,
            "current",
            "releases",
            "generations",
            "bundles",
            "intel-bundles",
        ] {
            ensure(!exists(&root.join(name))?, "unmanaged store entries")?;
        }
        if !create {
            return Ok(false);
        }
    }
    folder(&marker, create)?;
    entries(&marker, &[])?;
    Ok(true)
}

pub fn clear(root: &Path) -> Result<()> {
    ensure(
        !exists(&root.join(INCOMING))? && !exists(&root.join(NEXT))?,
        "interrupted transaction: inspect and run recover",
    )
}

// Never delete uncertain files or finish an interrupted activation. Retain
// incomplete operations under a fresh private quarantine name for inspection.
pub fn recover(root: &Path) -> Result<()> {
    for (name, is_link) in [(INCOMING, false), (NEXT, true)] {
        let p = root.join(name);
        if !exists(&p)? {
            continue;
        }
        if is_link {
            ensure(
                p.symlink_metadata()?.uid() == uid(),
                "unexpected pending link owner",
            )?;
            super::selector_key(&p)?;
        } else {
            folder(&p, false)?;
        }
        let mut index = 0u32;
        let to = loop {
            let dst = root.join(format!(".abandoned-{index}"));
            if !exists(&dst)? {
                break dst;
            }
            index = index.checked_add(1).ok_or("quarantine full")?;
        };
        fs::rename(&p, &to)?;
        sync(root)?;
        eprintln!("retained {name} as {}", to.display());
    }
    Ok(())
}

// Build in isolation. Only a complete, pinned, re-read directory is visible
// under its final name. Existing names are verified, never replaced.
pub fn publish(
    root: &Path,
    kind: &str,
    name: &str,
    prepare: impl FnOnce(&Path) -> Result<()>,
    check: impl Fn(&Path) -> Result<()>,
) -> Result<()> {
    let parent = root.join(kind);
    folder(&parent, true)?;
    let target = parent.join(name);
    if exists(&target)? {
        return check(&target);
    }
    let temp = root.join(INCOMING);
    folder(&temp, true)?;
    checkpoint("created")?;
    prepare(&temp)?;
    check(&temp)?;
    sync(&temp)?;
    checkpoint("verified")?;
    if kind != "generations" {
        space::require(&temp, 0)?;
    }
    ensure(!exists(&target)?, "existing version appeared")?;
    fs::rename(&temp, &target)?;
    sync(&parent)?;
    sync(root)?;
    checkpoint("published")
}
