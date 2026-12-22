// SPDX-License-Identifier: MIT
//! Validate the compiler and the independent bound-window experiment.
//! Check the original CTS non-passes separately from independent results.
#[allow(dead_code)]
#[path = "../iris72/check.rs"]
mod prior;
use prior::hardware;
use std::{env, fs, path::Path};

const MARK: &str = "HasVK grid: bounded by both runtime arrays";
const COUNT: u64 = 1 << 23;
const LAST: u64 = 127;
fn monitored(log: &str) -> bool {
    let one = |prefix: &str| {
        let mut values = log.lines().filter_map(|l| l.strip_prefix(prefix));
        let v = values.next()?;
        values.next().is_none().then_some(v)
    };
    let Some(fan) = one("fan_min_rpm=") else {
        return false;
    };
    let Some(heat) = one("max_package_mC=") else {
        return false;
    };
    let Some(process) = one("library=") else {
        return false;
    };
    let Some((min, max)) = fan.split_once(" fan_max_rpm=") else {
        return false;
    };
    let Some(Ok(max)) = max.strip_suffix(" target_rpm=6199").map(str::parse::<u32>) else {
        return false;
    };
    let Some(Ok(peak)) = heat.strip_suffix(" thermal_stop=0").map(str::parse::<u32>) else {
        return false;
    };
    min.parse::<u32>().is_ok_and(|n| (5800..=max).contains(&n))
        && (1..90000).contains(&peak)
        && process.ends_with(" timed_stop=0 killed=0")
        && !log.contains("HasVK grid: unsupported kernel")
}
fn text(dir: &Path, file: &str) -> String {
    let p = dir.join(file);
    fs::read_to_string(&p).unwrap_or_else(|e| panic!("{} {e}", p.display()))
}

