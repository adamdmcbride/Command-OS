// SPDX-License-Identifier: MIT
// Emit just the tested functions from a pinned Mesa source directory.
use std::{env, fs, path::Path};
fn main() {
    let args: Vec<_> = env::args().collect();
    assert_eq!(args.len(), 2);
    let root = Path::new(&args[1]).join("src/broadcom/vulkan");
    for (file, names) in [
        ("v3dv_timeline.cpp", "v3dv_timeline_create_temp v3dv_timeline_destroy_temp v3dv_timeline_prepare_waits v3dv_timeline_finish_waits v3dv_timeline_signal"),
        ("v3dv_device.c", "destroy_queue_syncs"),
        ("v3dv_video.cpp", "v3dv_queue_finish_lost_submit"),
        ("v3dv_queue.c", "gather_in_syncs merge_syncobjs update_pending_waits queue_submit_jobs v3dv_queue_driver_submit"),
    ] {
        let source = fs::read_to_string(root.join(file)).unwrap();
        for name in names.split_whitespace() {
            let prefix = format!("\n{name}(");
            let mut matches = source.match_indices(&prefix);
            let Some((start, _)) = matches.next() else {
                assert_eq!(name, "update_pending_waits");
                continue;
            };
            assert!(matches.next().is_none(), "duplicate {name}");
            let ret = source[..start].lines().next_back().unwrap();
            let body = source[start..].split_once("\n}\n").unwrap().0;
            println!("{ret}{body}\n}}");
        }
    }
}
