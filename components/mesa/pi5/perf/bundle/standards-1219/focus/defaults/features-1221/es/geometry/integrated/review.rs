// SPDX-License-Identifier: MIT
use std::{collections::BTreeMap, env, fs, path::Path};
const ARMS: [&str; 8] = [
    "before", "traced", "resolved", "fixed", "reversed", "repeat", "complete", "restored",
];
const INPUTS: [(&str, u32, u32); 8] = [
    ("ordinary", 5, 1),
    ("replay", 5, 1),
    ("ordinary3", 5, 3),
    ("replay3", 5, 3),
    ("zero", 5, 0),
    ("replaced", 2, 2),
    ("empty", 0, 1),
    ("after", 5, 1),
];
fn trace(arm: &str, single: Option<usize>, fault: bool) -> String {
    let trace = matches!(arm, "resolved" | "traced");
    let fixed = matches!(arm, "fixed" | "resolved" | "repeat" | "complete");
    let mut s = String::from("MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\n");
    for (i, (name, count, instances)) in INPUTS.into_iter().enumerate() {
        if single.is_some_and(|j| i != j) {
            continue;
        }
        if trace && (single.is_some() || i == 0 || i == 5) && count > 0 && (!fault || i == 0) {
            s += &format!("SYNTHETIC vertices={count}\n");
        }
        s += &format!("GS_BEGIN {name} count={count} instances={instances}\n");
        let ordinary = matches!(i, 0 | 2 | 7);
        if !ordinary && !fixed && instances != 0 {
            s += "MESA: error: Command GS: unsupported record layout or draw\n";
        } else if trace && count * instances > 0 && !(fault && i == 5) {
            s += &format!(
                "GS_RECORD first=0 count={count} instances={instances} stride=24 bytes={}\n",
                24 * count * instances
            );
        }
        if fault && (matches!(i, 2 | 7) || (arm == "resolved" && matches!(i, 1 | 3))) {
            s += "MESA: error: Could not prepare V3D binning dependencies\n";
        }
        if fault {
            s += "MESA: error: Export failed\n";
            // Rebinding the feedback buffer follows the zero-instance finish.
            if i == 4 {
                s += "MESA: error: Could not prepare V3D binning dependencies\n";
            }
        }
    }
    if !fault {
        s += "MESA: error: Export failed\n";
    }
    s
}
fn main() {
    let root = env::args().nth(1).expect("capture directory");
    let mut files = BTreeMap::new();
    let archived = env::args().nth(2).as_deref() == Some("--archive");
    if archived {
        let manifest = fs::read_to_string(Path::new(&root).join("captures.sha")).unwrap();
        for line in manifest.lines() {
            let (digest, name) = line.split_once("  ").unwrap();
            assert!(digest.len() == 64 && digest.bytes().all(|c| c.is_ascii_hexdigit()));
            assert!(files.insert(name.to_owned(), digest.to_owned()).is_none());
        }
        assert_eq!(files.len(), 512);
    }
    let mut n = 0;
    for arm in ARMS {
        for mode in ["desktop", "updated"] {
            let id = if mode == "desktop" {
                "4.6 (Core Profile)"
            } else {
                "OpenGL ES 3.2"
            };
            for rep in 1..=2 {
                let mut validate = |prefix: &str, one: Option<usize>, fault: bool| {
                    let key = format!("{prefix}{arm}.{mode}{rep}");
                    let expected=format!("renderer=V3D 7.1.10.2 version={id} Mesa 27.0.0-devel (git-5040b58efe) listed={}\nGS_DONE mode={mode} cases={} readback_words=0\n",u8::from(mode=="updated"),if one.is_some(){1}else{8});
                    for (suffix, want) in [("out", expected), ("err", trace(arm, one, fault))] {
                        let name = format!("{key}.{suffix}");
                        let file = if archived {
                            Path::new(&root)
                                .join("records")
                                .join(files.remove(&name).expect("missing output"))
                        } else {
                            Path::new(&root).join(&name)
                        };
                        assert_eq!(fs::read_to_string(&file).unwrap(), want, "{}", name);
                    }
                    n += 1;
                };
                validate("", None, true);
                validate("batch.", None, false);
                if !matches!(arm, "repeat" | "reversed") {
                    for (index, (label, _, _)) in INPUTS.iter().enumerate() {
                        validate(&format!("{label}."), Some(index), false);
                    }
                }
            }
        }
    }
    assert!(files.is_empty());
    assert_eq!(n, 256);
    println!("JOINED_PASS fault_runs=32 batch_runs=32 isolated_runs=192 attempts=704 gpu=false");
}
