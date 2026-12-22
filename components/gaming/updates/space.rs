//! Staging never deletes a prior generation or credits a future cleanup.
use super::*;
use std::process::Command;

const MIB: u64 = 1 << 20;

fn check(bytes: u64, available: u64, ram: Option<u64>) -> Result<()> {
    let needed = bytes.checked_add(256 * MIB).ok_or("size overflow")?;
    if needed > available {
        return Err(format!(
            "staging needs {needed} bytes including reserve, {available} available"
        )
        .into());
    }
    if let Some(memory) = ram {
        ensure(
            memory >= bytes.checked_add(512 * MIB).ok_or("RAM overflow")?,
            "insufficient available RAM for tmpfs staging",
        )?;
    }
    Ok(())
}

#[cfg(target_os = "linux")]
fn capacity(path: &Path) -> Result<(u64, Option<u64>)> {
    let info = Command::new("/usr/bin/stat")
        .args(["-f", "-c", "%a %S %t", "--"])
        .arg(path)
        // A fresh image has no /dev/null yet. stat receives an absolute
        // path and never consumes stdin, so it can keep the existing fd.
        .stdin(std::process::Stdio::inherit())
        .env_clear()
        .env("LC_ALL", "C")
        .output()?;
    ensure(info.status.success(), "cannot measure staging filesystem")?;
    let fields = std::str::from_utf8(&info.stdout)?
        .split_whitespace()
        .collect::<Vec<_>>();
    let [blocks, fragment, kind] = fields.as_slice() else {
        return Err("invalid filesystem geometry".into());
    };
    let bytes = blocks
        .parse::<u64>()?
        .checked_mul(fragment.parse()?)
        .ok_or("capacity overflow")?;
    let ram = if u64::from_str_radix(kind, 16)? == 0x01021994 {
        let info = fs::read_to_string("/proc/meminfo")?;
        let kb = info
            .lines()
            .find_map(|line| line.strip_prefix("MemAvailable:"))
            .and_then(|s| s.strip_suffix("kB"))
            .ok_or("missing MemAvailable")?;
        Some(
            kb.trim()
                .parse::<u64>()?
                .checked_mul(1024)
                .ok_or("RAM overflow")?,
        )
    } else {
        None
    };
    Ok((bytes, ram))
}

#[cfg(not(target_os = "linux"))]
fn capacity(path: &Path) -> Result<(u64, Option<u64>)> {
    let info = Command::new("/bin/df")
        .arg("-Pk")
        .arg(path)
        .env_clear()
        .env("LC_ALL", "C")
        .output()?;
    ensure(info.status.success(), "cannot measure staging filesystem")?;
    let kib = std::str::from_utf8(&info.stdout)?
        .lines()
        .nth(1)
        .and_then(|s| s.split_whitespace().nth(3))
        .ok_or("invalid capacity")?;
    Ok((
        kib.parse::<u64>()?
            .checked_mul(1024)
            .ok_or("capacity overflow")?,
        None,
    ))
}

pub fn require(path: &Path, bytes: u64) -> Result<()> {
    let (available, ram) = capacity(path)?;
    check(bytes, available, ram)
}

#[test]
fn reserves_cover_complete_copy_and_low_memory() {
    assert!(check(1, 256 * MIB, None).is_err());
    assert!(check(0, 256 * MIB, None).is_ok());
    assert!(check(1, 512 * MIB, Some(512 * MIB)).is_err());
    assert!(check(1, 512 * MIB, Some(512 * MIB + 1)).is_ok());
    assert!(check(u64::MAX, u64::MAX, None).is_err());
}
