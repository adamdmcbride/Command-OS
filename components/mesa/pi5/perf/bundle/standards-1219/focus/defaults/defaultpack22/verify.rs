// SPDX-License-Identifier: MIT
use std::{env, fs, path::Path};
fn main() {
    let path = env::args().nth(1).expect("evidence directory");
    let read = |name: &str| fs::read_to_string(Path::new(&path).join(name)).unwrap();
    for job in ["apiG22", "apiC22", "apiV22"] {
        let guest = read(&format!("{job}.guest"));
        let receipt = if job == "apiC22" {
            read("apiC22/reverse")
        } else {
            guest.clone()
        };
        assert!(
            guest.ends_with("CLEAN_NAMESPACE rc=0\n")
                && receipt.lines().any(|x| x == "ALL_REVERSED"),
            "{job}"
        );
    }
    for (stage, base) in [("base", "restored"), ("joined", "repeat")] {
        let get = |label: &str, f: &str| read(&format!("apiG22/{label}.{f}"));
        for suffix in ["sha", "fb", "multisample", "wide"] {
            assert_eq!(get(stage, suffix), get(base, suffix));
        }
        assert!(get(stage, "wide").ends_with("RESULT draws=14 pixels=0 errors=0\n"));
        let es = get(stage, "multisample");
        assert!(es.contains("COMPILE accepted=36 rejected=31 mismatches=0\nRECORD dispatches=24\n"));
        let fb = get(stage, "fb");
        assert!(fb.contains("readback_words=0"));
        if stage == "joined" {
            assert!(fb.contains("PASS mode=updated calls=7 errors_checked=6 api_checks=35"))
        }
    }
    for (stage, base) in [("before", "restored"), ("fixed", "repeat")] {
        let get = |label: &str, f: &str| read(&format!("apiC22/{label}.{f}"));
        for suffix in ["req", "limits", "verdict", "tsv"] {
            assert_eq!(get(stage, suffix), get(base, suffix));
        }
        assert!(get(stage, "req")
            .ends_with("checks=3184 formats=3 types=6 allocations=7 pitch=16 base=64\n"));
        assert!(get(stage, "limits").ends_with("rows=28 differences=15 failures=0\n"));
        let expected = if stage == "fixed" {
            "SHIM_VALIDATION_OK invalid=10 dependencies=6 transfers=0\n"
        } else {
            "BASELINE_OK\n"
        };
        assert_eq!(get(stage, "verdict"), expected);
    }
    println!("BUILD_REPLAY_PASS");
}
