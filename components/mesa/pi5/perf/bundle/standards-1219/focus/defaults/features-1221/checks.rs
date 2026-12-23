// SPDX-License-Identifier: MIT
use std::{env, fs, path::Path};
fn main() {
    let root = env::args().nth(1).expect("features-1221 directory");
    let read = |api: &str, name: &str| {
        fs::read_to_string(Path::new(&root).join(api).join("evidence").join(name)).unwrap()
    };
    let egl = |name: &str| read("egl", name);
    let es = |name: &str| read("es", name);
    assert_eq!(egl("rc"), "0\n");
    let bad = [
        "round_down",
        "strict_cll",
        "strict_fall",
        "cll_round_zero",
        "pq_over",
        "hlg_over",
        "rgb_over",
        "new_client",
        "new_below_min",
        "new_zero_range",
    ];
    for arm in ["before", "fixed", "reversed", "repeat", "restored"] {
        let fixed = matches!(arm, "fixed" | "repeat");
        let log = egl(&format!("{arm}.out"));
        assert_eq!(log, egl(if fixed { "fixed.out" } else { "before.out" }));
        assert!(egl(&format!("{arm}.err")).is_empty());
        assert_eq!(egl(&format!("{arm}.rc")), if fixed { "0\n" } else { "1\n" });
        let rows: Vec<_> = log.lines().collect();
        assert_eq!(rows.len(), 22);
        let mut errors = Vec::new();
        for line in &rows[..21] {
            if line.ends_with(" ok=0") {
                errors.push(line.split_ascii_whitespace().next().unwrap());
            } else {
                assert!(line.ends_with(" ok=1"));
            }
        }
        if fixed {
            assert!(errors.is_empty());
        } else {
            assert_eq!(errors, bad);
        }
        assert_eq!(
            rows[21],
            format!(
                "checks=21 errors={} requests=21 releases=21 commits=21 surfaces=21",
                errors.len()
            )
        );
        let retry = egl(&format!("{arm}.retry"));
        assert_eq!(retry, egl("before.retry"));
        assert!(retry.ends_with("checks=8 errors=0 refusals=3\n"));
    }
    assert_eq!(es("rc"), "0\n");
    for arm in ["base", "joined", "observed", "repeat", "restored"] {
        let fixed = matches!(arm, "joined" | "observed" | "repeat");
        let expected = if fixed {
            "1\nPASS mode=updated calls=7 errors_checked=6 api_checks=35"
        } else {
            "0\nPASS mode=parent calls=0 errors_checked=0 api_checks=4"
        };
        let mut err = "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\n".to_owned();
        if arm == "observed" {
            for count in [1, 3, 2, 1, 4, 1] {
                err += &format!("REPLAY first=0 vertices=0 instances={count}\n");
            }
        }
        err += "MESA: error: Export failed\n";
        for rep in [1, 2] {
            assert_eq!(es(&format!("{arm}.{rep}.out")),format!("renderer=V3D 7.1.10.2 version=OpenGL ES 3.2 Mesa 27.0.0-devel (git-5040b58efe) listed={expected} readback_words=0\n"));
            assert_eq!(es(&format!("{arm}.{rep}.err")), err);
        }
    }
    println!("ARM_CAPTURE_PASS EGL failures=10->0->10->0->10 retry=8 ES arms=5 repeats=2 calls=7 invalid=6 hardware_readbacks=0");
}
