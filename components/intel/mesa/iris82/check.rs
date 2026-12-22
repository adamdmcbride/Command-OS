// SPDX-License-Identifier: MIT
//! Verify the five opt-in Iris82 stages and the private runtime separately
//! from unmodified Vulkan cases. Run the evidence checksum check first.
#[allow(dead_code)]
#[path = "../iris72/check.rs"]
mod prior;
use prior::hardware;
use std::{env, fs, path::Path};

const MARK: &str = "HasVK grid: bounded by both runtime arrays";
const REJECT: &str = "HasVK grid: unsupported kernel";

fn read(dir: &Path, name: &str) -> String {
    let file = dir.join(name);
    fs::read_to_string(&file).unwrap_or_else(|e| panic!("{} {e}", file.display()))
}
fn memory(s: &str, abi: u32) -> bool {
    let mut lines = s.lines();
    for (size, evicted, reloaded) in [(4, 7930, 7801), (16, 7834, 7707), (32, 7747, 7623)] {
        if lines.next()!=Some(format!("PASS host abi={abi} GiB={size} operations=4096 evictions={evicted} reloads={reloaded}").as_str()) {return false;}
    }
    lines.next() == Some("PASS quota overflow alias alignment tails") && lines.next().is_none()
}
fn offline(dir: &Path) {
    let replay = read(dir, "replay.log");
    assert_eq!(read(dir, "final.log"), replay);
    assert_eq!(read(dir, "default-check.log"), read(dir, "default.log"));
    assert!(read(dir, "robust.log").trim_end().ends_with(
        "IRIS67_REPLAY_PASS 44 integrated and 29 experimental patches forward and reverse"
    ));
    assert!(replay.trim_end().ends_with("verified d8ea3a6ac31f9766977b513978bcb18e35147fff\nIRIS67_REPLAY_PASS 44 integrated and 34 experimental patches forward and reverse"));
    assert!(read(dir, "default.log").trim_end().ends_with(
        "IRIS67_REPLAY_PASS 44 integrated and 15 experimental patches forward and reverse"
    ));
    let stages = read(dir, "stages");
    assert_eq!(stages.lines().count(), 5);
    for (row, name) in stages
        .lines()
        .zip(["logical", "paged", "windows", "proof", "dispatch"])
    {
        let parts: Vec<_> = row.split_whitespace().collect();
        assert_eq!(parts.len(), 3);
        assert_eq!(parts[0], name);
        assert!(
            replay
                .lines()
                .filter(|l| *l == format!("verified {}", parts[2]))
                .count()
                >= 1
        );
        assert!(include_str!("../iris67/replay.rs").contains(parts[1]));
    }
    assert!(read(dir, "rebuild.log").lines().eq([
        "hasvk32.so: OK",
        "hasvk64.so: OK",
        "client32: OK",
        "client64: OK",
        "15.spv: OK"
    ]));
    for (target, bits) in [("native", 64), ("x86_64", 64), ("i686", 32)] {
        for mode in ["disk", "mem"] {
            assert!(memory(&read(dir, &format!("{mode}-{target}.log")), bits));
        }
    }
    for abi in [32, 64] {
        let id = format!("abi={abi} gpu=8086:0a2e");
        let ordinary = fs::read(dir.join(format!("ordinary{abi}.nir"))).unwrap();
        assert!(
            ordinary == fs::read(dir.join(format!("../lab77-grid/compile-{abi}-0.nir"))).unwrap(),
            "ordinary compiler changed"
        );
        assert_eq!(
            read(dir, &format!("ordinary{abi}.log"))
                .matches("pipeline_created=1 dispatch=0")
                .count(),
            3
        );
        let positive = read(dir, &format!("inspect{abi}.log"));
        let mut p = positive.lines();
        assert_eq!(p.next(), Some(id.as_str()));
        for (words, bits) in [(502, 26), (502, 28), (502, 30), (508, 24)] {
            let expected = format!(
                "PASS words={words} lanes=1024 limit={} rejected=512 submits=0",
                1u64 << bits
            );
            assert_eq!(p.next(), Some(expected.as_str()));
        }
        assert_eq!(p.next(), None);
        let diagnostics = read(dir, &format!("inspect{abi}.err"));
        assert_eq!(diagnostics.matches(MARK).count(), 4);
        assert_eq!(diagnostics.matches(REJECT).count(), 4);
        let negative = read(dir, &format!("reject{abi}.log"));
        let mut n = negative.lines();
        assert_eq!(n.next(), Some(id.as_str()));
        assert!(n.eq(["carried", "shifted", "conditional", "atomic", "lane"]
            .map(|name| format!("REJECT {name}.spv submits=0"))));
        let rejected = read(dir, &format!("reject{abi}.err"));
        assert!(!rejected.contains(MARK));
        assert_eq!(rejected.matches(REJECT).count(), 10);
    }
    println!(
        "Replay, incremental rebuild, six host paging runs and both compiler targets verified."
    );
}
fn kit(dir: &Path, name: &str) {
    let summary = read(dir, &format!("{name}.log"));
    assert_eq!(
        read(dir, "run.sums"),
        read(dir, &format!("{name}/run.sums"))
    );
    assert_eq!(
        summary
            .lines()
            .filter(|s| s.trim() == "17 installed.sums")
            .count(),
        2
    );
    for item in ["hasvk32.so", "hasvk64.so", "client32", "client64", "15.spv"] {
        assert!(summary.lines().any(|s| s == format!("{item}: OK")));
    }
}
fn monitored(path: &Path, abi: u32, needle: String) -> String {
    assert_eq!(read(path, "exit.status").trim(), "0");
    let log = read(path, "run.log");
    hardware::verify(
        &log,
        &format!("grid82/graphics/lib{abi}/libcommand_hasvk27.so"),
        &[needle],
    )
    .unwrap();
    let field = |name: &str| {
        log.split_ascii_whitespace()
            .find_map(|w| w.strip_prefix(name))
            .unwrap()
            .parse::<u32>()
            .unwrap()
    };
    assert_eq!(field("target_rpm="), 6199);
    assert!((5800..=field("fan_max_rpm=")).contains(&field("fan_min_rpm=")));
    assert!((1..90000).contains(&field("max_package_mC=")));
    log
}
fn client(log: &str, abi: u32, full: bool) -> bool {
    let mut pass = log.lines().filter(|l| l.starts_with("PASS "));
    if log.matches(MARK).count() != 1 || log.matches(REJECT).count() != usize::from(!full) {
        return false;
    }
    let end = if full {
        format!("PASS stream abi={abi} calls=1 submits=128 checked=1073741824 peak=167772160 input=17179869184 output=4294967296")
    } else {
        if pass.next() != Some("PASS negative stride alias extent") {
            return false;
        }
        format!("PASS stored abi={abi} calls=1 submits=3 checked=131109 peak=1310720 tail=37 guards=2 input_cross_GiB=16 output_cross_GiB=4")
    };
    pass.next() == Some(end.as_str()) && pass.next().is_none()
}
fn physical(dir: &Path, abi: u32) {
    let shader = fs::read(dir.join("15.spv")).unwrap();
    assert_eq!(
        shader,
        fs::read(dir.join("../lab77-grid/captured15.spv")).unwrap()
    );
    for mode in ["sample", "full"] {
        let run = dir.join(format!("physical/{mode}-{abi}"));
        let log = monitored(&run, abi, "device=Intel(R) Iris(R) Graphics 5100".into());
        assert_eq!(shader, fs::read(run.join("15.spv")).unwrap());
        assert!(client(&log, abi, mode == "full"));
        assert!(
            log.contains("level=15 map_bytes=268435712")
                && log.contains("BLAS primitives=1 bytes=268435616")
        );
    }
    println!("Iris {abi} stored and streaming dispatches verified.");
}
fn regression(dir: &Path, abi: u32) {
    let p = dir.join("regression");
    let old = dir.join("../lab77-grid");
    assert_eq!(read(&p, "project.sums"), read(&old, "stockB/project.sums"));
    let run = p.join(format!("project-{abi}"));
    assert_eq!(
        read(&run, "shader.sums"),
        read(&old, &format!("stockB/project-{abi}/shader.sums"))
    );
    let fma = if abi == 64 { 240 } else { 0 };
    let log=monitored(&run,abi,format!("PASS 200 frames, 13107200 pixels, 13107200 fill words, FMA differences {fma} hash a3c2b1aa51212b25"));
    assert!(log.contains("layouts OPTIMAL") && !log.contains("HasVK grid:"));
    for level in [12, 13] {
        let run = p.join(format!("level{level}-{abi}"));
        let control = old.join(format!("regression/level{level}-{abi}"));
        let bin = read(&control, "bin.sums");
        let sums = read(dir, "run.sums");
        let driver = sums
            .lines()
            .find_map(|l| l.strip_suffix(&format!("  hasvk{abi}.so")))
            .unwrap();
        assert_eq!(
            read(&run, "bin.sums"),
            format!(
                "{}\n{driver}  libcommand_hasvk27.so\n",
                bin.lines().next().unwrap()
            )
        );
        let log = monitored(&run, abi, "Passed: 1/1 (100.0%)".into());
        assert!(!log.contains("HasVK grid:"));
        let qpa = read(&run, "results.qpa");
        let list = prior::TARGET.replace("level_15", &format!("level_{level}"));
        assert_eq!(read(&run, "list.txt").trim(), list.trim());
        assert_eq!(
            prior::cases::verify(&list, &qpa).unwrap()[list.trim()],
            "Pass"
        );
        assert_eq!(
            prior::shader(&qpa).unwrap(),
            prior::shader(&read(&control, "results.qpa")).unwrap()
        );
        let input = 1u64 << (2 * level + 4);
        prior::successful(&prior::events(&log, abi).unwrap(), input, input / 4).unwrap();
    }
    println!("Iris {abi} Project 4 and original levels 12 and 13 verified.");
}
fn main() {
    let args: Vec<_> = env::args_os().collect();
    let dir = Path::new(&args[1]);
    offline(dir);
    if args.len() == 3 && args[2] == "--offline" {
        return;
    }
    assert_eq!(args.len(), 2);
    kit(dir, "physical");
    kit(dir, "regression");
    for abi in [64, 32] {
        physical(dir, abi);
        regression(dir, abi);
    }
    println!("Targeted results only. No original level 15 verdict.");
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn incomplete() {
        let ok=format!("{MARK}\nPASS stream abi=64 calls=1 submits=128 checked=1073741824 peak=167772160 input=17179869184 output=4294967296");
        assert!(client(&ok, 64, true));
        for bad in ["calls=1", "submits=128", "1073741824", "4294967296", MARK] {
            assert!(!client(&ok.replace(bad, "missing"), 64, true));
        }
        assert!(!client(&ok, 32, true));
        assert!(!client(&format!("{ok}\n{REJECT}"), 64, true));
        assert!(!memory("PASS quota overflow alias alignment tails", 32));
    }
}
