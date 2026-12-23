//! Reconstruct driver sources from upstream archives without a local Mesa fork.
use std::{
    env, fs,
    io::Write,
    os::unix::fs::DirBuilderExt,
    path::{Path, PathBuf},
    process::{Command, Stdio},
};

fn run(cmd: &mut Command) -> String {
    let out = cmd.output().expect("start tool");
    assert!(
        out.status.success(),
        "{cmd:?}: {}",
        String::from_utf8_lossy(&out.stderr)
    );
    String::from_utf8(out.stdout).unwrap().trim().to_owned()
}
fn verify(file: &Path, want: &str) {
    let mut sum = if cfg!(target_os = "macos") {
        let mut s = Command::new("shasum");
        s.args(["-a", "256"]);
        s
    } else {
        Command::new("sha256sum")
    };
    let hash = run(sum.arg(file));
    assert_eq!(
        hash.split_whitespace().next(),
        Some(want),
        "checksum for {}",
        file.display()
    );
}
struct Replay {
    repo: PathBuf,
    patches: Vec<(PathBuf, bool)>,
}
impl Replay {
    fn git(&self) -> Command {
        let mut c = Command::new("git");
        c.current_dir(&self.repo)
            .env("GIT_CONFIG_NOSYSTEM", "1")
            .env("GIT_CONFIG_GLOBAL", "/dev/null");
        c
    }
    fn tree(&self, want: &str) {
        assert_eq!(
            run(self.git().arg("write-tree")),
            want,
            "after {:?}",
            self.patches.last()
        );
        println!("verified {want}");
    }
    fn import(&self, archive: &Path, hash: &str) {
        verify(archive, hash);
        run(Command::new("tar")
            .args(["-xzf"])
            .arg(archive)
            .args(["--strip-components=1", "-C"])
            .arg(&self.repo));
        run(self.git().args(["init", "-q", "--object-format=sha1"]));
        run(self.git().args(["config", "core.ignorecase", "false"]));
        let files = self
            .git()
            .args(["ls-files", "--others", "-z"])
            .output()
            .unwrap();
        assert!(files.status.success());
        let mut index = self
            .git()
            .args(["update-index", "--add", "-z", "--stdin"])
            .stdin(Stdio::piped())
            .spawn()
            .unwrap();
        index
            .stdin
            .take()
            .unwrap()
            .write_all(&files.stdout)
            .unwrap();
        assert!(index.wait().unwrap().success());
    }
    fn apply(&self, path: &Path, reverse: bool) {
        let mut cmd = self.git();
        cmd.args(["apply", "--cached", "--whitespace=nowarn"]);
        if reverse {
            cmd.arg("-R");
        }
        run(cmd.arg(path));
    }
    fn series(&mut self, list: &str) {
        for row in list
            .lines()
            .filter(|s| !s.is_empty() && !s.starts_with('#'))
        {
            let (op, item) = row.split_once(' ').expect("bad series");
            match op {
                "tree" => self.tree(item),
                "pick" | "undo" => {
                    let (hash, path) = item.split_once(' ').unwrap();
                    let path = fs::canonicalize(path).unwrap_or_else(|_| panic!("missing {path}"));
                    assert!(path.starts_with(env::current_dir().unwrap()));
                    verify(&path, hash);
                    self.apply(&path, op == "undo");
                    self.patches.push((path, op == "undo"));
                }
                _ => panic!("unknown operation {op}"),
            }
        }
    }
    fn restore(&mut self, n: usize) {
        while self.patches.len() > n {
            let (p, rev) = self.patches.pop().unwrap();
            self.apply(&p, !rev);
        }
    }
    fn export(&self, out: &Path, tree: &str) {
        self.tree(tree);
        fs::create_dir(out).unwrap();
        run(self
            .git()
            .args(["checkout-index", "--all"])
            .arg(format!("--prefix={}/", out.display())));
        println!("exported {}", out.display());
    }
}

