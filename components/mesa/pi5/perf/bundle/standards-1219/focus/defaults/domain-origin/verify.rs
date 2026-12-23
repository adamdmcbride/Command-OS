// SPDX-License-Identifier: MIT
use std::{env, fs, path::Path};

fn expected(dynamic: bool, trace: bool) -> String {
    let mut s=String::from("MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\nPROBE_DEVICE name=V3D 7.1.10.2 api=1.4.370\n");
    for id in 1..=if dynamic { 5 } else { 3 } {
        let origin = u8::from(matches!(id, 2 | 4));
        let explicit = u8::from(matches!(id, 2..=4));
        for route in ["capture", "direct"] {
            s += &format!(
                "PROBE id={id} route={route} tess=1 points=3 origin={origin} explicit={explicit}\n"
            );
        }
        for scene in [0, 1] {
            s += &format!("SCENE index={scene} vertices=24\n");
            if trace {
                // The fixture is CCW. Upper-left flips winding. The command
                // stream needs a record on transitions, not repeated setters.
                if id < 4 {
                    s += &format!("WIND {}\n", 1 - origin);
                } else {
                    let mut last = None;
                    for value in [0, 1, 1, 0, 0, 1] {
                        let next = value ^ scene;
                        if last != Some(next) {
                            s += &format!("WIND {}\n", 1 - next);
                        }
                        last = Some(next);
                    }
                }
            }
        }
        s += "ENDED\n";
    }
    s
}
fn main() {
    let path = env::args().nth(1).expect("evidence folder");
    for (label, dynamic, trace) in [
        ("before", false, false),
        ("base_trace", false, true),
        ("fixed_trace", true, true),
        ("fixed", true, false),
        ("repeat", true, false),
        ("restored", false, false),
    ] {
        let read = |suffix: &str| {
            fs::read_to_string(Path::new(&path).join(format!("{label}.{suffix}"))).unwrap()
        };
        assert_eq!(read("err"), expected(dynamic, trace), "{label}");
        assert_eq!(
            read("out"),
            format!(
                "ORIGIN_RECORDED dynamic={} submissions=0\n",
                u8::from(dynamic)
            )
        );
    }
    println!("DOMAIN_REPLAY_PASS arms=6 static=6 dynamic=24 dynamic_records=16 submits=0");
}
