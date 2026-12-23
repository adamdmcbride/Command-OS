// SPDX-License-Identifier: MIT
use std::{env, fs, path::Path};

fn expected(dynamic: bool, trace: bool, transitions: bool) -> String {
    let mut s=String::from("MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\nPROBE_DEVICE name=V3D 7.1.10.2 api=1.4.370\n");
    for id in 1..=if dynamic { 5 } else { 3 } {
        let origin = u8::from(matches!(id, 2 | 4));
        let explicit = u8::from(matches!(id, 2..=4));
        let mut routes = vec!["capture", "direct"];
        if transitions && id == 4 {
            routes.splice(0..0, ["static7", "triangles"]);
        }
        for route in routes {
            s += &format!(
                "PROBE id={id} route={route} tess=1 points=3 origin={origin} explicit={explicit}\n"
            );
        }
        for scene in [0, 1] {
            s += &format!("SCENE index={scene} vertices=24\n");
            if trace {
                let mut last = None;
                let points: Vec<_> = if id < 4 {
                    vec![3]
                } else {
                    (1..=32)
                        .chain([32, 1])
                        .map(|n| if scene == 0 { n } else { 33 - n })
                        .collect()
                };
                for n in points {
                    if last != Some(n) {
                        s += &format!("PATCH in {n}\nPATCH in {n}\nPATCH out 3\nPATCH out 3\n");
                    }
                    s += &format!("MODE {}\n", 32 + (n - 1));
                    last = Some(n);
                }
            }
            if transitions && id == 4 {
                s += &format!("TRANSITIONS {scene}\n");
                if trace {
                    // Indexed, static, static rebound, indirect, indexed indirect,
                    // ordinary triangles, then a retained dynamic patch count.
                    for n in [11, 7, 7, 5, 6, 0, 19] {
                        if n == 0 {
                            s += "MODE 4\n";
                            continue;
                        }
                        s += &format!(
                            "PATCH in {n}\nPATCH in {n}\nPATCH out 3\nPATCH out 3\nMODE {}\n",
                            31 + n
                        );
                    }
                }
                s += "TRANSITIONS_END\n";
            }
        }
        s += "ENDED\n";
    }
    s
}
fn main() {
    let path = env::args().nth(1).expect("evidence folder");
    let transitions = match env::args().nth(2).as_deref() {
        None => false,
        Some("transitions") => true,
        _ => panic!("unknown case"),
    };
    for (label, dynamic, trace) in [
        ("before", false, false),
        ("fixed_trace", true, true),
        ("fixed", true, false),
        ("repeat", true, false),
        ("restored", false, false),
    ] {
        let read = |suffix: &str| {
            fs::read_to_string(Path::new(&path).join(format!("{label}.{suffix}"))).unwrap()
        };
        assert_eq!(
            read("err"),
            expected(dynamic, trace, transitions),
            "{label}"
        );
        assert_eq!(
            read("out"),
            format!(
                "POINTS_RECORDED dynamic={} submissions=0\n",
                u8::from(dynamic)
            )
        );
    }
    if transitions {
        println!(
            "POINTS_TRANSITIONS_PASS arms=5 draws=156 static=10 dynamic=144 triangles=2 submits=0"
        );
    } else {
        println!("POINTS_PASS arms=5 static=6 dynamic=136 dynamic_records=132 submits=0");
    }
}
