// SPDX-License-Identifier: GPL-2.0
//! Generate additional Kbuild initramfs entries from the pinned newc supplement.
//! Run in a fresh writable kernel output directory after checking input hashes.
use std::{env, fs, path::Path};
const OLD: &str = "usr/lib/modules/7.4.0-rc6-command-pi5-r28-boardup1";
const NEW: &str = "usr/lib/modules/7.4.0-rc6-command-pi5-r28-boardup2";
fn main() {
    let src = fs::read(env::args_os().nth(1).unwrap()).unwrap();
    let mut pos = 0;
    let mut files = std::collections::BTreeMap::new();
    for n in 0..=15 {
        let h = &src[pos..pos + 110];
        assert_eq!(&h[..6], b"070701");
        let field = |i: usize| {
            usize::from_str_radix(std::str::from_utf8(&h[6 + i * 8..14 + i * 8]).unwrap(), 16)
                .unwrap()
        };
        let end = pos + 110 + field(11);
        let path = std::str::from_utf8(&src[pos + 110..end])
            .unwrap()
            .strip_suffix('\0')
            .unwrap();
        let data = end.next_multiple_of(4);
        pos = (data + field(6)).next_multiple_of(4);
        if n == 15 {
            assert_eq!(path, "TRAILER!!!");
            assert_eq!(field(6), 0);
            assert!(src[pos..].iter().all(|&b| b == 0));
            break;
        }
        if n == 0 {
            assert_eq!(
                (path, field(1), field(2), field(3), field(6)),
                (OLD, 0o40755, 0, 0, 0)
            );
            continue;
        }
        let leaf = path.strip_prefix(OLD).unwrap().strip_prefix('/').unwrap();
        assert!(
            leaf.starts_with("modules.")
                && leaf.bytes().all(|b| b.is_ascii_lowercase() || b == b'.')
        );
        assert_eq!((field(1), field(4)), (0o100644, 1));
        let mut bytes = src[data..data + field(6)].to_vec();
        if leaf == "modules.builtin.modinfo" {
            let key = b"\0batman_adv.version=7.4.0-rc6-command-pi5-r28-boardup1\0";
            let offsets: Vec<_> = bytes
                .windows(key.len())
                .enumerate()
                .filter_map(|(i, s)| (s == key).then_some(i))
                .collect();
            assert_eq!(offsets.len(), 1);
            bytes[offsets[0] + key.len() - 2] = b'2';
        }
        assert!(files.insert(leaf, (bytes, field(2), field(3))).is_none());
    }
    assert_eq!(files.len(), 14);
    assert!(files.contains_key("modules.builtin.modinfo"));
    fs::create_dir("embedded").unwrap();
    for dir in ["usr", "usr/lib", "usr/lib/modules", NEW] {
        println!("dir /{dir} 0755 0 0")
    }
    for (leaf, (bytes, uid, gid)) in files {
        fs::write(Path::new("embedded").join(leaf), bytes).unwrap();
        println!("file /{NEW}/{leaf} embedded/{leaf} 0644 {uid} {gid}");
    }
}
