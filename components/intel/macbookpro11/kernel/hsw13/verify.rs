//! Replay the private HSW13 recovery patch in a new builder workspace.
#[path = "../../../../gaming/updates/sha256.rs"]
mod sha256;
use std::{env, fs, io, os::unix::fs::DirBuilderExt, path::Path, process::Command};
type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;
const BASE: &str = "linux-0c2bc7e77f8a46125d6da37a048612fe7dd4be24";
const PATCH: &[u8] = include_bytes!("hsw13.patch");
const BEFORE: &str = include_str!("linux-stock.sha256");
const AFTER: &str = include_str!("hsw13.sha256");
const CONFIG: &str = "fa550c8828b5b09b3b238f3a822c98cc46751f517ed208965fb21b65d973b9c9";

fn ensure(ok: bool, reason: &str) -> Result<()> {
    if !ok {
        return Err(reason.to_string().into());
    }
    Ok(())
}
fn digest(path: &Path) -> Result<String> {
    let f = fs::File::open(path)?;
    let size = f.metadata()?.len();
    Ok(sha256::transfer(f, io::sink(), size)?)
}
fn options(config: &str) -> Result<()> {
    for (value,keys) in [
        ("y","X86_64 IA32_EMULATION IKCONFIG IKCONFIG_PROC DRM_I915 DRM_I915_CAPTURE_ERROR SENSORS_APPLESMC SENSORS_CORETEMP X86_INTEL_PSTATE SND_HDA_INTEL SND_HDA_CODEC_CIRRUS SND_HDA_CODEC_HDMI_INTEL HID_APPLE APPLE_GMUX ZRAM BRCMFMAC_PCIE"),
        ("m","BT BT_HCIBTUSB CFG80211 BRCMFMAC"),
        ("n","DRM_XE"),
        ("\"-command-hsw13\"","LOCALVERSION"),
    ] {
        for key in keys.split_whitespace(){
            let prefix=format!("CONFIG_{key}=");
            let off=format!("# CONFIG_{key} is not set");
            let expected=if value=="n"{off.clone()}else{format!("{prefix}{value}")};
            let mut found=config.lines().filter(|l|l.starts_with(&prefix)||*l==off);
            ensure(found.next()==Some(expected.as_str()) && found.next().is_none(),&expected)?;
        }
    }
    Ok(())
}
fn inputs() -> Result<()> {
    for (bytes, pin) in [
        (
            PATCH,
            "8054d6a7c3440fa22c6b5f78c7cd787f7a5eec550f260a5e09f95c5fc31810c1",
        ),
        (
            BEFORE.as_bytes(),
            "775b791ff4c7a955ba07b8e06023cf04f78bcde9c1afc60ca31f429dc80196b3",
        ),
        (
            AFTER.as_bytes(),
            "abaf6e1924f13a0fcd45f7a07df2d8104dffa895526129a5b58b8018c0f35642",
        ),
        (&include_bytes!("hsw13.config")[..], CONFIG),
    ] {
        ensure(sha256::hash(bytes) == pin, "recovery input changed")?;
    }
    let diff = std::str::from_utf8(PATCH)?;
    ensure(
        diff.lines().filter(|s| s.starts_with("@@ ")).count() == 86
            && diff
                .lines()
                .filter(|s| s.starts_with("diff --git "))
                .count()
                == 26,
        "patch inventory changed",
    )?;
    options(include_str!("hsw13.config"))
}
fn tree(root: &Path, manifest: &str) -> Result<()> {
    ensure(manifest.lines().count() == 26, "incomplete manifest")?;
    for line in manifest.lines() {
        let (pin, path) = line.split_once("  ./").ok_or("manifest row")?;
        ensure(digest(&root.join(path))? == pin, path)?;
    }
    Ok(())
}
fn run(cmd: &mut Command, dir: &Path) -> Result<Vec<u8>> {
    let out = cmd
        .current_dir(dir)
        .env_clear()
        .env("PATH", "/usr/bin:/bin")
        .env("LC_ALL", "C")
        .env(
            "GIT_CEILING_DIRECTORIES",
            dir.parent().ok_or("scratch parent")?,
        )
        .output()?;
    let log = String::from_utf8_lossy(&out.stderr);
    ensure(
        out.status.success()
            && !log.contains("offset")
            && !log.contains("fuzz")
            && !log.contains("Skipped patch"),
        &format!("tool {}: {log}", out.status),
    )?;
    Ok(out.stdout)
}
fn main() -> Result<()> {
    let args: Vec<_> = env::args_os().skip(1).collect();
    let [archive, kernel, scratch] = args.as_slice() else {
        return Err("usage: verify kernel.tgz hsw13.bzImage NEW-DIR".into());
    };
    inputs()?;
    let archive = fs::canonicalize(archive)?;
    let kernel = fs::canonicalize(kernel)?;
    ensure(
        digest(&archive)? == "17bd7796a28fb4e09ff5bd6bb879488801470f21cf386c9ca6efc2548c70c6f2",
        "wrong Linux source",
    )?;
    ensure(
        digest(&kernel)? == "293bd9cb8a6c73cea3e5f05f276f3814ab7cb16daa790002b61b98df230d4d2a",
        "wrong HSW13 binary",
    )?;
    fs::DirBuilder::new().mode(0o700).create(scratch)?;
    let dir = fs::canonicalize(scratch)?;
    let mut tar = Command::new("tar");
    tar.arg("-xzf")
        .arg(archive)
        .args(["--strip-components=1", "--no-same-owner"]);
    for line in BEFORE.lines() {
        let (_, path) = line.split_once("  ./").ok_or("source row")?;
        tar.arg(format!("{BASE}/{path}"));
    }
    run(tar.arg(format!("{BASE}/scripts/extract-ikconfig")), &dir)?;
    let extractor = dir.join("scripts/extract-ikconfig");
    ensure(
        digest(&extractor)? == "070020a9c5a0b9e6f7e24f5728073e8e62155be49133a9f3f37e8fc19230a9b1",
        "extractor changed",
    )?;
    let actual = run(Command::new("sh").arg(extractor).arg(kernel), &dir)?;
    options(std::str::from_utf8(&actual)?)?;
    ensure(sha256::hash(&actual) == CONFIG, "embedded config drift")?;
    tree(&dir, BEFORE)?;
    fs::write(dir.join("hsw13.patch"), PATCH)?;
    for (reverse, want) in [(false, AFTER), (true, BEFORE)] {
        for dry in [true, false] {
            let mut git = Command::new("git");
            git.args(["apply", "--verbose", "-p1"]);
            if reverse {
                git.arg("-R");
            }
            if dry {
                git.arg("--check");
            }
            run(git.arg("hsw13.patch"), &dir)?;
        }
        tree(&dir, want)?;
    }
    println!("HSW13: verified embedded config {CONFIG}, 26 files, 86 hunks forward and reverse");
    Ok(())
}
#[test]
fn pin_and_predicate_drift() {
    inputs().unwrap();
    let config = include_str!("hsw13.config");
    for key in [
        "CONFIG_DRM_I915=y",
        "CONFIG_BT=m",
        "# CONFIG_DRM_XE is not set",
        "CONFIG_SENSORS_CORETEMP=y",
        "CONFIG_IA32_EMULATION=y",
    ] {
        assert!(options(&config.replace(key, "")).is_err());
        assert!(options(&format!("{config}\n{key}\n")).is_err());
    }
}
