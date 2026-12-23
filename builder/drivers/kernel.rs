//! Fetch just the upstream files needed to verify the kernel driver changes.
use std::{
    env, fs,
    os::unix::fs::DirBuilderExt,
    path::{Component, Path, PathBuf},
    process::Command,
};

fn run(cmd: &mut Command) {
    assert!(cmd.status().expect("start command").success(), "{cmd:?}");
}

fn check(root: &Path, manifest: &Path) {
    let mut cmd = if cfg!(target_os = "macos") {
        let mut cmd = Command::new("shasum");
        cmd.args(["-a", "256"]);
        cmd
    } else {
        Command::new("sha256sum")
    };
    run(cmd.current_dir(root).arg("-c").arg(manifest));
}

fn apply(root: &Path, patch: &Path, paths: &[String], reverse: bool) {
    let mut cmd = Command::new("git");
    cmd.current_dir(root)
        .env("GIT_CEILING_DIRECTORIES", root.parent().unwrap())
        .env("GIT_CONFIG_NOSYSTEM", "1")
        .env("GIT_CONFIG_GLOBAL", "/dev/null")
        .args(["apply", "--whitespace=nowarn"]);
    if reverse {
        cmd.arg("-R");
    }
    for path in paths {
        cmd.arg(format!("--include={path}"));
    }
    run(cmd.arg(patch));
}

fn main() {
    let args: Vec<_> = env::args_os().skip(1).collect();
    assert_eq!(args.len(), 2, "kernel-source pi5|intel NEW_DIRECTORY");
    let repo = env::current_dir().unwrap();
    let k = repo.join("components/pi5/kernel");
    let pi = k.join("board/r28/source");
    let intel = repo.join("components/intel/macbookpro11/kernel");
    let (revision, stock) = match args[0].to_str().unwrap() {
        "pi5" => (
            "292ac9b693fa0ccb541abb54c60a8507507ce364",
            pi.join("linux-stock.sha256"),
        ),
        "intel" => (
            "0c2bc7e77f8a46125d6da37a048612fe7dd4be24",
            intel.join("hsw13/linux-stock.sha256"),
        ),
        _ => panic!("unknown target"),
    };
    let out = PathBuf::from(&args[1]);
    fs::DirBuilder::new()
        .mode(0o700)
        .create(&out)
        .expect("need a new output directory");
    let out = out.canonicalize().unwrap();
    let root = out.join("source");
    fs::create_dir(&root).unwrap();
    let mut paths = vec![];
    for row in fs::read_to_string(&stock).unwrap().lines() {
        let (_, name) = row.split_once("  ./").expect("invalid manifest");
        assert!(Path::new(name)
            .components()
            .all(|p| matches!(p, Component::Normal(_))));
        let url = format!("https://raw.githubusercontent.com/torvalds/linux/{revision}/{name}");
        run(Command::new("curl")
            .args([
                "-qfsSL",
                "--proto",
                "=https",
                "--retry",
                "3",
                "--max-time",
                "90",
                "--create-dirs",
                &url,
                "-o",
            ])
            .arg(root.join(name)));
        paths.push(name.to_owned());
    }
    check(&root, &stock);
    let mut series = vec![];
    let mut add = |patch: PathBuf| {
        apply(&root, &patch, &[], false);
        series.push(patch);
    };
    if args[0] == "pi5" {
        check(&pi, &pi.join("inputs.sha256"));
        // r26 also touches unrelated drivers. Stage only the pinned subset.
        apply(&root, &k.join("board/r26/command-r26.patch"), &paths, false);
        let v3d = k.join("v3d/patches");
        for name in fs::read_to_string(v3d.join("series")).unwrap().lines() {
            add(v3d.join(name));
        }
        add(k.join("v3d/0001-v3d-syncobj-timeline.patch"));
        let io = k.join("board/r28/board-io");
        check(&root, &io.join("base.sha"));
        check(&root, &io.join("combined/gpu.sha"));
        add(repo.join("components/mesa/pi5/hw/kernel/0003-v3d-userptr-r28.patch"));
        add(io.join("board.patch"));
        add(io.join("combined/joint.patch"));
        check(&root, &io.join("combined/changed.sha"));
        fs::copy(io.join("command_io.rs"), root.join("lib/command_io.rs")).unwrap();
        for name in ["rtc-d0.patch", "axi.patch", "pmic.patch"] {
            add(pi.join(name));
        }
        check(&root, &pi.join("updated.sha256"));
    } else {
        for name in ["hsw13", "hsw14"] {
            add(intel.join(format!("{name}/{name}.patch")));
            check(&root, &intel.join(format!("{name}/{name}.sha256")));
        }
    }
    // Retain the reviewed post-images and reverse a separate copy.
    let reverse = out.join("reverse");
    run(Command::new("cp").arg("-R").arg(&root).arg(&reverse));
    for patch in series.iter().rev() {
        apply(&reverse, patch, &[], true);
        if patch.ends_with("hsw14.patch") {
            check(&reverse, &intel.join("hsw13/hsw13.sha256"));
        }
    }
    if args[0] == "pi5" {
        fs::remove_file(reverse.join("lib/command_io.rs")).unwrap();
        apply(
            &reverse,
            &k.join("board/r26/command-r26.patch"),
            &paths,
            true,
        );
    }
    check(&reverse, &stock);
    fs::write(out.join("verified"), format!("{revision}\n")).unwrap();
    println!(
        "Verified {} upstream paths for {revision} in both directions",
        paths.len()
    );
}
