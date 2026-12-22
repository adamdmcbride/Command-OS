// SPDX-License-Identifier: MIT
//! Check an independent diagnostic. A pass is never an original CTS result.
use std::{env, fs, path::Path};
#[allow(dead_code)]
#[path = "../../iris68/verify.rs"]
mod hardware;

fn compare(small: &[u8], large: &[u8]) -> Result<(), &'static str> {
    if small.len() != large.len() || small.len() % 4 != 0 || small.len() < 20 {
        return Err("module size");
    }
    let words = |s: &[u8]| {
        s.chunks_exact(4)
            .map(|c| u32::from_le_bytes(c.try_into().unwrap()))
            .collect::<Vec<_>>()
    };
    let a = words(small);
    let b = words(large);
    if a[0] != 0x07230203 || a[..5] != b[..5] {
        return Err("module header");
    }
    let mut i = 5;
    let mut changes = 0;
    while i < a.len() {
        let n = (a[i] >> 16) as usize;
        if n == 0 || n > a.len() - i {
            return Err("instruction length");
        }
        if a[i..i + n] != b[i..i + n] {
            // Only one OpConstant literal can differ. The two captured
            // modules are also individually pinned in the evidence manifest.
            if n != 4
                || a[i] & 0xffff != 43
                || a[i..i + 3] != b[i..i + 3]
                || a[i + 3] != 1 << 24
                || b[i + 3] != 1 << 30
            {
                return Err("unexpected difference");
            }
            changes += 1;
        }
        i += n;
    }
    if changes != 1 {
        return Err("loop bound");
    }
    Ok(())
}

fn rows(log: &str, full: bool) -> bool {
    let mut parts = log.lines().filter(|l| l.starts_with("part="));
    if parts.next() != Some("part=63 control=1 hits=8388608 miss=8388608 offset=16911433728") {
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

fn indices(log: &str, abi: u32) -> bool {
    let mut lines = log.lines();
    for (width, windows) in [(16777216, 64), (1048576, 1024)] {
        let expected=format!("PASS indices abi={abi} width={width} windows={windows} visits=1073741824 sum=576460751766552576");
        if lines.next() != Some(expected.as_str()) {
            return false;
        }
    }
    lines.next().is_none()
}

fn offline(dir: &Path) {
    let log = fs::read_to_string(dir.join("replay.log")).unwrap();
    assert!(log
        .lines()
        .any(|s| s == "verified 084bc2aae5141e8b8e4409bca6811b2be00daeb5"));
    assert!(log.trim_end().ends_with("verified d8ea3a6ac31f9766977b513978bcb18e35147fff\nIRIS67_REPLAY_PASS 44 integrated and 28 experimental patches forward and reverse"));
    for (tag, abi) in [("apple", 64), ("linux", 64), ("64", 64), ("32", 32)] {
        assert!(indices(
            &fs::read_to_string(dir.join(format!("index-{tag}.log"))).unwrap(),
            abi
        ));
    }
}
fn main() {
    let dir = env::args_os().nth(1).expect("verify GRID_DIRECTORY");
    let dir = Path::new(&dir);
    compare(
        &fs::read(dir.join("12.spv")).unwrap(),
        &fs::read(dir.join("15.spv")).unwrap(),
    )
    .unwrap();
    offline(dir);
    match env::args().nth(2).as_deref() {
        Some("--offline") if env::args().count() == 3 => {
            println!("Grid indices and captured loop bounds verified. No GPU claim.");
            return;
        }
        None => (),
        _ => panic!("verify GRID_DIRECTORY [--offline]"),
    }
    stops(dir);
    for abi in [64, 32] {
        for (mode, n) in [("sample", 1u64), ("full", 64u64)] {
            let run = dir.join(format!("{mode}-{abi}"));
            assert_eq!(
                fs::read_to_string(run.join("exit.status")).unwrap().trim(),
                "0"
            );
            assert_eq!(
                fs::read(run.join("12.spv")).unwrap(),
                fs::read(dir.join("12.spv")).unwrap()
            );
            let log = fs::read_to_string(run.join("run.log")).unwrap();
            let expected = format!(
                "PASS grid abi={abi} map=15 seed=1614676838 shader=12 parts={n} checked={}",
                n << 24
            );
            hardware::verify(
                &log,
                &format!("lab76/b/graphics/lib{abi}/libcommand_hasvk27.so"),
                &[
                    "device=Intel(R) Iris(R) Graphics 5100".into(),
                    "level=15 map_bytes=268435712".into(),
                    "BLAS primitives=1 bytes=268435616".into(),
                    expected.clone(),
                ],
            )
            .unwrap();
            assert_eq!(
                log.lines()
                    .filter(|l| l.starts_with("PASS "))
                    .collect::<Vec<_>>(),
                [expected.as_str()]
            );
            assert!(rows(&log, n == 64));
            println!(
                "grid {abi} {mode} verified {} indices plus mixed control",
                n << 24
            );
        }
    }
    println!("Separate windowed workload only. Original CTS level 15 remains unresolved.");
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn bounds() {
        let make = |words: &[u32]| {
            words
                .iter()
                .flat_map(|v| v.to_le_bytes())
                .collect::<Vec<_>>()
        };
        let mut words = [0x07230203u32, 0, 0, 0, 0, (4 << 16) | 43, 1, 3, 1 << 24];
        let first = make(&words);
        assert!(compare(&first, &first).is_err());
        words[8] = 1 << 30;
        assert!(compare(&first, &make(&words)).is_ok());
        words[7] = 4;
        assert!(compare(&first, &make(&words)).is_err());
        words[5] = 0;
        assert!(compare(&make(&words), &make(&words)).is_err());
    }
    #[test]
    fn order() {
        let mut log = "part=63 control=1 hits=8388608 miss=8388608 offset=16911433728\n".to_owned();
        for i in 0..64u64 {
            log.push_str(&format!(
                "part={i} control=0 hits=16777216 miss=0 offset={}\n",
                i << 28
            ));
        }
        assert!(rows(&log, true));
        assert!(!rows(&log, false));
        for bad in [
            "part=19 ",
            "offset=4294967296",
            "miss=8388608",
            "hits=16777216",
        ] {
            assert!(!rows(&log.replacen(bad, "invalid", 1), true));
        }
        assert!(!rows(&(log + "part=1"), true));
    }
}
fn stops(dir: &Path) {
    let rejected = dir.join("rejected256/sample-64");
    let log = fs::read_to_string(rejected.join("run.log")).unwrap();
    assert_eq!(
        fs::read_to_string(rejected.join("exit.status"))
            .unwrap()
            .trim(),
        "1"
    );
    assert!(
        log.contains("vkAllocateMemory(device, &a, nullptr, &result) returned -2")
            && !log.contains("part=")
            && !log.contains("PASS grid")
    );
    let stopped = dir.join("thermal/full-32");
    let log = fs::read_to_string(stopped.join("run.log")).unwrap();
    assert_eq!(
        fs::read_to_string(stopped.join("exit.status"))
            .unwrap()
            .trim(),
        "6"
    );
    assert!(
        log.contains("max_package_mC=90000 thermal_stop=1")
            && log.contains("part=38 control=0 hits=16777216 miss=0 offset=10200547328")
            && log
                .lines()
                .filter(|l| l.starts_with("part=") && l.contains(" control=0 "))
                .count()
                == 39
            && !log.contains("PASS grid")
    );
}
