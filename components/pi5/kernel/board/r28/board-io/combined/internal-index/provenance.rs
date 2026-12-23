// SPDX-License-Identifier: GPL-2.0
//! Read-only check of this exact three-patch build on Linux.
//! Independently replay all hunks using only the reviewed positions.
use std::{collections::BTreeMap, env, fs, path::Path, process::Command};

fn pinned(path: &Path, expected: &str) {
    assert!(path.symlink_metadata().unwrap().is_file());
    let output = Command::new("sha256sum")
        .arg("--")
        .arg(path)
        .output()
        .unwrap();
    assert!(output.status.success());
    assert_eq!(
        std::str::from_utf8(&output.stdout)
            .unwrap()
            .split_whitespace()
            .next(),
        Some(expected),
        "{}",
        path.display()
    );
}
fn range(word: &str, prefix: char) -> (usize, usize) {
    let (start, count) = word.strip_prefix(prefix).unwrap().split_once(',').unwrap();
    (start.parse().unwrap(), count.parse().unwrap())
}
fn apply(map: &mut BTreeMap<String, String>, patch: &str, number: usize) {
    let mut lines = patch.split_inclusive('\n');
    let mut file = "";
    let mut h = 0;
    let mut total = 0;
    while let Some(row) = lines.next() {
        if let Some(path) = row.strip_prefix("--- a/") {
            file = path.strip_suffix('\n').unwrap();
            assert_eq!(lines.next().unwrap(), format!("+++ b/{file}\n"));
            h = 0;
        } else if let Some(body) = row.strip_prefix("@@ ") {
            let mut nums = body.split_ascii_whitespace();
            let (old, n) = range(nums.next().unwrap(), '-');
            let (new, m) = range(nums.next().unwrap(), '+');
            assert_eq!(nums.next(), Some("@@"));
            let offset = match (number, file, h) {
                (0, "drivers/gpu/drm/v3d/v3d_drv.c", 0 | 1) => 17,
                (0, "drivers/gpu/drm/v3d/v3d_drv.h", 0) => 3,
                (0, "drivers/gpu/drm/v3d/v3d_drv.h", 1) => 12,
                _ => 0,
            };
            let data = map.get_mut(file).unwrap();
            let at = new - 1 - offset;
            let first = data
                .split_inclusive('\n')
                .take(at)
                .map(str::len)
                .sum::<usize>();
            let (mut remove, mut add) = (String::new(), String::new());
            let (mut a, mut b) = (0, 0);
            while a < n || b < m {
                let (kind, s) = lines.next().unwrap().split_at(1);
                assert!(matches!(kind, " " | "-" | "+"));
                if kind != "+" {
                    remove.push_str(s);
                    a += 1
                }
                if kind != "-" {
                    add.push_str(s);
                    b += 1
                }
            }
            assert_eq!((a, b), (n, m));
            assert!(
                data[first..].starts_with(&remove),
                "context {file} at {old}"
            );
            data.replace_range(first..first + remove.len(), &add);
            h += 1;
            total += 1;
        }
    }
    assert_eq!(total, [11, 11, 10][number]);
}
fn expected(source: &str) -> String {
    let mut out=source.replace("CONFIG_LOCALVERSION=\"-command-pi5-r28-boardup1\"","CONFIG_LOCALVERSION=\"-command-pi5-r28-boardup2\"")
 .replace("CONFIG_INITRAMFS_SOURCE=\"\"","CONFIG_INITRAMFS_SOURCE=\"board.list\"\nCONFIG_INITRAMFS_ROOT_UID=0\nCONFIG_INITRAMFS_ROOT_GID=0");
    let mut extra = String::from("CONFIG_RD_ZSTD=y\n");
    for name in ["GZIP", "BZIP2", "LZMA", "XZ", "LZO", "LZ4", "ZSTD"] {
        extra.push_str(&format!(
            "# CONFIG_INITRAMFS_COMPRESSION_{name} is not set\n"
        ));
    }
    extra.push_str("CONFIG_INITRAMFS_COMPRESSION_NONE=y");
    out = out.replace("CONFIG_RD_ZSTD=y", &extra);
    out
}
fn main() {
    let args: Vec<_> = env::args_os().skip(1).collect();
    let [pins, source, stage, config] = args.as_slice() else {
        panic!("INPUTS PRISTINE PATCHED CONFIG")
    };
    let paths = Path::new(pins);
    let mut files = BTreeMap::new();
    for (name, hash) in [
        (
            "base.sha",
            "72ccc2235507aaec747b71aa985bd388dee5f7118ed2c0d2934789b01662c53c",
        ),
        (
            "gpu.sha",
            "053c876f3a1cdc19b375cdf04bfa07130253f8bc6b5c989b15032301674d5bd4",
        ),
    ] {
        pinned(&paths.join(name), hash);
        for row in fs::read_to_string(paths.join(name)).unwrap().lines() {
            let (sum, file) = row.split_once("  ").unwrap();
            let file = file.strip_prefix("./").unwrap_or(file);
            let path = Path::new(source).join(file);
            pinned(&path, sum);
            files.insert(file.to_owned(), fs::read_to_string(path).unwrap());
        }
    }
    assert_eq!(files.len(), 15);
    assert!(!Path::new(source).join("lib/command_io.rs").exists());
    for (i, (p, digest)) in [
        (
            "userptr.patch",
            "fb72199ad928a98dd3855fe1cce32eda4812cef8dc5af06b7b948a0a697af200",
        ),
        (
            "board.patch",
            "1155353133a8687418d71be63ee71225b90023cb7f517903513f7591812fafe9",
        ),
        (
            "joint.patch",
            "05264842cad2b030b7dd32520748fa69655ebef759ec2f16a5a544813875dee1",
        ),
    ]
    .into_iter()
    .enumerate()
    {
        pinned(&paths.join(p), digest);
        apply(&mut files, &fs::read_to_string(paths.join(p)).unwrap(), i);
    }
    let stage = Path::new(stage);
    for (name, body) in &files {
        let path = stage.join(name);
        assert!(path.symlink_metadata().unwrap().is_file());
        assert!(!stage.join(format!("{name}.rej")).exists());
        assert!(
            fs::read(path).unwrap() == body.as_bytes(),
            "changed output {name}"
        );
    }
    pinned(
        &stage.join("lib/command_io.rs"),
        "76af81e58c3698c4226875da24620c368c5774f7da43ede7156d66667cd3bf49",
    );
    let base = paths.join("ready/config");
    pinned(
        &base,
        "5135447ebbc999c27497b533b405c6041e2c930ae704998fd643c4473efbdc75",
    );
    let want = expected(&fs::read_to_string(base).unwrap());
    let got = fs::read_to_string(config).unwrap();
    assert!(got == want, "wrong merged config");
    for flag in [
        "COMMAND_PI_IO",
        "ARM64_4K_PAGES",
        "PREEMPT",
        "HZ_1000",
        "RUST",
        "DRM_V3D",
        "MMC_SDHCI",
        "MACB",
        "ZSMALLOC",
        "USB_XHCI_HCD",
        "USB_STORAGE",
        "BLK_DEV_INITRD",
        "BLK_DEV_LOOP",
        "EXT4_FS",
        "MODULE_SIG",
        "RD_GZIP",
        "INITRAMFS_COMPRESSION_NONE",
    ] {
        assert!(got.lines().any(|s| s == format!("CONFIG_{flag}=y")));
    }
    println!(
        "PROVENANCE_PASS patches=3 hunks=32 known_offsets=4 files=16 config_lines={} flags=17",
        got.lines().count()
    );
}
