// SPDX-License-Identifier: MIT
use std::{env, fs, path::Path};
fn main() {
    let root = env::args().nth(1).expect("evidence/cpu");
    let read = |name: &str| fs::read_to_string(Path::new(&root).join(name)).unwrap();
    assert_eq!(read("rc"), "0\n");
    for arm in ["before", "fixed", "rollback", "repeat", "restored"] {
        let changed = matches!(arm, "fixed" | "repeat");
        assert_eq!(
            read(&format!("{arm}.mirror")),
            format!(
                "CORE_MIRROR stale={} payload=896 guard=896 readback=896\n",
                if changed { 0 } else { 896 }
            )
        );
        assert_eq!(
            read(&format!("{arm}.migrate")),
            if changed {
                "MIGRATE_OK invalid=10 dependencies=6 core=2 ext=2 host_bytes=28160 readback_bytes=26368\n"
            } else {
                "BASELINE_OK\n"
            }
        );
        for k in ["mirror", "migrate"] {
            assert!(read(&format!("{arm}.{k}.err")).is_empty());
        }
        assert_eq!(read(&format!("{arm}.out")),"IMAGE provider=llvmpipe (LLVM 19.1.7, 128 bits) checks=3209 formats=3 types=6 allocations=8 pitch=1 base=1\n");
    }
    for (f, tail) in [
        (
            "fixed.checks",
            "transfers=18 dimensions=10 mapped=1 events=5 failures=0\n",
        ),
        ("fixed.mixed", "checks=50 failures=0 packed=0\n"),
        ("fixed.copy", "checks=40 failures=0\n"),
    ] {
        assert!(read(f).ends_with(tail));
    }
    let kernel = read("fixed.kernel");
    let mut lines = kernel.lines();
    assert_eq!(
        lines.next(),
        Some("CPU_PITCH_REFERENCE platform=rusticl device=llvmpipe (LLVM 19.1.7, 128 bits)")
    );
    for i in 1..=10u32 {
        let mut row = lines.next().unwrap().split_ascii_whitespace();
        assert_eq!(row.next(), Some("CL31_WORDS"));
        assert_eq!(row.next().unwrap(), format!("stamp={i}"));
        for j in 0..80u32 {
            let word = if (16..64).contains(&j) {
                j + 16 * (i - 1) + 1
            } else {
                0xa5000000 | (i << 8) | j
            };
            assert_eq!(row.next().unwrap(), format!("{word:08x}"));
        }
        assert!(row.next().is_none());
    }
    assert!(lines.next().is_none());
    println!("MIGRATION_PASS arms=5 successful_transfers=4x2 guards=896 pitch_reference_words=800");
}
