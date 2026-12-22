//! Inspect a single hardware probe log. Use ../iris67/cases.rs for CTS records.
use std::{env, fs, process::ExitCode};

pub(crate) fn verify(log: &str, library: &str, expected: &[String]) -> Result<(), String> {
    let lines: Vec<_> = log.lines().map(str::trim).collect();
    let one = |prefix: &str| {
        let mut iter = lines.iter().copied().filter(|l| l.starts_with(prefix));
        match (iter.next(), iter.next()) {
            (Some(line), None) => Ok(line),
            _ => Err(format!("missing or duplicate {prefix} record")),
        }
    };
    let guard = one("library=")?;
    let fields: Vec<_> = guard.split_ascii_whitespace().collect();
    if !fields[0].ends_with(&format!("/{library}"))
        || ![
            "loaded=1",
            "lvp=0",
            "gl=0",
            "exit=0",
            "timed_stop=0",
            "killed=0",
        ]
        .iter()
        .all(|x| fields.contains(x))
        || !one("max_package_mC=")?.ends_with(" thermal_stop=0")
        || lines.iter().any(|l| {
            l.starts_with("FAIL") || l.contains("compiled only") || l.contains("Failed to compile")
        })
    {
        return Err("failed process, wrong driver or incomplete hardware run".into());
    }
    let active = one("i915_max_active_KiB=")?
        .split_ascii_whitespace()
        .find_map(|s| s.strip_prefix("active_samples="))
        .and_then(|s| s.parse::<u64>().ok())
        .unwrap_or(0);
    if active == 0 {
        return Err("no active i915 buffer sample".into());
    }
    if expected.is_empty() {
        return Err("missing expected output".into());
    }
    for needle in expected {
        let words: Vec<_> = needle.split_ascii_whitespace().collect();
        if words.is_empty()
            || !lines.iter().any(|line| {
                line.split_ascii_whitespace()
                    .collect::<Vec<_>>()
                    .windows(words.len())
                    .any(|w| w == words)
            })
        {
            return Err(format!("missing {needle}"));
        }
    }
    if lines.contains(&"PASS generic")
        && (!lines.contains(&"CL_DEVICE_GENERIC_ADDRESS_SPACE_SUPPORT=1")
            || !lines.contains(&"wrong: global 0 local 0 private 0 picked 0 kinds 0 dynlocal 0"))
    {
        return Err("missing generic address results".into());
    }
    Ok(())
}

fn main() -> ExitCode {
    let args: Vec<_> = env::args().skip(1).collect();
    if args.len() < 3 {
        eprintln!("usage: verify LIBRARY_SUFFIX RUN.LOG EXPECTED_SUBSTRING ...");
        return ExitCode::FAILURE;
    }
    match fs::read_to_string(&args[1])
        .map_err(|e| e.to_string())
        .and_then(|log| verify(&log, &args[0], &args[2..]))
    {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("{}: {e}", args[1]);
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const OK: &str = "PASS farloop\ni915_max_active_KiB=4 active_samples=1\nlibrary=/driver/lib.so loaded=1 lvp=0 gl=0 exit=0 timed_stop=0 killed=0\nmax_package_mC=50000 thermal_stop=0\n";
    #[test]
    fn reject_false_positives() {
        let pass = |s: &str| verify(s, "lib.so", &["PASS farloop".into()]).is_ok();
        assert!(pass(OK));
        for (a, b) in [
            ("exit=0", "exit=1"),
            ("active_samples=1", "active_samples=0"),
            ("lib.so", "other.so"),
            ("lvp=0", "lvp=1"),
            ("thermal_stop=0", "thermal_stop=1"),
            ("PASS", "FAIL"),
            ("PASS", "compiled only\nPASS"),
            ("PASS", "PASS generic\nPASS"),
        ] {
            assert!(!pass(&OK.replace(a, b)), "{b}");
        }
        assert!(!pass(&OK.repeat(2)));
        assert!(!pass(&OK.replace("PASS farloop", "PASS farloop_vs")));
        assert!(verify(
            &format!("10 wrong of 1024\n{OK}"),
            "lib.so",
            &["0 wrong of 1024".into()]
        )
        .is_err());
    }
}
