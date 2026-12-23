// SPDX-License-Identifier: MIT
//! Audit hardware runs separately from emulation and the independent host.
#[path = "../iris72/check.rs"]
#[allow(dead_code)]
mod prior;
use std::{fs, path::Path};
const LIST: &str = include_str!("../iris83/matched/cases.txt");
fn read(p: &Path, n: &str) -> String {
    fs::read_to_string(p.join(n)).unwrap_or_else(|e| panic!("{} {n} {e}", p.display()))
}
fn value(s: &str, k: &str) -> i64 {
    let mut v = s.split_ascii_whitespace().filter_map(|x| x.strip_prefix(k));
    let number = v
        .next()
        .unwrap_or_else(|| panic!("missing {k}"))
        .parse()
        .unwrap();
    assert!(v.next().is_none(), "duplicate {k}");
    number
}
fn duration(qpa: &str) -> Option<u64> {
    let case = LIST
        .lines()
        .find(|x| x.contains("timeline_semaphore."))
        .unwrap();
    let begin = format!("#beginTestCaseResult {case}\n");
    let (_, rest) = qpa.split_once(&begin)?;
    let (body, _) = rest.split_once("#endTestCaseResult")?;
    let mut times = body.lines().filter(|l| l.contains("Name=\"TestDuration\""));
    let (_, end) = times.next()?.split_once("Unit=\"us\">")?;
    if times.next().is_some() {
        return None;
    }
    end.strip_suffix("</Number>")?.parse().ok()
}
fn hardware(p: &Path, abi: u32, expected: &str) -> String {
    let run = read(p, "run.log");
    assert_eq!(read(p, "exit.status").trim(), "0");
    prior::hardware::verify(
        &run,
        &format!("grid83/graphics/lib{abi}/libcommand_hasvk27.so"),
        &[expected.into()],
    )
    .unwrap();
    assert!(value(&run, "fan_min_rpm=") >= 5800 && value(&run, "max_package_mC=") < 84000);
    assert_eq!(value(&run, "oom="), 0);
    assert!(value(&run, "wall_us=") > 0 && value(&run, "child_user_us=") > 0);
    run
}
fn main() {
    let path = std::env::args_os().nth(1).expect("lab84 path");
    let p = Path::new(&path);
    for b in [32, 64] {
        assert_eq!(
            read(p, &format!("routing_test{b}.log")).trim(),
            format!("PASS routing abi={b} windows=1024 output_markers=2048 order=CPWDF")
        );
        let sparse = read(p, &format!("sparse{b}.log"));
        assert!(sparse.contains(&format!(
            "PASS sparse abi={b} distinct_windows=1280 markers=2560"
        )));
        for boundary in [
            "windows=1024 bytes=17179869184",
            "windows=256 bytes=4294967296",
        ] {
            assert_eq!(sparse.matches(boundary).count(), 2);
        }
        assert_eq!(
            read(p, &format!("unit{b}.log")).trim(),
            format!(
                "PASS windows abi={b} input=17179869184 output=4294967296 peak=16777216 tail=37"
            )
        );
        assert!(read(p, &format!("map{b}.log")).contains(&format!(
            "PASS mapped abi={b} bytes=17179869184,4294967296 end_checks=2"
        )));
        assert_eq!(
            read(p, &format!("adapter_test{b}.log")).trim(),
            format!("PASS adapter unit abi={b} order=CPWDF")
        );
        let cache = read(p, &format!("drain_test{b}.log"));
        assert!(cache.starts_with(&format!("PASS data abi={b} bytes_per_arm=134217728 ")));
        assert_eq!(
            value(&cache, "resident_before=") * value(&cache, "page_bytes="),
            134217728
        );
        assert_eq!(value(&cache, "resident_after="), 0);
    }
    let host = read(p, "round32.log");
    let mut lines = host.lines();
    for write in [1, 0] {
        for (file, count) in [(8, 16), (9, 4)] {
            for gib in 1..=count {
                assert_eq!(
                    lines.next().unwrap(),
                    format!("file={file} write={write} GiB={gib}")
                );
            }
        }
    }
    let end = lines.next().unwrap();
    assert!(end.starts_with("PASS host abi=32 records=1073741824 bytes_each_way=21474836480 "));
    assert!((1..=768 << 20).contains(&value(end, "peak_encoded=")));
    assert!(lines.next().is_none());
    let offline = read(p, "compute-offline.qpa");
    assert_eq!(
        offline
            .matches("ComputeShader CompileStatus=\"OK\"")
            .count(),
        3
    );
    assert_eq!(offline.matches("StatusCode=\"Fail\"").count(), 3);
    assert!(!offline.contains("ResourceError"));
    let opened = read(p, "compute-assets.log");
    for name in ["atomic_barrier_sum_small", "branch_past_barrier"] {
        assert!(opened
            .lines()
            .any(|line| line.contains(&format!("/{name}.amber\"")) && !line.contains("= -1")));
    }
    println!("Offline i686 byte round trip complete. No-op GPU, three shaders compiled, three output checks failed.");
    let compute = read(p, "compute.txt");
    assert!(compute.lines().eq(LIST.lines().skip(2).take(3)));
    let software = read(p, "software.qpa");
    let sw24 = read(p, "sw24.qpa");
    for log in [&software, &sw24] {
        assert!(log.contains("#sessionInfo deviceName llvmpipe (LLVM 19.1.7, 256 bits)"));
        assert!(!log.contains("ResourceError"));
    }
    let control = prior::cases::verify(&compute, &software).unwrap();
    assert!(control.values().all(|v| v == "Pass"));
    let all = prior::cases::verify(LIST, &sw24).unwrap();
    for (name, status) in all {
        let expected = if name.starts_with("dEQP-VK.ray_query.acceleration_structures.empty.") {
            "Fail"
        } else if name.contains(".opacity_micromap.") || name.contains(".timeline_semaphore.") {
            "NotSupported"
        } else {
            "Pass"
        };
        assert_eq!(status, expected, "{name}");
    }
    assert!(sw24.contains("Image comparison failed: max difference = (4, 0, 0, 0)"));
    println!("Software Vulkan i686, 3/3 compute. Selected 24, 20 passed, 3 unsupported, 1 ray query image mismatch.");
    for (name, count) in [("stock", 13), ("joint", 24), ("candidate", 24)] {
        let root = p.join("../lab83/quick14").join(name);
        assert_eq!(read(&root, "list.txt"), LIST);
        let cases = prior::cases::verify(LIST, &read(&root, "results.qpa")).unwrap();
        assert_eq!(cases.values().filter(|s| *s == "Pass").count(), count);
        assert_eq!(
            cases.values().filter(|s| *s == "NotSupported").count(),
            24 - count
        );
        println!("Prior {name} passed {count}, unsupported {}", 24 - count);
    }
    let audit = match std::env::args_os().nth(2) {
        None => false,
        Some(a) if a == "--audit" => true,
        _ => panic!("expected lab84 [--audit]"),
    };
    let base = p.join("trial");
    for (name, stages) in [
        (
            "trial",
            "project-64 project-32 first-64 baseline-64 repeat-64 i686-32",
        ),
        ("completion", "full-32"),
    ] {
        let base = p.join(name);
        let admission = read(&base, "admission.log");
        assert!(admission
            .lines()
            .map(|l| l.split_ascii_whitespace().next().unwrap())
            .eq(stages.split_ascii_whitespace()));
        for line in admission.lines() {
            assert!((1000..55000).contains(&value(line, "start_mC=")));
            let floor = if line.starts_with("full-32 ") {
                4900000
            } else {
                3600000
            };
            assert!(value(line, "available_KiB=") > floor);
        }
        assert_eq!(read(&base, "kernel").trim(), "7.4.0-rc7-command-hsw14");
        assert_eq!(read(&base, "boot"), read(p, "../lab83/giant/boot"));
        for file in ["monitor.sums", "probe.sums"] {
            assert_eq!(read(&base, file), read(p, file));
        }
        assert_eq!(read(&base, "final.sums"), read(p, "../lab83/final.sums"));
        let outer = read(p, &format!("{name}.log"));
        assert_eq!(outer.matches("17 installed.sums").count(), 2);
        for err in [
            "volume still active",
            "volume cleanup requires review",
            "stream failed",
        ] {
            assert!(!outer.contains(err));
        }
    }
    for b in [32, 64] {
        let path = base.join(format!("project-{b}"));
        let control = hardware(&path, b, "hash a3c2b1aa51212b25");
        let old = read(p, &format!("../lab83/giant/project-{b}/run.log"));
        let expected = old
            .lines()
            .find(|line| {
                line.starts_with(
                    "PASS 200 frames, 13107200 pixels, 13107200 fill words, FMA differences ",
                )
            })
            .unwrap()
            .split_once(" median_us ")
            .unwrap()
            .0;
        assert!(control
            .lines()
            .any(|line| line.split_once(" median_us ").map(|x| x.0) == Some(expected)));
        assert_eq!(read(&path, "arena").trim(), "832");
        assert_eq!(
            read(&path, "shader.sums"),
            read(p, &format!("../lab83/giant/project-{b}/shader.sums"))
        );
    }
    let mut incomplete = false;
    println!("stage\tpassed\tus\tpeak_bytes\thigh_events\tuser_us\tsys_us\tpeak_mC");
    for (name, b, mib) in [
        ("first", 64, "832"),
        ("baseline", 64, "1024"),
        ("repeat", 64, "832"),
        ("i686", 32, "832"),
    ] {
        let path = base.join(format!("{name}-{b}"));
        let q = read(&path, "results.qpa");
        assert!(q.contains("#sessionInfo deviceID 0xa2e\n") && q.contains("#endSession"));
        assert_eq!(read(&path, "list.txt"), LIST);
        assert_eq!(read(&path, "arena").trim(), mib);
        assert_eq!(
            read(&path, "bin.sums"),
            read(p, &format!("../lab83/standard/level12-{b}/bin.sums"))
        );
        if b == 32 && read(&path, "exit.status").trim() == "1" {
            assert_eq!(q.matches("#beginTestCaseResult ").count(), 3);
            assert_eq!(q.matches("StatusCode=\"Pass\"").count(), 2);
            assert_eq!(q.matches("StatusCode=\"ResourceError\"").count(), 1);
            assert!(
                q.contains("iris29/compare32/vulkan/amber/compute/atomic_barrier_sum_small.amber")
            );
            assert_eq!(read(p,"completion/amber.sums").trim(),"b22ee385080ea359ba9f098d272ed6604716313e1d1f9a94751d8aaf6cc7f728  /home/deck/command-hardware-test/iris16/iris20/official32/vulkan/amber/compute/atomic_barrier_sum_small.amber");
            assert!(!p.join("completion/i686-32").exists());
            println!("INCOMPLETE i686 CTS, 2 passed, 1 archive error, 21 unrun. Corrected comparison unrun.");
            incomplete = true;
            continue;
        }
        let results = prior::cases::verify(LIST, &q).unwrap();
        assert_eq!(results.len(), 24);
        assert!(results.values().all(|x| x == "Pass"));
        let run = hardware(&path, b, "Passed: 24/24 (100.0%)");
        if b == 64 {
            let pressure = read(&path, "pressure.tsv");
            let mut crossed = false;
            for row in pressure.lines().skip(1) {
                let fields: Vec<i64> = row.split_whitespace().map(|s| s.parse().unwrap()).collect();
                assert_eq!(fields.len(), 5);
                crossed |= fields[1] > 2100 << 20 && fields[2] > 0;
            }
            let baseline = name == "baseline";
            assert_eq!(crossed, baseline);
            assert_eq!(value(&run, "high_events=") > 0, baseline);
            assert_eq!(value(&run, "peak_bytes=") > 2100 << 20, baseline);
            let us = duration(&q).unwrap();
            assert!(if baseline {
                us > 10_000_000
            } else {
                (1..1_000_000).contains(&us)
            });
        }
        println!(
            "{name}\t24\t{}\t{}\t{}\t{}\t{}\t{}",
            duration(&q).unwrap(),
            value(&run, "peak_bytes="),
            value(&run, "high_events="),
            value(&run, "child_user_us="),
            value(&run, "child_sys_us="),
            value(&run, "max_package_mC=")
        );
    }
    let full = p.join("completion/full-32");
    let sums = read(&full, "bin.sums");
    assert!(sums.lines().count() == 3);
    for (file, expected) in [
        ("streamed32", read(p, "probe.sums")),
        ("libcommand_hasvk27.so", read(&base, "i686-32/bin.sums")),
        ("15.spv", read(p, "routing.sums")),
    ] {
        let line = expected
            .lines()
            .find(|s| s.ends_with(&format!("  {file}")))
            .unwrap();
        assert_eq!(sums.lines().filter(|s| *s == line).count(), 1);
    }
    assert_eq!(read(&full, "arena").trim(), "1024");
    assert_eq!(
        fs::read(full.join("15.spv")).unwrap(),
        fs::read(p.join("../lab83/15.spv")).unwrap()
    );
    let volume = read(&full, "volume.log");
    assert!(volume.contains("volume rc=0") && !volume.contains("store error"));
    let run = read(&full, "run.log");
    assert!(run.contains("PASS mapped abi=32 bytes=17179869184,4294967296 end_checks=2"));
    if read(&full, "exit.status").trim() == "143" {
        assert!(run.contains("stop: seat or animation changed"));
        assert!(run.contains("grid83/graphics/lib32/libcommand_hasvk27.so loaded=1 lvp=0"));
        for k in ["active_samples=", "oom=", "thermal_stop=", "killed="] {
            assert_eq!(value(&run, k), 0);
        }
        assert_eq!(value(&run, "timed_stop="), 1);
        assert!(!run.contains("iris83 completed=") && !run.contains("PASS independent"));
        println!(
            "INCOMPLETE i686 host mapped both endpoints. Guard stopped during upload. No GPU pass."
        );
        incomplete = true;
    } else {
        let log = hardware(
            &full,
            32,
            "PASS independent abi=32 rays=1073741824 forced_opaque=1 max_host_map=16777216",
        );
        assert!(
            log.contains("iris83 completed=1073741824 submissions=1024 peak=20971520 lanes=1024")
        );
        assert_eq!(log.matches("windows=1024 bytes=17179869184").count(), 1);
        assert_eq!(log.matches("windows=256 bytes=4294967296").count(), 2);
        assert_eq!(read(&full, "volume.status").trim(), "detached");
        println!("Independent 32-bit full workload verified separately from CTS.");
    }
    if incomplete && !audit {
        std::process::exit(2);
    }
}
#[test]
fn exact_duration() {
    let case = LIST
        .lines()
        .find(|x| x.contains("timeline_semaphore."))
        .unwrap();
    let make = |body: &str| format!("#beginTestCaseResult {case}\n{body}#endTestCaseResult\n");
    let n = "<Number Name=\"TestDuration\" Unit=\"us\">123</Number>\n";
    assert_eq!(duration(&make(n)), Some(123));
    assert_eq!(duration(&make(&n.repeat(2))), None);
    assert_eq!(duration(&(make("") + n)), None);
    assert_eq!(duration(&make(&n.replace("us", "ms"))), None);
}
