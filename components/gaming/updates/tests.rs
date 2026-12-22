use super::*;
use std::{
    cell::Cell,
    os::unix::fs::{MetadataExt, PermissionsExt},
    sync::atomic::{AtomicUsize, Ordering},
};

thread_local! { static FAULT:Cell<&'static str> = const {Cell::new("")}; }
// A child inherits other tests' flock descriptors until exec. Keep that
// brief interval outside unrelated transactions, including their close.
static SPAWN_GATE: std::sync::RwLock<()> = std::sync::RwLock::new(());

pub(super) fn interrupt(step: &str) -> Result<()> {
    FAULT.with(|fault| {
        if step == "prepared" && fault.get() == "exit-now" {
            std::process::exit(77);
        }
        if fault.get() == step {
            fault.set("");
            Err("simulated interruption".into())
        } else {
            Ok(())
        }
    })
}

struct Scratch(PathBuf);
impl Scratch {
    fn new() -> Self {
        static NEXT: AtomicUsize = AtomicUsize::new(0);
        let p = env::temp_dir().canonicalize().unwrap().join(format!(
            "command-update-test-{}-{}",
            std::process::id(),
            NEXT.fetch_add(1, Ordering::Relaxed)
        ));
        fs::create_dir(&p).unwrap();
        fs::set_permissions(&p, fs::Permissions::from_mode(0o700)).unwrap();
        Self(p)
    }
    fn root(&self) -> PathBuf {
        self.0.join("home/.local/share/command-modes")
    }
    fn cmd(&self, words: &[&str]) -> Result<String> {
        let _transaction = SPAWN_GATE.read().unwrap();
        run(&self.root(), words)
    }
    fn stage(&self, v: &str, byte: u8) -> String {
        let file = self.0.join(format!("file-{byte}"));
        let data = elf(byte);
        fs::write(&file, &data).unwrap();
        let hash = sha256::hash(&data);
        self.cmd(&["stage", v, file.to_str().unwrap(), &hash])
            .unwrap();
        hash
    }
    fn install(&self, v: &str, byte: u8) -> String {
        let hash = self.stage(v, byte);
        self.cmd(&["activate", v, &hash]).unwrap();
        hash
    }
    fn active(&self) -> Vec<u8> {
        fs::read(self.root().join("current/command-modes")).unwrap()
    }
}
impl Drop for Scratch {
    fn drop(&mut self) {
        fs::remove_dir_all(&self.0).unwrap()
    }
}

// Structured ELF fixture only. Never execute a staged test file.
fn elf(tag: u8) -> Vec<u8> {
    let mut bytes = vec![0u8; 128];
    bytes[..7].copy_from_slice(b"\x7fELF\x02\x01\x01");
    bytes[16] = 3;
    bytes[18..20].copy_from_slice(&ELF_MACHINE.to_le_bytes());
    bytes[20] = 1;
    bytes[24] = 120;
    bytes[32] = 64;
    bytes[52..58].copy_from_slice(&[64, 0, 56, 0, 1, 0]);
    bytes[64] = 1;
    bytes[68] = 5;
    bytes[96] = 128;
    bytes[104] = 128;
    bytes[127] = tag;
    bytes
}

#[test]
fn sha_known_answers_and_exact_length() {
    assert_eq!(
        sha256::hash(b""),
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
    );
    assert_eq!(
        sha256::hash(b"abc"),
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
    );
    assert_eq!(
        sha256::hash(b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"
    );
    assert_eq!(
        sha256::hash(&vec![b'a'; 1_000_000]),
        "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"
    );
    for n in [2, 4, u64::MAX] {
        assert!(sha256::transfer(&b"abc"[..], io::sink(), n).is_err())
    }
}

#[test]
fn activate_same_version_previous_chain_and_deactivate() -> Result<()> {
    let s = Scratch::new();
    assert_eq!(s.cmd(&["status"])?, "current none\nprevious none");
    assert!(!s.root().exists());
    let a = s.stage("r1", 1);
    assert!(!s.root().join("current").exists());
    s.cmd(&["activate", "r1", &a])?;
    assert!(s.cmd(&["rollback", "r1", &a]).is_err());
    let b = s.install("r2", 2);
    assert_eq!(s.stage("r2", 2), b);
    assert_eq!(
        s.cmd(&["activate", "r2", &b])?,
        format!("current r2 {b}\nprevious r1 {a}")
    );
    assert_eq!(s.active(), elf(2));
    let c = s.install("r3", 3);
    assert!(s.cmd(&["status", "r1", &a]).is_err());
    assert!(s.cmd(&["rollback", "r1", &a]).is_err());
    assert!(s.cmd(&["rollback", "r2", &a]).is_err());
    assert!(s.cmd(&["deactivate", "r3", &a]).is_err());
    assert_eq!(
        s.cmd(&["status", "r3", &c])?,
        format!("current r3 {c}\nprevious r2 {b}")
    );
    s.cmd(&["rollback", "r2", &b])?;
    s.cmd(&["rollback", "r1", &a])?;
    assert_eq!(s.active(), elf(1));
    assert_eq!(
        s.root().join("current/command-modes").metadata()?.mode() & 0o7777,
        0o500
    );
    s.cmd(&["deactivate", "r1", &a])?;
    assert!(!exists(&s.root().join("current"))?);
    assert_eq!(s.cmd(&["status"])?, "current none\nprevious none");
    s.cmd(&["activate", "r1", &a])?;
    Ok(())
}

#[test]
fn malformed_version_wrong_pins_and_wrong_elf() -> Result<()> {
    let s = Scratch::new();
    let src = s.0.join("bad");
    let p = src.to_str().unwrap();
    let a = s.install("r1", 1);
    for v in [
        "",
        ".",
        "..",
        "bad..case",
        "/absolute",
        "a/b",
        "a\n",
        "x y",
        "x.",
        "-switch",
        &"x".repeat(49),
    ] {
        assert!(s.cmd(&["stage", v, p, &a]).is_err());
    }
    for h in ["", "x", &a.to_uppercase(), &"0".repeat(64), &"x".repeat(64)] {
        assert!(s.cmd(&["activate", "r1", h]).is_err());
    }
    let b = sha256::hash(&elf(2));
    fs::write(&src, elf(2))?;
    assert!(s.cmd(&["stage", "r1", p, &b]).is_err());
    assert!(s.cmd(&["stage", "r2", p, &a]).is_err());
    assert!(s.cmd(&["activate", "r1", &b]).is_err());
    for (where_, byte) in [
        (0, 0),
        (4, 1),
        (5, 2),
        (16, 1),
        (18, if ELF_MACHINE == 183 { 62 } else { 183 }),
        (19, 1),
        (24, 0),
        (32, 255),
        (56, 0),
        (68, 4),
        (96, 120),
    ] {
        let mut data = elf(1);
        data[where_] = byte;
        fs::write(&src, &data)?;
        assert!(s.cmd(&["stage", "bad", p, &sha256::hash(&data)]).is_err());
    }
    assert_eq!(s.active(), elf(1));
    Ok(())
}

#[test]
fn broken_active_can_roll_back_but_broken_predecessor_cannot() -> Result<()> {
    let s = Scratch::new();
    let a = s.install("one", 1);
    let b = s.install("two", 2);
    let first = s.root().join("releases/one/command-modes");
    fs::set_permissions(&first, fs::Permissions::from_mode(0o700))?;
    assert!(s.cmd(&["rollback", "one", &a]).is_err());
    assert_eq!(s.active(), elf(2));
    fs::write(&first, elf(3))?;
    fs::set_permissions(&first, fs::Permissions::from_mode(0o500))?;
    assert!(s.cmd(&["rollback", "one", &a]).is_err());
    assert!(s.cmd(&["status"]).is_err());
    fs::set_permissions(&first, fs::Permissions::from_mode(0o700))?;
    fs::write(&first, elf(1))?;
    fs::set_permissions(&first, fs::Permissions::from_mode(0o500))?;
    let second = s.root().join("releases/two/command-modes");
    fs::set_permissions(&second, fs::Permissions::from_mode(0o700))?;
    fs::write(&second, elf(3))?;
    fs::set_permissions(&second, fs::Permissions::from_mode(0o500))?;
    assert!(s.cmd(&["status", "two", &b]).is_err());
    assert!(s.cmd(&["activate", "one", &a]).is_err());
    s.cmd(&["rollback", "one", &a])?;
    assert_eq!(s.active(), elf(1));
    Ok(())
}

#[test]
fn locked_and_unmanaged_entries_refuse() -> Result<()> {
    let s = Scratch::new();
    let a = s.install("a", 1);
    let lock = store::lock(&s.root(), false)?.unwrap();
    for cmd in [&["status"][..], &["deactivate", "a", &a], &["recover"]] {
        assert!(s.cmd(cmd).is_err());
    }
    drop(lock);
    s.cmd(&["status"])?;
    let current = s.root().join("current");
    fs::remove_file(&current)?;
    symlink("not-managed", &current)?;
    assert!(s.cmd(&["activate", "a", &a]).is_err());
    assert!(s.cmd(&["deactivate", "a", &a]).is_err());
    assert!(s.cmd(&["recover"]).is_err());
    assert_eq!(fs::read_link(&current)?, PathBuf::from("not-managed"));
    fs::remove_file(&current)?;
    fs::write(&current, b"user file")?;
    assert!(s.cmd(&["activate", "a", &a]).is_err());
    assert_eq!(fs::read(current)?, b"user file");
    Ok(())
}

#[test]
fn avoid_substitutions_and_damaged_selections() -> Result<()> {
    let s = Scratch::new();
    let a = s.install("a", 1);
    let src = s.0.join("file-1");
    let link = s.0.join("link");
    symlink(&src, &link)?;
    assert!(s.cmd(&["stage", "b", link.to_str().unwrap(), &a]).is_err());
    fs::remove_file(&link)?;
    fs::hard_link(&src, &link)?;
    assert!(s.cmd(&["stage", "b", link.to_str().unwrap(), &a]).is_err());
    fs::remove_file(&link)?;
    symlink(s.root(), &link)?;
    assert!(run(&link, &["status"]).is_err());
    assert!(run(&link.join("subdir"), &["status"]).is_err());
    fs::set_permissions(s.root(), fs::Permissions::from_mode(0o777))?;
    assert!(s.cmd(&["status"]).is_err());
    fs::set_permissions(s.root(), fs::Permissions::from_mode(0o700))?;
    let data = s.root().join("releases/a/command-modes");
    fs::remove_file(&data)?;
    symlink(&src, &data)?;
    assert!(s.cmd(&["status"]).is_err());
    fs::remove_file(&data)?;
    fs::write(&data, elf(1))?;
    fs::set_permissions(&data, fs::Permissions::from_mode(0o500))?;
    s.cmd(&["status"])?;
    let path = s.root().join("current/command-modes");
    let old = fs::read_link(&path)?;
    fs::remove_file(&path)?;
    symlink(&data, &path)?;
    assert!(s.cmd(&["status"]).is_err());
    fs::remove_file(&path)?;
    symlink(old, &path)?;
    let meta = s.root().join("current/selection");
    fs::set_permissions(&meta, fs::Permissions::from_mode(0o600))?;
    fs::write(&meta, b"wrong")?;
    fs::set_permissions(&meta, fs::Permissions::from_mode(0o400))?;
    assert!(s.cmd(&["status"]).is_err());
    assert!(s.cmd(&["deactivate", "a", &a]).is_err());
    Ok(())
}

#[test]
fn recover_partial_staging_and_every_switch_boundary() -> Result<()> {
    for step in ["created", "verified", "published", "prepared", "switched"] {
        let s = Scratch::new();
        let a = s.install("a", 1);
        let b = s.stage("b", 2);
        FAULT.with(|fault| fault.set(step));
        assert_eq!(
            s.cmd(&["activate", "b", &b]).unwrap_err().to_string(),
            "simulated interruption"
        );
        let committed = step == "switched";
        assert_eq!(s.active(), elf(if committed { 2 } else { 1 }));
        s.cmd(&["recover"])?;
        s.cmd(&["recover"])?;
        if committed {
            s.cmd(&["status", "b", &b])?;
        } else {
            s.cmd(&["status", "a", &a])?;
        }
        s.cmd(&["activate", "b", &b])?;
        s.cmd(&["rollback", "a", &a])?;
        assert_eq!(s.active(), elf(1));
    }
    let s = Scratch::new();
    let a = s.install("a", 1);
    let temp = s.root().join(store::INCOMING);
    store::folder(&temp, true)?;
    fs::write(temp.join("release"), b"partial")?;
    assert!(s.cmd(&["deactivate", "a", &a]).is_err());
    s.cmd(&["recover"])?;
    assert_eq!(fs::read(s.root().join(".abandoned-0/release"))?, b"partial");
    assert_eq!(s.active(), elf(1));
    Ok(())
}

fn bundle(dir: &Path, version: &str) -> Result<String> {
    fs::create_dir(dir)?;
    let mut data = format!("command-os-pi5-v1 {version}\n");
    for file in [
        "system.img.zst",
        "image.json",
        "command-pi5-one-shot.tar",
        "mesa.tar.zst",
        "recovery.json",
    ] {
        let bytes = format!("opaque test payload {version} {file}");
        fs::write(dir.join(file), &bytes)?;
        data.push_str(&format!("{}  {file}\n", sha256::hash(bytes.as_bytes())));
    }
    fs::write(dir.join("bundle.sha256"), &data)?;
    Ok(sha256::hash(data.as_bytes()))
}

#[test]
fn intel_transport_cannot_mix_boot_or_platform() -> Result<()> {
    let s = Scratch::new();
    let dir = s.0.join("delivery");
    let pi = bundle(&dir, "v1")?;
    let p = dir.to_str().unwrap();
    assert!(s.cmd(&["stage-intel-bundle", "v1", p, &pi]).is_err());
    s.cmd(&["stage-bundle", "v1", p, &pi])?;
    fs::rename(
        dir.join("command-pi5-one-shot.tar"),
        dir.join("Command.efi"),
    )?;
    let manifest = dir.join("bundle.sha256");
    let wrong = fs::read_to_string(&manifest)?.replace("command-pi5-one-shot.tar", "Command.efi");
    fs::write(&manifest, &wrong)?;
    assert!(s
        .cmd(&[
            "stage-intel-bundle",
            "v1",
            p,
            &sha256::hash(wrong.as_bytes())
        ])
        .is_err());
    s.cmd(&["recover"])?;
    let data = wrong.replace("command-os-pi5-v1", "command-os-macbookpro11-v1");
    fs::write(&manifest, &data)?;
    let h = sha256::hash(data.as_bytes());
    s.cmd(&["stage-intel-bundle", "v1", p, &h])?;
    s.cmd(&["intel-bundle-status", "v1", &h])?;
    s.cmd(&["bundle-status", "v1", &pi])?;
    assert!(s.cmd(&["bundle-status", "v1", &h]).is_err());
    assert!(!exists(&s.root().join("current"))?);
    Ok(())
}

#[test]
fn bundle_staging_is_cohesive_and_never_an_activation() -> Result<()> {
    let s = Scratch::new();
    let _a = s.install("modes", 1);
    let from = current(&s.root())?;
    let dir = s.0.join("delivery");
    let h = bundle(&dir, "os1")?;
    let p = dir.to_str().unwrap();
    let stage = ["stage-bundle", "os1", p, &h];
    assert!(s.cmd(&["stage-bundle", "os1", p, &"a".repeat(64)]).is_err());
    assert!(!s.root().join("bundles/os1").exists());
    s.cmd(&["recover"])?;
    assert!(s.cmd(&["stage-bundle", "os2", p, &h]).is_err());
    s.cmd(&["recover"])?;
    fs::write(dir.join("other"), b"unexpected")?;
    assert!(s.cmd(&stage).is_err());
    fs::remove_file(dir.join("other"))?;
    s.cmd(&["recover"])?;
    let mesa = dir.join("mesa.tar.zst");
    let old = fs::read(&mesa)?;
    fs::write(&mesa, b"mixed provider")?;
    assert!(s.cmd(&stage).is_err());
    assert!(!s.root().join("bundles/os1").exists());
    s.cmd(&["recover"])?;
    fs::write(&mesa, &old)?;
    s.cmd(&stage)?;
    s.cmd(&stage)?;
    s.cmd(&["bundle-status", "os1", &h])?;
    for cmd in ["activate", "activate-bundle", "rollback", "deactivate"] {
        assert!(s.cmd(&[cmd, "os1", &h]).is_err());
    }
    fs::remove_file(dir.join("recovery.json"))?;
    assert!(s.cmd(&stage).is_err());
    let staged = s.root().join("bundles/os1/mesa.tar.zst");
    fs::remove_file(&staged)?;
    symlink(&mesa, &staged)?;
    assert!(s.cmd(&["bundle-status", "os1", &h]).is_err());
    fs::remove_file(&staged)?;
    fs::write(&staged, b"new data")?;
    fs::set_permissions(&staged, fs::Permissions::from_mode(0o400))?;
    assert!(s.cmd(&["bundle-status", "os1", &h]).is_err());
    assert_eq!(current(&s.root())?, from);
    assert_eq!(s.active(), elf(1));
    Ok(())
}

#[test]
fn bundle_rejects_repinned_duplicates_and_missing_files() -> Result<()> {
    let s = Scratch::new();
    let dir = s.0.join("files");
    bundle(&dir, "v1")?;
    let manifest = dir.join("bundle.sha256");
    let good = fs::read_to_string(&manifest)?;
    for bad in [
        good.replace("recovery.json", "image.json"),
        good.replace("mesa.tar.zst", "../mesa.tar.zst"),
        good.trim_end().to_string(),
        format!("{good}\n"),
    ] {
        fs::write(&manifest, &bad)?;
        assert!(s
            .cmd(&[
                "stage-bundle",
                "v1",
                dir.to_str().unwrap(),
                &sha256::hash(bad.as_bytes())
            ])
            .is_err());
        s.cmd(&["recover"])?;
    }
    fs::write(&manifest, &good)?;
    fs::remove_file(dir.join("command-pi5-one-shot.tar"))?;
    assert!(s
        .cmd(&[
            "stage-bundle",
            "v1",
            dir.to_str().unwrap(),
            &sha256::hash(good.as_bytes())
        ])
        .is_err());
    assert!(!exists(&s.root().join("current"))?);
    assert!(!exists(&s.root().join("bundles/v1"))?);
    Ok(())
}

#[test]
fn refuse_unrelated_recovery_and_invalid_root() -> Result<()> {
    let s = Scratch::new();
    let unknown = s.0.join(".incoming");
    let next = s.0.join(".next");
    store::folder(&unknown, true)?;
    symlink("another-tool", &next)?;
    assert!(run(&s.0, &["recover"]).is_err());
    assert!(run(&s.0, &["stage", "r1", "unused", &"a".repeat(64)]).is_err());
    assert_eq!(fs::read_link(&next)?, PathBuf::from("another-tool"));
    assert!(unknown.exists());
    assert!(!s.0.join(".command-modes-v1").exists());
    assert!(run(&s.0.join("absent/../other"), &["status"]).is_err());
    let a = s.install("a", 1);
    let temp = s.root().join(".next");
    symlink("another-tool", &temp)?;
    assert!(s.cmd(&["recover"]).is_err());
    assert_eq!(fs::read_link(&temp)?, PathBuf::from("another-tool"));
    assert_eq!(s.active(), elf(1));
    fs::remove_file(temp)?;
    s.cmd(&["status", "a", &a])?;
    Ok(())
}

#[test]
fn process_exit_releases_lock_and_keeps_old_selection() -> Result<()> {
    const CHILD: &str = "COMMAND_UPDATE_TEST_CHILD_PIN";
    if let Ok(hash) = env::var(CHILD) {
        FAULT.with(|fault| fault.set("exit-now"));
        run(&env::current_dir()?, &["activate", "second", &hash])?;
        panic!("fault not reached");
    }
    let s = Scratch::new();
    let a = s.install("first", 1);
    let b = s.stage("second", 2);
    let spawning = SPAWN_GATE.write().unwrap();
    // In user-mode emulation the kernel may not have a binfmt handler for the child.
    let exe = env::current_exe()?;
    let mut child = if let Some(runner) = env::var_os("COMMAND_UPDATE_TEST_RUNNER") {
        let mut command = std::process::Command::new(runner);
        command.arg(exe);
        command
    } else {
        std::process::Command::new(exe)
    };
    let result = child
        .current_dir(s.root())
        .env(CHILD, &b)
        .args([
            "--exact",
            "tests::process_exit_releases_lock_and_keeps_old_selection",
        ])
        .output()?;
    drop(spawning);
    assert_eq!(
        result.status.code(),
        Some(77),
        "{}",
        String::from_utf8_lossy(&result.stderr)
    );
    assert!(exists(&s.root().join(".next"))?);
    assert_eq!(s.active(), elf(1));
    s.cmd(&["recover"])?;
    s.cmd(&["status", "first", &a])?;
    s.cmd(&["activate", "second", &b])?;
    assert_eq!(s.active(), elf(2));
    Ok(())
}
