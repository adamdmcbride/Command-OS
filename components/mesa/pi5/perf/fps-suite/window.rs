// SPDX-License-Identifier: MIT
//! Linux child only. The enclosing Pi supervisor controls custody, provider
//! mappings, desktop, boot identity, health, X11 ownership and wall clock.
use std::{
    collections::BTreeSet,
    env, fs,
    io::Write,
    os::unix::{
        fs::{FileTypeExt, MetadataExt},
        process::CommandExt,
    },
    path::{Path, PathBuf},
    process::{Command, Stdio},
};

const MANIFEST: &str = "8b7bb5f53bb1af622a1b73e0b6eacbed7ebb3835521fafca37a5f8e1761e283a";
const VK: &str = include_str!("vk.argv");
const ES: &str = include_str!("es.argv");
type Check<T> = Result<T, Box<dyn std::error::Error>>;

fn ensure(ok: bool, why: &str) -> Check<()> {
    if !ok {
        return Err(why.into());
    }
    Ok(())
}

fn tree(path: &Path, uid: u32, files: &mut BTreeSet<PathBuf>) -> Check<()> {
    let md = path.symlink_metadata()?;
    ensure(
        md.uid() == uid && md.mode() & 0o7022 == 0,
        "unsafe owner or mode",
    )?;
    if md.is_dir() {
        ensure(
            files.len() < 191 && files.insert(path.into()),
            "extra directory",
        )?;
        for entry in fs::read_dir(path)? {
            tree(&entry?.path(), uid, files)?;
        }
    } else {
        ensure(
            md.is_file() && md.nlink() == 1 && files.len() < 191 && files.insert(path.into()),
            "unexpected entry",
        )?;
    }
    Ok(())
}

fn digest(dir: &Path, list: &[u8]) -> Check<()> {
    let mut p = Command::new("/usr/bin/sha256sum")
        .env_clear()
        .env("LC_ALL", "C")
        .args(["--check", "--strict", "--quiet", "-"])
        .current_dir(dir)
        .stdin(Stdio::piped())
        .stdout(Stdio::null())
        .spawn()?;
    let sent = p.stdin.take().ok_or("missing pipe")?.write_all(list);
    let status = p.wait()?;
    sent?;
    ensure(status.success(), "manifest mismatch")
}

fn verify(dir: &Path, uid: u32) -> Check<()> {
    ensure(
        dir.is_absolute() && dir.canonicalize()? == dir,
        "noncanonical package",
    )?;
    let mut actual = BTreeSet::new();
    tree(dir, uid, &mut actual)?;
    digest(dir, format!("{MANIFEST}  window.sha\n").as_bytes())?;
    let manifest = fs::read_to_string(dir.join("window.sha"))?;
    let mut expected = BTreeSet::from([dir.to_owned(), dir.join("window.sha")]);
    ensure(manifest.lines().count() == 179, "entry count")?;
    for line in manifest.lines() {
        let (_, rel) = line.split_once("  ").ok_or("manifest format")?;
        let file = dir.join(rel);
        ensure(expected.insert(file.clone()), "duplicate entry")?;
        for parent in file.ancestors().skip(1).take_while(|p| *p != dir) {
            expected.insert(parent.into());
        }
    }
    ensure(actual == expected, "package membership")?;
    digest(dir, manifest.as_bytes())
}

fn route(command: bool, display: &str, runtime: &Path, root: &Path) -> Check<String> {
    let number = display.strip_prefix(':').ok_or("local X display")?;
    let n: u16 = number.parse()?;
    ensure(
        n.to_string() == number && (n != 0) == command,
        "display route",
    )?;
    let expected = if command {
        root.join("runtime")
    } else {
        PathBuf::from("/run/user/1000")
    };
    ensure(expected == runtime, "runtime route")?;
    Ok(format!("/tmp/.X11-unix/X{n}"))
}

fn args(api: &str, dir: &Path) -> Check<Vec<String>> {
    let template = match api {
        "vk" => VK,
        "es" => ES,
        _ => return Err("expected vk or es".into()),
    };
    let suite = dir.join("suite");
    Ok(template
        .lines()
        .map(|x| x.replacen("/suite", suite.to_str().unwrap(), 1))
        .collect())
}

