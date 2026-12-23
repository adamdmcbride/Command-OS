// SPDX-License-Identifier: MIT
//! Check private receipts. Keep workload, host, and actual CTS results separate.
#[path = "../iris72/check.rs"]
#[allow(dead_code)]
mod prior;
use std::{env, fs, path::Path};
fn text(p: &Path, n: &str) -> String {
    fs::read_to_string(p.join(n)).unwrap_or_else(|e| panic!("{n} {e}"))
}
fn one(s: &str, line: &str) {
    assert_eq!(s.lines().filter(|&l| l == line).count(), 1, "{line}");
}
fn active(p: &Path, abi: u32) {
    let run = p.join(format!("active/full-{abi}"));
    let log = text(&run, "run.log");
    let driver = format!("grid83/graphics/lib{abi}/libcommand_hasvk27.so");
    assert_eq!(text(&run, "exit.status").trim(), "0");
    let pass=format!("PASS stream abi={abi} calls=1 submits=128 checked=1073741824 peak=167772160 input=17179869184 output=4294967296");
    prior::hardware::verify(&log, &driver, &[pass.clone()]).unwrap();
    one(&log, &pass);
    one(&log, "HasVK grid: bounded by both runtime arrays");
    let hist = log
        .lines()
        .filter_map(|s| s.strip_prefix("state_count="))
        .collect::<Vec<_>>();
    assert_eq!(hist, ["268417912", "268427339", "268424610", "268471963"]);
    assert!(log.contains("target_rpm=6199") && log.contains("level=15 map_bytes=268435712"));
    assert_eq!(text(p, "active/run.sums"), text(p, "run.sums"));
    let sums = text(p, "../lab82/run.sums");
    for name in [format!("hasvk{abi}.so"), "15.spv".into()] {
        let line = sums
            .lines()
            .find(|l| l.ends_with(&format!("  {name}")))
            .unwrap();
        one(&text(p, "run.sums"), line);
        one(&text(p, "final.sums"), line);
    }
    println!("{abi}-bit active map using two-state ray flags verified.");
}
fn offline(p: &Path) {
    for name in ["x86.log", "native.log"] {
        one(
            &text(p, name),
            "PASS blocks evicted=39 restored=39 random=3145757",
        );
    }
    one(&text(p,"scale.log"),"PASS scale peak=290810883 written=47244640256 read=51539607552 evicted=45056 restored=49152");
    one(&text(p,"decode.log"),"PASS CPU cells=1073741824 states=268417912,268427339,268424610,268471963 miss=268417912 candidate=536896573 opaque=268427339");
    for name in ["vm.log", "integrated.log"] {
        let vm = text(p, name);
        one(&vm, "PASS heap bytes=1073741824 sum=2251799780130816");
        one(&vm, "VERIFIED");
        one(&vm, "END=0");
        assert!(vm.contains("volume rc=0") && !vm.contains("store error"));
        if name == "integrated.log" {
            one(&vm, "PASS adapter unit abi=64 order=CPWDF");
        }
    }
    for abi in [64, 32] {
        let unit = text(p, &format!("unit{abi}.log"));
        one(&unit, &format!("PASS adapter unit abi={abi} order=CPWDF"));
        let map = text(p, &format!("map{abi}.log"));
        one(
            &map,
            &format!("PASS mapped abi={abi} bytes=17179869184,4294967296 end_checks=2"),
        );
        let record = text(p, &format!("record{abi}.log"));
        assert_eq!(
            record
                .matches("HasVK grid: bounded by both runtime arrays")
                .count(),
            2
        );
        assert!(record.contains("returned -7") && !record.contains("PASS standard"));
    }
    println!(
        "M5 host capacity, VM, unit, mapping and compiler checks passed. GPU execution excluded."
    );
}
fn hardware(run: &Path, abi: u32, marker: &str) -> String {
    assert_eq!(text(run, "exit.status").trim(), "0");
    let log = text(run, "run.log");
    prior::hardware::verify(
        &log,
        &format!("grid83/graphics/lib{abi}/libcommand_hasvk27.so"),
        &[marker.to_owned()],
    )
    .unwrap();
    assert!(log.contains("target_rpm=6199"));
    log
}
fn original(p: &Path, dir: &str, abi: u32, level: u32) {
    let run = p.join(dir).join(format!("level{level}-{abi}"));
    let list = text(&run, "list.txt");
    assert_eq!(
        list.trim(),
        prior::TARGET
            .replace("level_15", &format!("level_{level}"))
            .trim()
    );
    let qpa = text(&run, "results.qpa");
    assert_eq!(
        prior::cases::verify(&list, &qpa).unwrap()[list.trim()],
        "Pass"
    );
    let old = p.join(format!("../lab82/regression/level13-{abi}"));
    assert_eq!(text(&run, "bin.sums"), text(&old, "bin.sums"));
    let log = hardware(&run, abi, "Passed: 1/1 (100.0%)");
    assert_eq!(
        log.matches("HasVK grid: bounded by both runtime arrays")
            .count(),
        2
    );
    assert!(log.contains("vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538"));
    if level >= 14 {
        let before = text(p, &format!("large/level{level}-64/results.qpa"));
        let shader = prior::shader(&qpa).unwrap();
        assert_eq!(shader, prior::shader(&before).unwrap());
        let source = |s: &str| {
            let (_, tail) = s.split_once("<ShaderSource>").unwrap();
            let (body, rest) = tail.split_once("</ShaderSource>").unwrap();
            assert!(!body.is_empty() && !rest.contains("<ShaderSource>"));
            body.to_owned()
        };
        assert_eq!(source(&qpa), source(&before));
        assert_eq!(
            prior::sizes(level, shader).unwrap(),
            (16u64 << (2 * level), 4u64 << (2 * level))
        );
    } else {
        let previous = text(
            p,
            &format!("../lab82/regression/level{level}-{abi}/results.qpa"),
        );
        assert_eq!(
            prior::shader(&qpa).unwrap(),
            prior::shader(&previous).unwrap()
        );
    }
    let count = 1u64 << (level * 2);
    for n in [count * 16, count * 4] {
        one(&log, &format!("iris83 allocation={n}"));
    }
    one(
        &log,
        &format!(
            "iris83 completed={count} submissions={} peak=20971520 lanes=1024",
            count >> 20
        ),
    );
    if level >= 14 {
        let volume = text(&run, "volume.log");
        assert!(!volume.contains("store error") && volume.contains("volume rc=0"));
        assert!(log.contains(&format!("linear heap bytes={}", count * 16)));
    }
    println!("Original level {level} passed on {abi}-bit.");
}
fn kit(p: &Path, dir: &str) {
    assert_eq!(text(p, "final.sums"), text(&p.join(dir), "final.sums"));
    let receipt = text(p, &format!("{dir}.log"));
    assert_eq!(
        receipt
            .lines()
            .filter(|&l| l == "17 installed.sums")
            .count(),
        2
    );
    for row in text(p, "final.sums").lines() {
        let (_, name) = row.split_once("  ").unwrap();
        one(&receipt, &format!("{name}: OK"));
    }
}
fn allocation_history(p: &Path) {
    kit(p, "large");
    original(p, "large", 64, 14);
    let dir = p.join("large/level15-64");
    let list = text(&dir, "list.txt");
    assert_eq!(list.trim(), prior::TARGET.trim());
    assert_eq!(text(&dir, "exit.status").trim(), "1");
    assert_eq!(text(&dir, "bin.sums"), text(p, "large/level14-64/bin.sums"));
    let qpa = text(&dir, "results.qpa");
    let before = prior::shader(&qpa).unwrap();
    assert_eq!(prior::sizes(15, before).unwrap(), (16u64 << 30, 4u64 << 30));
    one(before, "%22 = OpConstant %6 1073741824");
    assert!(
        qpa.contains("<Result StatusCode=\"ResourceError\">vk.allocateMemory(")
            && qpa.contains("VK_ERROR_OUT_OF_DEVICE_MEMORY")
            && qpa.contains("#endSession")
    );
    assert_eq!(qpa.matches("<Result StatusCode=").count(), 1);
    let run = text(&dir, "run.log");
    assert!(
        run.contains("loaded=1 lvp=0 gl=0")
            && run.contains("exit=1 timed_stop=0 killed=0")
            && run.contains("thermal_stop=0")
    );
    assert!(!run.contains("iris83 allocation=") && !run.contains("iris83 completed="));
    one(
        &text(&dir, "volume.log"),
        "volume rc=0 compressed_peak=0 read=0 written=0 evicted=0 restored=0",
    );
    for abi in [32, 64] {
        for mib in [768, 832, 1024] {
            let record = text(p, &format!("arena{abi}-{mib}.log"));
            one(&record, "address request 2 bytes=268435616 usage=1179648");
            if mib == 768 {
                assert!(record.contains("returned -2") && !record.contains("bound 2 "));
                one(&record, "exit=1");
            } else {
                assert!(record.contains("bound 2 "));
                one(
                    &record,
                    &format!("PASS mapped abi={abi} bytes=17179869184,4294967296 end_checks=2"),
                );
                one(&record, "exit=0");
            }
        }
    }
    println!("Original 64-bit level 15 failed allocation at 768 MiB. Verified separate offline allocation replays at 832 and 1024 MiB.");
}
fn storage_ok(log: &str, rays: u64) -> bool {
    let mut rows = log.lines();
    if rows.next() != Some("ready writeback=1") {
        return false;
    }
    let Some(summary) = rows.next().and_then(|s| s.strip_prefix("volume rc=0 ")) else {
        return false;
    };
    let mut fields = summary.split_ascii_whitespace();
    for (key, min) in [
        ("compressed_peak=", 1),
        ("read=", 16 * rays),
        ("written=", 16 * rays),
        ("evicted=", 1),
        ("restored=", 1),
    ] {
        let value = fields
            .next()
            .and_then(|s| s.strip_prefix(key))
            .and_then(|n| n.parse::<u64>().ok());
        if !matches!(value, Some(n) if n >= min) {
            return false;
        }
    }
    fields.next().is_none() && rows.next().is_none()
}

