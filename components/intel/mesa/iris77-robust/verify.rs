// SPDX-License-Identifier: MIT
//! The compiler logs, bounded hardware probe and original CTS are separate results.
use std::{env, fs, path::Path};
#[allow(dead_code)]
#[path = "../iris68/verify.rs"]
mod hardware;

fn markers(text: &str, step: u32, limits: &[u32]) -> bool {
    text.lines()
        .filter(|l| l.starts_with("hasvk robust grid"))
        .eq(limits
            .iter()
            .map(|n| format!("hasvk robust grid set=0 binding=2 stride={step} limit={n}")))
}

fn pipelines(log: &str, bits: u32, names: [&str; 3]) -> bool {
    let mut lines = log.lines();
    if lines.next() != Some(format!("abi={bits} gpu=8086:0a2e").as_str()) {
        return false;
    }
    names.iter().all(|name| {
        lines.next().is_some_and(|l| {
            let f: Vec<_> = l.split_ascii_whitespace().collect();
            f.len() == 4
                && f[0].ends_with(&format!("/{name}.spv"))
                && f[1]
                    .strip_prefix("words=")
                    .and_then(|s| s.parse::<u32>().ok())
                    .is_some_and(|w| w > 5)
                && f[2..] == ["pipeline_created=1", "dispatch=0"]
        })
    }) && lines.next().is_none()
}

fn compiler(dir: &Path, bits: u32) {
    for suffix in ["", "-off", "-unprotected"] {
        let sub = dir.join(format!("check{bits}{suffix}"));
        let output = fs::read_to_string(sub.join("compile.log")).unwrap();
        assert!(pipelines(&output, bits, ["13", "14", "15"]));
        let trace = fs::read_to_string(sub.join("compiler.txt")).unwrap();
        let limits: &[u32] = if suffix.is_empty() {
            &[1 << 26, 1 << 28, 1 << 30]
        } else {
            &[]
        };
        assert!(markers(&trace, 1024, limits));
        if suffix.is_empty() {
            assert_eq!(trace.matches("SIMD8 shader:").count(), 3);
            assert_eq!(trace.lines().filter(|l| l.contains(" EOT")).count(), 3);
        }
    }
    let sub = dir.join(format!("check{bits}-controls"));
    for name in [
        "REGULAR", "ATOMIC", "BARRIER", "PREFIX", "DOUBLE", "OFFSET", "VECTOR", "OVERFLOW", "WRAP",
        "VOLATILE", "COHERENT",
    ] {
        let output = fs::read_to_string(sub.join(format!("{name}.log"))).unwrap();
        assert!(pipelines(&output, bits, [name; 3]));
        let trace = fs::read_to_string(sub.join(format!("{name}.trace"))).unwrap();
        // Identical modules within one process can reuse the pipeline cache.
        let count = trace.matches("hasvk robust grid").count();
        if name == "REGULAR" {
            assert!((1..=3).contains(&count) && markers(&trace, 128, &vec![131075; count]));
        } else {
            assert_eq!(count, 0, "unexpected change in {name}");
        }
    }
    println!("{bits}-bit compiler probes passed, no execution");
}

fn coverage(log: &str, full: bool) -> bool {
    let mut parts = log
        .lines()
        .filter(|l| l.starts_with("part=") || l.starts_with("short "));
    if parts.next() != Some("short checked=1031 unchanged=16776185")
        || parts.next() != Some("part=63 control=1 hits=8388608 miss=8388608 offset=16911433728")
    {
        return false;
    }
    for p in (if full { 0 } else { 63 })..64u64 {
        if parts.next()
            != Some(format!("part={p} control=0 hits=16777216 miss=0 offset={}", p << 28).as_str())
        {
            return false;
        }
    }
    parts.next().is_none()
}

