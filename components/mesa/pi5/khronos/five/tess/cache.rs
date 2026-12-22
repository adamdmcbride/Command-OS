// SPDX-License-Identifier: MIT
// Only for the no-device pipeline cache fixtures.
use std::{env, fs};
fn effective(n: u8) -> u8 {
    if n == 8 {
        1
    } else {
        n
    }
}
fn expected(writer: u8, fixed: bool) -> String {
    let mut s = String::from("CACHE_SAVED\nCONTROL_PASS\n");
    for reader in 0..9 {
        let mask = if fixed { 7 } else { 4 };
        let hit = u8::from((effective(writer) ^ effective(reader)) & mask == 0);
        s += &format!("FEATURE {reader} GRAPHICS {hit} COMPUTE {hit}\nCONTROL_PASS\n");
    }
    s
}
fn main() {
    let mut args = env::args().skip(1);
    let single = match args.next().as_deref() {
        Some("combined") => false,
        Some("single") => true,
        _ => panic!("choose single or combined"),
    };
    env::set_current_dir(args.next().expect("log directory")).unwrap();
    assert!(args.next().is_none());
    assert_eq!(fs::read_to_string("rc").unwrap(), "0\n");
    let log = fs::read_to_string("chain").unwrap();
    assert!(log.lines().any(|s| s == "CACHE_PASS"));
    if single {
        assert!(log.lines().any(|s| s == "ALL_REVERSED"));
    }
    let prefix = if single { "replay." } else { "" };
    for arm in [
        "base",
        "candidate",
        if single { "reverse" } else { "fixed" },
    ] {
        let fixed = arm == if single { "candidate" } else { "fixed" };
        let mut hits = 0;
        for w in 0..9 {
            let name = format!("{prefix}{arm}.{w}");
            let stderr = fs::read_to_string(format!("{name}.err")).unwrap();
            assert_eq!(
                stderr,
                "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\n".repeat(10)
            );
            let s = fs::read_to_string(&name).unwrap();
            assert_eq!(s, expected(w, fixed), "{name}");
            hits += s.matches("GRAPHICS 1 COMPUTE 1").count();
        }
        assert_eq!(hits, if fixed { 11 } else { 41 });
        println!("{arm} hits={hits}/81 for both graphics and compute");
    }
}
#[test]
fn aliases() {
    assert_eq!(expected(1, true), expected(8, true));
    for n in 0..8 {
        assert!(expected(n, true).contains(&format!("FEATURE {n} GRAPHICS 1 COMPUTE 1\n")));
        for bit in [1, 2, 4] {
            assert_ne!(expected(n, true), expected(n ^ bit, true));
            assert_eq!(expected(n, false) == expected(n ^ bit, false), bit != 4);
        }
    }
}
