//! Exercise the installed switch assertions without starting a unit or touching a seat.
use std::{env, fs, path::Path, process::Command};

const MARKER: &str = "/run/command-kde-desktop-test";

fn evaluate(config: &str, boot: &str, marker: bool, missing: &str, expect: bool) {
    let mut cmd = Command::new("systemd-analyze");
    cmd.env("LC_ALL", "C")
        .env("SYSTEMD_PROC_CMDLINE", boot)
        .arg("condition");
    for line in config.lines().filter(|s| s.starts_with("Assert")) {
        let (kind, value) = line.split_once('=').unwrap();
        if kind == "AssertKernelCommandLine" {
            cmd.arg(line);
            continue;
        }
        assert!(matches!(
            kind,
            "AssertFileIsExecutable" | "AssertPathExists"
        ));
        let path = value.trim_start_matches('|');
        let trigger = if value.starts_with('|') { "|" } else { "" };
        let stand_in = if path == missing
            && (path.contains("/bin/")
                || path.ends_with("/command-kde-shell")
                || path.ends_with("/command-desktop-ready"))
        {
            // Present but not executable. A mere existence check must fail this test.
            "/etc/passwd"
        } else if path == missing || (path == MARKER && !marker) {
            "/dev/null/absent"
        } else {
            "/usr/bin/true"
        };
        cmd.arg(format!("{kind}={trigger}{stand_in}"));
    }
    let out = cmd.output().unwrap();
    let log = String::from_utf8_lossy(&out.stderr);
    assert_eq!(
        out.status.success(),
        expect,
        "{boot}, missing {missing}: {log}"
    );
    assert!(
        log.contains(if expect {
            "Asserts succeeded"
        } else {
            "Asserts failed"
        }),
        "{log}"
    );
}

fn check(root: &Path, pi: bool, kde: bool) {
    let name = if kde { "kde" } else { "omarchy" };
    let path = root.join(format!(
        "command-desktop-switch@{name}.service.d/40-target.conf"
    ));
    let config = fs::read_to_string(&path).unwrap();
    let boot = if pi {
        "command.omarchy=1 command.kde=1"
    } else {
        "command.desktop=1"
    };
    evaluate(&config, boot, false, "", true);
    let mut required = vec!["/dev/tty1", "/usr/bin/dbus-run-session"];
    required.push(if pi {
        "/usr/local/lib/command-os/command-desktop-ready"
    } else {
        "/run/command-os/lib/command-desktop-ready"
    });
    if kde {
        required.extend(["/usr/bin/kwin_wayland", "/usr/bin/plasmashell"]);
        if pi {
            required.extend([
                "/usr/local/bin/command-os-graphics",
                "/usr/local/lib/command-os/command-kde-shell",
                "/home/steamos/.config/command-kde/kwinoutputconfig.json",
            ]);
            evaluate(&config, "command.omarchy=1", false, "", false);
            evaluate(&config, "command.omarchy=1", true, "", true);
            evaluate(&config, "command.kde=1", true, "", false);
        } else {
            required.push("/run/command-os/lib/command-kde-shell");
            evaluate(&config, "command.desktop=0", false, "", false);
        }
    } else {
        required.extend(["/usr/bin/command-omarchy-session", "/usr/bin/setpriv"]);
        if pi {
            evaluate(&config, "command.omarchy=0", false, "", false);
        }
    }
    for file in required {
        evaluate(&config, boot, false, file, false);
    }
    println!("PASS {}", path.display());
}

fn main() {
    let args: Vec<_> = env::args_os().collect();
    assert_eq!(args.len(), 3, "target PI-UNITS INTEL-UNITS");
    for kde in [true, false] {
        check(Path::new(&args[1]), true, kde);
        check(Path::new(&args[2]), false, kde);
    }
}
