// SPDX-License-Identifier: MIT
// Check key separation independently from shader text on the pinned V3DV builds.
use std::{collections::BTreeSet, env, fs};
fn parse(data: &str, stats: bool) -> (Vec<String>, String) {
    let mut keys = Vec::new();
    let mut code = String::new();
    let mut rows = data.lines();
    for mode in [0, 3, 1, 2, 4, 0, 3] {
        let key = rows
            .next()
            .unwrap()
            .strip_prefix(&format!("KEY {mode} "))
            .unwrap();
        assert_eq!(key.len(), 64);
        assert!(key.bytes().all(|c| c.is_ascii_hexdigit()));
        keys.push(key.to_owned());
        for (name, reads, writes) in [
            ("TCS (Render)", 64, 68),
            ("TCS (Binning)", if stats { 68 } else { 64 }, 68),
            ("TES (Render)", 66, 4),
            ("TES (Binning)", 66, 6),
        ] {
            assert_eq!(rows.next().unwrap(), format!("BEGIN {mode} {name}"));
            let (mut r, mut w) = (0, 0);
            loop {
                let row = rows.next().unwrap();
                if row == "END" {
                    break;
                }
                assert!(!row.starts_with("KEY ") && !row.starts_with("BEGIN "));
                r += usize::from(row.contains("ldvpm"));
                w += usize::from(row.contains("stvpm"));
                code += row;
                code.push('\n');
            }
            assert_eq!((r, w), (reads, writes));
            code.push_str("END\n");
        }
    }
    assert_eq!(rows.next(), Some("CONTROL_PASS"));
    assert!(rows.next().is_none());
    for i in [1, 4, 5, 6] {
        assert_eq!(keys[i], keys[0]);
    }
    assert_eq!(keys.iter().collect::<BTreeSet<_>>().len(), 3);
    (keys, code)
}
fn main() {
    let args: Vec<_> = env::args().collect();
    assert_eq!(
        args.len(),
        4,
        "expected original, candidate and restored directories"
    );
    let mut seen = BTreeSet::new();
    for mode in ["independent", "dependent"] {
        let mut controls = Vec::new();
        for flag in 0..=1 {
            let mut arms = Vec::new();
            for dir in &args[1..] {
                let mut pair = Vec::new();
                for n in 1..=2 {
                    let path = format!("{dir}/{mode}.{flag}.{n}");
                    assert_eq!(
                        fs::read_to_string(format!("{path}.err")).unwrap(),
                        "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\n"
                    );
                    pair.push(fs::read_to_string(path).unwrap());
                }
                assert!(pair[0] == pair[1]);
                arms.push(parse(&pair[0], flag == 1));
            }
            assert!(arms[0] == arms[2] && arms[0].1 == arms[1].1);
            seen.extend(arms[1].0.iter().cloned());
            controls.push(arms.remove(0));
        }
        assert_eq!(controls[0].0, controls[1].0);
        assert!(controls[0].1 != controls[1].1);
    }
    assert_eq!(seen.len(), 12);
    println!("V3DV stages=672 builds=3 programs=2 features=2 trial_keys=12 restored=1");
}
