// SPDX-License-Identifier: MIT
// Inspect all compiler records. No elapsed times or hardware scores.
use std::{env, fs};

const MODES: [&str; 14] = [
    "full",
    "terrain",
    "jellyfish",
    "bump-normals",
    "light-refract",
    "shadow",
    "ideas-logo",
    "light-basic",
    "desktop",
    "pulsar",
    "effect2d",
    "nodiv",
    "nonorm",
    "flat",
];
const STAGES: [&str; 3] = ["FRAGMENT", "VERTEX", "VERTEX_BIN"];

#[derive(Clone, Debug, PartialEq, Eq)]
struct Row {
    inst: u32,
    loops: u32,
    uniforms: u32,
    nops: u32,
    threads: u32,
    temps: u32,
    spills: u32,
    fills: u32,
    stalls: u32,
}
fn parse(s: &str, stage: &str) -> Option<Row> {
    let prefix = format!("MESA: info: SHADER-DB-GLSL1 - MESA_SHADER_{stage} shader: ");
    let mut s = s.strip_prefix(&prefix)?;
    let mut number = |unit: &str| {
        let (n, next) = s.split_once(unit)?;
        s = next;
        n.parse::<u32>().ok()
    };
    let inst = number(" inst, ")?;
    let threads = number(" threads, ")?;
    let loops = number(" loops, ")?;
    let uniforms = number(" uniforms, ")?;
    let temps = number(" max-temps, ")?;
    let spills = number(":")?;
    let fills = number(" spills:fills, ")?;
    let stalls = number(" sfu-stalls, ")?;
    let total = number(" inst-and-stalls, ")?;
    let nops = number(" nops")?;
    (s.is_empty() && inst > 0 && total == inst.checked_add(stalls)? && matches!(threads, 2 | 4))
        .then_some(Row {
            inst,
            loops,
            uniforms,
            nops,
            threads,
            temps,
            spills,
            fills,
            stalls,
        })
}
fn main() {
    let root = std::path::PathBuf::from(env::args_os().nth(1).expect("evidence directory"));
    let mut common = std::collections::BTreeMap::<&str, Vec<Row>>::new();
    println!("run\tarm\tmode\tstage\tinst\tstalls\tthreads\ttemps\tuniforms\tspills\tfills\tloops\tnops\tvs_I\tvs_parent");
    for (job, labels) in [
        (
            "run1",
            "mixroot square clamped packed paired gate by-one marked",
        ),
        ("run2", "mixroot gate early shifted folded"),
        ("run3", "mixroot gate shared roots blended"),
    ] {
        let src = fs::read_to_string(root.join(format!("{job}.txt"))).unwrap();
        assert!(src.ends_with('\n') && !src.contains('\r'));
        let mut lines = src.lines();
        let mut baseline = Vec::new();
        let mut previous = Vec::new();
        for name in labels.split_ascii_whitespace() {
            if job != "run1" && name != "mixroot" && name != "gate" {
                previous = common["gate"].clone();
            }
            let mut arm = vec![];
            let mut matched = 0;
            let mut regressions = 0;
            let mut step_regressions = 0;
            for mode in MODES {
                let mut prec_rows = vec![];
                for prec in ["mediump", "highp"] {
                    assert_eq!(lines.next().unwrap(), format!("== {name}.{prec}.{mode}"));
                    assert_eq!(
                        lines.next().unwrap(),
                        format!("COMPILED V3D 7.1.10.2 {prec} {mode}")
                    );
                    assert_eq!(
                        lines.next().unwrap(),
                        "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096"
                    );
                    for stage in STAGES {
                        let mut line = lines.next().unwrap();
                        let hit = name == "marked"
                            && stage == "FRAGMENT"
                            && matches!(mode, "full" | "light-refract" | "shadow" | "nonorm");
                        assert_eq!(line == "TRAVEL_SHARED_HIT", hit);
                        if hit {
                            assert_eq!(stage, "FRAGMENT");
                            matched += 1;
                            eprintln!("MATCH {name} {prec} {mode}");
                            line = lines.next().unwrap();
                        }
                        let row = parse(line, stage)
                            .unwrap_or_else(|| panic!("{name} {prec} {mode} {stage}: {line}"));
                        if prec == "mediump" {
                            prec_rows.push(row);
                        } else {
                            assert_eq!(row, prec_rows[arm.len() % 3]);
                            let worse = |a: &Row| {
                                row.loops > a.loops
                                    || row.inst > a.inst
                                    || row.inst + row.stalls > a.inst + a.stalls
                                    || row.threads < a.threads
                                    || row.spills > a.spills
                                    || row.fills > a.fills
                            };
                            let decision = |bad| if bad { "review" } else { "ok" };
                            let bad = baseline.get(arm.len()).is_some_and(worse);
                            let step = previous.get(arm.len()).is_some_and(worse);
                            regressions += usize::from(bad);
                            step_regressions += usize::from(step);
                            println!(
                            "{job}\t{name}\t{mode}\t{stage}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}",
                            row.inst,
                            row.stalls,
                            row.threads,
                            row.temps,
                            row.uniforms,
                            row.spills,
                            row.fills,
                            row.loops,
                            row.nops,
                            decision(bad),
                            decision(step)
                        );
                            arm.push(row);
                        }
                    }
                }
            }
            assert_eq!(arm.len(), 42);
            if baseline.is_empty() {
                assert_eq!(name, "mixroot");
                baseline = arm.clone();
            }
            if matches!(name, "mixroot" | "gate") {
                if let Some(other) = common.insert(name, arm.clone()) {
                    assert_eq!(arm, other);
                }
            }
            if name == "shared" {
                assert_eq!(step_regressions, 0);
                let mut saved = 0usize;
                for (idx, (a, b)) in previous.iter().zip(&arm).enumerate() {
                    if idx % 3 == 0 {
                        assert_eq!(a, b, "fragment stage changed");
                    }
                    saved += (a.inst - b.inst) as usize;
                }
                assert_eq!(saved, 8);
            }
            if name == "marked" {
                assert_eq!(previous, arm);
            }
            eprintln!("ARM {job} {name} stages=42 precision=2 vs_I={regressions} vs_parent={step_regressions} hits={matched}");
            previous = arm;
        }
        assert!(!previous.is_empty());
        assert!(lines.next().is_none());
    }
}
#[test]
fn rejects_wrong_stage_trailing_content_and_inconsistent_counts() {
    let line = "MESA: info: SHADER-DB-GLSL1 - MESA_SHADER_FRAGMENT shader: 297 inst, 2 threads, 0 loops, 27 uniforms, 34 max-temps, 0:0 spills:fills, 1 sfu-stalls, 298 inst-and-stalls, 1 nops";
    let parse_fs = |s: &str| parse(s, "FRAGMENT");
    assert_eq!(parse_fs(line).unwrap().inst, 297);
    assert!(parse(line, "VERTEX").is_none());
    for (a, b) in [
        ("1 nops", "1 nops extra"),
        ("2 threads", "0 threads"),
        ("1 sfu-stalls", "0 sfu-stalls"),
        ("297 inst", "-1 inst"),
        ("0:0", "0:-1"),
        ("1 nops", ""),
    ] {
        assert!(parse_fs(&line.replace(a, b)).is_none());
    }
}
