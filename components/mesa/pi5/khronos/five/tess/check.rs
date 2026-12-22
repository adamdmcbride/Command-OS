// SPDX-License-Identifier: MIT
// rustc --edition 2021 check.rs && ./check BUILD_LOG_DIR
use std::{collections::BTreeSet, env, fs};
const PARAM: &str = "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096";
fn read(file: &str) -> String {
    let s = fs::read_to_string(file).unwrap_or_else(|e| panic!("{file} {e}"));
    assert!(s.ends_with('\n'), "{file}");
    s
}

fn check_stage(old: &str, new: &str, counts: (usize, usize), remove: bool) {
    let pair = |s: &str| (s.matches("tmud,").count(), s.matches("tmua").count());
    assert_eq!(pair(old), counts, "old {old}");
    assert_eq!(pair(new), if remove { (0, 0) } else { counts }, "new {new}");
    if remove {
        assert!(new.lines().any(|l| !l.is_empty()) && new.lines().count() < old.lines().count());
    } else {
        assert_eq!(old, new);
    }
}
fn gl(s: &str) -> Vec<String> {
    let mut lines = s.lines();
    assert_eq!(lines.next(), Some(PARAM));
    let mut code = vec![];
    for stage in [
        "FRAGMENT",
        "TESS_EVAL",
        "TESS_EVAL_BIN",
        "TESS_CTRL",
        "TESS_CTRL_BIN",
        "VERTEX",
        "VERTEX_BIN",
        "FRAGMENT",
        "TESS_CTRL",
        "TESS_CTRL_BIN",
    ] {
        let h = lines.next().unwrap();
        assert!(
            h.starts_with(&format!("MESA: info: MESA_SHADER_{stage} prog "))
                && h.ends_with(" QPU:")
        );
        let mut text = String::new();
        loop {
            let line = lines.next().unwrap();
            if line == "MESA: info: " {
                break;
            }
            let opcode = &line.strip_prefix("MESA: info: 0x").unwrap()[..16];
            u64::from_str_radix(opcode, 16).unwrap();
            text.push_str(line);
            text.push('\n');
        }
        let db = lines.next().unwrap();
        let id = if code.len() < 7 { 1 } else { 6 };
        assert!(
            db.starts_with(&format!(
                "MESA: info: SHADER-DB-GLSL{id} - MESA_SHADER_{stage} shader: {} inst,",
                text.lines().count()
            )) && db.contains("0:0 spills:fills"),
            "{db}"
        );
        code.push(text);
    }
    assert_eq!(lines.next(), None);
    code
}
fn vk(s: &str) -> Vec<String> {
    let mut it = s.lines();
    let mut stages = vec![];
    for mode in [0, 3, 1, 2, 4, 0, 3] {
        assert!(it.next().unwrap().starts_with(&format!("KEY {mode} ")));
        for shader in [
            "TCS (Render)",
            "TCS (Binning)",
            "TES (Render)",
            "TES (Binning)",
        ] {
            assert_eq!(it.next().unwrap(), format!("BEGIN {mode} {shader}"));
            let mut body = String::new();
            loop {
                let line = it.next().unwrap();
                if line == "END" {
                    break;
                }
                body.push_str(line);
                body.push('\n');
            }
            assert!(body.contains("nop"));
            stages.push(body);
        }
    }
    assert_eq!(it.next(), Some("CONTROL_PASS"));
    assert_eq!(it.next(), None);
    assert_eq!(stages[..8], stages[20..]);
    stages
}

