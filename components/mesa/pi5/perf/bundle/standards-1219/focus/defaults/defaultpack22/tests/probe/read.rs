// SPDX-License-Identifier: MIT
// Record-only V3DV trace. The client refuses /dev/dri and never submits.
use std::{env,fs,path::Path};

fn expected(shape: &str, fixed: bool, parent_forward: u8) -> String {
    let mut log = String::from("MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\nPROBE_DEVICE name=V3D 7.1.10.2 api=1.4.370\n");
    let point = u8::from(shape == "point");
    let line = u8::from(shape == "line");
    let forward = if fixed {point | line} else {parent_forward};
    for id in 1..=5 {
        let origin = u8::from(matches!(id, 2 | 4));
        let explicit = u8::from(matches!(id, 2..=4));
        for route in ["capture", "direct"] {
            log += &format!("PROBE id={id} route={route} tess=1 points=3 origin={origin} explicit={explicit}\n");
        }
        for scene in [0,1] {
            log += &format!("SCENE index={scene} vertices=24\n");
            let sizes:Vec<_> = if id<4 {vec![3]} else {
                (1..=32).chain([32,1]).map(|n| if scene==0 {n} else {33-n}).collect()
            };
            let mut last = None;
            for n in sizes {
                if last != Some(n) {
                    log += &format!("PATCH in {n}\nPATCH in {n}\nPATCH out 3\nPATCH out 3\n");
                    log += &format!("RASTER_TES point={point} line={line}\n");
                }
                if last.is_none() {
                    log += &format!("RASTER_CFG cull=1 forward={forward} reverse=1\n");
                    if fixed && point==1 { log += "RASTER_DEFAULT 1\n"; }
                }
                log += &format!("MODE {}\n",31+n);
                last = Some(n);
            }
        }
        log += "ENDED\n";
    }
    log
}

fn main() {
    let root=env::args().nth(1).expect("trace directory");
    let read=|name:&str|fs::read_to_string(Path::new(&root).join(name)).expect(name);
    // Require a single consistent input-assembly-only decision from both
    // original arms. Either possible value gives a concrete counterexample.
    let old = read("before.tri.err");
    let parent_forward=(0..=1).find(|&n|old==expected("tri",false,n)).expect("unexpected parent");
    for shape in ["tri","line","point"] {
        for label in ["before","fixed","repeat","restored"] {
            let prefix=format!("{label}.{shape}");
            let changed=matches!(label,"fixed"|"repeat");
            assert_eq!(read(&format!("{prefix}.out")), "POINTS_RECORDED dynamic=1 submissions=0\n", "{prefix}");
            let actual=read(&format!("{prefix}.err"));
            let want=expected(shape,changed,parent_forward);
            if actual!=want {
                let matched=actual.lines().zip(want.lines()).take_while(|(a,b)|a==b).count();
                panic!("{prefix} diverged after {matched} lines, saw {:?}, expected {:?}",
                       actual.lines().nth(matched),want.lines().nth(matched));
            }
        }
    }
    println!("RASTER_PASS shapes=3 arms=4 draws_per_shape_arm=142 parent_forward={parent_forward} submissions=0");
}
