// SPDX-License-Identifier: MIT
// Inspect all compiler records. No elapsed times or hardware scores.
use std::{env, fs, path::Path};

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

#[derive(Debug, PartialEq, Eq)]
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
fn load(dir: &Path, label: &str, mode: &str, prec: &str) -> [Row; 3] {
    let stem = format!("{label}.{prec}.{mode}");
    let read = |ext: &str| fs::read_to_string(dir.join(format!("{stem}.{ext}"))).unwrap();
    assert_eq!(
        read("out"),
        format!("COMPILED V3D 7.1.10.2 {prec} {mode}\n")
    );
    let log = read("err");
    let mut lines = log.lines();
    if label != "stock" {
        assert_eq!(
            lines.next(),
            Some("MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096")
        );
    }
    let rows = STAGES.map(|stage| {
        let line = lines.next().unwrap();
        parse(line, stage).unwrap_or_else(|| panic!("Bad {stem} {stage}: {line}"))
    });
    assert_eq!(lines.next(), None);
    rows
}
fn main() {
    let args: Vec<_> = env::args().collect();
    assert!(
        matches!(args.len(), 4 | 5),
        "CONTROL_DIR CANDIDATE_DIR LABEL [stock|root]"
    );
    let baseline = args.get(4).map(String::as_str).unwrap_or("tile");
    assert!(matches!(baseline, "stock" | "tile" | "root"));
    let base = Path::new(&args[1]);
    let other = Path::new(&args[2]);
    let label = &args[3];
    println!("probe\tstage\tbefore\tafter\tthreads_before\tthreads_after\ttemps_before\ttemps_after\tspills_before\tspills_after\tuniforms_before\tuniforms_after\tdecision");
    let mut worse = 0;
    for mode in MODES {
        let read = |p: &Path, l: &str| {
            let r = load(p, l, mode, "mediump");
            assert_eq!(
                r,
                load(p, l, mode, "highp"),
                "{l} {mode} precision mismatch"
            );
            r
        };
        let control = read(base, baseline);
        if baseline == "tile" {
            assert_eq!(control, read(base, "base"));
        }
        let trial = read(other, label);
        for ((a, b), stage) in control.iter().zip(&trial).zip(STAGES) {
            let bad = b.loops > a.loops
                || b.inst > a.inst
                || b.inst + b.stalls > a.inst + a.stalls
                || b.threads < a.threads
                || b.spills > a.spills
                || b.fills > a.fills;
            if bad {
                worse += 1;
            }
            println!(
                "{mode}\t{stage}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}",
                a.inst,
                b.inst,
                a.threads,
                b.threads,
                a.temps,
                b.temps,
                a.spills,
                b.spills,
                a.uniforms,
                b.uniforms,
                if bad { "review" } else { "ok" }
            );
        }
    }
    if worse > 0 {
        eprintln!("review {worse} rows");
        std::process::exit(2);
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
