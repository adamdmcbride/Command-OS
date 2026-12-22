// SPDX-License-Identifier: GPL-2.0
//! Match the mode of two built-in module indexes to stock in a private
//! uncompressed newc stream. Refuse other names, modes or input layouts.
use std::io::{self, Read, Write};
const REL: &str = "7.4.0-rc6-command-pi5-r28-boardup1";
fn normalize(buf: &mut [u8]) -> Option<()> {
    let mut pos = 0usize;
    let mut offsets = [None; 2];
    let targets = ["modules.builtin", "modules.builtin.modinfo"]
        .map(|name| format!("usr/lib/modules/{REL}/{name}"));
    loop {
        let h = buf.get(pos..pos.checked_add(110)?)?;
        if &h[..6] != b"070701" {
            return None;
        }
        let field = |i: usize| {
            usize::from_str_radix(std::str::from_utf8(&h[6 + i * 8..14 + i * 8]).ok()?, 16).ok()
        };
        let size = field(6)?;
        let end = (pos + 110).checked_add(field(11)?)?;
        let name = buf.get(pos + 110..end)?.strip_suffix(&[0])?;
        if name.contains(&0) || name.is_empty() {
            return None;
        }
        for (i, target) in targets.iter().enumerate() {
            if name == target.as_bytes() {
                if field(1)? != 0o100600
                    || field(4)? != 1
                    || size == 0
                    || offsets[i].replace(pos + 14).is_some()
                {
                    return None;
                }
            }
        }
        pos = end
            .checked_next_multiple_of(4)?
            .checked_add(size)?
            .checked_next_multiple_of(4)?;
        if name == b"TRAILER!!!" {
            if size != 0 || buf.get(pos..)?.iter().any(|x| *x != 0) {
                return None;
            }
            break;
        }
    }
    let indexes = [offsets[0]?, offsets[1]?];
    for i in indexes {
        buf[i..i + 8].copy_from_slice(b"000081A4");
    }
    Some(())
}
fn main() {
    let mut bytes = vec![];
    io::stdin()
        .take(128 * 1024 * 1024 + 1)
        .read_to_end(&mut bytes)
        .unwrap();
    assert!(bytes.len() <= 128 * 1024 * 1024);
    let mut copy = bytes.clone();
    normalize(&mut copy).expect("unexpected metadata in private image");
    assert_eq!(bytes.iter().zip(&copy).filter(|(a, b)| a != b).count(), 4);
    assert!(normalize(&mut copy).is_none());
    io::stdout().write_all(&copy).unwrap();
}