fn programs(log: &str) -> bool {
    let chunks: Vec<_> = log.split(MARK).skip(1).collect();
    chunks.len() == 3
        && chunks.iter().zip([26, 28, 30]).all(|(s, n)| {
            let Some((before, code)) = s.split_once("SIMD8 shader:") else {
                return false;
            };
            before.matches("@deref_buffer_array_length").count() == 2
                && before.contains(&format!(
                    "= load_const (0x{:08x} = {})",
                    1u32 << n,
                    1u32 << n
                ))
                && before.contains(&format!("= umin %4 (0x{:x}), %17", 1u32 << n))
                && before.contains("= umin %16, %10")
                && code.matches(" EOT };").count() == 1
                && !code.contains("SIMD8 shader:")
        })
}
fn offline(dir: &Path) {
    let index_source = include_str!("../iris75/grid/coverage.cpp").replace(
        "return check(1u<<24)",
        "return check(1u<<23) && check(1u<<24)",
    );
    assert_eq!(text(dir, "indices.cpp"), index_source);
    for (arch, abi) in [("native", 64), ("x86_64", 64), ("i686", 32)] {
        assert_eq!(
            text(dir, &format!("units-{arch}.log")).trim(),
            format!("PASS grid abi={abi} items=1073741824 segments=64 negative=ok")
        );
        let indices = text(dir, &format!("indices-{arch}.log"));
        let n = COUNT * (LAST + 1);
        let sum = n * (n - 1) / 2;
        assert!(indices.lines().eq([COUNT, 1 << 24, 1 << 20].map(|width| {
            let windows = n / width;
            format!("PASS indices abi={abi} width={width} windows={windows} visits={n} sum={sum}")
        })));
    }
    let replay = text(dir, "replay.log");
    assert!(text(dir, "default.log").trim_end().ends_with(
        "IRIS67_REPLAY_PASS 44 integrated and 15 experimental patches forward and reverse"
    ));
    assert_eq!(
        text(dir, "tree").trim(),
        "5edae0616c3b46a5a16dfe4f5f1e8b3e44f48d95"
    );
    assert_eq!(text(dir, "runtime.patch"), include_str!("runtime.patch"));
    assert!(replay.contains("verified 5edae0616c3b46a5a16dfe4f5f1e8b3e44f48d95"));
    assert!(replay.trim_end().ends_with("verified d8ea3a6ac31f9766977b513978bcb18e35147fff\nIRIS67_REPLAY_PASS 44 integrated and 29 experimental patches forward and reverse"));
    let kit = text(dir, "run.sums");
    assert!(kit
        .lines()
        .any(|l| l == "a2eb6c2445b21aff637248b983e83e947bd433e51b4022f79a18d3fd9c06f178  15.spv"));
    assert_eq!(
        fs::read(dir.join("15.spv")).unwrap(),
        fs::read(dir.join("../lab72/shaders/15.spv")).unwrap()
    );
    assert_eq!(
        text(dir, "rebuild.log").lines().collect::<Vec<_>>(),
        [
            "hasvk32.so: OK",
            "hasvk64.so: OK",
            "raygrid32: OK",
            "raygrid64: OK",
            "15.spv: OK"
        ]
    );
    for abi in [64, 32] {
        let read = |mode: &str| text(dir, &format!("compile-{abi}-{mode}"));
        let plain = read("0.nir");
        assert_eq!(plain, text(dir, &format!("baseline-{abi}-0.nir")));
        assert_eq!(plain.matches(" EOT };").count(), 3);
        assert!(!plain.contains(MARK));
        for lanes in [0, 1024] {
            assert_eq!(read(&format!("{lanes}.rc")).trim(), "0");
            let stdout = read(&format!("{lanes}.log"));
            assert_eq!(stdout.matches("pipeline_created=1 dispatch=0").count(), 3);
            for level in [13, 14, 15] {
                assert!(stdout.contains(&format!(
                    "/{level}.spv words=502 pipeline_created=1 dispatch=0"
                )));
            }
        }
        assert_eq!(read("512.rc").trim(), "1");
        assert!(read("512.nir").contains("HasVK grid: unsupported kernel"));
        assert!(!read("512.log").contains("pipeline_created=1"));
        assert!(programs(&read("1024.nir")));
    }
    assert_eq!(
        text(dir, "compile-64-1024.nir"),
        text(dir, "compile-32-1024.nir")
    );
    println!(
        "Both ABIs verified, disabled output unchanged, 512 rejected, 1024 bounded, offline only."
    );
}
fn checks(full: bool) -> Vec<String> {
    let mut result = Vec::new();
    for (control, tail) in [(1, 73), (2, 309)] {
        let end = COUNT - tail;
        result.push(format!(
            "part={LAST} control={control} hits={} miss={} untouched={tail} offset={}",
            end / 2,
            end - end / 2,
            LAST * COUNT * 16
        ));
    }
    for k in (if full { 0 } else { LAST })..=LAST {
        result.push(format!(
            "part={k} control=0 hits={COUNT} miss=0 untouched=0 offset={}",
            k * COUNT * 16
        ));
    }
    result
}
fn rows(log: &str, full: bool) -> bool {
    let wanted = checks(full);
    log.lines()
        .filter(|l| l.starts_with("part="))
        .eq(wanted.iter().map(String::as_str))
}
fn run(dir: &Path, mode: &str, abi: u32) {
    let full = mode == "full";
    let count = if full { 128 } else { 1 };
    let run = dir.join(format!("physical/{mode}-{abi}"));
    assert_eq!(text(&run, "exit.status").trim(), "0");
    assert_eq!(
        fs::read(run.join("15.spv")).unwrap(),
        fs::read(dir.join("15.spv")).unwrap()
    );
    let log = text(&run, "run.log");
    assert!(monitored(&log), "incomplete run {}", run.display());
    let pass = format!(
        "PASS bounds abi={abi} map=15 seed=1614676838 shader=15 parts={count} checked={}",
        COUNT * count
    );
    hardware::verify(
        &log,
        &format!("grid77/graphics/lib{abi}/libcommand_hasvk27.so"),
        &[
            "device=Intel(R) Iris(R) Graphics 5100".into(),
            "level=15 map_bytes=268435712".into(),
            "BLAS primitives=1 bytes=268435616".into(),
            pass.clone(),
        ],
    )
    .unwrap();
    assert_eq!(log.matches(MARK).count(), 1);
    assert_eq!(
        log.lines()
            .filter(|l| l.starts_with("PASS "))
            .collect::<Vec<_>>(),
        [pass.as_str()]
    );
    assert!(rows(&log, full));
    println!(
        "Physical {mode}-{abi} both tail checks and {} rays verified",
        COUNT * count
    );
}
fn project(dir: &Path, abi: u32) {
    let run = dir.join(format!("stockB/project-{abi}"));
    let base = dir.join("../lab76-resume-1425");
    assert_eq!(
        text(dir, "stockB/project.sums"),
        text(&base, "project.sums")
    );
    assert_eq!(
        text(&run, "shader.sums"),
        text(&base, &format!("project26-{abi}/shader.sums"))
    );
    assert_eq!(text(&run, "exit.status").trim(), "0");
    let log = text(&run, "run.log");
    assert!(monitored(&log), "incomplete run {}", run.display());
    let differences = if abi == 64 { 240 } else { 0 };
    assert!(!log.contains("HasVK grid:"));
    assert_eq!(log.matches("PASS ").count(), 1);
    let result = format!("PASS 200 frames, 13107200 pixels, 13107200 fill words, FMA differences {differences} hash a3c2b1aa51212b25");
    hardware::verify(
        &log,
        &format!("grid77/graphics/lib{abi}/libcommand_hasvk27.so"),
        &["Iris 5100".into(), "layouts OPTIMAL".into(), result],
    )
    .unwrap();
    println!("Project 4 ABI {abi} passed 200 frames with the grid switch off");
}
fn cts(dir: &Path, abi: u32, mode: &str) {
    let (level, status, previous) = match mode {
        "level12" => (12, "Pass", "level12"),
        "level13" => (13, "Pass", "level13"),
        "original" => (15, "NotSupported", "gate"),
        "level15" if abi == 64 => (15, "ResourceError", "target"),
        _ => panic!("unexpected test"),
    };
    let run = dir.join(format!("regression/{mode}-{abi}"));
    let guard = text(&run, "guard.txt");
    let (budget, floor) = if level == 13 {
        (3584, 4718592)
    } else {
        (2400, 3600000)
    };
    assert_eq!(
        guard.lines().next().unwrap(),
        format!("budget={budget}M floor={floor}")
    );
    let available = guard
        .lines()
        .nth(1)
        .unwrap()
        .split_whitespace()
        .nth(1)
        .unwrap()
        .parse::<u64>()
        .unwrap();
    assert!(available > floor);
    let base = dir.join(format!("../lab76-resume-1425/{previous}-{abi}"));
    let old = text(&base, "bin.sums");
    let kit = text(dir, "run.sums");
    let driver = kit
        .lines()
        .find_map(|l| l.strip_suffix(&format!("  hasvk{abi}.so")))
        .unwrap();
    assert_eq!(
        text(&run, "bin.sums"),
        format!(
            "{}\n{driver}  libcommand_hasvk27.so\n",
            old.lines().next().unwrap()
        )
    );
    let log = text(&run, "run.log");
    assert!(monitored(&log), "incomplete run {}", run.display());
    let qpa = text(&run, "results.qpa");
    let list = prior::TARGET.replace("level_15", &format!("level_{level}"));
    assert_eq!(text(&run, "list.txt").trim(), list.trim());
    assert_eq!(
        prior::cases::verify(&list, &qpa).unwrap()[list.trim()],
        status
    );
    let trace = prior::events(&log, abi).unwrap();
    let suffix = format!("grid77/graphics/lib{abi}/libcommand_hasvk27.so");
    let code = text(&run, "exit.status");
    assert!(log.contains(&format!("/{suffix} loaded=1 lvp=0 gl=0 ")));
    assert_eq!(log.matches(MARK).count(), usize::from(status == "Pass"));
    if mode == "original" {
        assert!(
            trace.is_empty()
                && qpa.contains("Requires a higher supported 4 state subdivision level")
        );
        assert!(!qpa.contains("OpRayQueryInitializeKHR"));
        assert!(match code.trim() {
            "5" => prior::no_activity(&log),
            "0" => log.contains(" exit=0 timed_stop=0"),
            _ => false,
        });
    } else {
        let shader = prior::shader(&qpa).unwrap();
        assert_eq!(shader, prior::shader(&text(&base, "results.qpa")).unwrap());
        let (input, output) = if level == 12 {
            (1 << 28, 1 << 26)
        } else {
            prior::sizes(level, shader).unwrap()
        };
        if mode == "level15" {
            prior::rejected(&trace, input).unwrap();
            assert_eq!(code.trim(), "1");
            assert!(log.contains(" exit=1 timed_stop=0"));
            assert!(
                qpa.contains("VK_ERROR_OUT_OF_DEVICE_MEMORY") && qpa.contains("vk.createBuffer(")
            );
            assert!(!log.contains("hasvk resident"));
        } else {
            assert_eq!(code.trim(), "0");
            prior::successful(&trace, input, output).unwrap();
            hardware::verify(&log, &suffix, &["Passed: 1/1 (100.0%)".into()]).unwrap();
            assert!(log
                .lines()
                .filter_map(|l| l.strip_prefix("hasvk resident "))
                .eq([
                    format!("acquire bytes={input}"),
                    format!("acquire bytes={output}"),
                    "release".into(),
                    "release".into()
                ]));
        }
    }
    println!("CTS {mode}-{abi} level {level} {status}");
}

