//! command-update — offline user-local Command Modes switcher.
mod bundle;
mod sha256;
mod space;
mod store;
#[cfg(test)]
mod tests;

use std::{
    env,
    fs::{self, File},
    io::{self, Read},
    os::unix::{
        ffi::OsStrExt,
        fs::{symlink, FileExt},
    },
    path::{Path, PathBuf},
};
use store::{exists, folder};
type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;

fn ensure(ok: bool, why: &'static str) -> Result<()> {
    if ok {
        Ok(())
    } else {
        Err(why.into())
    }
}

fn checkpoint(_step: &str) -> Result<()> {
    #[cfg(test)]
    tests::interrupt(_step)?;
    Ok(())
}

const APP: &str = "command-modes";
const MAX_APP: u64 = 128 * 1024 * 1024;

fn pin(s: &str) -> Result<()> {
    ensure(
        s.len() == 64
            && s.bytes()
                .all(|c| c.is_ascii_hexdigit() && !c.is_ascii_uppercase())
            && s.bytes().any(|c| c != b'0'),
        "expected nonzero lowercase SHA-256",
    )
}

#[derive(Debug, Clone, PartialEq, Eq)]
struct Release {
    version: String,
    digest: String,
}

impl Release {
    fn new(version: &str, digest: &str) -> Result<Self> {
        ensure(
            (1..=48).contains(&version.len())
                && version.as_bytes()[0].is_ascii_alphanumeric()
                && version
                    .bytes()
                    .all(|c| c.is_ascii_alphanumeric() || b"._-".contains(&c))
                && !version.contains("..")
                && !version.ends_with('.'),
            "invalid release version",
        )?;
        pin(digest)?;
        Ok(Self {
            version: version.into(),
            digest: digest.into(),
        })
    }

    fn spec(&self) -> String {
        format!("{} {}", self.version, self.digest)
    }
    fn receipt(&self) -> String {
        format!("command-modes-v1 {}\n", self.spec())
    }
    fn verify(&self, dir: &Path) -> Result<()> {
        folder(dir, false)?;
        store::entries(dir, &[APP, "release"])?;
        ensure(
            store::text(&dir.join("release"), Some(0o400))? == self.receipt(),
            "version or release pin mismatch",
        )?;
        let f = store::file(&dir.join(APP), MAX_APP, Some(0o500))?;
        executable(&f)?;
        let length = f.metadata()?.len();
        ensure(
            sha256::transfer(f, io::sink(), length)? == self.digest,
            "launcher digest mismatch",
        )
    }

    fn installed(&self, root: &Path) -> Result<()> {
        let parent = root.join("releases");
        folder(&parent, false)?;
        self.verify(&parent.join(&self.version))
    }

    fn stage(&self, root: &Path, source: &Path) -> Result<()> {
        let mut file = store::file(source, MAX_APP, None)?;
        executable(&file)?;
        let size = file.metadata()?.len();
        if !exists(&root.join("releases").join(&self.version))? {
            space::require(root, size)?;
        }
        ensure(
            sha256::transfer(&file, io::sink(), size)? == self.digest,
            "untrusted launcher bytes",
        )?;
        std::io::Seek::rewind(&mut file)?;
        store::publish(
            root,
            "releases",
            &self.version,
            |dir| {
                store::write(&dir.join(APP), file, size, 0o500, &self.digest)?;
                store::record(&dir.join("release"), &self.receipt())
            },
            |dir| self.verify(dir),
        )
    }
}

// Pin the payload to the updater's build target, including when running under QEMU.
// The Mac host continues to check ARM64 image inputs.
#[cfg(all(target_os = "linux", target_arch = "x86_64"))]
const ELF_MACHINE: u16 = 62;
#[cfg(not(all(target_os = "linux", target_arch = "x86_64")))]
const ELF_MACHINE: u16 = 183;

