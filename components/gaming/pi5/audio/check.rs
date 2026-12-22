//! Offline only. The outer process supplies the extracted Valve root and a private bus.
use std::env;
use std::io::{Error, Result};
use std::path::Path;
use std::process::{Child, Command, Stdio};
use std::thread::sleep;
use std::time::{Duration, Instant};

const SINK: &str = "alsa_output.platform-vc4hdmi0";
const CONF: &str = "99-command-pi5-audio.conf";

struct Service(Child);
impl Drop for Service {
    fn drop(&mut self) {
        let _ = self.0.kill();
        let _ = self.0.wait();
    }
}

fn service(program: &str) -> Result<Service> {
    Command::new(program)
        .env("GIO_USE_VFS", "local")
        .spawn()
        .map(Service)
}

fn wait_for_sink(name: &str, manager: &mut Child) -> Result<()> {
    let deadline = Instant::now() + Duration::from_secs(6);
    while Instant::now() < deadline {
        if let Some(status) = manager.try_wait()? {
            return Err(Error::other(format!(
                "WirePlumber stopped awaiting {name}, {status}"
            )));
        }
        let current = Command::new("/usr/bin/timeout")
            .args(["-k", "1", "1", "/usr/bin/pactl", "get-default-sink"])
            .output()?;
        if current.status.success() && String::from_utf8_lossy(&current.stdout).trim() == name {
            println!("Default {name}");
            return Ok(());
        }
        sleep(Duration::from_millis(100));
    }
    Err(Error::other(format!("no default {name}")))
}

fn trial() -> Result<()> {
    if !Path::new("/run/isolated-test").is_file()
        || Path::new("/dev/snd").exists()
        || Path::new("/run/user/1000/pipewire-0").exists()
        || Path::new("/run/systemd").exists()
        || Path::new("/run/ladspa").exists()
    {
        return Err(Error::other("expected an isolated audio fixture"));
    }
    let mut server = service("/usr/bin/pipewire")?;
    wait_for_socket("pipewire-0", &mut server.0)?;
    let mut manager = service("/usr/bin/wireplumber")?;
    let mut pulse = service("/usr/bin/pipewire-pulse")?;
    // A premature pactl can race the server creating its runtime directory.
    wait_for_socket("pulse/native", &mut pulse.0)?;
    wait_for_sink("auto_null", &mut manager.0)?;
    sleep(Duration::from_millis(1300));
    if manager.0.try_wait()?.is_some() {
        return Err(Error::other("WirePlumber stopped before the output change"));
    }
    let properties = format!("{{ factory.name=support.null-audio-sink node.name={SINK} \
                              media.class=Audio/Sink object.linger=true audio.position=[ FL FR ] }}");
    let created = Command::new("/usr/bin/timeout")
        .args(["-k", "1", "3", "/usr/bin/pw-cli", "create-node", "adapter"])
        .arg(properties)
        .status()?;
    sleep(Duration::from_millis(1300));
    if let Some(status) = manager.0.try_wait()? {
        return Err(Error::other(format!(
            "WirePlumber stopped on output change, {status}"
        )));
    }
    if !created.success() {
        return Err(Error::other("synthetic output creation failed"));
    }
    wait_for_sink(SINK, &mut manager.0)?;
    if !Command::new("/usr/bin/aplay")
        .args([
            "-q",
            "-d",
            "1",
            "-t",
            "raw",
            "-f",
            "S16_LE",
            "-r",
            "48000",
            "-c",
            "2",
            "/dev/zero",
        ])
        .status()?
        .success()
        || manager.0.try_wait()?.is_some()
    {
        return Err(Error::other("playback or manager failed"));
    }
    println!("PASS isolated synthetic output change and silent playback");
    Ok(())
}

fn wait_for_socket(name: &str, service: &mut Child) -> Result<()> {
    use std::os::unix::fs::FileTypeExt;
    let path = Path::new("/run/user/1000").join(name);
    let start = Instant::now();
    while start.elapsed() < Duration::from_secs(4) && service.try_wait()?.is_none() {
        if path
            .symlink_metadata()
            .is_ok_and(|s| s.file_type().is_socket())
        {
            return Ok(());
        }
        sleep(Duration::from_millis(50));
    }
    Err(Error::other(format!("missing fixture socket {name}")))
}

fn main() -> Result<()> {
    let args: Vec<_> = env::args_os().collect();
    if args.len() == 2 && args[1] == "--inside" {
        return trial();
    }
    if args.len() != 3 || !matches!(args[2].to_str(), Some("stock" | "desktop")) {
        return Err(Error::other("usage: check ROOT stock|desktop"));
    }
    let root = Path::new(&args[1]).canonicalize()?;
    if root == Path::new("/")
        || !root
            .join("etc/wireplumber/wireplumber.conf.d/70-spatial-node-config.conf")
            .is_file()
    {
        return Err(Error::other("expected extracted Steam Frame root"));
    }
    let mut cmd = Command::new("timeout");
    cmd.args([
        "-k",
        "2",
        "36",
        "bwrap",
        "--unshare-user",
        "--uid",
        "1000",
        "--gid",
        "1000",
        "--unshare-net",
        "--unshare-pid",
        "--die-with-parent",
        "--clearenv",
    ]);
    for dir in ["usr", "opt", "etc"] {
        cmd.arg("--ro-bind")
            .arg(root.join(dir))
            .arg(format!("/{dir}"));
    }
    if args[2] == "desktop" {
        cmd.args([
            "--dir",
            "/home/steamos/.config/wireplumber/wireplumber.conf.d",
            "--ro-bind",
        ])
        .arg(Path::new(CONF).canonicalize()?)
        .arg(format!(
            "/home/steamos/.config/wireplumber/wireplumber.conf.d/{CONF}"
        ));
    }
    cmd.args([
        "--symlink",
        "usr/lib",
        "/lib",
        "--symlink",
        "usr/bin",
        "/bin",
        "--dev",
        "/dev",
        "--proc",
        "/proc",
        "--dir",
        "/tmp",
        "--dir",
        "/var",
        "--dir",
        "/home/steamos",
        "--perms",
        "0700",
        "--dir",
        "/run/user/1000",
        "--setenv",
        "HOME",
        "/home/steamos",
        "--setenv",
        "XDG_RUNTIME_DIR",
        "/run/user/1000",
        "--setenv",
        "USER",
        "steamos",
        "--setenv",
        "PATH",
        "/usr/bin",
        "--setenv",
        "LANG",
        "C",
        "--chdir",
        "/home/steamos",
        "--ro-bind",
    ])
    .arg(env::current_exe()?)
    .args([
        "/run/isolated-test",
        "/usr/bin/dbus-run-session",
        "--",
        "/run/isolated-test",
        "--inside",
    ])
    .stdin(Stdio::null());
    let status = cmd.status()?;
    if !status.success() {
        return Err(Error::other(format!(
            "isolated audio check failed ({status})"
        )));
    }
    Ok(())
}