// A returned success from a separate workload must never erase this failure.
fn rejected(dir: &Path) {
    let first = text(dir, "build-a/run.sums");
    assert_ne!(first, text(dir, "run.sums"));
    for case in ["rejected-a", "rejected-cts"] {
        assert_eq!(text(dir, &format!("{case}/run.sums")), first);
    }
    for (location, status, reason) in [
        ("rejected-a/sample-64", "1", "part 127 index 1 observed 0"),
        ("rejected-cts/level12-64", "143", "exit=143 timed_stop=1"),
    ] {
        let path = dir.join(location);
        let log = text(&path, "run.log");
        assert_eq!(text(&path, "exit.status").trim(), status);
        assert!(!monitored(&log));
        assert!(log.contains("HasVK grid: unsupported kernel") && log.contains(reason));
        assert!(!log.contains("PASS bounds"));
    }
}
fn assembled(dir: &Path) {
    let log = text(dir, "assemble.log");
    for (level, old) in [
        (12, "../lab76-resume-1425/grid/12.spv"),
        (13, "../lab72/shaders/13.spv"),
        (15, "15.spv"),
    ] {
        let file = format!("captured{level}.spv");
        assert!(log
            .lines()
            .any(|line| line == format!("{file} words=502 validated=1 same_instructions=1")));
        assert_eq!(
            text(dir, &format!("captured{level}.qpa")),
            text(dir, &format!("regression/level{level}-64/results.qpa"))
        );
        let code = fs::read(dir.join(file)).unwrap();
        assert_eq!(code.len(), 502 * 4);
        assert_eq!(code, fs::read(dir.join(old)).unwrap());
    }
    println!("CTS assembly revalidated and matched for levels 12, 13 and 15");
}
fn kit(dir: &Path, name: &str) {
    assert_eq!(
        text(dir, &format!("{name}/run.sums")),
        text(dir, "run.sums")
    );
    let report = text(dir, &format!("{name}.log"));
    assert_eq!(
        report
            .lines()
            .filter(|l| l.trim() == "17 installed.sums")
            .count(),
        2
    );
    for item in [
        "hasvk32.so",
        "hasvk64.so",
        "raygrid32",
        "raygrid64",
        "15.spv",
    ] {
        assert_eq!(
            report
                .lines()
                .filter(|l| *l == format!("{item}: OK"))
                .count(),
            1
        );
    }
}
fn main() {
    let args: Vec<_> = env::args_os().collect();
    assert!(
        (2..=3).contains(&args.len()),
        "check LAB77 [--offline|--independent]"
    );
    let dir = Path::new(&args[1]);
    offline(dir);
    if args.len() == 3 {
        if args[2] == "--offline" {
            return;
        }
        assert_eq!(args[2], "--independent");
    }
    rejected(dir);
    kit(dir, "physical");
    for abi in [64, 32] {
        for mode in ["sample", "full"] {
            run(dir, mode, abi);
        }
    }
    if args.len() == 3 {
        println!("Independent workload only. No CTS verdict.");
        return;
    }
    kit(dir, "stockB");
    for abi in [64, 32] {
        project(dir, abi);
    }
    kit(dir, "regression");
    for abi in [64, 32] {
        for mode in ["level12", "level13", "original"] {
            cts(dir, abi, mode);
        }
    }
    cts(dir, 64, "level15");
    assembled(dir);
    println!("Original CTS level 15 remains blocked before dispatch.");
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn guard_records() {
        let ok="library=/driver timed_stop=0 killed=0\nfan_min_rpm=6000 fan_max_rpm=6200 target_rpm=6199\nmax_package_mC=81000 thermal_stop=0";
        assert!(monitored(ok));
        for (from, to) in [
            ("6000", "0"),
            ("6200", "5000"),
            ("6199", "2000"),
            ("81000", "90000"),
            ("timed_stop=0", "timed_stop=1"),
            ("thermal_stop=0", "thermal_stop=1"),
            ("killed=0", "killed=1"),
        ] {
            assert!(!monitored(&ok.replace(from, to)));
        }
        assert!(!monitored(&format!("{ok}\n{ok}")));
        assert!(!monitored(&format!("HasVK grid: unsupported kernel\n{ok}")));
    }
    #[test]
    fn fail_partial() {
        let good = checks(true).join("\n");
        assert!(rows(&good, true));
        assert!(!rows(&good, false));
        assert!(!rows(&checks(false).join("\n"), true));
        for mask in [
            "part=63 ",
            "untouched=73",
            "untouched=309",
            "control=2",
            "offset=4294967296",
            "hits=8388608",
        ] {
            assert!(!rows(&good.replacen(mask, "bad", 1), true));
        }
        assert!(!rows(&(good + "\npart=0"), true));
    }
    #[test]
    fn reject_unbounded() {
        assert!(!programs(&MARK.repeat(3)));
        assert!(!programs("SIMD8 shader: EOT };"));
    }
}
