// SPDX-License-Identifier: MIT
//! Compare the offscreen Project 4 control on verified driver pairs.
#[allow(dead_code)]
#[path = "../iris68/verify.rs"]
mod hardware;
use std::{env, fs, path::Path};
fn read(path: &Path, name: &str) -> String {
    fs::read_to_string(path.join(name)).unwrap_or_else(|e| panic!("{name}: {e}"))
}
fn timing(line: &str) -> Option<(f64, f64)> {
    let (_, tail) = line.split_once(" hash a3c2b1aa51212b25 median_us ")?;
    let (a, b) = tail.split_once(" p95_us ")?;
    let (median, p95) = (a.parse::<f64>().ok()?, b.parse::<f64>().ok()?);
    (median.is_finite() && p95.is_finite() && median > 0. && median <= p95).then_some((median, p95))
}
fn field(log: &str, key: &str) -> u64 {
    let mut values = log
        .split_ascii_whitespace()
        .filter_map(|v| v.strip_prefix(key));
    let value = values.next().unwrap_or_else(|| panic!("missing {key}"));
    assert!(values.next().is_none(), "duplicate {key}");
    value.parse().unwrap()
}

// This receipt is specifically for the four runs at the same sampled GT clock.
fn clocks(data: &str) -> Option<(usize, u64)> {
    let mut rows = data.lines();
    if rows.next()? != "ms\tmC\tcpu0_khz\tcpu1_khz\tgt_act_mhz\tgt_req_mhz" {
        return None;
    }
    let (mut last, mut count, mut cpu) = (0, 0usize, 0u64);
    for row in rows {
        let values = row
            .split('\t')
            .map(str::parse::<u64>)
            .collect::<Result<Vec<_>, _>>()
            .ok()?;
        let &[ms, temp, cpu0, _, 200, 200] = values.as_slice() else {
            return None;
        };
        if ms <= last || ms > 15000 || !(1000..84000).contains(&temp) || cpu0 == 0 {
            return None;
        }
        last = ms;
        count += 1;
        cpu = cpu.checked_add(cpu0)?;
    }
    Some((count, cpu.checked_div(count as u64)? / 1000))
}

