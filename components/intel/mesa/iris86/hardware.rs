// SPDX-License-Identifier: MIT
//! Audit the isolated mixed-fill and Project 4 comparison.
#[allow(dead_code)]
#[path = "../iris68/verify.rs"]
pub(crate) mod guard;
use std::{env, fs, path::Path};

const ORDER: [&str; 10] = [
    "mixed-off-32",
    "mixed-on-32",
    "mixed-off-64",
    "mixed-on-64",
    "joint-32",
    "off-32",
    "on-32",
    "on-64",
    "off-64",
    "joint-64",
];

pub(crate) fn read(root: &Path, file: &str) -> String {
    let p = root.join(file);
    fs::read_to_string(&p).unwrap_or_else(|e| panic!("{}: {e}", p.display()))
}
pub(crate) fn number(log: &str, key: &str) -> u64 {
    let mut fields = log
        .split_ascii_whitespace()
        .filter_map(|v| v.strip_prefix(key));
    let n = fields.next().unwrap_or_else(|| panic!("missing {key}"));
    assert!(fields.next().is_none(), "duplicate {key}");
    n.parse().unwrap()
}
pub(crate) fn timing(log: &str, abi: &str) -> Option<(f64, f64)> {
    let fma = if abi == "64" { 240 } else { 0 };
    let prefix=format!("PASS 200 frames, 13107200 pixels, 13107200 fill words, FMA differences {fma} hash a3c2b1aa51212b25 median_us ");
    let mut pass = log.lines().filter(|s| s.starts_with("PASS "));
    let (median, p95) = pass.next()?.strip_prefix(&prefix)?.split_once(" p95_us ")?;
    let (m, p) = (median.parse::<f64>().ok()?, p95.parse::<f64>().ok()?);
    (pass.next().is_none() && m > 0. && m <= p && p.is_finite()).then_some((m, p))
}
pub(crate) fn mixed(log: &str) -> bool {
    log.lines()
        .filter(|s| s.starts_with("fill_words=") || s.starts_with("PASS "))
        .eq([
            "fill_words=1048576 mismatches=0",
            "PASS mixed fills 512 regions 24 submits",
        ])
}
pub(crate) fn clocks(data: &str, limit_ms: u64) -> Option<(usize, u64, u64, u64)> {
    let mut it = data.lines();
    if it.next()? != "ms\tmC\tcpu0_khz\tcpu1_khz\tgt_act_mhz\tgt_req_mhz" {
        return None;
    }
    let (mut lo, mut hi, mut cpu, mut last, mut n) = (u64::MAX, 0, 0u64, 0, 0usize);
    for line in it {
        let row = line
            .split('\t')
            .map(str::parse::<u64>)
            .collect::<Result<Vec<_>, _>>()
            .ok()?;
        let &[ms, t, c, _, gpu, req] = row.as_slice() else {
            return None;
        };
        if ms <= last
            || ms > limit_ms
            || !(1000..84000).contains(&t)
            || c == 0
            || gpu > 1100
            || req > 1100
        {
            return None;
        }
        lo = lo.min(gpu);
        hi = hi.max(gpu);
        cpu = cpu.checked_add(c)?;
        last = ms;
        n += 1;
    }
    Some((n, lo, hi, cpu.checked_div(n as u64)? / 1000))
}
pub(crate) fn digest<'a>(manifest: &'a str, file: &str) -> &'a str {
    let mut found = manifest
        .lines()
        .filter_map(|s| s.split_once("  "))
        .filter(|(_, name)| *name == file);
    let value = found.next().unwrap().0;
    assert_eq!(value.len(), 64);
    assert!(found.next().is_none());
    value
}
fn main() {
    let dir = env::args_os().nth(1).expect("lab86 directory");
    let lab = Path::new(&dir);
    let root = lab.join("physical");
    let old = lab.join("../lab85/project");
    let outer = read(lab, "physical.log");
    assert_eq!(outer.matches("17 installed.sums").count(), 2);
    assert_eq!(outer.matches("stable_samples=5").count(), ORDER.len());
    assert_eq!(
        outer
            .lines()
            .filter(|l| l.ends_with(" session=146"))
            .count(),
        ORDER.len()
    );
    assert!(!outer.contains("dismissed_idle") && !outer.contains("stream failed"));
    assert!(read(&root, "clamp")
        .lines()
        .any(|l| l
            .split_ascii_whitespace()
            .eq(["effective", "uclamp.max", ":", "640"])));
    for f in ["boot", "kernel", "project.sums", "monitor.sums"] {
        assert_eq!(read(&root, f), read(&old, f))
    }
    for f in ["final.sums", "probe.sums"] {
        assert_eq!(read(&root, f), read(&lab.join("kit"), f))
    }
    let admissions = read(&root, "admission.log");
    let mut entries = admissions.lines();
    let drivers = read(&lab.join("offline"), "driver.sums");
    let mixed_bins = read(&lab.join("offline"), "mixed.sums");
    let games = read(&root, "project.sums");
    println!("stage\tmedian_us\tp95_us\twall_us\tpeak_mC\tsamples\tgt_min\tgt_max\tcpu0_mean_MHz");
    for stage in ORDER {
        let (mode, abi) = stage.rsplit_once('-').unwrap();
        let path = root.join(stage);
        let a = entries.next().unwrap();
        assert_eq!(a.split_ascii_whitespace().next(), Some(stage));
        assert!((1000..55000).contains(&number(a, "start_mC=")));
        assert!(number(a, "available_KiB=") > 3600000);
        let reuse = mode == "joint" || mode.ends_with("on");
        assert_eq!(read(&path, "reuse").trim(), if reuse { "1" } else { "0" });
        assert_eq!(read(&path, "exit.status").trim(), "0");
        let reference = old.join(format!("joint-{abi}"));
        assert_eq!(read(&path, "shader.sums"), read(&reference, "shader.sums"));
        let (directory, lib) = if mode == "joint" {
            assert_eq!(read(&path, "bin.sums"), read(&reference, "bin.sums"));
            ("mesa27-joint-v", "libvulkan_intel_hasvk.so")
        } else {
            let (exe, manifest) = if mode.starts_with("mixed") {
                ("mixed", &mixed_bins)
            } else {
                ("game", &games)
            };
            let app = format!("{exe}{abi}");
            let lib = "libcommand_hasvk27.so";
            assert_eq!(
                read(&path, "bin.sums"),
                format!(
                    "{}  {app}\n{}  {lib}\n",
                    digest(manifest, &app),
                    digest(&drivers, &format!("fill{abi}.so"))
                )
            );
            ("grid83/graphics", lib)
        };
        let log = read(&path, "run.log");
        guard::verify(
            &log,
            &format!("{directory}/lib{abi}/{lib}"),
            &["PASS".into()],
        )
        .unwrap();
        assert!(!log.contains("HasVK grid:") && log.contains("high_events=0 max_events=0 oom=0"));
        let peak = number(&log, "max_package_mC=");
        let wall = number(&log, "wall_us=");
        assert!((1000..84000).contains(&peak) && (1..=15000000).contains(&wall));
        assert!(number(&log, "fan_min_rpm=") >= 5800 && number(&log, "target_rpm=") == 6199);
        let time = if mode.starts_with("mixed") {
            assert!(mixed(&log));
            "NA\tNA".to_owned()
        } else {
            assert!(log.contains("layouts OPTIMAL"));
            let (m, p) = timing(&log, abi).unwrap();
            format!("{m:.3}\t{p:.3}")
        };
        let (samples, lo, hi, cpu) = clocks(&read(&path, "clocks.tsv"), 15000).unwrap();
        println!("{stage}\t{time}\t{wall}\t{peak}\t{samples}\t{lo}\t{hi}\t{cpu}");
    }
    assert!(entries.next().is_none());
}
#[test]
fn reject_incomplete_or_invalid_clock_traces() {
    let header = "ms\tmC\tcpu0_khz\tcpu1_khz\tgt_act_mhz\tgt_req_mhz\n";
    let first = "38\t47000\t1900000\t1900000\t200\t200\n";
    let second = "41\t50000\t2100000\t1700000\t500\t600\n";
    let trace = format!("{header}{first}{second}");
    assert_eq!(clocks(&trace, 15000), Some((2, 200, 500, 2000)));
    for bad in [
        header.to_string(),
        trace.replace("41\t", "38\t"),
        trace.replace("47000", "84000"),
        trace.replace("1900000", "-1"),
        trace.replace("600", "1200"),
        trace.replace("41\t", "15001\t"),
    ] {
        assert_eq!(clocks(&bad, 15000), None);
    }
}
#[test]
fn reject_missing_or_duplicate_binaries() {
    let manifest = format!("{}  fill32.so\n", "a".repeat(64));
    assert!(std::panic::catch_unwind(|| digest(&manifest, "fill64.so")).is_err());
    let doubled = manifest.repeat(2);
    assert!(std::panic::catch_unwind(|| digest(&doubled, "fill32.so")).is_err());
}
#[test]
fn reject_noop_and_partial() {
    let ok = "fill_words=1048576 mismatches=0\nPASS mixed fills 512 regions 24 submits\n";
    assert!(mixed(ok));
    for bad in [
        ok.replace("=0", "=243520"),
        ok.replace("24", "23"),
        ok.repeat(2),
        ok.replace("PASS", "FAIL"),
    ] {
        assert!(!mixed(&bad));
    }
}
#[test]
fn reject_changed_pixel_results() {
    let ok="PASS 200 frames, 13107200 pixels, 13107200 fill words, FMA differences 0 hash a3c2b1aa51212b25 median_us 400 p95_us 550\n";
    assert_eq!(timing(ok, "32"), Some((400., 550.)));
    assert!(timing(ok, "64").is_none());
    for bad in [
        ok.replace("400", "600"),
        ok.replace("550", "inf"),
        ok.repeat(2),
        ok.replace("a3c2", "abcd"),
    ] {
        assert!(timing(&bad, "32").is_none());
    }
}