// Architecture and executable entry sanity check, never an execution probe.
fn executable(f: &File) -> Result<()> {
    let mut h = [0; 64];
    f.read_exact_at(&mut h, 0)?;
    let u64at = |s: &[u8]| u64::from_le_bytes(s[..8].try_into().unwrap());
    let entry = u64at(&h[24..]);
    let start = u64at(&h[32..]);
    let count = u16::from_le_bytes([h[56], h[57]]) as u64;
    let size = f.metadata()?.len();
    ensure(
        &h[..7] == b"\x7fELF\x02\x01\x01"
            && matches!(h[7], 0 | 3)
            && matches!(h[16], 2 | 3)
            && h[17] == 0
            && u16::from_le_bytes([h[18], h[19]]) == ELF_MACHINE
            && h[20..24] == [1, 0, 0, 0]
            && h[52..56] == [64, 0, 56, 0]
            && entry > 0
            && (1..=512).contains(&count)
            && start >= 64
            && start <= size
            && count * 56 <= size - start,
        "expected Linux executable ELF for this updater's target",
    )?;
    for i in 0..count {
        let mut segment = [0; 56];
        f.read_exact_at(&mut segment, start + 56 * i)?;
        if segment[..4] != [1, 0, 0, 0] || segment[4] & 1 == 0 {
            continue;
        }
        let offset = u64at(&segment[8..]);
        let addr = u64at(&segment[16..]);
        let len = u64at(&segment[32..]);
        let mem = u64at(&segment[40..]);
        if len <= mem
            && offset <= size
            && len <= size - offset
            && addr <= entry
            && entry - addr < len
        {
            return Ok(());
        }
    }
    Err("entry outside executable payload".into())
}

// The generation hashes both the selected release and its predecessor.
// A single link replacement is the only commit point for both fields.
struct Generation {
    release: Release,
    previous: String,
}

impl Generation {
    fn record(&self) -> String {
        format!(
            "modes-selection-v1 {} {}\n",
            self.release.spec(),
            self.previous
        )
    }
    fn link(&self) -> PathBuf {
        Path::new("../../releases")
            .join(&self.release.version)
            .join(APP)
    }
    fn load(root: &Path, key: &str) -> Result<Self> {
        pin(key)?;
        let parent = root.join("generations");
        folder(&parent, false)?;
        let dir = parent.join(key);
        folder(&dir, false)?;
        store::entries(&dir, &["selection", APP])?;
        let spec = store::text(&dir.join("selection"), Some(0o400))?;
        ensure(sha256::hash(spec.as_bytes()) == key, "corrupt generation")?;
        let words = spec.split_ascii_whitespace().collect::<Vec<_>>();
        ensure(words.len() == 4, "invalid selection")?;
        let previous = words[3];
        if previous != "-" {
            pin(previous)?;
        }
        let result = Self {
            release: Release::new(words[1], words[2])?,
            previous: previous.into(),
        };
        ensure(spec == result.record(), "noncanonical selection")?;
        result.check_link(&dir)?;
        Ok(result)
    }
    fn check_link(&self, dir: &Path) -> Result<()> {
        let actual = fs::read_link(dir.join(APP))?;
        ensure(
            actual.as_os_str().as_bytes() == self.link().as_os_str().as_bytes(),
            "wrong launcher link",
        )
    }
    fn prepare(&self, root: &Path) -> Result<String> {
        let data = self.record();
        let key = sha256::hash(data.as_bytes());
        store::publish(
            root,
            "generations",
            &key,
            |dir| {
                store::record(&dir.join("selection"), &data)?;
                symlink(self.link(), dir.join(APP))?;
                Ok(())
            },
            |dir| {
                folder(dir, false)?;
                store::entries(dir, &["selection", APP])?;
                ensure(
                    store::text(&dir.join("selection"), Some(0o400))? == data,
                    "generation mismatch",
                )?;
                self.check_link(dir)
            },
        )?;
        Ok(key)
    }
}

fn current(root: &Path) -> Result<String> {
    let name = root.join("current");
    if !exists(&name)? {
        return Ok("-".into());
    }
    selector_key(&name)
}

fn selector_key(name: &Path) -> Result<String> {
    let target = fs::read_link(name)?;
    let key = target
        .to_str()
        .and_then(|t| t.strip_prefix("generations/"))
        .ok_or("unmanaged current")?;
    pin(key)?;
    Ok(key.to_string())
}

fn checked(root: &Path, key: &str) -> Result<Generation> {
    let g = Generation::load(root, key)?;
    g.release.installed(root)?;
    Ok(g)
}

fn status(root: &Path, expected: Option<&Release>) -> Result<String> {
    let key = current(root)?;
    if key == "-" {
        ensure(expected.is_none(), "no active release")?;
        return Ok("current none\nprevious none".into());
    }
    let g = checked(root, &key)?;
    if let Some(want) = expected {
        ensure(*want == g.release, "wrong active release")?
    }
    let prev = if g.previous == "-" {
        "none".to_string()
    } else {
        checked(root, &g.previous)?.release.spec()
    };
    Ok(format!("current {}\nprevious {}", g.release.spec(), prev))
}

