// SPDX-License-Identifier: MIT
//! Require complete, native Iris 5100 results for the ten-stage private comparison.
#[path = "../iris67/cases.rs"]
#[allow(dead_code)]
mod cases;
#[path = "../iris86/hardware.rs"]
#[allow(dead_code)]
mod previous;
use previous::{clocks, digest, guard, mixed, number, read, timing};
use std::{env, path::Path};
const ORDER: [&str; 10] = [
    "mixed-on-32",
    "mixed-on-64",
    "joint-32",
    "off-32",
    "on-32",
    "on-64",
    "off-64",
    "joint-64",
    "cts-on-32",
    "cts-on-64",
];
const LIST: &str = include_str!("../iris83/matched/cases.txt");

pub(crate) fn selected(qpa: &str) -> Result<u64, String> {
    let results = cases::verify(LIST, qpa)?;
    let pass = results.values().filter(|s| *s == "Pass").count();
    let skip = results.values().filter(|s| *s == "NotSupported").count();
    if results.len() != 24 || pass != 24 {
        return Err(format!(
            "pass={pass} unsupported={skip} other={}",
            results.len() - pass - skip
        ));
    }
    if !qpa.contains(
        "#sessionInfo releaseName vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538\n",
    ) || !qpa.contains("#sessionInfo vendorID 0x8086\n")
        || !qpa.contains("#sessionInfo deviceID 0xa2e\n")
        || !qpa.lines().any(|s| s == "#endSession")
    {
        return Err("unexpected device, version or end marker".into());
    }
    let id = LIST
        .lines()
        .find(|l| l.contains(".timeline_semaphore."))
        .unwrap();
    let start = format!("#beginTestCaseResult {id}");
    let mut times = qpa
        .lines()
        .skip_while(|s| *s != start)
        .take_while(|s| *s != "#endTestCaseResult")
        .filter(|l| l.contains("Name=\"TestDuration\""))
        .filter_map(|l| {
            l.split_once("Unit=\"us\">")?
                .1
                .strip_suffix("</Number>")?
                .parse::<u64>()
                .ok()
        });
    match (times.next(), times.next()) {
        (Some(n), None) if n > 0 => Ok(n),
        _ => Err("invalid timeline duration".into()),
    }
}
fn main() {
    let dir = env::args_os().nth(1).expect("lab87");
    let lab = Path::new(&dir);
    let root = lab.join("physical");
    let old = lab.join("../lab86/physical");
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
    for file in ["boot", "kernel", "project.sums", "monitor.sums", "clamp"] {
        assert_eq!(read(&root, file), read(&old, file));
    }
    assert_eq!(
        read(&root, "amber.sums"),
        read(&lab.join("../lab85/physical"), "amber.sums")
    );
    for file in ["probe.sums", "final.sums"] {
        assert_eq!(read(&root, file), read(&lab.join("kit"), file));
    }
    let stages = read(&root, "admission.log");
    let mut admission = stages.lines();
    let drivers = read(&lab.join("offline"), "sources.sha");
    println!("stage\tmedian_us\tp95_us\ttimeline_us\twall_us\tpeak_mC\tgt_min\tgt_max\tcpu0_MHz\tsamples");
    for stage in ORDER {
        let (mode, abi) = stage.rsplit_once('-').unwrap();
        let path = root.join(stage);
        let line = admission.next().unwrap();
        assert_eq!(line.split_ascii_whitespace().next(), Some(stage));
        assert!((1000..55000).contains(&number(line, "start_mC=")));
        assert!(number(line, "available_KiB=") > 3600000);
        assert_eq!(
            read(&path, "empty").trim(),
            if mode.ends_with("on") { "1" } else { "0" }
        );
        assert_eq!(read(&path, "exit.status").trim(), "0");
        let joint = old.join(format!("joint-{abi}"));
        assert_eq!(read(&path, "shader.sums"), read(&joint, "shader.sums"));
        let log = read(&path, "run.log");
        let is_cts = mode == "cts-on";
        let library = if mode == "joint" {
            assert_eq!(read(&path, "bin.sums"), read(&joint, "bin.sums"));
            format!("mesa27-joint-v/lib{abi}/libvulkan_intel_hasvk.so")
        } else {
            let app = if is_cts {
                if abi == "32" {
                    "d7f3339d0393f3bd3ada28c32f9a07f6d9bff9529618ab0c4b57ccc1d0faacc9  deqp-vk"
                        .to_owned()
                } else {
                    "2c31af8442b5ccfe35c9ee9f977bfcb864eab8db2aeeff000dc4e8c870de4d9e  deqp-vk"
                        .to_owned()
                }
            } else {
                read(&old.join(stage), "bin.sums")
                    .lines()
                    .next()
                    .unwrap()
                    .to_owned()
            };
            let sha = digest(&drivers, &format!("compact{abi}.so"));
            assert_eq!(
                read(&path, "bin.sums"),
                format!("{app}\n{sha}  libcommand_hasvk27.so\n")
            );
            format!("grid83/graphics/lib{abi}/libcommand_hasvk27.so")
        };
        let required = if is_cts { "Passed: 24/24" } else { "PASS" };
        guard::verify(&log, &library, &[required.to_string()]).unwrap();
        assert!(!log.contains("HasVK grid:") && log.contains("high_events=0 max_events=0 oom=0"));
        let peak = number(&log, "max_package_mC=");
        let wall = number(&log, "wall_us=");
        let limit = if is_cts { 90000 } else { 15000 };
        assert!((1000..84000).contains(&peak) && (1..=1000 * limit).contains(&wall));
        assert!(number(&log, "fan_min_rpm=") >= 5800 && number(&log, "target_rpm=") == 6199);
        let data = if is_cts {
            assert_eq!(read(&path, "list.txt"), LIST);
            let us = selected(&read(&path, "results.qpa")).unwrap();
            format!("NA\tNA\t{us}")
        } else if mode == "mixed-on" {
            assert!(mixed(&log));
            "NA\tNA\tNA".into()
        } else {
            assert!(log.contains("layouts OPTIMAL"));
            let (m, p) = timing(&log, abi).unwrap();
            format!("{m:.3}\t{p:.3}\tNA")
        };
        let (n, lo, hi, cpu) = clocks(&read(&path, "clocks.tsv"), limit).unwrap();
        println!("{stage}\t{data}\t{wall}\t{peak}\t{lo}\t{hi}\t{cpu}\t{n}");
    }
    assert!(admission.next().is_none());
}
#[test]
fn reject_truncated_or_unsupported_set() {
    let mut qpa=String::from("#sessionInfo releaseName vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538\n#sessionInfo vendorID 0x8086\n#sessionInfo deviceID 0xa2e\n#beginSession\n");
    for id in LIST.lines() {
        qpa.push_str(&format!("#beginTestCaseResult {id}\n<Number Name=\"TestDuration\" Unit=\"us\">100</Number>\n<Result StatusCode=\"Pass\">OK</Result>\n#endTestCaseResult\n"));
    }
    assert!(selected(&qpa).is_err());
    qpa.push_str("#endSession\n");
    assert_eq!(selected(&qpa), Ok(100));
    assert_eq!(
        selected(&qpa.replacen("Pass", "NotSupported", 1)).unwrap_err(),
        "pass=23 unsupported=1 other=0"
    );
    assert!(selected(&qpa.replace("0xa2e", "0x0")).is_err());
}