fn main() -> Check<()> {
    let argv: Vec<_> = env::args().skip(1).collect();
    let [mode, api, base] = argv.as_slice() else {
        return Err("usage: window stock|command vk|es ROOT".into());
    };
    let command = match mode.as_str() {
        "command" => true,
        "stock" => false,
        _ => return Err("bad platform".into()),
    };
    let root = Path::new(base);
    let suffix = base.strip_prefix("/tmp/ces-physical.").ok_or("root")?;
    ensure(
        suffix.len() == 8 && suffix.bytes().all(|b| b.is_ascii_alphanumeric()),
        "scratch name",
    )?;
    let package = root.join("fps");
    let cmd = args(api, &package)?;
    let kernel = fs::read_to_string("/proc/sys/kernel/osrelease")?;
    ensure(
        kernel.trim()
            == if command {
                "7.4.0-rc6-command-pi5-r28-boardup3"
            } else {
                "6.18.65+rpt-rpi-2712"
            },
        "kernel",
    )?;
    let status = fs::read_to_string("/proc/self/status")?;
    ensure(
        status.lines().any(|s| s == "Uid:\t1000\t1000\t1000\t1000")
            && status.lines().any(|s| s == "Cpus_allowed_list:\t0-1"),
        "uid or affinity",
    )?;
    let stat = fs::read_to_string("/proc/self/stat")?;
    ensure(
        stat.rsplit_once(") ")
            .and_then(|(_, rest)| rest.split_whitespace().nth(16))
            == Some("15"),
        "nice",
    )?;
    let display = env::var("DISPLAY")?;
    let runtime = PathBuf::from(env::var("XDG_RUNTIME_DIR")?);
    let socket = route(command, &display, &runtime, root)?;
    ensure(
        fs::symlink_metadata(socket)?.file_type().is_socket(),
        "X socket",
    )?;
    for dir in [root, runtime.as_path()] {
        let m = fs::symlink_metadata(dir)?;
        ensure(
            m.is_dir() && m.uid() == 1000 && m.mode() & 0o7777 == 0o700,
            "private directory",
        )?;
    }
    verify(&package, 1000)?;
    let home = root.join("fps-home");
    fs::create_dir(&home)?;
    let mut child = Command::new(&cmd[0]);
    child
        .args(&cmd[1..])
        .env_clear()
        .current_dir(&home)
        .stdin(Stdio::null())
        .env("PATH", "/usr/bin:/bin")
        .env("LC_ALL", "C")
        .env("LANG", "C")
        .env("DISPLAY", display)
        .env("XDG_RUNTIME_DIR", runtime)
        .env("HOME", &home)
        .env("TMPDIR", &home)
        .env("XDG_CACHE_HOME", home.join(".cache"))
        .env("MESA_SHADER_CACHE_DISABLE", "true");
    if !command {
        if let Some(auth) = env::var_os("XAUTHORITY") {
            let auth = PathBuf::from(auth);
            let md = auth.symlink_metadata()?;
            ensure(
                auth.is_absolute()
                    && auth.canonicalize()? == auth
                    && md.is_file()
                    && md.uid() == 1000,
                "Xauthority",
            )?;
            child.env("XAUTHORITY", auth);
        }
    }
    if api == "vk" {
        let icd = if command {
            "/opt/command-os/graphics/current/share/vulkan/icd.d/broadcom_icd.aarch64.json"
        } else {
            "/usr/share/vulkan/icd.d/broadcom_icd.json"
        };
        child
            .env("VK_DRIVER_FILES", icd)
            .env("VK_LOADER_LAYERS_DISABLE", "~implicit~");
    }
    Err(child.exec().into())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn routes() {
        let root = Path::new("/tmp/ces-physical.test1234");
        let a = Path::new("/run/user/1000");
        let b = root.join("runtime");
        assert!(route(false, ":0", a, root).is_ok());
        assert!(route(true, ":3", &b, root).is_ok());
        for wrong in ["host:0", ":0.0", ":", ":01", ":-1", ":65536"] {
            assert!(route(true, wrong, &b, root).is_err());
        }
        assert!(route(true, ":0", &b, root).is_err());
        assert!(route(false, ":3", a, root).is_err());
        assert!(route(true, ":3", a, root).is_err());
        assert!(route(false, ":0", &b, root).is_err());
    }
    #[test]
    fn package_and_argv() {
        let source = PathBuf::from(env::var_os("PACKAGE").unwrap());
        let path = env::temp_dir().join(format!("package-{}", std::process::id()));
        fs::create_dir(&path).unwrap();
        assert!(Command::new("/usr/bin/cp")
            .arg("-R")
            .arg(source.join("."))
            .arg(&path)
            .status()
            .unwrap()
            .success());
        let uid = path.metadata().unwrap().uid();
        verify(&path, uid).unwrap();
        for (api, scenes) in [("vk", 7), ("es", 11)] {
            let a = args(api, &path).unwrap();
            assert_eq!(a.iter().filter(|s| *s == "-b").count(), scenes);
            assert!(Path::new(&a[0]).is_file());
            assert!(a.contains(&"immediate".to_string()));
            assert!(a.contains(&"1920x1080".to_string()));
            assert!(!a
                .iter()
                .any(|s| s.contains("headless") || s.contains("off-screen")));
        }
        assert!(args("other", &path).is_err());
        let tmp = path.join("unexpected");
        std::os::unix::fs::symlink("suite", &tmp).unwrap();
        assert!(verify(&path, uid).is_err());
        fs::remove_file(&tmp).unwrap();
        fs::write(&tmp, b"extra").unwrap();
        assert!(verify(&path, uid).is_err());
        fs::remove_file(tmp).unwrap();
        let app = path.join("suite/vkmark");
        let bytes = fs::read(&app).unwrap();
        fs::write(&app, b"corrupt").unwrap();
        assert!(verify(&path, uid).is_err());
        fs::write(app, bytes).unwrap();
        verify(&path, uid).unwrap();
        fs::remove_dir_all(path).unwrap();
    }
}
