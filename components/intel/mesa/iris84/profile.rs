// SPDX-License-Identifier: MIT
//! Per-process arena selection for the private Iris83 HasVK environment.
//! The caller still owns driver selection, thermal control and time limits.
use std::{
    env, ffi::OsString, fs, io, os::unix::process::CommandExt, path::Path, process::Command,
};
const LIST: &str = include_str!("../iris83/matched/cases.txt");
const AMBER: [&str; 2] = [
    "vulkan/amber/compute/atomic_barrier_sum_small.amber",
    "vulkan/amber/compute/branch_past_barrier.amber",
];

fn invalid(reason: &str) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidInput, reason)
}

fn comparison(root: &Path, bits32: bool) -> io::Result<Command> {
    let official = root.join("iris20/official64");
    let archive = if bits32 {
        root.join("iris20/official32")
    } else {
        official.clone()
    };
    let bin = if bits32 {
        root.join("iris29/compare32")
    } else {
        official.clone()
    };
    for file in AMBER {
        let data = fs::read(archive.join(file))?;
        if data.is_empty() || data != fs::read(official.join(file))? {
            return Err(invalid(&format!("Amber archive mismatch for {file}")));
        }
    }
    let mut path = OsString::from("--deqp-archive-dir=");
    path.push(archive);
    let mut c = Command::new(bin.join("deqp-vk"));
    c.args([
        "--deqp-log-images=disable",
        "--deqp-log-shader-sources=disable",
    ])
    .arg(path)
    .args([
        "--deqp-caselist-file=list.txt",
        "--deqp-log-filename=results.qpa",
    ]);
    Ok(c)
}

fn profile(args: &[OsString]) -> io::Result<Command> {
    let [mode, path, rest @ ..] = args else {
        return Err(invalid("expected mode and program or CTS root"));
    };
    let path = Path::new(path);
    if !path.is_absolute() {
        return Err(invalid("expected an absolute path"));
    }
    let mut c = match mode.to_str() {
        Some("short" | "large") => {
            let mut c = Command::new(path);
            c.args(rest);
            c
        }
        Some("cts32" | "cts64") if rest.is_empty() => {
            if fs::read("list.txt")? != LIST.as_bytes() || Path::new("results.qpa").try_exists()? {
                return Err(invalid(
                    "use an empty output directory with the pinned list.txt",
                ));
            }
            comparison(path, mode == "cts32")?
        }
        _ => {
            return Err(invalid(
                "expected short|large PROGRAM [ARGS...] or cts32|cts64 CTS_ROOT",
            ))
        }
    };
    c.env_remove("HASVK_HSW_GRID_LANES");
    if mode == "large" {
        c.env("HASVK_HSW_ARENA_MIB", "1024")
            .env("HASVK_STREAM_MAPS", "1");
    } else {
        c.env("HASVK_HSW_ARENA_MIB", "832")
            .env_remove("HASVK_STREAM_MAPS");
        if env::var_os("VK_INSTANCE_LAYERS").is_some_and(|v| {
            v.to_string_lossy()
                .split(':')
                .any(|l| l == "VK_LAYER_COMMAND_paged_compute")
        }) {
            return Err(invalid("unset the paging layer for short comparisons"));
        }
    }
    Ok(c)
}
fn main() -> io::Result<()> {
    let args: Vec<_> = env::args_os().skip(1).collect();
    Err(profile(&args)?.exec())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn arena_and_argument_boundaries() {
        for (mode, size, stream) in [("short", "832", None), ("large", "1024", Some("1"))] {
            let c = profile(&[mode.into(), "/bin/echo".into(), "two words".into()]).unwrap();
            assert_eq!(c.get_args().collect::<Vec<_>>(), ["two words"]);
            let get = |k: &str| {
                c.get_envs()
                    .find(|(key, _)| *key == k)
                    .unwrap()
                    .1
                    .map(|v| v.to_str().unwrap())
            };
            assert_eq!(get("HASVK_HSW_ARENA_MIB"), Some(size));
            assert_eq!(get("HASVK_STREAM_MAPS"), stream);
            assert_eq!(get("HASVK_HSW_GRID_LANES"), None);
        }
    }
    #[test]
    fn reject_ambiguous_arguments() {
        for args in [
            vec![],
            vec!["short", "relative"],
            vec!["bad", "/x"],
            vec!["cts32", "/root", "--override"],
        ] {
            assert!(profile(&args.into_iter().map(OsString::from).collect::<Vec<_>>()).is_err());
        }
    }
    #[test]
    fn independent_archive() {
        let root = env::temp_dir().join(format!("iris84-archive-{}", std::process::id()));
        fs::create_dir(&root).unwrap();
        for file in AMBER {
            let a = root.join("iris20/official32").join(file);
            let b = root.join("iris20/official64").join(file);
            for file in [&a, &b] {
                fs::create_dir_all(file.parent().unwrap()).unwrap();
            }
            fs::write(&b, "control").unwrap();
            assert!(comparison(&root, true).is_err());
            fs::write(&a, "wrong").unwrap();
            assert!(comparison(&root, true).is_err());
            fs::write(&a, "control").unwrap();
        }
        let c = comparison(&root, true).unwrap();
        assert_eq!(
            c.get_program(),
            root.join("iris29/compare32/deqp-vk").as_os_str()
        );
        assert!(c
            .get_args()
            .any(|s| s.to_string_lossy().ends_with("/iris20/official32")));
        assert_eq!(
            comparison(&root, false).unwrap().get_program(),
            root.join("iris20/official64/deqp-vk").as_os_str()
        );
        fs::remove_dir_all(root).unwrap();
    }
}
