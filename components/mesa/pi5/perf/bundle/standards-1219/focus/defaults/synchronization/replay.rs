// SPDX-License-Identifier: MIT
// Run from synchronization, with a Mesa export and a new scratch directory.
// Never patch or build inside the input tree.
use std::{
    env, fs,
    path::{Path, PathBuf},
    process::Command,
};

fn run(at: &Path, exe: &str, args: &[&str], code: i32) -> String {
    let r = Command::new(exe)
        .current_dir(at)
        .args(args)
        .output()
        .unwrap();
    assert_eq!(
        r.status.code(),
        Some(code),
        "{exe} {args:?}: {} {}",
        String::from_utf8_lossy(&r.stdout),
        String::from_utf8_lossy(&r.stderr)
    );
    String::from_utf8(r.stdout).unwrap()
}
fn path(p: &Path) -> &str {
    p.to_str().unwrap()
}
fn verify(at: &Path, manifest: &Path) {
    run(at, "shasum", &["-a", "256", "-c", path(manifest)], 0);
}
fn apply(tree: &Path, file: &Path, reverse: bool) {
    let mut args = vec!["apply"];
    if reverse {
        args.push("-R");
    }
    args.push(path(file));
    run(tree, "git", &args, 0);
}
fn body(src: &str, name: &str, ret: &str) -> String {
    let first = format!("\n{name}(");
    assert_eq!(src.matches(&first).count(), 1);
    let tail = &src[src.find(&first).unwrap() + 1..];
    let (func, _) = tail.split_once("\n}\n").unwrap();
    format!("{ret} {func}\n}}\n")
}
fn gallium(tree: &Path, dir: &Path, tests: &Path) {
    let read =
        |name: &str| fs::read_to_string(tree.join("src/gallium/drivers/v3d").join(name)).unwrap();
    let f = read("v3d_fence.c");
    let c = read("v3d_context.c");
    let mut server = String::new();
    for (func, ret) in [
        ("v3d_fence_wait", "bool"),
        ("v3d_fence_failure", "static void"),
        ("v3d_fence_server_signal", "static void"),
        ("v3d_wait_snapshot", "static bool"),
        ("v3d_fence_server_sync", "static void"),
        ("v3d_fence_get_fd", "static int"),
    ] {
        server += &body(&f, func, ret);
    }
    server += &body(&c, "v3d_get_device_reset_status", "static status");
    server += &body(&read("v3dx_tfu.c"), "v3d_tfu_dependencies", "static bool");
    let pending = read("v3d_pending.cpp");
    fs::write(
        dir.join("pending.inc"),
        body(&pending, "v3d_input_sync", "bool") + &body(&pending, "v3d_sync_submitted", "void"),
    )
    .unwrap();
    fs::write(dir.join("server.inc"), server).unwrap();
    fs::write(
        dir.join("flush.inc"),
        body(&c, "v3d_pipe_flush", "static void"),
    )
    .unwrap();
    run(
        dir,
        "c++",
        &[
            "-std=c++17",
            "-O2",
            "-I.",
            path(&tests.join("gl/failure.cpp")),
            "-o",
            "gltest",
        ],
        0,
    );
    let seen = run(dir, "./gltest", &[], 0);
    assert!(seen.contains("wait_errors=12 cross_engine=2 reset_controls=4"));
    assert!(seen
        .contains("cases=72 misses file=0 binary=0 timeline=0 flush=0 snapshots=4/4 errors=0/18"));
    print!("{seen}");
}
fn vulkan(dir: &Path, tests: &Path, arm: &str, extended: bool, result: &str, rc: i32) {
    let file = if extended {
        "vk/mixed.cpp"
    } else {
        "vk/test.cpp"
    };
    run(
        dir,
        "c++",
        &[
            "-std=gnu++20",
            "-I.",
            path(&tests.join(file)),
            "-o",
            "vktest",
        ],
        0,
    );
    let seen = run(dir, "./vktest", &[], rc);
    assert_eq!(seen.trim(), result);
    print!("{arm} {seen}");
}
fn main() {
    let args: Vec<PathBuf> = env::args_os().skip(1).map(PathBuf::from).collect();
    assert_eq!(
        args.len(),
        2,
        "usage: replay <Mesa export> <new directory outside any checkout>"
    );
    let tests = env::current_dir().unwrap();
    let scratch = &args[1];
    fs::create_dir(scratch).unwrap();
    let dir = scratch.canonicalize().unwrap();
    assert!(!dir.ancestors().any(|a| a.join(".git").exists()));
    let tree = dir.join("patched");
    let origin = dir.join("origin");
    let manifests = [
        "../relay/source.sha",
        "cl/origin.sha",
        "cl/transfer.sha",
        "cl/profiling.sha",
        "vk/parent.sha",
    ];
    let mut files = std::collections::BTreeSet::new();
    for name in manifests.into_iter().chain(["gl/parent.sha"]) {
        for row in fs::read_to_string(tests.join(name)).unwrap().lines() {
            let file = row.split_whitespace().nth(1).unwrap();
            assert!(file.starts_with("src/") && !file.contains(".."));
            files.insert(file.to_owned());
        }
    }
    for name in &files {
        for copy in [&tree, &origin] {
            let out = copy.join(name);
            fs::create_dir_all(out.parent().unwrap()).unwrap();
            fs::copy(args[0].join(name), out).unwrap();
        }
    }
    for manifest in manifests {
        verify(&tree, &tests.join(manifest));
    }
    fs::copy(tests.join("cl/test.rs"), dir.join("test.rs")).unwrap();
    run(
        &dir,
        "rustc",
        &[
            "--edition=2021",
            path(&tests.join("vk/slice.rs")),
            "-o",
            "slice",
        ],
        0,
    );
    let deltas = [
        "../relay/wait.patch",
        "../relay/flush.patch",
        "gl/failure.patch",
        "../pitch/stride.patch",
        "../pitch/extended/host.patch",
        "../pitch/extended/query.patch",
        "cl/copy.patch",
        "cl/copy2.patch",
        "cl/write.patch",
        "cl/rusticl.patch",
        "vk/errors.patch",
        "vk/carry.patch",
        "vk/mixed.patch",
        "cl/profile.patch",
    ];
    for (n, d) in deltas.iter().enumerate() {
        if n == 2 {
            verify(&tree, &tests.join("gl/parent.sha"));
        }
        apply(&tree, &tests.join(d), false);
        if n == 2 {
            gallium(&tree, &dir, &tests);
        }
        if n == 9 {
            verify(&tree, &tests.join("cl/patched.sha"));
            for (cfg, count) in [("baseline", 1), ("corrected", 7)] {
                run(
                    &dir,
                    "rustc",
                    &[
                        "--edition=2021",
                        "--cfg",
                        cfg,
                        "--test",
                        "test.rs",
                        "-o",
                        "cltest",
                    ],
                    0,
                );
                let out = run(&dir, "./cltest", &[], 0);
                assert!(out.contains(&format!("{count} passed; 0 failed")));
                println!("CL {cfg} {count}");
            }
        }
        if *d == "cl/profile.patch" {
            let source =
                fs::read_to_string(tree.join("src/gallium/frontends/rusticl/core/event.rs"))
                    .unwrap();
            let snippet = &source[source.find("    pub fn new(").unwrap()
                ..source.find("    pub fn new_user(").unwrap()];
            fs::write(
                dir.join("constructor.inc"),
                format!("impl Event {{\n{snippet}\n}}"),
            )
            .unwrap();
            fs::copy(tests.join("cl/profile.rs"), dir.join("profile.rs")).unwrap();
            run(
                &dir,
                "rustc",
                &["--edition=2021", "profile.rs", "-o", "profile"],
                0,
            );
            print!("{}", run(&dir, "./profile", &[], 0));
            continue;
        }
        if n >= 9 {
            let bodies = run(&dir, "./slice", &["patched"], 0);
            fs::write(dir.join("bodies.inc"), bodies).unwrap();
            if n < 12 {
                let (label, loss, carry, rc) =
                    [("base", 6, 13, 1), ("errors", 0, 13, 1), ("carry", 0, 0, 0)][n - 9];
                vulkan(
                    &dir,
                    &tests,
                    label,
                    false,
                    &format!("loss_misses={loss} carry_misses={carry}"),
                    rc,
                );
            }
            if n >= 11 {
                let (misses, transitions, rc) = if n == 11 { (4088, 2, 1) } else { (0, 0, 0) };
                vulkan(&dir,&tests,d,true,&format!("loss_misses=0 carry_misses=0 mixed_misses={misses} transition_misses={transitions} batch_checks=16384"),rc);
            }
        }
    }
    for d in deltas.iter().rev() {
        apply(&tree, &tests.join(d), true);
    }
    for file in &files {
        assert_eq!(
            fs::read(tree.join(file)).unwrap(),
            fs::read(origin.join(file)).unwrap()
        );
    }
    println!(
        "SYNC_PASS patches={} restored={}",
        deltas.len(),
        files.len()
    );
}
