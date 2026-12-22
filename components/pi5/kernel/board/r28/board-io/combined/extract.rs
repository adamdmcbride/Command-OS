// SPDX-License-Identifier: GPL-2.0
//! Extract unchanged function bodies from the two private Linux trees.
use std::{env, fs, path::Path};
fn part<'a>(s: &'a str, a: &str, b: &str) -> &'a str {
    assert_eq!(s.matches(a).count(), 1, "missing or ambiguous {a}");
    let from = &s[s.find(a).unwrap()..];
    &from[..from.find(b).unwrap()]
}
fn main() {
    let root = env::args().nth(1).expect("kernel tree");
    let read = |name: &str| {
        fs::read_to_string(Path::new(&root).join("drivers/gpu/drm/v3d").join(name)).unwrap()
    };
    let bo = read("v3d_bo.c");
    let sched = read("v3d_sched.c");
    let submit = read("v3d_submit.c");
    println!(
        "{}",
        part(&bo, "void v3d_get_bo_vaddr(", "int v3d_create_bo_ioctl(")
    );
    println!(
        "{}",
        part(
            &submit,
            "static int\nv3d_check_copy_extent(",
            "/**\n * v3d_submit_cpu_ioctl"
        )
    );
    let start = if sched.contains("static bool v3d_cpu_map(") {
        "static bool v3d_cpu_map("
    } else {
        "static void\nv3d_rewrite_csd_job_wg_counts_from_indirect("
    };
    println!(
        "{}",
        part(&sched, start, "static void\nv3d_reset_performance_queries(")
    );
    println!(
        "{}",
        part(
            &sched,
            "static void\nv3d_copy_performance_query(",
            "static const v3d_cpu_job_fn"
        )
    );
    println!(
        "{}",
        part(
            &sched,
            "static bool v3d_job_failed(",
            "static struct dma_fence *v3d_bin_job_run"
        )
    );
}