fn probe(dir: &Path, bits: u32, mode: &str) {
    let full = mode == "full";
    let n = if full { 64u64 } else { 1 };
    let run = dir.join(format!("{mode}-{bits}"));
    let sums = fs::read_to_string(dir.join("build.sums")).unwrap();
    let hash = |name: &str| {
        sums.lines()
            .find_map(|l| l.strip_suffix(&format!("  {name}")))
            .unwrap()
    };
    let shader = "a2eb6c2445b21aff637248b983e83e947bd433e51b4022f79a18d3fd9c06f178";
    let executable = hash(&format!("window{bits}"));
    let driver = hash(&format!("hasvk{bits}.so"));
    assert_eq!(
        fs::read_to_string(run.join("bin.sums")).unwrap(),
        format!("{shader}  15.spv\n{executable}  window{bits}\n{driver}  libcommand_hasvk27.so\n")
    );
    assert_eq!(
        fs::read_to_string(run.join("exit.status")).unwrap().trim(),
        "0"
    );
    assert_eq!(
        fs::read(run.join("15.spv")).unwrap(),
        fs::read(dir.join("15.spv")).unwrap()
    );
    let log = fs::read_to_string(run.join("run.log")).unwrap();
    hardware::verify(
        &log,
        &format!("lab77/b/graphics/lib{bits}/libcommand_hasvk27.so"),
        &[
            "device=Intel(R) Iris(R) Graphics 5100".into(),
            "level=15 map_bytes=268435712".into(),
            "BLAS primitives=1 bytes=268435616".into(),
            format!(
                "PASS grid abi={bits} map=15 seed=1614676838 shader=15 parts={n} checked={}",
                n << 24
            ),
        ],
    )
    .unwrap();
    assert!(markers(&log, 1024, &[1 << 30]) && coverage(&log, full));
    assert_eq!(log.matches("PASS grid").count(), 1);
    println!(
        "{bits}-bit {mode} independent shader probe verified {} indices",
        n << 24
    );
}

fn thermal_stop(dir: &Path) {
    let stop = dir.join("thermal/full-32");
    let log = fs::read_to_string(stop.join("run.log")).unwrap();
    assert_eq!(
        fs::read_to_string(stop.join("exit.status")).unwrap().trim(),
        "6"
    );
    assert_eq!(
        fs::read(stop.join("bin.sums")).unwrap(),
        fs::read(dir.join("sample-32/bin.sums")).unwrap()
    );
    assert!(
        log.contains("max_package_mC=90000 thermal_stop=1")
            && log.contains("part=60 control=0 hits=16777216 miss=0 offset=16106127360")
            && log.matches(" control=0 ").count() == 61
            && !log.contains("PASS grid")
    );
    println!("32-bit first run stopped at 90 C after 61 windows, incomplete");
}

fn main() {
    let root = env::args_os().nth(1).expect("verify LAB77 [sample|full]");
    let root = Path::new(&root);
    let dir = root.join("b");
    assert_eq!(
        fs::read(root.join("15.spv")).unwrap(),
        fs::read(dir.join("15.spv")).unwrap()
    );
    let mode = env::args().nth(2);
    if mode.as_deref() == Some("full") {
        thermal_stop(&dir);
    }
    for bits in [64, 32] {
        compiler(&dir, bits);
        match mode.as_deref() {
            None => (),
            Some("sample") => probe(&dir, bits, "sample"),
            Some("full") => {
                probe(&dir, bits, "sample");
                probe(&dir, bits, "full");
            }
            _ => panic!("expected sample or full"),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn no_missing_repeated_or_wrong_offsets() {
        let mut log = "short checked=1031 unchanged=16776185\npart=63 control=1 hits=8388608 miss=8388608 offset=16911433728\n".to_owned();
        for p in 0..64u64 {
            assert!(!coverage(&log, true));
            log += &format!(
                "part={p} control=0 hits=16777216 miss=0 offset={}\n",
                p << 28
            );
        }
        assert!(coverage(&log, true));
        assert!(!coverage(&log, false));
        for bad in [
            "unchanged=16776185",
            "offset=4294967296",
            "hits=8388608",
            "miss=0",
            "part=63 control=0",
        ] {
            assert!(!coverage(&log.replacen(bad, "wrong", 1), true));
        }
        assert!(!coverage(&(log + "part=63"), true));
    }
    #[test]
    fn reject_wrong_binding_and_duplicates() {
        let s = "hasvk robust grid set=0 binding=2 stride=1024 limit=1073741824\n";
        assert!(markers(s, 1024, &[1 << 30]));
        assert!(!markers(s, 1024, &[]));
        assert!(!markers(
            &s.replace("binding=2", "binding=1"),
            1024,
            &[1 << 30]
        ));
        assert!(!markers(&s.repeat(2), 1024, &[1 << 30]));
    }
    #[test]
    fn reject_wrong_compiler_inputs() {
        let l = "abi=32 gpu=8086:0a2e\n".to_string()
            + &"/tmp/test.spv words=6 pipeline_created=1 dispatch=0\n".repeat(3);
        assert!(pipelines(&l, 32, ["test"; 3]));
        assert!(!pipelines(&l, 64, ["test"; 3]));
        assert!(!pipelines(&l, 32, ["other"; 3]));
        assert!(!pipelines(
            &l.replace("dispatch=0", "dispatch=1"),
            32,
            ["test"; 3]
        ));
    }
}
