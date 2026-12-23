// SPDX-License-Identifier: MIT
use std::{env, fs, path::Path};

fn reference(changed: bool, shim: bool) -> String {
    let mut result = String::new();
    let mut held = 0;
    for mode in 0..6 {
        for phase in 0..3 {
            let status = if phase != 2 {
                -81
            } else if shim {
                -5
            } else {
                0
            };
            let released = changed || status == 0;
            let mask = if released { 7 } else { 0 };
            let queries = if released { 3 } else { 0 };
            held += 3 - queries;
            result.push_str(&format!("LIFETIME mode={mode} phase={phase} status={status} mask={mask} queries={queries}\n"));
        }
    }
    result.push_str(&format!(
        "LIFETIME_OK events=18 objects=54 held={held} queries={}\n",
        54 - held
    ));
    result
}

fn main() {
    let mut args = env::args().skip(1);
    let root = args.next().expect("capture directory");
    let path = Path::new(&root);
    let shim = match args.next().as_deref() {
        Some("shim") => true,
        Some("software") => false,
        _ => panic!("expected software or shim"),
    };
    assert!(args.next().is_none());
    let read = |name: &str| fs::read_to_string(path.join(name)).unwrap();
    assert_eq!(read("rc"), "0\n");
    let mut n = 0;
    for arm in ["before", "fixed", "rollback", "repeat", "restored"] {
        if shim && arm == "rollback" {
            continue;
        }
        let expected = reference(matches!(arm, "fixed" | "repeat"), shim);
        let fixed = matches!(arm, "fixed" | "repeat");
        let pitch = if fixed { (128, 128) } else { (384, 640) };
        let (mode, different) = if fixed { ("fixed", 0) } else { ("parent", 2) };
        let (transfers, rejected) = match (shim, fixed) {
            (true, _) => (0, 0),
            (false, true) => (4, 0),
            (false, false) => (2, 2),
        };
        let axis = format!(
            "ignored=0 slice=128\nignored=1 slice=128\nignored=3 slice={}\nignored=5 slice={}\n\
             AXES mode={mode} metadata=5 different={different} transfers={transfers} rejected={rejected}\n",
            pitch.0, pitch.1
        );
        assert_eq!(read(&format!("{arm}.axis")), axis, "{arm}");
        if !shim {
            assert_eq!(
                read(&format!("{arm}.mirror")),
                "CORE_MIRROR stale=0 payload=896 guard=896 readback=896\n"
            );
            assert_eq!(read(&format!("{arm}.migrate")),"MIGRATE_OK invalid=10 dependencies=6 core=2 ext=2 host_bytes=28160 readback_bytes=26368\n");
            for test in ["migrate", "mirror"] {
                assert!(read(&format!("{arm}.{test}.err")).is_empty());
            }
        } else {
            assert_eq!(
                read(&format!("{arm}.verdict")),
                "SHIM_VALIDATION_OK invalid=10 dependencies=6 transfers=0\n"
            );
            assert!(read(&format!("{arm}.verr")).is_empty());
        }
        for rep in 1..=2 {
            let key = format!("{arm}.{rep}");
            assert_eq!(read(&format!("{key}.out")), expected, "{key}");
            let err = read(&format!("{key}.err"));
            assert_eq!(
                err,
                if shim {
                    "MESA: error: Export failed\nMESA: error: Export failed\nRusticl: context teardown fence failed\n".repeat(6)
                } else {
                    String::new()
                },
                "{key}"
            );
            n += 1;
        }
    }
    println!(
        "MIGRATION_LIFETIME_PASS shim={shim} events={} objects={} physical_transfers=0",
        18 * n,
        54 * n
    );
}
