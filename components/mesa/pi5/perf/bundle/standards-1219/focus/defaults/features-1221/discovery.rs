// SPDX-License-Identifier: MIT
use std::{collections::BTreeMap, env, fs, path::Path};
type Fields = BTreeMap<String, u32>;
fn table(path: &Path) -> Fields {
    let mut rows = Fields::new();
    for line in fs::read_to_string(path).unwrap().lines() {
        let (k, v) = line.rsplit_once('\t').unwrap();
        assert_eq!(k.split('\t').count(), 3);
        assert!(
            rows.insert(
                if k.starts_with("opencl\til\t") {
                    line.to_owned()
                } else {
                    k.to_string()
                },
                v.parse().unwrap()
            )
            .is_none(),
            "{k}"
        );
    }
    rows
}
fn main() {
    let root = env::args().nth(1).expect("features-1221");
    let dir = Path::new(&root);
    let base = dir.join("../coverage/evidence/imcaps3");
    let cldir = dir.join("cl/evidence/v3d");
    let mut cl = table(&base.join("cl1.tsv"));
    for scope in ["extension", "platform"] {
        assert_eq!(
            cl.insert(format!("opencl\t{scope}\tcl_ext_migrate_memobject"), 1),
            None
        );
    }
    *cl.get_mut("opencl\tproperty\tCL_PLATFORM_EXTENSION_COUNT")
        .unwrap() += 1;
    *cl.get_mut("opencl\tend\topencl").unwrap() += 2;
    assert_eq!(cl, table(&cldir.join("fixed.tsv")));
    for arm in ["before", "fixed", "repeat", "restored"] {
        assert_eq!(
            fs::read_to_string(cldir.join(format!("{arm}.verdict"))).unwrap(),
            if matches!(arm, "before" | "restored") {
                "BASELINE_OK\n"
            } else {
                "SHIM_VALIDATION_OK invalid=10 dependencies=6 transfers=0\n"
            }
        );
        assert!(fs::read(cldir.join(format!("{arm}.verr")))
            .unwrap()
            .is_empty());
    }
    println!("OPENCL_EXTENSION_DELTA_PASS device=1 platform=1");
}