fn main() {
    let args: Vec<_> = env::args().skip(1).collect();
    assert_eq!(
        args.len(),
        3,
        "use: driver-source pi5|intel UPSTREAM.tar.gz NEW_DIRECTORY"
    );
    for k in [
        "GIT_DIR",
        "GIT_INDEX_FILE",
        "GIT_WORK_TREE",
        "GIT_OBJECT_DIRECTORY",
        "GIT_ALTERNATE_OBJECT_DIRECTORIES",
        "GIT_COMMON_DIR",
    ] {
        assert!(env::var_os(k).is_none(), "unset {k} before running");
    }
    let pi = match args[0].as_str() {
        "pi5" => true,
        "intel" => false,
        _ => panic!("unknown target"),
    };
    let (pin, upstream) = if pi {
        (
            "b9be968e1a650f4371c763a330a1283900e8c9eaf9bf5278536dd4350937b969",
            "288081e4a7b960dc575228e1fa0f157c0176271d",
        )
    } else {
        (
            "09e76d047554aae63bf54f059bc3959f4e6a9aefd5223cdb12ba2a631a78595f",
            "5d1d3667a18266830183a2cde58b241f6d593049",
        )
    };
    fs::DirBuilder::new()
        .mode(0o700)
        .create(&args[2])
        .expect("need a new output directory");
    let out = fs::canonicalize(&args[2]).unwrap();
    let mut r = Replay {
        repo: out.join("upstream"),
        patches: Vec::new(),
    };
    fs::create_dir(&r.repo).unwrap();
    r.import(Path::new(&args[1]), pin);
    r.tree(upstream);
    // The Haswell development tree omitted Meson fallback package files.
    // Reproduce this in the temporary index only, retaining upstream bytes.
    let helpers = "subprojects/packagefiles";
    if !pi {
        assert_eq!(
            run(r.git().args(["ls-files", "--", helpers])),
            include_str!("intel-omissions.txt").trim_end()
        );
        run(r.git().args(["rm", "-rq", "--cached", "--", helpers]));
    }
    let read = |name: &str| fs::read_to_string(format!("builder/drivers/{name}.series")).unwrap();
    r.series(&read(&args[0]));
    let checkpoint = r.patches.len();
    let (base, targets): (&str, &[(&str, &str)]) = if pi {
        (
            "f45be9fbf54982b338d59055a6c81a9e477f5d47",
            &[
                ("pi5-base", "f45be9fbf54982b338d59055a6c81a9e477f5d47"),
                ("pi5-dense", "29ff5715dda402b5e4d5d2d79b93fa8c3705ec31"),
                ("pi5-gallium", "0f1b2cfe59d331d195dfe9578f6deac732884cd6"),
                ("pi5-control", "713487346d4a0af42380f7df7c2a7e7ea0ccba15"),
                ("pi5-v3dv", "3838fc80365ef3fbf11329848f3d5e0a8b0e2c62"),
                ("pi5-rusticl", "d6bea853d95604136c3d35a153debacbbcec6a3f"),
            ],
        )
    } else {
        (
            "ea1c397de99e2d4315b78510a6d502c0a655c241",
            &[
                ("intel-joint-v", "a8bfb406d19f1c2695c53086aa00f5a0c203dee3"),
                ("intel-bs", "773539d0eaac21255e4a0abecd4aea7d15031716"),
                ("intel-rusticl", "b07cb0e3d47a5d86e47841f99b57d52f0e5d3b21"),
            ],
        )
    };
    r.tree(base);
    for &(name, tree) in targets {
        r.series(&read(name));
        r.export(&out.join(name), tree);
        r.restore(checkpoint);
        r.tree(base);
    }
    r.restore(0);
    if !pi {
        run(r
            .git()
            .args(["restore", "--staged", "--source", upstream, "--", helpers]));
    }
    r.tree(upstream);
    fs::write(out.join("verified"), format!("{} {upstream}\n", args[0])).unwrap();
}