fn switch(root: &Path, from: &str, to: &str, want: &Release) -> Result<String> {
    ensure(checked(root, to)?.release == *want, "wrong target")?;
    let temp = root.join(store::NEXT);
    symlink(format!("generations/{to}"), &temp)?;
    store::sync(root)?;
    checkpoint("prepared")?;
    ensure(current(root)? == from, "selector changed")?;
    ensure(selector_key(&temp)? == to, "pending selector changed")?;
    fs::rename(temp, root.join("current"))?;
    store::sync(root)?;
    checkpoint("switched")?;
    ensure(current(root)? == to, "selector readback failed")?;
    status(root, Some(want))
}

fn change(root: &Path, action: &str, want: &Release) -> Result<String> {
    let from = current(root)?;
    if action == "activate" {
        want.installed(root)?;
        if from != "-" && checked(root, &from)?.release == *want {
            return status(root, Some(want));
        }
        let key = Generation {
            release: want.clone(),
            previous: from.clone(),
        }
        .prepare(root)?;
        return switch(root, &from, &key, want);
    }
    ensure(from != "-", "no active release")?;
    // A damaged current executable must not prevent a pinned rollback. The
    // selector and its link still have to be intact and fully attributable.
    let g = Generation::load(root, &from)?;
    if action == "deactivate" {
        ensure(
            g.release == *want && current(root)? == from,
            "wrong release to deactivate",
        )?;
        fs::remove_file(root.join("current"))?;
        store::sync(root)?;
        return status(root, None);
    }
    ensure(
        action == "rollback" && g.previous != "-",
        "no previous release",
    )?;
    // Verify the history the rollback will expose before its commit point.
    let back = checked(root, &g.previous)?;
    ensure(back.release == *want, "rollback must name previous release")?;
    if back.previous != "-" {
        checked(root, &back.previous)?;
    }
    switch(root, &from, &g.previous, want)
}

const USAGE: &str = "command-update [--root ABSOLUTE_PRIVATE_DIR] COMMAND
  stage VERSION FILE SHA256
  activate VERSION SHA256
  status [VERSION SHA256]
  rollback VERSION SHA256
  deactivate VERSION SHA256
  recover
  stage-bundle VERSION DIR MANIFEST_SHA256
  bundle-status VERSION MANIFEST_SHA256
  stage-intel-bundle VERSION DIR MANIFEST_SHA256
  intel-bundle-status VERSION MANIFEST_SHA256
OS activation is disabled. Supply independently approved SHA-256 pins.";

fn run(root: &Path, args: &[&str]) -> Result<String> {
    let (action, want, source) = match args {
        [cmd @ ("stage" | "stage-bundle" | "stage-intel-bundle"), v, p, h] => {
            (*cmd, Some(Release::new(v, h)?), Some(Path::new(p)))
        }
        [cmd @ ("status"
        | "activate"
        | "rollback"
        | "deactivate"
        | "bundle-status"
        | "intel-bundle-status"), v, h] => (*cmd, Some(Release::new(v, h)?), None),
        [cmd @ ("status" | "recover")] => (*cmd, None, None),
        _ => return Err(USAGE.into()),
    };
    let _guard = store::lock(root, source.is_some())?;
    if _guard.is_none() || !store::layout(root, source.is_some())? {
        ensure(
            (action == "status" || action == "recover") && want.is_none(),
            "no installed store",
        )?;
        return Ok("current none\nprevious none".into());
    }
    if action == "recover" {
        store::recover(root)?
    }
    store::clear(root)?;
    match (action, want, source) {
        ("status" | "recover", pin, _) => status(root, pin.as_ref()),
        ("stage", Some(want), Some(file)) => {
            want.stage(root, file)?;
            Ok(format!("staged {}", want.spec()))
        }
        ("stage-bundle" | "bundle-status", Some(want), src) => bundle::PI.handle(root, &want, src),
        ("stage-intel-bundle" | "intel-bundle-status", Some(want), src) => {
            bundle::INTEL.handle(root, &want, src)
        }
        ("activate" | "rollback" | "deactivate", Some(want), _) => change(root, action, &want),
        _ => Err(USAGE.into()),
    }
}

fn cli() -> Result<String> {
    let args = env::args_os().skip(1).collect::<Vec<_>>();
    let words = args
        .iter()
        .map(|w| w.to_str().ok_or("UTF-8 arguments required"))
        .collect::<std::result::Result<Vec<_>, _>>()?;
    match words.as_slice() {
        ["--help"] => Ok(USAGE.into()),
        ["--root", p, cmd @ ..] => run(Path::new(p), cmd),
        args => {
            let home = PathBuf::from(env::var_os("HOME").ok_or("HOME required")?);
            run(&home.join(".local/share/command-modes"), args)
        }
    }
}

fn main() {
    match cli() {
        Ok(report) => println!("{report}"),
        Err(e) => {
            eprintln!("command-update: {e}");
            std::process::exit(1)
        }
    }
}
