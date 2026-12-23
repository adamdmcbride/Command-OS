// SPDX-License-Identifier: MIT
//! Require complete, native Iris 5100 results for the six-stage private comparison.
#[path = "../iris67/cases.rs"]
#[allow(dead_code)]
mod cases;
#[path = "../iris86/hardware.rs"]
#[allow(dead_code)]
mod previous;
use previous::{clocks, digest, guard, number, read, timing};
use std::{env, path::Path};
const ORDER: [&str; 6] = [
    "game-32",
    "game-64",
    "cts832-32",
    "cts384-32",
    "cts384-64",
    "cts832-64",
];
const LIST: &str = include_str!("../iris83/matched/cases.txt");

#[path = "../iris87/hardware.rs"]
#[allow(dead_code)]
mod prior;
use prior::selected;
fn main() {
    let dir = env::args_os().nth(1).expect("lab88");
    let lab = Path::new(&dir);
    let small = env::args().nth(2).is_some_and(|arg| {
        assert_eq!(arg, "--small");
        true
    });
    let order = if small {
        [
            "joint-32",
            "game-32",
            "game-64",
            "joint-64",
            "cts128-32",
            "cts128-64",
        ]
    } else {
        ORDER
    };
    let run = lab.join(if small { "small" } else { "" });
    let root = run.join("physical");
    let old = lab.join("../lab86/physical");
    let outer = read(&run, "physical.log");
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
    let drivers = read(&root, "final.sums");
    println!("stage\tmedian_us\tp95_us\ttimeline_us\twall_us\tpeak_bytes\tpeak_mC\tgt_min\tgt_max\tcpu0_MHz\tsamples");
    for stage in order {
        let (mode, abi) = stage.rsplit_once('-').unwrap();
        let path = root.join(stage);
        let line = admission.next().unwrap();
        assert_eq!(line.split_ascii_whitespace().next(), Some(stage));
        assert!((1000..55000).contains(&number(line, "start_mC=")));
        assert!(number(line, "available_KiB=") > 3600000);
        assert_eq!(read(&path, "empty").trim(), "0");
        assert_eq!(read(&path, "exit.status").trim(), "0");
        let joint = old.join(format!("joint-{abi}"));
        assert_eq!(read(&path, "shader.sums"), read(&joint, "shader.sums"));
        let log = read(&path, "run.log");
        let is_cts = mode.starts_with("cts");
        assert_eq!(
            read(&path, "settings").trim(),
            match mode {
                "joint" => "0 0",
                "game" if small => "128 0",
                "cts128" => "128 1",
                "game" => "384 0",
                "cts832" => "832 1",
                "cts384" => "384 1",
                _ => unreachable!(),
            }
        );
        assert_eq!(log.contains("hsw_span anv_CreateComputePipelines "), is_cts);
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
                read(&joint, "bin.sums").lines().next().unwrap().to_owned()
            };
            let sha = digest(&drivers, &format!("hasvk{abi}.so"));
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
        } else {
            assert!(log.contains("layouts OPTIMAL"));
            let (m, p) = timing(&log, abi).unwrap();
            format!("{m:.3}\t{p:.3}\tNA")
        };
        let (n, lo, hi, cpu) = clocks(&read(&path, "clocks.tsv"), limit).unwrap();
        let bytes = number(&log, "peak_bytes=");
        assert!((1..2100 * 1024 * 1024).contains(&bytes));
        println!("{stage}\t{data}\t{wall}\t{bytes}\t{peak}\t{lo}\t{hi}\t{cpu}\t{n}");
    }
    assert!(admission.next().is_none());
}