fn giant(p: &Path) {
    kit(p, "giant");
    let dir = p.join("giant");
    one(&text(&dir, "arena"), "1024");
    let kernel = text(&dir, "kernel");
    assert_eq!(kernel.trim(), "7.4.0-rc7-command-hsw14");
    assert_eq!(text(&dir, "boot"), text(p, "quick14/boot"));
    let admission = text(&dir, "admission.log");
    let stages = ["project-64", "project-32", "level14-64", "level15-64"];
    assert_eq!(admission.lines().count(), stages.len());
    for (stage, entry) in stages.into_iter().zip(admission.lines()) {
        let (temp, available) = entry
            .strip_prefix(&format!("{stage} start_mC="))
            .unwrap()
            .split_once(" available_KiB=")
            .unwrap();
        assert!((1000..55000).contains(&temp.parse::<u32>().unwrap()));
        let min_kib = if stage.starts_with("level") {
            4900000
        } else {
            3600000
        };
        assert!(available.parse::<u32>().unwrap() > min_kib);
        let log = text(&dir.join(stage), "run.log");
        let value = |field: &str| {
            log.split_ascii_whitespace()
                .find_map(|s| s.strip_prefix(field))
                .unwrap()
                .parse::<u32>()
                .unwrap()
        };
        assert!((1000..84000).contains(&value("max_package_mC=")));
        assert!(value("fan_min_rpm=") >= 5800);
    }
    let receipt = text(p, "giant.log");
    assert_eq!(text(&dir, "monitor.sums"), text(p, "cool/monitor.sums"));
    for marker in [
        "watch1024.cpp: OK",
        "watch1024: OK",
        "PASS normal sample plus seven stop cases",
    ] {
        one(&receipt, marker);
    }
    assert_eq!(text(&dir, "project.sums"), text(p, "standard/project.sums"));
    for b in [64, 32] {
        let frame = dir.join(format!("project-{b}"));
        let log = hardware(&frame, b, "hash a3c2b1aa51212b25");
        assert!(log.contains("PASS 200 frames, 13107200 pixels") && !log.contains("HasVK grid:"));
        assert_eq!(
            text(&frame, "shader.sums"),
            text(p, &format!("standard/project-{b}/shader.sums"))
        );
    }
    for level in [14, 15] {
        original(p, "giant", 64, level);
        let run = dir.join(format!("level{level}-64"));
        assert_eq!(text(&run, "volume.status").trim(), "detached");
        assert!(storage_ok(&text(&run, "volume.log"), 1u64 << (2 * level)));
    }
    println!(
        "Verified 1024 MiB on {} with Project 4 and both original large cases.",
        kernel.trim()
    );
}

