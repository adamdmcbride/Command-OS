// SPDX-License-Identifier: MIT
use std::{env, fs, path::Path};

const CASES: [(&str, u32, u32); 8] = [
    ("ordinary", 5, 1),
    ("replay", 5, 1),
    ("ordinary3", 5, 3),
    ("replay3", 5, 3),
    ("zero", 5, 0),
    ("replaced", 2, 2),
    ("empty", 0, 1),
    ("after", 5, 1),
];
fn packets(log: &str, arm: &str, software: bool) -> Option<u32> {
    let fixed = matches!(arm, "resolved" | "repeat" | "complete" | "fixed");
    let observed = matches!(arm, "traced" | "resolved");
    let mut draws = Vec::new();
    let mut captured = Vec::new();
    let mut stride = None;
    let mut errors = 0;
    let mut param = 0;
    for s in log.lines() {
        if s.starts_with("GS_BEGIN ") {
            let (name, count, instances) = CASES[draws.len()];
            assert_eq!(
                s,
                format!("GS_BEGIN {name} count={count} instances={instances}")
            );
            draws.push((0, 0));
        } else if s.starts_with("GS_RECORD ") {
            assert!(observed);
            let (_, count, instances) = CASES[draws.len() - 1];
            let n = s
                .split_whitespace()
                .find_map(|v| v.strip_prefix("stride="))
                .unwrap()
                .parse::<u32>()
                .unwrap();
            assert_ne!(n, 0);
            if let Some(old) = stride.replace(n) {
                assert_eq!(old, n);
            }
            let size = n
                .checked_mul(count)
                .unwrap()
                .checked_mul(instances)
                .unwrap();
            assert_eq!(
                s,
                format!(
                    "GS_RECORD first=0 count={count} instances={instances} stride={n} bytes={size}"
                )
            );
            draws.last_mut().unwrap().0 += 1;
        } else if s == "MESA: error: Command GS: unsupported record layout or draw" {
            draws.last_mut().unwrap().1 += 1;
        } else if let Some(value) = s.strip_prefix("SYNTHETIC vertices=") {
            captured.push(value.parse::<u32>().unwrap());
        } else if s == "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096" {
            param += 1;
        } else if s == "MESA: error: Export failed" {
            errors += 1;
        } else {
            panic!("unexpected {s}");
        }
    }
    assert_eq!(draws.len(), CASES.len());
    if observed {
        assert_eq!(captured, [5, 2]);
    } else {
        assert!(captured.is_empty());
    }
    if software {
        assert_eq!((param, errors), (0, 0));
    } else {
        assert_eq!((param, errors), (1, 8));
    }
    for ((label, n, i), (records, refused)) in CASES.iter().zip(draws) {
        let source = !matches!(*label, "ordinary" | "ordinary3" | "after");
        assert_eq!(
            records,
            i32::from(observed && *n > 0 && *i > 0 && (!source || fixed)),
            "{arm} {label}"
        );
        assert_eq!(
            refused,
            i32::from(!software && !fixed && *i > 0 && source),
            "{arm} {label}"
        );
    }
    stride
}
fn main() {
    let folder = env::args().nth(1).expect("directory");
    let read = |name: &str| fs::read_to_string(Path::new(&folder).join(name)).unwrap();
    assert_eq!(read("rc"), "0\n");
    let software = match env::args().nth(2).as_deref() {
        Some("software") => true,
        Some("shim") => false,
        _ => panic!("expected software or shim"),
    };
    let arms: &[&str] = if software {
        &["gs"]
    } else {
        &[
            "before", "traced", "resolved", "fixed", "reversed", "repeat", "complete", "restored",
        ]
    };
    let mut strides = vec![];
    for &arm in arms {
        if !software {
            assert_eq!(read(&format!("{arm}.fb")), "renderer=V3D 7.1.10.2 version=OpenGL ES 3.2 Mesa 27.0.0-devel (git-5040b58efe) listed=1\nPASS mode=updated calls=7 errors_checked=6 api_checks=35 readback_words=0\n");
            let mut diag = "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\n".to_owned();
            if matches!(arm, "traced" | "resolved") {
                for n in [5, 5, 15, 10, 10, 2, 8, 0] {
                    diag += &format!("SYNTHETIC vertices={n}\n");
                }
            }
            diag += "MESA: error: Export failed\n";
            assert_eq!(read(&format!("{arm}.fberr")), diag);
        }
        for es in [false, true] {
            let mode = match (es, software) {
                (false, false) => "desktop",
                (true, false) => "updated",
                (false, true) => "reference",
                (true, true) => "software-es",
            };
            let provider = if software {
                "llvmpipe (LLVM 19.1.7, 128 bits)"
            } else {
                "V3D 7.1.10.2"
            };
            let version = if es {
                "OpenGL ES 3.2"
            } else {
                "4.6 (Core Profile)"
            };
            let listed = u8::from(es);
            let words = if software { 256 } else { 0 };
            let out=format!("renderer={provider} version={version} Mesa 27.0.0-devel (git-5040b58efe) listed={listed}\nGS_DONE mode={mode} cases=8 readback_words={words}\n");
            for i in 1..=2 {
                let file = format!("{arm}.{mode}{i}");
                assert_eq!(read(&format!("{file}.out")), out, "{file}");
                let err = read(&format!("{file}.err"));
                assert_eq!(read(&format!("{arm}.{mode}1.err")), err);
                if let Some(s) = packets(&err, arm, software) {
                    strides.push(s);
                }
            }
        }
    }
    if !software {
        assert_eq!(strides.len(), 8);
        assert_eq!(strides, [24; 8]);
    }
    println!(
        "GEOMETRY_PASS software={software} calls={} physical=false",
        arms.len() * 32
    );
}