fn main() {
    let arg = env::args_os().nth(1).expect("lab85");
    let base = Path::new(&arg);
    let root = base.join("project");
    let outer = read(base, "project.log");
    assert_eq!(outer.matches("17 installed.sums").count(), 2);
    assert_eq!(outer.matches("stable_samples=5").count(), 4);
    assert_eq!(
        outer
            .lines()
            .filter(|l| l.ends_with(" session=146"))
            .count(),
        4
    );
    assert!(!outer.contains("dismissed_idle"));
    assert!(outer.lines().any(|l| l.split_ascii_whitespace().eq([
        "effective",
        "uclamp.max",
        ":",
        "640"
    ])));
    assert!(!outer.contains("stream failed"));
    for file in ["boot", "kernel", "final.sums", "probe.sums", "monitor.sums"] {
        assert_eq!(read(&root, file), read(&base.join("physical"), file));
    }
    let old = base.join("../lab84/trial");
    assert_eq!(read(&root, "project.sums"), read(&old, "project.sums"));
    let admissions = read(&root, "admission.log");
    let mut entries = admissions.lines();
    println!("driver\tabi\tmedian_us\tp95_us\tclock_samples\tmean_cpu0_mhz\tpeak_mC");
    for (driver, abi, sha) in [
        (
            "joint",
            32,
            "354b793319f8e15805f1b06adb9516c2c623d5572316c4036988a76752a857d6",
        ),
        (
            "private",
            32,
            "d614c5f3ce1e372538f84b39023ba9fe734c7c0d71d8a3aac4d4d0e45a61deef",
        ),
        (
            "private",
            64,
            "039434ef73fc119c38d2437e1279b1d24e3108275050ea3c8a235ad7a5972f3d",
        ),
        (
            "joint",
            64,
            "4fcaaa6cc47adaab671065f288cf4e850de4cdf190f68065058650b8e0ec6c4d",
        ),
    ] {
        let stage = format!("{driver}-{abi}");
        let path = root.join(&stage);
        let mut entry = entries.next().unwrap().split_ascii_whitespace();
        assert_eq!(entry.next().unwrap(), stage);
        let temp = entry
            .next()
            .unwrap()
            .strip_prefix("start_mC=")
            .unwrap()
            .parse::<u32>()
            .unwrap();
        assert!((1000..55000).contains(&temp));
        assert!(field(entry.next().unwrap(), "available_KiB=") > 3600000);
        assert!(entry.next().is_none());
        let original = old.join(format!("project-{abi}"));
        assert_eq!(read(&path, "shader.sums"), read(&original, "shader.sums"));
        let (dir, lib) = if driver == "joint" {
            ("mesa27-joint-v", "libvulkan_intel_hasvk.so")
        } else {
            ("grid83/graphics", "libcommand_hasvk27.so")
        };
        let sums = read(&root, "project.sums");
        let game = sums
            .lines()
            .find(|s| s.ends_with(&format!("  game{abi}")))
            .unwrap();
        assert_eq!(read(&path, "bin.sums"), format!("{game}\n{sha}  {lib}\n"));
        assert_eq!(read(&path, "exit.status").trim(), "0");
        let log = read(&path, "run.log");
        let reference = read(&original, "run.log");
        let hash = reference
            .lines()
            .find(|l| l.starts_with("PASS 200 frames,"))
            .unwrap()
            .split_once(" median_us ")
            .unwrap()
            .0;
        hardware::verify(
            &log,
            &format!("{dir}/lib{abi}/{lib}"),
            &[hash.to_string(), "layouts OPTIMAL".into()],
        )
        .unwrap();
        assert!(log.contains("high_events=0 max_events=0 oom=0"));
        assert!(!log.contains("HasVK grid:"));
        let peak = field(&log, "max_package_mC=");
        assert!((1000..84000).contains(&peak));
        assert!(field(&log, "fan_min_rpm=") >= 5800);
        assert_eq!(field(&log, "target_rpm="), 6199);
        assert!((1..=15000000).contains(&field(&log, "wall_us=")));
        let (samples, cpu) = clocks(&read(&path, "clocks.tsv")).unwrap();
        let mut results = log.lines().filter(|l| l.starts_with("PASS "));
        let result = results.next().unwrap();
        assert!(result.starts_with(hash));
        let (median, p95) = timing(result).unwrap();
        assert!(results.next().is_none());
        println!("{driver}\t{abi}\t{median:.3}\t{p95:.3}\t{samples}\t{cpu}\t{peak}");
    }
    assert_eq!(entries.next(), None);
}
#[test]
fn check_telemetry() {
    let header = "ms\tmC\tcpu0_khz\tcpu1_khz\tgt_act_mhz\tgt_req_mhz\n";
    let row = "38\t46000\t1899962\t1900107\t200\t200\n";
    assert_eq!(clocks(&format!("{header}{row}")), Some((1, 1899)));
    for bad in [
        String::new(),
        format!("{row}{row}"),
        row.replace("46000", "84000"),
        row.replace("200", "500"),
        row.replace("38", "15001"),
    ] {
        assert_eq!(clocks(&format!("{header}{bad}")), None);
    }
}
#[test]
fn reject_bad_measurements() {
    let prefix = "PASS hash a3c2b1aa51212b25 median_us ";
    assert_eq!(
        timing(&format!("{prefix}500 p95_us 570")),
        Some((500., 570.))
    );
    for bad in [
        "500",
        "0 p95_us 0",
        "500 p95_us 400",
        "NaN p95_us 1",
        "1 p95_us inf",
    ] {
        assert_eq!(timing(&format!("{prefix}{bad}")), None);
    }
}