#[test]
fn require_clean_backing_and_large_transfers() {
    let ok = "ready writeback=1\nvolume rc=0 compressed_peak=61141574 read=24520421376 written=14114471936 evicted=13323 restored=13323\n";
    assert!(storage_ok(ok, 1 << 28));
    assert!(!storage_ok(ok, 1 << 30));
    for invalid in [
        ok.replace("rc=0", "rc=1"),
        ok.replace("restored=13323", "restored=0"),
        format!("{ok}store error\n"),
        ok.repeat(2),
        ok.replace("read=", "offset="),
    ] {
        assert!(!storage_ok(&invalid, 1 << 28));
    }
}

fn main() {
    let arg = env::args().collect::<Vec<_>>();
    let p = Path::new(&arg[1]);
    offline(p);
    for b in [64, 32] {
        active(p, b);
    }
    match arg.get(2).map(|s| s.as_str()) {
        None | Some("standard") => {
            kit(p, "standard");
            for b in [64, 32] {
                let log = hardware(
                    &p.join(format!("standard/states-{b}")),
                    b,
                    &format!("PASS standard abi={b} checked=1048613"),
                );
                one(
                    &log,
                    "iris83 completed=1048613 submissions=2 peak=20971520 lanes=1024",
                );
                one(&log,&format!("PASS standard abi={b} checked=1048613 states=263333,261846,261489,261945 guards=2 tail=37"));
                one(
                    &log,
                    &format!("PASS mapped abi={b} bytes=34359738368,17179869184 end_checks=2"),
                );
                let frames = hardware(
                    &p.join(format!("standard/project-{b}")),
                    b,
                    "hash a3c2b1aa51212b25",
                );
                assert!(
                    frames.contains("PASS 200 frames, 13107200 pixels")
                        && !frames.contains("HasVK grid:")
                );
                assert_eq!(
                    text(p, &format!("standard/project-{b}/shader.sums")),
                    text(p, &format!("../lab82/regression/project-{b}/shader.sums"))
                );
                println!("{b}-bit standard dispatch and Project 4 verified.");
                for level in [12, 13] {
                    original(p, "standard", b, level);
                }
            }
            if arg.len() == 2 {
                allocation_history(p);
                giant(p);
            }
        }
        Some("large") => {
            kit(p, "large");
            for level in [14, 15] {
                original(p, "large", 64, level);
            }
        }
        Some("giant") => {
            allocation_history(p);
            giant(p);
        }
        _ => panic!("expected evidence directory and optional standard, large or giant"),
    }
}