fn main() {
    env::set_current_dir(env::args().nth(1).unwrap()).unwrap();
    for api in ["gl", "es"] {
        let file = |arm: &str, suffix: &str| read(&format!("{arm}.teclient.{api}.{suffix}"));
        let base = file("base", "err");
        assert_eq!(base, file("reverse", "err"));
        let out = file("base", "out");
        assert_eq!(out, file("candidate", "out"));
        assert_eq!(out, file("reverse", "out"));
        assert_eq!(out.lines().count(), 123);
        let version = if api == "gl" {
            "gl46 renderer=V3D 7.1.10.2 version=4.6 (Core Profile) Mesa 27.0.0-devel (git-5040b58efe) glsl=4.60"
        } else {
            "es32 renderer=V3D 7.1.10.2 version=OpenGL ES 3.2 Mesa 27.0.0-devel (git-5040b58efe) glsl=OpenGL ES GLSL ES 3.20"
        };
        assert_eq!(
            out.lines().next().unwrap(),
            format!("CONTEXT compile {version}")
        );
        for (i, l) in out.lines().skip(1).take(121).enumerate() {
            assert_eq!(
                l,
                format!(
                    "SUBMITTED {} controlWrites={} discard={}",
                    i + 1,
                    u8::from(i % 8 >= 4),
                    u8::from(matches!(i % 4, 1 | 2))
                )
            );
        }
        for (name, rows) in [("prior", 967), ("stores", 14)] {
            let stats = |arm: &str| read(&format!("{arm}.{name}.{api}.stats"));
            let a = stats("base");
            assert_eq!(a.lines().count(), rows);
            assert_eq!(a, stats("candidate"));
            assert_eq!(a, stats("reverse"));
        }
        assert!(out.ends_with("COMPILE_ONLY_PASS\n"));
        let old = gl(&base);
        let new = gl(&file("candidate", "err"));
        for i in 0..10 {
            check_stage(
                &old[i],
                &new[i],
                if matches!(i, 1 | 2 | 8 | 9) {
                    (1, 2)
                } else {
                    (0, 0)
                },
                matches!(i, 1 | 8),
            );
            if matches!(i, 1 | 8) {
                println!(
                    "{api} {i} {} -> {}",
                    old[i].lines().count(),
                    new[i].lines().count()
                );
            }
        }
    }
    let mut compute = BTreeSet::new();
    let mut graphics = BTreeSet::new();
    for shape in ["independent", "dependent"] {
        let mut old_keys = [vec![], vec![]];
        let mut stats_keys = vec![];
        for flag in 0..=8 {
            let file = |arm: &str| {
                let f = format!("{arm}.{shape}{flag}");
                for i in [1, 2] {
                    assert_eq!(read(&format!("{f}.{i}.err")), format!("{PARAM}\n"));
                }
                let first = read(&format!("{f}.1"));
                assert_eq!(first, read(&format!("{f}.2")));
                first
            };
            let base = file("base");
            assert_eq!(base, file("reverse"));
            let candidate = file("candidate");
            let a = keys(&base, flag);
            let b = keys(&candidate, flag);
            // The baseline already changes keys for nullDescriptor, but aliases
            // the statistics and min/max sampler compiler settings within each set.
            let domain = (flag >> 2) & 1;
            if flag == 0 || flag == 4 {
                old_keys[domain] = a.clone();
            }
            assert_eq!(old_keys[domain], a);
            if flag >= 4 {
                assert!(old_keys[0].iter().all(|k| !old_keys[1].contains(k)));
            }
            assert!(b.iter().all(|k| !a.contains(k)));
            if flag == 1 {
                stats_keys = b.clone();
            }
            if flag == 8 {
                assert_eq!(stats_keys, b);
            } else {
                if shape == "independent" {
                    assert!(compute.insert(b[0].clone()));
                } else {
                    assert!(compute.contains(&b[0]));
                }
                for k in &b[1..5] {
                    assert!(graphics.insert(k.clone()));
                }
            }
            if flag > 1 {
                continue;
            }
            let old = vk(base.split_once('\n').unwrap().1);
            let new = vk(candidate.split_once('\n').unwrap().1);
            for i in 0..28 {
                let extra = match i % 4 {
                    1 => 3 * flag,
                    3 => flag,
                    _ => 0,
                };
                let reload = usize::from(i % 4 >= 2 && shape == "dependent");
                check_stage(
                    &old[i],
                    &new[i],
                    (1 + extra, 2 + extra + reload),
                    shape == "independent" && i % 2 == 0,
                );
            }
            println!("{shape} stats={flag} checked {} stages", old.len());
        }
    }
    assert_eq!((compute.len(), graphics.len()), (8, 64));
    assert!(compute.is_disjoint(&graphics));
    println!("TESS_QPU_PASS compute=8 graphics=64");
}
fn keys(s: &str, flag: usize) -> Vec<String> {
    let mut it = s.lines();
    let mut out = vec![it
        .next()
        .unwrap()
        .strip_prefix("COMPUTE ")
        .unwrap()
        .to_owned()];
    let mut short = vec![];
    for l in it {
        if l.starts_with("KEY ") {
            short.push(l);
        } else if flag > 1 {
            assert_eq!(l, "CONTROL_PASS");
        }
    }
    assert!(s.ends_with("CONTROL_PASS\n"));
    assert_eq!(short.len(), 7);
    if flag > 1 {
        assert_eq!(s.lines().count(), 9);
    }
    for (l, i) in short.iter().zip([0, 3, 1, 2, 4, 0, 3]) {
        out.push(l.strip_prefix(&format!("KEY {i} ")).unwrap().to_owned());
    }
    assert!(out
        .iter()
        .all(|k| k.len() == 64 && k.bytes().all(|x| x.is_ascii_hexdigit())));
    assert_eq!(out.iter().collect::<BTreeSet<_>>().len(), 5);
    assert_eq!(out[2], out[5]);
    assert_eq!(out[1..3], out[6..]);
    out
}
#[test]
fn guard_stage_ownership() {
    let body = "tmud, rf2\ntmua, rf3\ntmuau, rf4\nnop\n";
    check_stage(body, "nop\n", (1, 2), true);
    for (candidate, drop) in [
        (body, true),
        ("nop\n", false),
        ("", true),
        ("tmua, rf3\n", true),
    ] {
        assert!(std::panic::catch_unwind(|| check_stage(body, candidate, (1, 2), drop)).is_err());
    }
}
#[test]
fn guard_keys() {
    let mut s = format!("COMPUTE {:064x}\n", 0);
    for (mode, id) in [(0, 1), (3, 2), (1, 3), (2, 4), (4, 2), (0, 1), (3, 2)] {
        s += &format!("KEY {mode} {id:064x}\n");
    }
    s += "CONTROL_PASS\n";
    keys(&s, 3);
    for bad in [
        s.replace("KEY 3", "KEY 0"),
        s.replace(&format!("{:064x}", 4), &format!("{:064x}", 2)),
        s.replace("CONTROL_PASS", ""),
        s.replace("CONTROL_PASS", "CONTROL_PASS\nCONTROL_PASS"),
    ] {
        assert!(std::panic::catch_unwind(|| keys(&bad, 3)).is_err());
    }
}
