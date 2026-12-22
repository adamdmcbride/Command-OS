// Command OS session comparison. No launcher, privilege escalation or device writes.
use std::{collections::BTreeMap, fs, path::Path};
mod host;
mod report;
mod sha;
#[cfg(test)]
mod tests;

type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;
const MODES: [&str; 4] = ["kde", "omarchy", "kde-gamescope", "gamescope"];
fn require(ok: bool, why: &str) -> Result<()> {
    if ok {
        Ok(())
    } else {
        Err(why.to_owned().into())
    }
}
fn uint(s: &str) -> Result<u64> {
    require(
        !s.is_empty() && s.bytes().all(|b| b.is_ascii_digit()),
        "unsigned integer required",
    )?;
    Ok(s.parse()?)
}
fn digest(s: &str) -> bool {
    s.len() == 64
        && s.bytes()
            .all(|b| b.is_ascii_hexdigit() && !b.is_ascii_uppercase())
        && s.bytes().any(|b| b != s.as_bytes()[0])
}
fn file(p: &Path, max: u64) -> Result<Vec<u8>> {
    let info = fs::symlink_metadata(p).map_err(|e| format!("{}: {e}", p.display()))?;
    require(
        info.is_file() && (1..=max).contains(&info.len()),
        "expected nonempty bounded regular file",
    )?;
    let bytes = fs::read(p)?;
    require(bytes.len() as u64 == info.len(), "file changed length")?;
    Ok(bytes)
}
fn text(b: &[u8]) -> Result<&str> {
    let s = std::str::from_utf8(b)?;
    require(
        s.ends_with('\n') && !s.contains(['\r', '\0']),
        "expected LF-terminated text",
    )?;
    Ok(s)
}
pub(crate) type Plan<'a> = BTreeMap<&'a str, &'a str>;
fn plan(bytes: &[u8]) -> Result<Plan<'_>> {
    const PINS: [&str; 9] = [
        "machine",
        "build",
        "driver",
        "workload",
        "replay",
        "inputs",
        "settings",
        "instruments",
        "reference",
    ];
    const OTHER: [&str; 13] = [
        "cache",
        "width",
        "height",
        "refresh_mHz",
        "quality",
        "limiter",
        "scaling",
        "clocks",
        "frame_method",
        "latency_method",
        "image_method",
        "checkpoint",
        "input_count",
    ];
    let mut p = Plan::new();
    for line in text(bytes)?.lines() {
        let (key, value) = line.split_once('=').ok_or("expected key=value")?;
        require(
            (PINS.contains(&key) || OTHER.contains(&key)) && p.insert(key, value).is_none(),
            "unknown or repeated plan key",
        )?;
        require(
            !value.is_empty()
                && value.len() <= 256
                && value.bytes().all(|b| b.is_ascii_graphic())
                && !matches!(
                    value.to_ascii_lowercase().as_str(),
                    "unknown" | "na" | "n/a" | "-" | "synthetic" | "mock" | "todo"
                ),
            "empty or placeholder setting",
        )?;
    }
    require(p.len() == PINS.len() + OTHER.len(), "missing plan key")?;
    for key in PINS {
        require(digest(p[key]), &format!("invalid {key} SHA-256"))?;
    }
    for (key, lo, hi) in [
        ("width", 1, 8192),
        ("height", 1, 8192),
        ("refresh_mHz", 1000, 1000000),
        ("input_count", 1, 100000),
    ] {
        require(
            (lo..=hi).contains(&uint(p[key])?),
            &format!("invalid {key}"),
        )?;
    }
    require(
        matches!(p["cache"], "cold" | "warm"),
        "cache must be cold or warm",
    )?;
    Ok(p)
}

fn run(args: &[String]) -> Result<String> {
    const HELP:&str="usage: command-bench collect MODE PLAN SECONDS NEW_DIR | inspect DIR | compare KDE_DIR SHA OMARCHY_DIR SHA KDE_GAMESCOPE_DIR SHA GAMESCOPE_DIR SHA";
    match args {
        [c, mode, config, duration, out] if c == "collect" => {
            require(
                cfg!(target_os = "linux") && cfg!(target_pointer_width = "64"),
                "collection requires 64-bit Linux",
            )?;
            let bytes = file(Path::new(config), 16384)?;
            plan(&bytes)?;
            let seconds = uint(duration)?;
            require(
                (10..=3600).contains(&seconds) && MODES.contains(&mode.as_str()),
                HELP,
            )?;
            host::collect(mode, &bytes, seconds, Path::new(out))
        }
        [c, path] if c == "inspect" => {
            let run = report::read(Path::new(path))?;
            Ok(format!(
                "REVIEW_ONLY\t{}\t{}\n{}{}",
                run.mode,
                run.digest,
                report::HEADER,
                run.row
            ))
        }
        [c, rest @ ..] if c == "compare" && rest.len() == 8 => report::compare(rest),
        _ => Err(HELP.into()),
    }
}
fn main() {
    match run(&std::env::args().skip(1).collect::<Vec<_>>()) {
        Ok(output) => print!("{output}"),
        Err(e) => {
            eprintln!("HOLD: {e}");
            std::process::exit(2)
        }
    }
}
